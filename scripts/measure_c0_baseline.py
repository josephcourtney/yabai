#!/usr/bin/env python3
"""Read-only, bounded C0/O0 reference workload. No desktop or service mutations."""
from __future__ import annotations

import argparse
import json
import math
import os
from pathlib import Path
import platform
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
SOURCE_BASELINE = "037a9a419a449fba7b656adda3085850ac158290"
QUERIES = ("displays", "spaces", "windows")
CONFIG_FLAGS = ("manage","window_reconciliation","mouse_bsp_live_resize",
                "mouse_bsp_resize_preview","window_sublayer_auto")


def run(*argv: str, timeout: float = 5) -> str:
    result = subprocess.run(argv, cwd=ROOT, capture_output=True, text=True, timeout=timeout)
    if result.returncode:
        raise RuntimeError(f"{Path(argv[0]).name} failed (exit {result.returncode})")
    return result.stdout.strip()


def distribution(values: list[float]) -> dict:
    if not values or any(type(v) not in (int,float) or not math.isfinite(v) or v < 0 for v in values):
        raise ValueError("empty or invalid measurement")
    ordered = sorted(values)
    return {"n": len(ordered), **{f"p{p}": ordered[math.ceil(len(ordered)*p/100)-1]
            for p in (50, 95, 99)}, "max": ordered[-1]}


def cpu_seconds(value: str) -> float:
    parts = value.split(":")
    if len(parts) not in (2, 3):
        raise ValueError("unexpected ps CPU time format")
    result = sum(float(p)*60**i for i, p in enumerate(reversed(parts)))
    if not math.isfinite(result) or result < 0:
        raise ValueError("invalid CPU time")
    return result


def process_sample(pid: int) -> dict:
    started = time.monotonic()
    fields = run("ps", "-p", str(pid), "-o", "time=", "-o", "rss=").split()
    if len(fields) != 2:
        raise RuntimeError("daemon resource sample unavailable")
    rss = int(fields[1])
    if rss <= 0:
        raise ValueError("invalid RSS")
    return {"t": started, "cpu_s": cpu_seconds(fields[0]), "rss_kib": rss}


def summarize_resources(samples: list[dict]) -> dict:
    first, last = samples[0], samples[-1]
    elapsed = last["t"] - first["t"]
    cpu = last["cpu_s"] - first["cpu_s"]
    if elapsed <= 0 or cpu < 0:
        raise ValueError("nonmonotonic resource samples")
    return {"elapsed_s": elapsed, "cpu_one_core_pct": 100*cpu/elapsed,
            "rss_mib": distribution([s["rss_kib"]/1024 for s in samples])}


def unique_fields(pairs):
    data = dict(pairs)
    if len(data) != len(pairs):
        raise ValueError("duplicate JSON field")
    return data


def query_ids(payload: str) -> set[int]:
    records = json.loads(payload, object_pairs_hook=unique_fields)
    if not isinstance(records, list) or any(not isinstance(r, dict) or set(r) != {"id"}
            or type(r["id"]) is not int or not 0 < r["id"] < 2**64 for r in records):
        raise ValueError("unexpected ID-only query reply")
    ids = {record["id"] for record in records}
    if len(ids) != len(records):
        raise ValueError("duplicate query ID")
    return ids


def count_reply(payload: str) -> int:
    return len(query_ids(payload))


def identity() -> tuple[int, str]:
    from qualify_runtime import CANDIDATE, find_scroot, process_executable, yabai_pids
    pids = yabai_pids()
    if find_scroot() or len(pids) != 1 or process_executable(pids[0]) != CANDIDATE.resolve():
        raise RuntimeError("qualification daemon identity or isolation check failed")
    started = run("ps", "-p", str(pids[0]), "-o", "lstart=")
    if not started:
        raise RuntimeError("daemon generation unavailable")
    return pids[0], started


def check_profile(data, profile):
    if (not isinstance(data,dict)
            or type(data.get("daemon_pid")) is not int or not 0 < data["daemon_pid"] < 2**31
            or type(data.get("profile")) is not int
            or data["profile"] != ("off","minimal","standard","trace").index(profile)
            or not isinstance(data.get("session"),str) or len(data["session"]) != 32
            or any(c not in "0123456789abcdef" for c in data["session"])):
        raise ValueError("invalid diagnostic profile evidence")


