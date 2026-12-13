"""Local read-only diagnostic foundation smoke and preliminary profile attribution."""
import argparse
import json
import signal
from pathlib import Path
import subprocess
import sys
import tempfile
import time

from diagnostic_capture import compare, invoke, private_write
from diagnostic_history import incident_context
from startup_evidence import StartupEvidence
from qualify_runtime import qualification_environment
from measure_c2_attribution import (ROOT, DOMAINS, command, inspect_idle, verify,
    wait_ready, check_identity, stop_child, socket_query, cli_query, workload_snapshot,
    check_workload, check_row, reply_metrics, digest as file_digest)
from measure_c0_baseline import config_snapshot, check_profile, distribution, unique_fields, write_private


def check(condition, message):
    if not condition:
        raise RuntimeError(message)


ROUNDS = 20
MODES = ("cli", "framed")


def profile_boundary(status, name, pid, session):
    check_profile(status, name)
    check(status["daemon_pid"] == pid and status["session"] == session
          and type(status.get("schema")) is int and status["schema"] == 1,
          "profile session or daemon changed")


def settle_workload(read_workload, *, samples=10, consecutive=3, interval=.75):
    """Bounded stabilization by ID sets. Reuse between observations remains possible."""
    observations = []
    streak = 0
    for i in range(samples):
        current = read_workload()
        check_workload(current)
        streak = streak + 1 if observations and current == observations[-1] else 1
        observations.append(current)
        if streak >= consecutive:
            return {"stable":True,"observations":observations,"workload":current}
        if i+1 < samples:
            time.sleep(interval)
    return {"stable":False,"observations":observations,"workload":observations[-1]}


def record_sample(block, domain, mode, result, expected):
    actual = {k:result[k] for k in ("count","ids_sha256")}
    row = {"domain":domain,"mode":mode,"measurements":result,
           "expected_count":expected["count"],"count_matched":result["count"]==expected["count"],
           "identity_matched":actual == expected}
    block["rows"].append(row)
    check_row(row, {domain:actual})
    if not row["count_matched"]:
        block["count_mismatches"] += 1
    if not row["identity_matched"]:
        block["identity_mismatches"] += 1
    return row["identity_matched"]


def finish_profile(block, initial_stable, expected, end_workload):
    check_workload(expected)
    check_workload(block["start_workload"])
    check_workload(end_workload)
    block["end_workload"] = end_workload
    order = [(domain,mode) for domain in DOMAINS for mode in MODES] * ROUNDS
    complete = [(row["domain"],row["mode"]) for row in block["rows"]] == order
    matched = (initial_stable and complete and not block["identity_mismatches"]
               and block["start_workload"] == expected and end_workload == expected)
    block["workload_matched"] = matched
    block["summary"] = ({d:{mode:distribution([r["measurements"]["total_ms"] for r in block["rows"]
                       if r["domain"]==d and r["mode"]==mode]) for mode in MODES}
                       for d in DOMAINS} if matched else None)
    block["outcome"] = "measured" if matched else "unmatched_workload"


def client_phases(line):
    phases = json.loads(line, object_pairs_hook=unique_fields)
    durations = ("prepare_ns","connect_ns","send_ns","receive_ns","output_ns")
    check(isinstance(phases,dict) and set(phases) == set(durations) | {
        "schema","client_wall_ns","client_cpu_ns","entry_to_client_ns"}
        and all(type(n) is int and 0 <= n < 2**64 for n in phases.values())
        and phases["schema"] == 1
        and sum(phases[k] for k in durations) == phases["client_wall_ns"],
        "invalid CLI phase evidence")
    return phases


def expect_rejection(result, expected):
    check(result.returncode == 1 and not result.stdout and result.stderr == expected + "\n",
          "missing specific diagnostic rejection")


