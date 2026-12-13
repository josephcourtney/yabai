#!/usr/bin/env python3
"""Matched, local-only C0/C1/C2 attribution; never install, load SA or change service state."""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import platform
import pwd
import random
import signal
import socket
import stat
import struct
import subprocess
import sys
import time

from measure_c0_baseline import CONFIG_FLAGS, query_ids, unique_fields, distribution, config_snapshot, write_private
from qualify_runtime import qualification_environment, find_scroot, borders_pids, yabai_pids, process_executable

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
SOCKET_TIMINGS = ("connect_ms", "client_send_ms", "first_byte_ms", "receive_tail_ms")
MAX_REPORT_BYTES = 64 * 1024 * 1024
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


def reply_metrics(text, identify):
    ids = query_ids(text)
    metrics = {"count":len(ids)}
    if identify:
        # Compare order-independent sets without persisting query bodies or raw IDs.
        identity = b"".join(n.to_bytes(8, "big") for n in sorted(ids))
        metrics["ids_sha256"] = hashlib.sha256(identity).hexdigest()
    return metrics


def decode_reply(raw, mode, *, identify=False):
    if mode not in ("legacy", "framed", "timed"):
        raise ValueError("unknown reply format")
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
    metrics = reply_metrics(raw.decode("utf-8"), identify)
    return metrics.pop("count"), {**phases, **metrics}


def socket_query(domain, mode, timeout=5.0, *, identify=False):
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
    count, phases = decode_reply(data, mode, identify=identify)
    if first is None:
        raise ValueError("empty query response")
    return {"total_ms": (end-start)/1e6, "connect_ms": (connected-start)/1e6,
            "client_send_ms": (sent-connected)/1e6, "first_byte_ms": (first-start)/1e6,
            "receive_tail_ms": (end-first)/1e6, "count": count, **phases}


def cli_query(binary, domain=None, *, identify=False):
    if domain is not None and domain not in DOMAINS:
        raise ValueError("unsupported query domain")
    argv = [binary, "--version"] if domain is None else [binary, "-m", "query", "--"+domain, "id"]
    start = time.perf_counter_ns()
    out = command(argv, timeout=5).stdout
    elapsed = (time.perf_counter_ns()-start)/1e6
    if domain is None:
        if not out.strip().startswith("yabai-v"):
            raise ValueError("unexpected version output")
        return {"total_ms": elapsed}
    return {"total_ms": elapsed, **reply_metrics(out, identify)}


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
    if borders_pids():
        raise RuntimeError("borders running during benchmark")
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
    if child.poll() is not None or find_scroot() or borders_pids() or yabai_pids() != [child.pid]:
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


def valid_hash(value):
    return isinstance(value, str) and len(value)==64 and all(ch in "0123456789abcdef" for ch in value)


def check_workload(workload):
    if not isinstance(workload, dict) or set(workload) != set(DOMAINS):
        raise ValueError("incomplete attribution workload")
    for domain, item in workload.items():
        if (not isinstance(item, dict) or set(item) != {"count","ids_sha256"}
                or type(item["count"]) is not int or item["count"] < (0 if domain=="windows" else 1)
                or not valid_hash(item["ids_sha256"])):
            raise ValueError("invalid workload identity")


def workload_snapshot():
    workloads = {}
    for domain in DOMAINS:
        result = socket_query(domain, "legacy", identify=True)
        workloads[domain] = {key:result[key] for key in ("count","ids_sha256")}
    check_workload(workloads)
    return workloads