def profile_witness(binary, pid, profile):
    """Read the existing profile without changing it or timing this query."""
    data = json.loads(run(str(binary), "-m", "diagnostics", "--status"), object_pairs_hook=unique_fields)
    check_profile(data, profile)
    if type(data.get("schema")) is not int or data["schema"] != 1 or data["daemon_pid"] != pid:
        raise ValueError("candidate profile or process mismatch")
    return {k:data[k] for k in ("profile","daemon_pid","session")}


def measure(pid: int, seconds: float, requests: int, period: float, *, initial_ids=None) -> dict:
    from qualify_runtime import CANDIDATE
    if initial_ids is None:
        initial_ids = {}
    stable = dict.fromkeys(QUERIES, True)
    resources = [process_sample(pid)]
    latencies = {q: [] for q in QUERIES}
    counts = {q: [] for q in QUERIES}
    start = time.monotonic()
    if requests:
        for i in range(requests):
            if i:
                time.sleep(max(0, next_at-time.monotonic()))
            next_at = time.monotonic()+period
            q = QUERIES[i % len(QUERIES)]
            t = time.monotonic()
            reply = run(str(CANDIDATE), "-m", "query", "--"+q, "id")
            latencies[q].append((time.monotonic()-t)*1000)
            ids = query_ids(reply)
            counts[q].append(len(ids))
            if initial_ids.setdefault(q, ids) != ids:
                stable[q] = False
            if time.monotonic()-resources[-1]["t"] >= 1:
                resources.append(process_sample(pid))
    else:
        while time.monotonic()-start < seconds:
            time.sleep(min(1, max(0, seconds-(time.monotonic()-start))))
            resources.append(process_sample(pid))
    resources.append(process_sample(pid))
    return {"resources": summarize_resources(resources),
            "latency_ms": {q: distribution(v) for q,v in latencies.items() if v},
            "counts": {q: {"min": min(v), "max": max(v)} for q,v in counts.items() if v},
            "samples_ms": latencies, **({"stable_ids":stable} if requests else {})}


def budget(repeats: list[dict]) -> dict:
    """Predeclared engineering headroom over measured reference, not a measured regression."""
    result = {}
    for mode in ("idle", "query"):
        runs = [r[mode] for r in repeats]
        cpu = max(r["resources"]["cpu_one_core_pct"] for r in runs)
        rss = max(r["resources"]["rss_mib"]["max"] for r in runs)
        entry = {"cpu_one_core_pct_max": cpu+max(1.0, 0.2*cpu),
                 "rss_mib_max": rss+max(8.0, 0.1*rss)}
        if mode == "query":
            entry["latency_ms_max"] = {q: {k: (v:=max(r["latency_ms"][q][k] for r in runs))+
                    max(1.0, 0.1*v) for k in ("p50", "p95", "p99")} for q in QUERIES}
        result[mode] = entry
    return result


def measurement(value, *, positive=False):
    return (type(value) in (int, float) and math.isfinite(value)
            and (value > 0 if positive else value >= 0))


