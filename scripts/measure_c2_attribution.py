#!/usr/bin/env python3
"""Matched, local-only C0/C1/C2 attribution; never install, load SA or change service state."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import pwd
import random
import signal
import socket
import struct
import subprocess
import sys
import time

from measure_c0_baseline import count_reply, distribution, config_snapshot, write_private
from qualify_runtime import qualification_environment, find_scroot, yabai_pids, process_executable

ROOT = Path(__file__).resolve().parents[1]
VARIANTS = {
    "c0": ("98ce3860755fbce5c0b8c5b5e6f63fc7aa257a95", ("cli", "legacy")),
    "c1": ("ead3304cc6cb52a169d9b2897ea141fb18aa9ad9", ("cli", "legacy")),
    "c2": ("68b5d9012279de87e75e95f74e46da52c7bdd2da", ("cli", "legacy", "framed")),
    "c2-timed": ("5709c1269ffc40bce66900a64f769ffcba545235", ("cli", "legacy", "framed", "timed")),
}
DOMAINS = ("displays", "spaces", "windows")
TOKEN = b"__yabai_ipc2\0"
TIMING = b"__yabai_ipc_timing1\0"
FRAME_MAGIC = 0x32425959
TIMING_MAGIC = 0x31544d4959414259
LIMIT = 8 * 1024 * 1024
PHASES = ("admission_ms", "queue_ms", "owner_ms", "worker_resume_ms", "server_write_ms")
SOCKET = f"/tmp/yabai_{pwd.getpwuid(os.geteuid()).pw_name}.socket"


def command(args, *, cwd=ROOT, timeout=60, capture=True):
    return subprocess.run([str(x) for x in args], cwd=cwd, check=True,
                          capture_output=capture, text=True, timeout=timeout)


def query_body(domain, mode):
    if domain not in DOMAINS or mode not in ("legacy", "framed", "timed"):
        raise ValueError("not an admitted read-only query")
    prefix = {"legacy": b"", "framed": TOKEN, "timed": TIMING}[mode]
    return prefix + b"query\0--" + domain.encode("ascii") + b"\0id\0\0"


def decode_reply(raw, mode):
    phases = {}
    if mode != "legacy":
        trailer = 56 if mode == "timed" else 0
        if len(raw) < 8 + trailer:
            raise ValueError("missing complete framed reply")
        magic, size = struct.unpack_from("=II", raw)
        if magic != FRAME_MAGIC or size > LIMIT or len(raw) != 8 + size + trailer:
            raise ValueError("invalid framed reply length or magic")
        if trailer:
            marker, *stamps = struct.unpack_from("=7Q", raw, 8 + size)
            if marker != TIMING_MAGIC or not all(stamps) or stamps != sorted(stamps):
                raise ValueError("invalid timing trailer")
            phases = {name: (b-a)/1e6 for name, a, b in zip(PHASES, stamps, stamps[1:])}
        raw = raw[8:8+size]
    if len(raw) > LIMIT or raw.startswith(b"\x07"):
        raise ValueError("oversized or refused query")
    return count_reply(raw.decode("utf-8")), phases


def socket_query(domain, mode, timeout=5.0):
    body = query_body(domain, mode)
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as sock:
        start = time.perf_counter_ns()
        deadline = time.monotonic() + timeout

        def remaining():
            value = deadline - time.monotonic()
            if value <= 0:
                raise TimeoutError("absolute socket deadline")
            sock.settimeout(value)

        remaining()
        sock.connect(SOCKET)
        connected = time.perf_counter_ns()
        remaining()
        sock.sendall(struct.pack("=i", len(body)) + body)
        sock.shutdown(socket.SHUT_WR)
        sent = time.perf_counter_ns()
        data = bytearray()
        first = None
        while True:
            remaining()
            part = sock.recv(65536)
            if not part:
                break
            if first is None:
                first = time.perf_counter_ns()
            data.extend(part)
            if len(data) > LIMIT + 64:
                raise ValueError("reply exceeded limit")
        end = time.perf_counter_ns()
    count, phases = decode_reply(data, mode)
    if first is None:
        raise ValueError("empty query response")
    return {"total_ms": (end-start)/1e6, "connect_ms": (connected-start)/1e6,
            "client_send_ms": (sent-connected)/1e6, "first_byte_ms": (first-start)/1e6,
            "receive_tail_ms": (end-first)/1e6, "count": count, **phases}


def cli_query(binary, domain=None):
    argv = [binary, "--version"] if domain is None else [binary, "-m", "query", "--"+domain, "id"]
    start = time.perf_counter_ns()
    out = command(argv, timeout=5).stdout
    elapsed = (time.perf_counter_ns()-start)/1e6
    if domain is None:
        if not out.strip().startswith("yabai-v"):
            raise ValueError("unexpected version output")
        return {"total_ms": elapsed}
    return {"total_ms": elapsed, "count": count_reply(out)}


def schedule(modes, samples, seed):
    # One process launch control per mini-block; all modes/domains
    # interleaved without concurrent clients or burst bias.
    rng = random.Random(seed)
    order = []
    for _ in range(samples):
        block = [(mode, domain) for mode in modes for domain in DOMAINS]
        block.append(("version", "control"))
        rng.shuffle(block)
        order.extend(block)
    return order


def summarize(rows):
    groups = {}
    for row in rows:
        key = row["mode"] + "/" + row["domain"]
        group = groups.setdefault(key, {})
        for k, v in row["measurements"].items():
            if k.endswith("_ms"):
                group.setdefault(k, []).append(v)
    return {key: {k: distribution(v) for k, v in metrics.items()}
            for key, metrics in groups.items()}


def order_for(round_index):
    keys = list(VARIANTS)
    return keys if round_index == 0 else list(reversed(keys))


def inspect_idle():
    if find_scroot():
        raise RuntimeError("Scroot running; close it before benchmarking")
    if yabai_pids():
        raise RuntimeError("existing yabai process; stop your foreground daemon or service yourself")


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024*1024), b""):
            h.update(block)
    return h.hexdigest()


def verify(root, ref):
    if command(["git", "rev-parse", "HEAD"], cwd=root).stdout.strip() != ref:
        raise RuntimeError("worktree revision mismatch")
    command([sys.executable, root/"scripts/qualification_build_stamp.py", "verify"], cwd=root)
    command(["codesign", "--verify", root/"bin/yabai"], cwd=root)
    return digest(root/"bin/yabai")


def prepare(workspace, report, output):
    roots = {}
    for name, (ref, _) in VARIANTS.items():
        inspect_idle()
        root = workspace/name
        print(f"Preparing {name}: {ref[:12]}", flush=True)
        command(["git", "worktree", "add", "--detach", root, ref], timeout=60, capture=False)
        command(["make", "clean"], cwd=root, capture=False)
        command(["just", "build"], cwd=root, timeout=300, capture=False)
        report["builds"][name] = {"checkout": ref, "binary_sha256": verify(root, ref)}
        write_private(output, report)
        roots[name] = root
    return roots


def check_identity(child, binary):
    if child.poll() is not None or find_scroot() or yabai_pids() != [child.pid]:
        raise RuntimeError("daemon identity/isolation changed")
    if process_executable(child.pid) != binary.resolve():
        raise RuntimeError("wrong running executable")


def stop_child(child):
    if child.poll() is None:
        child.send_signal(signal.SIGINT)
        try:
            child.wait(timeout=8)
        except subprocess.TimeoutExpired:
            child.terminate()
            try:
                child.wait(timeout=5)
            except subprocess.TimeoutExpired:
                child.kill()
                child.wait(timeout=5)


def wait_ready(child, binary, *, evidence=None):
    started = time.monotonic()
    deadline = started + 15
    attempts = 0
    last_error = None
    phase = "identity"
    def record(outcome):
        if evidence is not None:
            evidence.update(outcome=outcome, attempts=attempts,
                elapsed_ms=round((time.monotonic()-started)*1000, 3),
                last_probe_phase=phase, last_probe_error=last_error,
                child_returncode=child.poll())
    while time.monotonic() < deadline:
        if child.poll() is not None:
            record("exited")
            raise RuntimeError(f"candidate exited during startup ({child.returncode})")
        attempts += 1
        try:
            phase = "identity"
            check_identity(child, binary)
            phase = "socket_query"
            socket_query("displays", "legacy", timeout=min(1, max(.001, deadline-time.monotonic())))
            record("ready")
            return
        except (OSError, ValueError, RuntimeError, TimeoutError) as exc:
            # No raw reply, paths or arbitrary exception messages in a report.
            last_error = {"type":type(exc).__name__, "errno":getattr(exc,"errno",None)}
            if isinstance(exc, RuntimeError) and str(exc) in (
                "daemon identity/isolation changed", "wrong running executable"):
                last_error["reason"] = str(exc)
            time.sleep(min(.2,max(0,deadline-time.monotonic())))
    record("timeout")
    raise RuntimeError(f"candidate did not become ready (last probe: {phase}, {last_error})")


def check_counts(snapshot, expected):
    if expected is not None and snapshot != expected:
        raise RuntimeError("desktop query counts changed; unmatched workload")


def run_block(name, root, round_index, args, report, output):
    ref, modes = VARIANTS[name]
    binary = root/"bin/yabai"
    inspect_idle()
    if verify(root, ref) != report["builds"][name]["binary_sha256"]:
        raise RuntimeError("binary changed since build")
    # Same inert startup configuration and quiet logging on every stage.
    child = subprocess.Popen([str(binary), "--config", str(ROOT/"scripts/qualification.yabairc")],
                             cwd=root, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, env=qualification_environment())
    block = {"variant": name, "round": round_index+1, "status": "incomplete", "rows": []}
    report["blocks"].append(block)
    try:
        wait_ready(child, binary)
        check_identity(child, binary)
        config = config_snapshot(binary)
        if report["config"] is None:
            report["config"] = config
        elif config != report["config"]:
            raise RuntimeError("configuration differs between variants")
        block["config"] = config
        # Read-only SA status; differing exit values are expected for old/new
        # protocols, and no SA calls that modify Dock are issued here.
        sa = subprocess.run([str(binary), "--check-sa"], capture_output=True, text=True, timeout=5)
        block["sa_status"] = {"exit": sa.returncode, "message": sa.stdout.strip()}
        # Warmup (excluded by protocol, identical query set).
        for _ in range(3):
            for domain in DOMAINS:
                cli_query(binary, domain)
                socket_query(domain, "legacy")
                for mode in modes:
                    if mode not in ("cli", "legacy"):
                        socket_query(domain, mode)
        counts = {domain: socket_query(domain, "legacy")["count"] for domain in DOMAINS}
        if report["counts"] is None:
            report["counts"] = counts
        check_counts(counts, report["counts"])
        block["counts"] = counts
        time.sleep(3)
        for i, (mode, domain) in enumerate(schedule(modes, args.samples, args.seed+round_index)):
            if i % 50 == 0:
                check_identity(child, binary)
            if mode == "version":
                values = cli_query(binary)
            elif mode == "cli":
                values = cli_query(binary, domain)
            else:
                values = socket_query(domain, mode)
            if mode != "version" and values["count"] != counts[domain]:
                raise RuntimeError("desktop query count changed mid-block")
            block["rows"].append({"mode": mode, "domain": domain, "measurements": values})
            # A fixed minimum gap avoids sustained saturation; no outlier deletion.
            time.sleep(args.gap)
        check_identity(child, binary)
        if config_snapshot(binary) != config:
            raise RuntimeError("configuration changed mid-block")
        if verify(root, ref) != report["builds"][name]["binary_sha256"]:
            raise RuntimeError("binary changed during measurement")
        block["summary"] = summarize(block["rows"])
        block["status"] = "measured"
    finally:
        stop_child(child)
        block["daemon_exit"] = child.returncode
        write_private(output, report)
    inspect_idle()


def completed_prefix(report, protocol, host):
    """Validate completed balanced blocks; never pool interrupted observations."""
    if (report.get("schema") != 1 or report.get("status") != "incomplete"
            or report.get("protocol") != protocol or report.get("host") != host
            or set(report.get("builds", {})) != set(VARIANTS)):
        raise ValueError("resume report schema, host, protocol or builds mismatch")
    for name, (ref, _) in VARIANTS.items():
        if report["builds"][name]["checkout"] != ref:
            raise ValueError("resume revision mismatch")
    expected = [(i+1, name) for i in range(2) for name in order_for(i)]
    complete, interrupted = [], []
    for block in report["blocks"]:
        if block["status"] == "incomplete":
            interrupted.append(block)
            continue
        if (interrupted or block["status"] != "measured" or len(complete) >= len(expected)
                or (block["round"], block["variant"]) != expected[len(complete)]):
            raise ValueError("invalid completed block order")
        modes = VARIANTS[block["variant"]][1]
        rows = block["rows"]
        order = schedule(modes, protocol["samples_per_round"], protocol["seed"]+block["round"]-1)
        if [(r["mode"], r["domain"]) for r in rows] != order:
            raise ValueError("resume block is not a complete scheduled block")
        if block["counts"] != report["counts"] or block["config"] != report["config"]:
            raise ValueError("resume block workload mismatch")
        if any(r["mode"] != "version" and r["measurements"]["count"] != report["counts"][r["domain"]]
               for r in rows):
            raise ValueError("resume query count mismatch")
        if summarize(rows) != block["summary"]:
            raise ValueError("resume summary does not match observations")
        complete.append(block)
    if interrupted:
        if len(interrupted) != 1 or len(complete) >= len(expected) or (
                interrupted[0]["round"], interrupted[0]["variant"]) != expected[len(complete)]:
            raise ValueError("unexpected interrupted block")
    return complete, interrupted


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--workspace", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--resume", type=Path, help="retain completed blocks from an incomplete report; reuse verified builds")
    parser.add_argument("--samples", type=int, default=100, help="per mode/domain per round; two rounds")
    parser.add_argument("--gap", type=float, default=.03, help="minimum seconds between requests")
    parser.add_argument("--seed", type=int, default=20261201)
    args = parser.parse_args()
    if sys.platform != "darwin" or not 50 <= args.samples <= 500 or not .02 <= args.gap <= 1:
        parser.error("macOS required; 50–500 samples, 0.02–1 s gap")
    workspace, output = args.workspace.expanduser().resolve(), args.output.expanduser().resolve()
    if output.exists() or workspace == ROOT or ROOT in workspace.parents:
        parser.error("use a workspace outside the source worktree and a new output path")
    if bool(args.resume) != workspace.is_dir() or (not args.resume and workspace.exists()):
        parser.error("new runs require a new workspace; resume requires the existing workspace")
    inspect_idle()
    if not args.resume:
        workspace.mkdir(mode=0o700, parents=True)
    report = {"schema": 1, "status": "incomplete", "builds": {}, "blocks": [],
              "host": {"macos": platform.mac_ver()[0], "arch": platform.machine(),
                       "build": command(["sw_vers", "-buildVersion"]).stdout.strip(),
                       "model": command(["sysctl", "-n", "hw.model"]).stdout.strip(),
                       "sip": command(["csrutil", "status"]).stdout.strip()},
              "protocol": {"samples_per_round": args.samples, "gap_s": args.gap,
                           "seed": args.seed, "order": [order_for(i) for i in range(2)],
                           "logging": "quiet", "warmups": 3, "sa_mutations": False},
              "counts": None, "config": None}
    try:
        if args.resume:
            prior_path = args.resume.expanduser().resolve()
            prior = json.loads(prior_path.read_text())
            complete, interrupted = completed_prefix(prior, report["protocol"], report["host"])
            roots = {name: workspace/name for name in VARIANTS}
            for name, (ref, _) in VARIANTS.items():
                if verify(roots[name], ref) != prior["builds"][name]["binary_sha256"]:
                    raise ValueError("resume binary bytes differ from original build")
            report.update(prior)
            report["blocks"] = complete
            report["interrupted_blocks"] = prior.get("interrupted_blocks", []) + interrupted
            report["resume_history"] = prior.get("resume_history", []) + [{
                "source_sha256": digest(prior_path), "retained_blocks": len(complete),
                "previous_error": prior.get("error"), "resumed_at_unix": time.time()}]
            report.pop("error", None)
            report.pop("summary", None)
            print(f"Retaining {len(complete)} complete blocks; reusing four verified binaries", flush=True)
        else:
            write_private(output, report)
            roots = prepare(workspace, report, output)
        write_private(output, report)
        done = {(b["round"], b["variant"]) for b in report["blocks"]}
        for round_index in range(2):
            for name in order_for(round_index):
                if (round_index+1, name) in done:
                    continue
                print(f"Measuring round {round_index+1}/2: {name}", flush=True)
                run_block(name, roots[name], round_index, args, report, output)
        report["summary"] = {name: summarize([row for block in report["blocks"]
                               if block["variant"] == name for row in block["rows"]])
                             for name in VARIANTS}
        report["status"] = "measured"
    except (Exception, KeyboardInterrupt) as exc:
        report["error"] = f"{type(exc).__name__}: {exc}"
        print(f"FAIL: {report['error']}", file=sys.stderr)
        return 1
    finally:
        write_private(output, report)
    print(f"Measured all four variants, two rounds: {output}", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