def check_row(row, workload):
    mode, domain, values = row["mode"], row["domain"], row["measurements"]
    metrics = {"total_ms"}
    if mode not in ("version","cli"):
        metrics.update(SOCKET_TIMINGS)
    if mode == "timed":
        metrics.update(PHASES)
    if not isinstance(values,dict) or set(values) != metrics | ({"count","ids_sha256"} if mode!="version" else set()):
        raise ValueError("unexpected attribution measurements")
    if any(type(values[k]) not in (float,int) or not math.isfinite(values[k]) or values[k]<0 for k in metrics):
        raise ValueError("invalid attribution timings")
    if mode != "version" and (type(values["count"]) is not int or
            any(values[k] != v for k,v in workload[domain].items())):
        raise ValueError("desktop query identity changed")
    if mode not in ("version","cli"):
        total, first = values["total_ms"], values["first_byte_ms"]
        if (values["connect_ms"] + values["client_send_ms"] > first + 1e-9 or
                not math.isclose(first + values["receive_tail_ms"], total, rel_tol=0, abs_tol=1e-9)):
            raise ValueError("inconsistent socket timings")
        if mode=="timed" and sum(values[k] for k in PHASES) > total + 1e-9:
            raise ValueError("server phases exceed client interval")


def run_block(name, root, round_index, args, report, output):
    ref, modes = VARIANTS[name]
    binary = root/"bin/yabai"
    inspect_idle()
    if verify(root, ref) != report["builds"][name]["binary_sha256"]:
        raise RuntimeError("binary changed since build")
    # Same inert startup configuration and quiet logging on every stage.
    child = subprocess.Popen([str(binary), "--config", str(root/"scripts/qualification.yabairc")],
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
        workload = block["workload"] = workload_snapshot()
        counts = block["counts"] = {k:v["count"] for k,v in workload.items()}
        if report["counts"] is None:
            report.update(counts=counts, workload=workload)
        check_counts(counts, report["counts"])
        if workload != report["workload"]:
            raise RuntimeError("desktop identity differs between blocks")
        time.sleep(3)
        for i, (mode, domain) in enumerate(schedule(modes, args.samples, args.seed+round_index)):
            if i % 50 == 0:
                check_identity(child, binary)
            if mode == "version":
                values = cli_query(binary)
            elif mode == "cli":
                values = cli_query(binary, domain, identify=True)
            else:
                values = socket_query(domain, mode, identify=True)
            row = {"mode": mode, "domain": domain, "measurements": values}
            block["rows"].append(row)
            check_row(row, workload)
            # A fixed minimum gap avoids sustained saturation; no outlier deletion.
            time.sleep(args.gap)
        check_identity(child, binary)
        block["end_workload"] = workload_snapshot()
        if block["end_workload"] != workload:
            raise RuntimeError("desktop identity changed after sampling")
        if config_snapshot(binary) != config:
            raise RuntimeError("configuration changed mid-block")
        if verify(root, ref) != report["builds"][name]["binary_sha256"]:
            raise RuntimeError("binary changed during measurement")
        check_identity(child, binary)
        summary = summarize(block["rows"])
    finally:
        try:
            stop_child(child)
        finally:
            block["daemon_exit"] = child.returncode
            write_private(output, report)
    inspect_idle()
    if child.returncode not in (0, -signal.SIGINT):
        raise RuntimeError("unexpected daemon termination")
    block.update(summary=summary, status="measured")
    write_private(output, report)


def completed_prefix(report, protocol, host):
    """Validate completed balanced blocks; never pool interrupted observations."""
    if (type(report.get("schema")) is not int or report["schema"] != 2 or report.get("status") != "incomplete"
            or report.get("protocol") != protocol or report.get("host") != host
            or set(report.get("builds", {})) != set(VARIANTS)):
        raise ValueError("resume report schema, host, protocol or builds mismatch")
    for name, (ref, _) in VARIANTS.items():
        if (report["builds"][name]["checkout"] != ref or
                not valid_hash(report["builds"][name].get("binary_sha256"))):
            raise ValueError("resume revision mismatch")
    if report.get("config") is not None:
        config = report["config"]
        if (not isinstance(config,dict) or any(config.get(k) not in ("on","off") for k in CONFIG_FLAGS)
                or type(config.get("window_reconciliation_interval")) is not int):
            raise ValueError("incomplete attribution configuration")
    if report.get("workload") is not None:
        check_workload(report["workload"])
        if report["counts"] != {k:v["count"] for k,v in report["workload"].items()}:
            raise ValueError("resume workload counts disagree")
    expected = [(i+1, name) for i in range(2) for name in order_for(i)]
    complete, interrupted = [], []
    for block in report["blocks"]:
        if type(block.get("round")) is not int:
            raise ValueError("invalid round")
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
        sa = block.get("sa_status")
        if not isinstance(sa,dict) or type(sa.get("exit")) is not int or not isinstance(sa.get("message"),str):
            raise ValueError("missing SA status")
        if (not report.get("workload") or not report["config"] or block["counts"] != report["counts"]
                or block.get("workload") != report["workload"] or block.get("end_workload") != report["workload"]
                or block["config"] != report["config"] or type(block.get("daemon_exit")) is not int
                or block["daemon_exit"] not in (0, -signal.SIGINT)):
            raise ValueError("resume block workload or shutdown mismatch")
        for row in rows:
            check_row(row, report["workload"])
        if summarize(rows) != block["summary"]:
            raise ValueError("resume summary does not match observations")
        complete.append(block)
    if interrupted:
        if len(interrupted) != 1 or len(complete) >= len(expected) or (
                interrupted[0]["round"], interrupted[0]["variant"]) != expected[len(complete)]:
            raise ValueError("unexpected interrupted block")
    return complete, interrupted


def read_resume(path):
    fd = os.open(path, os.O_RDONLY | os.O_NONBLOCK | os.O_NOFOLLOW)
    with os.fdopen(fd, "rb") as stream:
        info = os.fstat(fd)
        if not stat.S_ISREG(info.st_mode) or info.st_uid != os.geteuid() or info.st_mode & 0o077:
            raise ValueError("expected a private attribution file")
        raw = stream.read(MAX_REPORT_BYTES + 1)
    if len(raw) > MAX_REPORT_BYTES:
        raise ValueError("resume report exceeds size limit")
    data = json.loads(raw, object_pairs_hook=unique_fields)
    json.dumps(data, allow_nan=False)
    return data, hashlib.sha256(raw).hexdigest()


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
    report = {"schema": 2, "status": "incomplete", "builds": {}, "blocks": [],
              "host": {"macos": platform.mac_ver()[0], "arch": platform.machine(),
                       "build": command(["sw_vers", "-buildVersion"]).stdout.strip(),
                       "model": command(["sysctl", "-n", "hw.model"]).stdout.strip(),
                       "sip": command(["csrutil", "status"]).stdout.strip()},
              "protocol": {"samples_per_round": args.samples, "gap_s": args.gap,
                           "seed": args.seed, "order": [order_for(i) for i in range(2)],
                           "logging": "quiet", "warmups": 3, "sa_mutations": False},
              "counts": None, "config": None, "workload": None}
    try:
        if args.resume:
            prior, source_hash = read_resume(args.resume.expanduser())
            complete, interrupted = completed_prefix(prior, report["protocol"], report["host"])
            roots = {name: workspace/name for name in VARIANTS}
            for name, (ref, _) in VARIANTS.items():
                if verify(roots[name], ref) != prior["builds"][name]["binary_sha256"]:
                    raise ValueError("resume binary bytes differ from original build")
            report.update(prior)
            report["blocks"] = complete
            report["interrupted_blocks"] = prior.get("interrupted_blocks", []) + interrupted
            report["resume_history"] = prior.get("resume_history", []) + [{
                "source_sha256": source_hash, "retained_blocks": len(complete),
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
        completed, interrupted = completed_prefix(report, report["protocol"], report["host"])
        if len(completed) != len(VARIANTS)*2 or interrupted:
            raise ValueError("incomplete balanced attribution")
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