def validate_record(record):
    """Check the original schema-1 collector's evidence before applying its budgets."""
    if (type(record["schema"]) is not int or record["schema"] != 1
            or record["source_baseline"] != SOURCE_BASELINE or record["status"] != "measured"
            or record["matched_counts"] is not True
            or record["profile"] not in ("off","minimal","standard","trace")):
        raise ValueError("invalid measurement status")
    for key, size in (("checkout",40),("binary_sha256",64)):
        value = record[key]
        if not isinstance(value,str) or len(value)!=size or any(c not in "0123456789abcdef" for c in value):
            raise ValueError("missing provenance")
    if (not all(isinstance(record[k],str) and record[k].strip() for k in
                ("macos_build","arch","hardware_model","sip_status","version","macos"))
            or type(record["memory_bytes"]) is not int or record["memory_bytes"] <= 0):
        raise ValueError("invalid host")
    if "logical_cpus" in record and (type(record["logical_cpus"]) is not int or record["logical_cpus"] <= 0):
        raise ValueError("invalid logical CPU count")
    config = record["config"]
    if (not all(config[k] in ("on","off") for k in CONFIG_FLAGS)
            or type(config["window_reconciliation_interval"]) is not int):
        raise ValueError("invalid configuration")
    protocol, repeats = record["protocol"], record["repeats"]
    n, requests = protocol["repetitions"], protocol["requests"]
    if (type(n) is not int or not 3 <= n <= 10 or not isinstance(repeats,list) or len(repeats)!=n
            or type(requests) is not int or not 120 <= requests <= 600 or requests % 3
            or not measurement(protocol["period_s"]) or not .1 <= protocol["period_s"] <= 2
            or not measurement(protocol["idle_s"]) or not 10 <= protocol["idle_s"] <= 60
            or protocol["queries"] != list(QUERIES)):
        raise ValueError("invalid protocol")
    if "profile_before" in record or "profile_after" in record:
        for key in ("profile_before","profile_after"):
            check_profile(record[key],record["profile"])
        if record["profile_before"] != record["profile_after"]:
            raise ValueError("inconsistent profile evidence")
    counts = {}
    for repeat in repeats:
        for mode in ("idle","query"):
            sample = repeat[mode]
            resources = sample["resources"]
            rss = resources["rss_mib"]
            levels = [rss[key] for key in ("p50","p95","p99","max")]
            minimum = protocol["idle_s"] if mode == "idle" else (requests-1)*protocol["period_s"]
            if (not measurement(resources["cpu_one_core_pct"])
                    or not measurement(resources["elapsed_s"], positive=True)
                    or resources["elapsed_s"] + 1e-6 < minimum
                    or type(rss["n"]) is not int or rss["n"] < 2
                    or not all(measurement(v, positive=True) for v in levels)
                    or levels != sorted(levels)):
                raise ValueError("invalid resource sample")
            domains = set(QUERIES) if mode=="query" else set()
            # The original collector retains one empty raw list per domain
            # during idle, although the two summary mappings are empty.
            raw_samples = sample["samples_ms"]
            if mode == "idle" and raw_samples == {q:[] for q in QUERIES}:
                raw_samples = {}
            if any(not isinstance(section,dict) or set(section)!=domains
                   for section in (sample["counts"],raw_samples,sample["latency_ms"])):
                raise ValueError("incomplete measurement domains")
            for domain in domains:
                bounds = sample["counts"][domain]
                low, high = bounds["min"], bounds["max"]
                if (type(low) is not int or type(high) is not int or low < (0 if domain=="windows" else 1)
                        or low != high or counts.setdefault(domain,low)!=low):
                    raise ValueError("desktop count drift")
                raw, summary = sample["samples_ms"][domain], sample["latency_ms"][domain]
                if (not isinstance(raw,list) or len(raw)!=requests//3 or type(summary["n"]) is not int
                        or not all(measurement(summary[k]) for k in ("p50","p95","p99","max"))
                        or distribution(raw)!=summary):
                    raise ValueError("latency summary disagrees with samples")
    if not stable_workload(record["repeats"], legacy=True):
        raise ValueError("query identities changed during measurement")
    return counts


def stable_workload(repeats, *, legacy=False):
    # Original schema-1 reports only contain count ranges. Preserve historical replay.
    if legacy and all("stable_ids" not in r["query"] for r in repeats):
        return True
    for repeat in repeats:
        stable = repeat["query"].get("stable_ids")
        if (not isinstance(stable,dict) or set(stable) != set(QUERIES)
                or any(value is not True for value in stable.values())):
            return False
    return bool(repeats)


def compare_records(reference: dict, candidate: dict) -> dict:
    keys = ("schema", "source_baseline", "macos_build", "arch", "hardware_model",
            "memory_bytes", "sip_status", "protocol", "config")
    try:
        before, after = validate_record(reference), validate_record(candidate)
        mismatches = [k for k in keys if reference[k] != candidate[k]]
        # Preserve comparisons of two archived schema-1 records. A new
        # measurement must never inherit the other run's CPU allocation.
        if reference.get("logical_cpus") != candidate.get("logical_cpus"):
            mismatches.append("logical_cpus")
        if before != after:
            mismatches.append("window/Space/display counts")
        if reference["profile"] != "off":
            mismatches.append("instrumented reference")
        if budget(reference["repeats"]) != reference["proposed_standard_budgets"]:
            mismatches.append("reference budget differs from measurements")
    except (KeyError, TypeError, ValueError, OverflowError):
        mismatches = ["invalid or incomplete measurement evidence"]
    if mismatches:
        return {"status": "unmatched", "mismatches": mismatches}
    violations = []
    for mode in ("idle", "query"):
        limits = reference["proposed_standard_budgets"][mode]
        for i, repeat in enumerate(candidate["repeats"]):
            sample = repeat[mode]
            metrics = {"cpu_one_core_pct_max": sample["resources"]["cpu_one_core_pct"],
                       "rss_mib_max": sample["resources"]["rss_mib"]["max"]}
            for k, v in metrics.items():
                if v > limits[k]:
                    violations.append({"mode": mode, "repeat": i, "metric": k,
                                       "observed": v, "limit": limits[k]})
            if mode == "query":
                for q in QUERIES:
                    for k in ("p50", "p95", "p99"):
                        v, limit = sample["latency_ms"][q][k], limits["latency_ms_max"][q][k]
                        if v > limit:
                            violations.append({"mode": mode, "repeat": i, "metric": q+"."+k,
                                               "observed": v, "limit": limit})
    return {"status": "fail" if violations else "pass", "violations": violations,
            "cpu_count_verified": "logical_cpus" in reference,
            "within_run_id_checks": {key:stable_workload(data["repeats"])
                                     for key,data in (("reference",reference),("candidate",candidate))}}


