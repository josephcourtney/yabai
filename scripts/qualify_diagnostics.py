"""Local read-only diagnostic foundation smoke and preliminary profile attribution."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

from diagnostic_capture import compare, invoke, private_write
from startup_evidence import StartupEvidence
from qualify_runtime import qualification_environment
from measure_c2_attribution import (ROOT, DOMAINS, command, inspect_idle, verify,
    wait_ready, check_identity, stop_child, socket_query, cli_query)
from measure_c0_baseline import config_snapshot, count_reply, distribution, write_private


def check(condition, message):
    if not condition:
        raise RuntimeError(message)


def desktop_counts():
    return {d: socket_query(d,"legacy")["count"] for d in DOMAINS}


def settle_counts(read_counts, *, samples=10, consecutive=3, interval=.75):
    """Bounded count stabilization, not a proof of identical window identity."""
    observations = []
    streak = 0
    for i in range(samples):
        current = read_counts()
        streak = streak + 1 if observations and current == observations[-1] else 1
        observations.append(current)
        if streak >= consecutive:
            return {"stable":True,"observations":observations,"counts":current}
        if i+1 < samples:
            time.sleep(interval)
    return {"stable":False,"observations":observations,"counts":observations[-1]}


def record_sample(block, domain, mode, result, expected):
    row = {"domain":domain,"mode":mode,"measurements":result,
           "expected_count":expected,"count_matched":result["count"]==expected}
    block["rows"].append(row)
    if not row["count_matched"]:
        block["count_mismatches"] += 1
    return row["count_matched"]


def finish_profile(block, initial_stable, expected, end_counts):
    block["end_counts"] = end_counts
    matched = (initial_stable and not block["count_mismatches"]
               and block["start_counts"] == expected and end_counts == expected)
    block["workload_matched"] = matched
    block["summary"] = ({d:{mode:distribution([r["measurements"]["total_ms"] for r in block["rows"]
                       if r["domain"]==d and r["mode"]==mode]) for mode in ("cli","framed")}
                       for d in DOMAINS} if matched else None)
    block["outcome"] = "measured" if matched else "unmatched_workload"


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--output", required=True, type=Path)
    a = p.parse_args()
    output = a.output.expanduser().resolve()
    if sys.platform != "darwin" or output.exists():
        p.error("macOS and a new report path required")
    binary = ROOT/"bin/yabai"
    observer = ROOT/"bin/diagnostic-observer"
    inspect_idle()
    ref = command(["git","rev-parse","HEAD"]).stdout.strip()
    digest = verify(ROOT, ref)
    command(["codesign","--verify",observer])
    report = {"schema":1,"status":"incomplete","checkout":ref,"binary_sha256":digest,
              "cases":{},"profiles":{},"structural_violations":None}
    write_private(output, report)
    startup = report["startup"] = {}
    child = subprocess.Popen([str(binary),"--config",str(ROOT/"scripts/qualification.yabairc")],
                             cwd=ROOT,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE,
                             env={**qualification_environment(), "YABAI_QUAL_STARTUP_TRACE":"1"})
    capture = StartupEvidence(child.stderr)
    try:
        wait_ready(child,binary,evidence=startup)
        def query(*tokens):
            check_identity(child,binary)
            return invoke([str(binary),"-m","diagnostics",*tokens])
        config = config_snapshot(binary)
        report["config"] = config
        report["initial_counts"] = desktop_counts()
        start = query("--status")
        check(start["profile"]==0 and bool(start["session"]), "default profile or session invalid")
        report["cases"]["default_off"] = start
        def expect_failure(*tokens):
            r = subprocess.run([str(binary),"-m","diagnostics",*tokens],
                capture_output=True,text=True,timeout=12)
            check(r.returncode!=0,"invalid diagnostic command unexpectedly accepted")
        expect_failure("--profile","invalid")
        expect_failure("--check","geometry")
        expect_failure("--snapshot","extra")
        expect_failure("--mark")
        report["cases"]["invalid_commands"] = "passed"
        settlement = report["count_settlement"] = settle_counts(desktop_counts)
        counts = report["counts"] = settlement["counts"]
        write_private(output,report)
        for name,value in (("off",0),("minimal",1),("standard",2),("trace",3)):
            status = query("--profile",name)
            check(status["profile"]==value and status["session"]==start["session"],"profile change failed")
            block = report["profiles"][name] = {
                "outcome":"incomplete","rows":[],"count_mismatches":0,
                "start_counts":desktop_counts(),"start_status":status,"summary":None}
            # Screening only. Retain unmatched samples as evidence, never
            # mix them into comparative distributions or silently rebaseline.
            for _ in range(20):
                for domain in DOMAINS:
                    check_identity(child,binary)
                    for mode in ("cli","framed"):
                        result = cli_query(binary,domain) if mode=="cli" else socket_query(domain,mode)
                        matched = record_sample(block,domain,mode,result,counts[domain])
                        if not matched and "first_mismatch_status" not in block:
                            block["first_mismatch_status"] = query("--status")
                            write_private(output,report)
                        time.sleep(.03)
            finish_profile(block,settlement["stable"],counts,desktop_counts())
            block["status"] = query("--status")
            write_private(output,report)
        report["profile_comparison"] = ("matched_screening" if
            all(b["workload_matched"] for b in report["profiles"].values())
            else "unmatched_workload")
        query("--profile","standard")
        snapshot = query("--snapshot")
        check(snapshot["session"]==start["session"] and not snapshot["snapshot"]["truncated"],"snapshot invalid or capped")
        report["cases"]["snapshot"] = snapshot
        result = query("--check","structural")
        check(result["structural"] in ("pass","structural_violation","unobservable"),"invalid check status")
        report["structural_violations"] = result["snapshot"]["structural_violations"]
        report["cases"]["structural_check"] = result
        history = query("--history")
        records = history["events"]
        check(bool(records) and len(records)<=4096,"invalid history size")
        check(all(b["seq"]==a["seq"]+1 for a,b in zip(records,records[1:])), "history sequence gap")
        check(any(r["kind"]==1 for r in records) and any(r["kind"]==2 for r in records),"missing event/API observations")
        report["cases"]["history"] = history
        status = query("--status")
        recovery = status["reconciliation"]
        check(0 <= recovery["submitted"]-recovery["completed"] <= 1, "reconciliation single-flight accounting")
        check(recovery["registration_attempts"]<=recovery["completed"],"too many registration attempts")
        check(recovery["registration_prepared"]==recovery["registration_attempts"],"registration preparation accounting")
        check(recovery["registered"]+recovery["registration_failed"]==recovery["registration_attempts"],"registration result accounting")
        report["cases"]["reconciliation"] = {"status":recovery,
            "outcome":"measured" if recovery["completed"] else "unobservable",
            "worker_spans":[r for r in records if r["name"].startswith("reconcile_worker_")],
            "owner_spans":[r for r in records if r["name"] in ("WINDOW_RECONCILE","WINDOW_RECONCILE_RESULT","reconcile_owner_register")]}
        titles = status["title_observations"]
        check(0 <= titles["submitted"]-titles["completed"] <= 1, "title single-flight accounting")
        check(titles["completed"]==sum(titles[k] for k in
            ("applied","superseded","expired","failed","gone")), "title outcome accounting")
        report["cases"]["title_observations"] = {"status":titles,
            "outcome":"measured" if titles["completed"] else "unobservable",
            "spans":[r for r in records if r["name"] in
                ("WINDOW_TITLE_CHANGED","WINDOW_TITLE_RESULT","title_worker")]}
        if status["incident"]:
            # Preserve any naturally triggered incident. Only the disposable
            # daemon owned by this script is ever cleared.
            time.sleep(10.1)
            report["cases"]["automatic_incident"] = query("--incident")
            query("--clear-incident")
        marked = query("--mark")
        check(marked["incident"]>0,"mark did not allocate incident")
        time.sleep(10.1)
        incident = query("--incident")
        check(incident["id"]==marked["incident"] and incident["complete"],"incident did not finalize")
        check(len(incident["pre"])<=512 and len(incident["post"])<=256,"incident exceeds capacity")
        with tempfile.TemporaryDirectory(prefix="yabai-diag-qual-") as temp:
            path = private_write(Path(temp)/"incidents",incident)
            check(path.stat().st_mode&0o777==0o600,"incident export permission")
            check(json.loads(path.read_text())==incident,"incident export mismatch")
        report["cases"]["manual_incident"] = incident
        query("--clear-incident")
        before = query("--snapshot")
        try:
            observed = invoke([str(observer),"--cg-only"],timeout=6)
            full_observed = invoke([str(observer)],timeout=6)
        except (OSError,ValueError,subprocess.SubprocessError) as exc:
            observed = full_observed = None
            report["cases"]["observer_error"] = type(exc).__name__
        after = query("--snapshot")
        report["cases"]["observer"] = {"before":before,"after":after,
            "cg":observed,"full":full_observed,
            "comparison":compare(before,observed,after) if observed else {"outcome":"unobservable"}}
        cli = subprocess.run([str(binary),"--ipc-profile","-m","query","--windows","id"],
            capture_output=True,text=True,check=True,timeout=12)
        # Validate response shape, but a changed desktop is not a malformed reply.
        report["cases"]["cli_profile_window_count"] = count_reply(cli.stdout)
        lines = [s.removeprefix("YABAI_IPC_PROFILE ") for s in cli.stderr.splitlines()
                 if s.startswith("YABAI_IPC_PROFILE ")]
        check(len(lines)==1,"missing CLI profile")
        report["cases"]["cli_phases"] = json.loads(lines[0])
        query("--disable")
        check(config_snapshot(binary)==config,"diagnostic commands changed production configuration")
        report["cases"]["configuration_unchanged"] = True
        report["final_counts"] = desktop_counts()
        if report["final_counts"] != counts:
            report["profile_comparison"] = "unmatched_workload"
        report["functional_smoke"] = "completed"
        report["status"] = ("measured" if report["profile_comparison"]=="matched_screening"
                            else "functional_measured_unmatched")
    except (Exception,KeyboardInterrupt) as exc:
        report["error"] = f"{type(exc).__name__}: {exc}"
        print(f"FAIL: {report['error']}",file=sys.stderr)
        return 1
    finally:
        stop_child(child)
        startup["daemon_stderr"] = capture.finish()
        write_private(output,report)
    if report["status"]=="functional_measured_unmatched":
        print(f"Functional smoke completed; performance comparison unmatched: {output}",file=sys.stderr)
        return 1
    print(f"Diagnostic foundation smoke measured: {output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
