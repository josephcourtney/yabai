"""G1 symbol inspection by default. Only a disposable session can run the fixture."""
import argparse
import math
import platform
from pathlib import Path
import subprocess
import sys
import tempfile
import time

from diagnostic_capture import PinnedExecutable, private_write
from measure_c2_attribution import inspect_idle
from qualification_build_stamp import clean_revision, fingerprint

SOURCE = Path(__file__).with_name("constraint_probe.m")
CONTROLS = (((201,143),(813,541)), ((243,175),(723,612)), ((0,0),(0,0)))


def require(condition):
    if not condition:
        raise ValueError("inconsistent G1 evidence")


def number(value):
    return type(value) in (float,int) and math.isfinite(value)


def validate(reply, build, arch, fixture):
    require(type(reply.get("schema")) is int and reply["schema"] == 1
            and reply["source"] == "SLSWindowIteratorGetConstraints"
            and reply["os_build"] == build and reply["architecture"] == arch
            and reply["symbol_present"] is True and reply["dependencies_present"] is True)
    rows = reply["observations"]
    if not fixture:
        require(reply["abi"]=="unverified" and rows==[])
        return
    require(reply["abi"]=="fixture_matched" and isinstance(rows,list) and len(rows)==3)
    end = 0
    for revision,(row,(lo,hi)) in enumerate(zip(rows,CONTROLS),1):
        require(type(row["wid"]) is int and 0 < row["wid"] < 2**32 and
                type(row["revision"]) is int and row["revision"]==revision and
                row["state"]=="reported" and row["matches_control"] is True)
        start,finish = row["started_ns"],row["ended_ns"]
        require(type(start) is int and type(finish) is int and 0 < start <= finish < 2**64 and end <= start)
        end = finish
        size = row["observed_size"]
        require(type(size) is list and len(size)==2 and all(number(x) and x>0 for x in size))
        fixed = revision==3
        require(row["fixed_size"] == (size if fixed else None))
        for field,expected in (("expected_min",lo),("expected_max",hi)):
            require(row[field]==list(expected) and all(number(x) for x in row[field]))
        for i,key in enumerate(("width","height")):
            axis = row[key]
            for bound,value in (("minimum",lo[i]),("maximum",hi[i])):
                require(axis[bound]["state"]==("unpublished" if fixed else "finite")
                        and number(axis[bound]["raw"]) and axis[bound]["raw"]==value)
            require(axis["observed_comparison"] == ("unknown" if fixed else "within_reported_bounds"))
            require(fixed or lo[i] <= size[i] <= hi[i])


def supervise(pin, report, requested, check, *, deferred=False, visible=False):
    require(not visible or deferred)
    require(not deferred or requested is not None)
    build,arch = report["os_build"],report["architecture"]
    report["capabilities"] = pin.run("--capabilities", timeout=7, limit=65536)
    validate(report["capabilities"],build,arch,False)
    if requested is None:
        return "symbols_only"
    require(requested == build)
    check()
    scope = "visible" if visible else "unshown"
    print(f"G1 ready. Checking three {scope} fixture windows once.", flush=True)
    mode = "--verify-deferred-fixture" if deferred else "--verify-fixture"
    if visible:
        mode = "--verify-visible-fixture"
    report["fixture_mode"] = mode
    code, reply = pin.run(mode,build,timeout=7,limit=65536,failure_report=True)
    report.update(fixture_exit=code,fixture=reply)
    check()
    require(code == 0)
    validate(reply,build,arch,True)
    for row in reply["observations"]:
        require(row.get("visible") is visible)
        elapsed = row.get("run_loop_ns")
        require(type(elapsed) is int and (200_000_000 <= elapsed < 5_000_000_000 if deferred else elapsed == 0))
    return "fixture_matched"


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--directory",required=True,type=Path)
    parser.add_argument("--disposable-fixture",metavar="EXACT_BUILD")
    parser.add_argument("--after-run-loop",action="store_true",
                        help="sample unshown controls once after servicing the AppKit run loop")
    parser.add_argument("--show-controls",action="store_true",
                        help="show one nonactivating control at a time on an empty disposable single display")
    args = parser.parse_args(argv)
    if args.show_controls and not args.after_run_loop:
        parser.error("--show-controls requires --after-run-loop and --disposable-fixture EXACT_BUILD")
    if args.after_run_loop and not args.disposable_fixture:
        parser.error("--after-run-loop requires --disposable-fixture EXACT_BUILD")
    if sys.platform != "darwin":
        parser.error("requires macOS")
    report = {"schema":1,"outcome":"incomplete","started_ns":time.monotonic_ns()}
    initial = private_write(args.directory, report)
    try:
        head = clean_revision()
        build = subprocess.check_output(["/usr/bin/sw_vers","-buildVersion"],text=True,timeout=5).strip()
        report.update(commit=head,os_build=build,architecture=platform.machine(),source_sha256=fingerprint(SOURCE))
        with tempfile.TemporaryDirectory(prefix="g1-") as temp:
            exe = Path(temp)/"probe"
            subprocess.run(["/usr/bin/clang","-Wall","-Wextra","-Werror","-fobjc-arc",
                            SOURCE,"-framework","Cocoa","-o",exe],check=True,timeout=90)
            report["helper_sha256"] = fingerprint(exe)
            pin = PinnedExecutable(exe,report["helper_sha256"])
            def check():
                require(clean_revision()==head and fingerprint(SOURCE)==report["source_sha256"])
                inspect_idle()
            outcome = supervise(pin,report,args.disposable_fixture,check,deferred=args.after_run_loop,
                                visible=args.show_controls)
            require(clean_revision()==head and fingerprint(SOURCE)==report["source_sha256"])
            report["outcome"] = outcome
    except (OSError,ValueError,KeyError,TypeError,RuntimeError,subprocess.SubprocessError,KeyboardInterrupt) as exc:
        report["failure"] = type(exc).__name__
        if isinstance(exc,subprocess.CalledProcessError):
            report["returncode"] = exc.returncode
    finally:
        report.update(initial=initial.name,finished_ns=time.monotonic_ns())
        result = private_write(args.directory,report)
        print(f"G1 {report['outcome']} in {result}",flush=True)
    return int("failure" in report)


if __name__ == "__main__":
    sys.exit(main())