def config_snapshot(binary: Path) -> dict:
    config = {k: run(str(binary), "-m", "config", k) for k in CONFIG_FLAGS}
    if any(v not in ("on","off") for v in config.values()):
        raise ValueError("unexpected baseline config reply")
    config["window_reconciliation_interval"] = int(run(str(binary), "-m", "config",
                                                         "window_reconciliation_interval"))
    return config


def validate_probe(raw: object) -> dict:
    """Only allow aggregate public API observations, never arbitrary probe fields."""
    integer_fields = ("cg_records", "cg_normal", "ax_apps_total", "ax_attempted", "ax_success", "ax_windows")
    timing_fields = ("cg_ms", "ax_ms")
    flag_fields = ("cg_available", "screen_capture_allowed", "ax_trusted")
    if not isinstance(raw, dict) or raw.get("schema") != 1:
        raise ValueError("invalid probe schema")
    for k in integer_fields:
        if type(raw.get(k)) is not int or raw[k] < 0:
            raise ValueError("invalid probe count")
    for k in timing_fields:
        if type(raw.get(k)) not in (int, float) or not math.isfinite(raw[k]) or raw[k] < 0:
            raise ValueError("invalid probe timing")
    for k in flag_fields:
        if type(raw.get(k)) is not bool:
            raise ValueError("invalid probe capability")
    if not (raw["cg_normal"] <= raw["cg_records"] and
            raw["ax_success"] <= raw["ax_attempted"] <= min(8, raw["ax_apps_total"])):
        raise ValueError("inconsistent probe counts")
    return {"status": "sampled", "schema": 1,
            **{k: raw[k] for k in (*integer_fields, *timing_fields, *flag_fields)}}