def stop_and_record(child, capture, report, output):
    try:
        stop_child(child)
    finally:
        report["daemon_exit"] = child.returncode
        report["startup"]["daemon_stderr"] = capture.finish()
        write_private(output, report)
    check(child.returncode in (0, -signal.SIGINT), "unexpected daemon termination")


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
    observer_digest = file_digest(observer)
    report = {"observer_sha256":observer_digest,"schema":2,"status":"incomplete","checkout":ref,"binary_sha256":digest,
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
        report["initial_workload"] = workload_snapshot()
        start = query("--status")
        profile_boundary(start,"off",child.pid,start["session"])
        report["cases"]["default_off"] = start
        def expect_failure(reason, *tokens):
            check_identity(child,binary)
            r = subprocess.run([str(binary),"-m","diagnostics",*tokens],
                capture_output=True,text=True,timeout=12)
            expect_rejection(r,reason)
        expect_failure("invalid diagnostic profile","--profile","invalid")
        expect_failure("only structural checks implemented","--check","geometry")
        expect_failure("unexpected diagnostic argument","--snapshot","extra")
        expect_failure("enable recording before marking an incident","--mark")
        report["cases"]["invalid_commands"] = "passed"
        settlement = report["settlement"] = settle_workload(workload_snapshot)
        expected = report["workload"] = settlement["workload"]
        write_private(output,report)
        for name in ("off","minimal","standard","trace"):
            status = query("--profile",name)
            profile_boundary(status,name,child.pid,start["session"])
            block = report["profiles"][name] = {
                "outcome":"incomplete","rows":[],"count_mismatches":0,
                "identity_mismatches":0,"start_workload":workload_snapshot(),"start_status":status,"summary":None}
            # Screening only. Retain unmatched samples as evidence, never
            # mix them into comparative distributions or silently rebaseline.
            for _ in range(ROUNDS):
                for domain in DOMAINS:
                    check_identity(child,binary)
                    for mode in MODES:
                        result = (cli_query(binary,domain,identify=True) if mode=="cli"
                                  else socket_query(domain,mode,identify=True))
                        matched = record_sample(block,domain,mode,result,expected[domain])
                        if not matched and "first_mismatch_status" not in block:
                            block["first_mismatch_status"] = query("--status")
                            write_private(output,report)
                        time.sleep(.03)
            end = workload_snapshot()
            block["status"] = query("--status")
            profile_boundary(block["status"],name,child.pid,start["session"])
            finish_profile(block,settlement["stable"],expected,end)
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
        def retain_incident(label, owner):
            profile_boundary(owner, "standard", child.pid, start["session"])
            check(type(owner["incident"]) is int and owner["incident"]>0, "invalid incident identity")
            time.sleep(10.1)
            incident = query("--incident")
            report["cases"][label] = incident
            # Preserve failed evidence and finish local persistence before clearing
            # the disposable daemon's only retained slot.
            write_private(output, report)
            context = incident_context(incident)
            check(incident["session"] == start["session"] and context["id"] == owner["incident"]
                  and context["complete"], "incident did not finalize in this session")
            if label == "manual_incident":
                check(context["post_profile_changed"] is False
                      and context["post_recording_interrupted"] is False, "manual recording changed")
            with tempfile.TemporaryDirectory(prefix="yabai-diag-qual-") as temp:
                path = private_write(Path(temp)/"incidents",incident)
                check(path.stat().st_mode&0o777==0o600,"incident export permission")
                check(json.loads(path.read_text())==incident,"incident export mismatch")
            cleared = query("--clear-incident")
            profile_boundary(cleared, "standard", child.pid, start["session"])
            check(type(cleared["incident"]) is int and cleared["incident"] == 0, "incident still retained")

        if status["incident"]:
            retain_incident("automatic_incident", status)
        retain_incident("manual_incident", query("--mark"))
        observations = report["cases"]["observer"] = {}
        for kind, flags in (("cg",["--cg-only"]), ("full",[])):
            check(file_digest(observer)==observer_digest, "observer changed")
            before = query("--snapshot")
            witness = observations[kind] = {"before":before}
            try:
                observed = invoke([str(observer),*flags],timeout=6)
            except (OSError,ValueError,subprocess.SubprocessError) as exc:
                observed = None
                witness["error"] = type(exc).__name__
            after = query("--snapshot")
            witness.update(after=after, observation=observed,
                           comparison=compare(before,observed,after) if observed else {"outcome":"unobservable"})
        cli = subprocess.run([str(binary),"--ipc-profile","-m","query","--windows","id"],
            capture_output=True,text=True,check=True,timeout=12)
        # Validate response shape, but a changed desktop is not a malformed reply.
        report["cases"]["cli_profile_windows"] = reply_metrics(cli.stdout, True)
        lines = [s.removeprefix("YABAI_IPC_PROFILE ") for s in cli.stderr.splitlines()
                 if s.startswith("YABAI_IPC_PROFILE ")]
        check(len(lines)==1,"missing CLI profile")
        report["cases"]["cli_phases"] = client_phases(lines[0])
        profile_boundary(query("--disable"),"off",child.pid,start["session"])
        check(config_snapshot(binary)==config,"diagnostic commands changed production configuration")
        report["cases"]["configuration_unchanged"] = True
        report["final_workload"] = workload_snapshot()
        if (report["final_workload"] != expected or
                report["cases"]["cli_profile_windows"] != expected["windows"]):
            report["profile_comparison"] = "unmatched_workload"
        check_identity(child,binary)
        check(verify(ROOT,ref)==digest and file_digest(observer)==observer_digest, "build changed")
        check(result["structural"]=="pass" and type(report["structural_violations"]) is int
              and report["structural_violations"]==0, "structural check failed or unavailable")
        report["functional_smoke"] = "completed"
    except (Exception,KeyboardInterrupt) as exc:
        report["error"] = f"{type(exc).__name__}: {exc}"
        print(f"FAIL: {report['error']}",file=sys.stderr)
        return 1
    finally:
        stop_and_record(child,capture,report,output)
    inspect_idle()
    report["status"] = ("measured" if report["profile_comparison"]=="matched_screening"
                            else "functional_measured_unmatched")
    write_private(output,report)
    if report["status"]=="functional_measured_unmatched":
        print(f"Functional smoke completed; performance comparison unmatched: {output}",file=sys.stderr)
        return 1
    print(f"Diagnostic foundation smoke measured: {output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