def write_private(path: Path, data: dict) -> None:
    path.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
    fd, name = tempfile.mkstemp(prefix=".c0-", dir=path.parent)
    try:
        with os.fdopen(fd, "w") as stream:
            json.dump(data, stream, indent=2, allow_nan=False)
            stream.write("\n")
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(name, path)
    finally:
        if os.path.exists(name):
            os.unlink(name)


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--output", type=Path, required=True)
    p.add_argument("--observer", type=Path, help="optional separately compiled public AX/CG probe")
    p.add_argument("--reference", type=Path, help="compare a later candidate to this measured baseline")
    p.add_argument("--profile", choices=("off", "minimal", "standard", "trace"), default="off")
    p.add_argument("--repetitions", type=int, default=3)
    p.add_argument("--requests", type=int, default=120, help="per repeat, divisible by 3")
    p.add_argument("--period", type=float, default=.15)
    p.add_argument("--idle-seconds", type=float, default=15)
    a = p.parse_args()
    if not (3 <= a.repetitions <= 10 and 120 <= a.requests <= 600 and a.requests % 3 == 0
            and .1 <= a.period <= 2 and 10 <= a.idle_seconds <= 60):
        p.error("use 3–10 repeats, 120–600 requests divisible by 3, 0.1–2 s period, 10–60 s idle")
    if sys.platform != "darwin":
        p.error("native baseline requires macOS")
    try:
        from qualification_build_stamp import BINARY, fingerprint, git, tracked_changes
        from qualify_runtime import CANDIDATE
        head = git("rev-parse", "HEAD")
        reference = json.loads(a.reference.read_text(), object_pairs_hook=unique_fields) if a.reference else None
        if a.reference and not isinstance(reference,dict):
            raise ValueError("expected a measured reference")
        if a.reference and a.output.resolve() == a.reference.resolve():
            raise ValueError("do not overwrite the reference")
        if reference is None:
            if a.profile != "off":
                raise ValueError("initial baseline must be uninstrumented")
            run("git", "diff", "--exit-code", SOURCE_BASELINE, head, "--", "src", "makefile", "assets")
        run(sys.executable, str(ROOT/"scripts/qualification_build_stamp.py"), "verify")
        run("codesign", "--verify", str(BINARY))
        stamp = fingerprint()
        daemon = identity()
        # No stderr/stdout from OS or yabai is persisted except validated counts and metadata.
        data = {"schema": 1, "status": "incomplete", "source_baseline": SOURCE_BASELINE,
                "checkout": head, "binary_sha256": stamp, "macos": run("sw_vers", "-productVersion"),
                "macos_build": run("sw_vers", "-buildVersion"), "arch": platform.machine(),
                "hardware_model": run("sysctl", "-n", "hw.model"),
                "logical_cpus": int(run("sysctl", "-n", "hw.logicalcpu")),
                "memory_bytes": int(run("sysctl", "-n", "hw.memsize")),
                "profile": a.profile, "config": config_snapshot(CANDIDATE),
                "sip_status": run("csrutil", "status"), "version": run(str(CANDIDATE), "--version"),
                "protocol": {"repetitions": a.repetitions, "requests": a.requests,
                             "period_s": a.period, "idle_s": a.idle_seconds, "queries": list(QUERIES)},
                "repeats": [], "unmeasured": {m: "no independent baseline instrumentation" for m in
                 ("event_queue_depth", "event_drops", "receipt_to_dispatch", "snapshot_cost",
                  "AX_SLS_observer_latency", "operation_convergence", "invariant_coverage")}}
        if a.observer:
            try:
                observed = json.loads(run(str(a.observer.resolve()), timeout=10))
                data["independent_probe"] = validate_probe(observed)
            except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as exc:
                data["independent_probe"] = {"status": "unobservable", "reason": type(exc).__name__}
        else:
            data["independent_probe"] = {"status": "unobservable", "reason": "probe not supplied"}
        write_private(a.output, data)
        if reference is not None:
            data["profile_before"] = profile_witness(CANDIDATE, daemon[0], a.profile)
            write_private(a.output, data)
        # Keep only three initial sets in memory. Do not persist window identifiers.
        initial_ids = {}
        for i in range(a.repetitions):
            if identity() != daemon:
                raise RuntimeError("daemon changed during baseline")
            idle = measure(daemon[0], a.idle_seconds, 0, a.period)
            query = measure(daemon[0], 0, a.requests, a.period, initial_ids=initial_ids)
            if identity() != daemon:
                raise RuntimeError("daemon changed during baseline")
            data["repeats"].append({"idle": idle, "query": query})
            write_private(a.output, data)
            print(f"Completed repeat {i+1}/{a.repetitions}", flush=True)
        if reference is not None:
            data["profile_after"] = profile_witness(CANDIDATE, daemon[0], a.profile)
            write_private(a.output, data)
            if data["profile_before"] != data["profile_after"]:
                raise RuntimeError("diagnostic session changed during measurement")
        if (data["logical_cpus"] <= 0 or int(run("sysctl", "-n", "hw.logicalcpu")) != data["logical_cpus"]
                or tracked_changes() or git("rev-parse", "HEAD") != head or fingerprint() != stamp
                or identity() != daemon or config_snapshot(CANDIDATE) != data["config"]):
            raise RuntimeError("checkout or executable changed during baseline")
        if reference is None:
            data["proposed_standard_budgets"] = budget(data["repeats"])
        # Stable counts are a necessary but insufficient proxy for matched desktop workload.
        data["matched_counts"] = all(len({(r["query"]["counts"][q]["min"],
            r["query"]["counts"][q]["max"]) for r in data["repeats"]}) == 1 and
            all(r["query"]["counts"][q]["min"] == r["query"]["counts"][q]["max"]
                for r in data["repeats"]) for q in QUERIES)
        matched = data["matched_counts"] and stable_workload(data["repeats"])
        data["status"] = "measured" if matched else "unmatched-workload"
        if reference is not None:
            data["comparison"] = compare_records(reference, data)
        write_private(a.output, data)
        print(f"{data['status']}: {a.output}")
        return 0 if (matched and
                     data.get("comparison", {}).get("status", "pass") == "pass") else 1
    except (OSError, ValueError, RuntimeError, KeyError, IndexError, TypeError, subprocess.SubprocessError) as exc:
        print(f"FAIL: {type(exc).__name__}: baseline incomplete", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
