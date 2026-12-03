#!/usr/bin/env python3
"""One-command, fail-closed Mission Control diagnostic session.

The Mission Control drag itself remains manual; all other stages are automated.
Requires explicit disposable Space/window identities and no existing daemon.
"""
from __future__ import annotations

import argparse
import datetime as dt
import json
from pathlib import Path
import signal
import subprocess
import sys
import os
import math
import time

from mission_control_assertions import assess_transfer
from qualification_guidance import Guide, Requirement, State, add_options, requirement
from qualification_evidence import Evidence
from qualify_runtime import yabai_pids, process_executable, find_scroot

ROOT = Path(__file__).resolve().parent.parent
BINARY = ROOT / "bin" / "yabai"
CONFIG = ROOT / "scripts" / "qualification.yabairc"


def run(*args: str, timeout: int = 90) -> subprocess.CompletedProcess[str]:
    return subprocess.run(args, cwd=ROOT, text=True, capture_output=True, timeout=timeout)


def require(*args: str, timeout: int = 90) -> str:
    result = run(*args, timeout=timeout)
    if result.returncode:
        raise RuntimeError(f"{' '.join(args)} failed ({result.returncode}): {result.stderr or result.stdout}")
    return result.stdout


def wait_for_message_socket(proc: subprocess.Popen[bytes], folder: Path, timeout: float = 45.0) -> None:
    """Require a working query, not merely an existing process."""
    started = time.monotonic()
    attempts = 0
    last_failure = ""
    while time.monotonic() - started < timeout:
        if (exit_code := proc.poll()) is not None:
            raise RuntimeError(f"test daemon exited during startup (exit={exit_code})")
        result = run(str(BINARY), "-m", "query", "--spaces", timeout=5)
        attempts += 1
        if result.returncode == 0:
            try:
                data = json.loads(result.stdout)
            except json.JSONDecodeError:
                last_failure = "malformed Space-query JSON"
            else:
                if isinstance(data, list):
                    (folder / "socket-readiness.txt").write_text(
                        f"READY after {time.monotonic() - started:.2f}s, "
                        f"{attempts} query attempts\n"
                    )
                    return
                last_failure = "Space query returned non-list JSON"
        else:
            last_failure = (result.stderr or result.stdout).strip()
        time.sleep(0.5)
    (folder / "socket-readiness.txt").write_text(
        f"TIMEOUT after {time.monotonic() - started:.2f}s, "
        f"{attempts} attempts; last error: {last_failure}\n"
    )
    raise RuntimeError(
        f"test daemon message socket not ready within {timeout:.0f}s "
        f"({attempts} attempts): {last_failure}"
    )


def snapshot(folder: Path, name: str, space_indices: tuple[int, int] | None = None) -> None:
    for kind in ("spaces", "windows", "displays"):
        result = run(str(BINARY), "-m", "query", "--" + kind, timeout=15)
        if result.returncode:
            raise RuntimeError(f"{name} {kind} query failed: {result.stderr}")
        data=json.loads(result.stdout)
        if kind=="spaces":
            data=[s for s in data if s["index"] in space_indices]
        elif kind=="windows":
            data=[{k:w[k] for k in ("id","space","frame","is-floating","is-minimized","is-sticky") if k in w}
                  for w in data if w.get("space") in space_indices]
        (folder/f"{name}-{kind}.json").write_text(json.dumps(data,indent=2)+"\n")
    if space_indices:
        for index in space_indices:
            result = run(str(BINARY), "-m", "space", str(index), "--dump-layout", timeout=15)
            (folder / f"{name}-bsp-{index}.json").write_text(result.stdout)
            if result.returncode:
                raise RuntimeError(f"{name} BSP dump for Space {index} failed: {result.stderr}")
            json.loads(result.stdout)


def spaces() -> list[dict]:
    data = json.loads(require(str(BINARY), "-m", "query", "--spaces", timeout=15))
    if not isinstance(data, list):
        raise RuntimeError("unexpected Space query response")
    return data


def selected_spaces(source: int, destination: int) -> tuple[dict, dict]:
    entries = {space["index"]: space for space in spaces()}
    if source not in entries or destination not in entries:
        raise RuntimeError("selected Space index is missing")
    selected = entries[source], entries[destination]
    for space in selected:
        if space.get("is-native-fullscreen") or space.get("type") == "fullscreen":
            raise RuntimeError("refusing to modify fullscreen Space")
        if space.get("type") not in ("float", "bsp"):
            raise RuntimeError(f"unsupported original layout: {space.get('type')}")
    return selected


def set_layout(index: int, layout: str) -> None:
    require(str(BINARY), "-m", "space", str(index), "--layout", layout, timeout=15)


def restore_layouts(original: dict[int, tuple[int, str]], folder: Path) -> None:
    errors = []
    for index, (sid, layout) in original.items():
        try:
            current = selected_spaces(index, index)[0]
            if current["id"] != sid:
                raise RuntimeError(f"Space {index} ID changed from {sid} to {current['id']}")
            if current["type"] != layout:
                set_layout(index, layout)
            if selected_spaces(index, index)[0]["type"] != layout:
                raise RuntimeError(f"Space {index} restoration not verified")
        except Exception as exc:
            errors.append(str(exc))
    (folder / "restoration.txt").write_text(
        "RESTORED original layouts\n" if not errors else "RESTORATION FAILED:\n" + "\n".join(errors) + "\n"
    )
    if errors:
        print("WARNING: layout restoration failed; see restoration.txt", file=sys.stderr)


def stop_daemon(proc: subprocess.Popen[bytes]) -> None:
    if proc.poll() is not None:
        return
    proc.send_signal(signal.SIGINT)
    try:
        proc.wait(timeout=8)
    except subprocess.TimeoutExpired:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait(timeout=5)


def main() -> int:
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out",type=Path)
    parser.add_argument("--source",type=int,required=True)
    parser.add_argument("--destination",type=int,required=True)
    parser.add_argument("--source-id",type=int,required=True)
    parser.add_argument("--destination-id",type=int,required=True)
    parser.add_argument("--test-window-ids",nargs="+",type=int,required=True)
    parser.add_argument("--allow-layout-mutation",action="store_true")
    parser.add_argument("--skip-build",action="store_true")
    parser.add_argument("--trials",type=int,default=1)
    parser.add_argument("--reverse",action="store_true")
    parser.add_argument("--settle",type=float,default=5.5)
    add_options(parser)
    args=parser.parse_args()
    if sys.platform!="darwin" or not args.allow_layout_mutation or args.noninteractive:
        parser.error("requires macOS, explicit layout authorization and manual drag")
    if (args.source==args.destination or args.source_id==args.destination_id or
        min(args.source,args.destination,args.source_id,args.destination_id,*args.test_window_ids)<1 or
        len(set(args.test_window_ids))!=len(args.test_window_ids) or len(args.test_window_ids)<2):
        parser.error("require distinct positive persistent Space and fixture window IDs")
    if (not 1<=args.trials<=20 or not math.isfinite(args.settle) or args.settle<1.2 or
        not math.isfinite(args.prepare_timeout) or not 0<args.prepare_timeout<=900 or
        not math.isfinite(args.countdown) or not 0<=args.countdown<=300):
        parser.error("invalid trial count or duration")
    os.umask(0o077)
    stamp=dt.datetime.now().strftime("%Y%m%d-%H%M%S")
    folder=(args.out or Path("/tmp")/f"yabai-mc-{stamp}").resolve()
    folder.mkdir(mode=0o700)
    evidence=Evidence(folder,ROOT/"bin"/"qualification-capture","off" if args.screenshots=="window" else args.screenshots)
    guide=Guide(sink=evidence.event,mode=args.progress,audible=args.audible)
    report={"schema":1,"kind":"manual-mission-control","result":"incomplete","phases":{}}
    proc=None
    original={}
    expected={args.source:args.source_id,args.destination:args.destination_id}
    labels={args.source:"yabai-mc-qualification-source",args.destination:"yabai-mc-qualification-destination"}
    ids=set(args.test_window_ids)
    def identity():
        if proc is None or proc.poll() is not None or yabai_pids()!=[proc.pid] or find_scroot() or process_executable(proc.pid)!=BINARY.resolve():
            raise RuntimeError("exact isolated candidate identity changed")
    def guard(*, bsp=False):
        identity()
        pair=selected_spaces(args.source,args.destination)
        for s in pair:
            index=s["index"]
            if s["id"]!=expected[index] or s.get("label")!=labels[index]:
                raise RuntimeError("disposable Space identity/label changed")
            if bsp and s["type"]!="bsp":
                raise RuntimeError("Space no longer BSP")
        memberships=[set(s["windows"]) for s in pair]
        if memberships[0]&memberships[1] or set.union(*memberships)!=ids:
            raise RuntimeError("exact fixture membership changed")
        return pair
    def readiness(src_idx,bsp):
        try:
            pair=guard(bsp=bsp)
            src=next(s for s in pair if s["index"]==src_idx)
            return [requirement("space_ids","Verify explicitly labeled disposable Spaces",sorted(expected.values()),sorted(s["id"] for s in pair)),
                    requirement("fixture_windows","Use only declared fixture windows",sorted(ids),sorted(set().union(*(set(s["windows"]) for s in pair)))),
                    requirement("source_focus","Select source Space",True,bool(src.get("has-focus"))),
                    requirement("source_visible","Make source visible",True,bool(src.get("is-visible"))),
                    requirement("source_windows","Keep at least two source windows to exercise retile",True,len(src["windows"])>=2)]
        except (RuntimeError,OSError,ValueError,KeyError,subprocess.SubprocessError) as exc:
            return [Requirement("scope","Verify source/destination labels and exact fixture membership","verified",str(exc),State.PENDING)]
    def capture(stage,pair):
        if evidence.policy=="off":
            return
        try:
            identity()
            ws=json.loads(require(str(BINARY),"-m","query","--windows",timeout=8))
            src=next((s for s in pair if s.get("has-focus") and s.get("is-visible")),None)
            if src is None:
                raise RuntimeError("no verified visible fixture Space")
            scoped=[{"id":w["id"],"frame":[w["frame"][k] for k in ("x","y","w","h")]}
                    for w in ws if w["id"] in ids and w.get("space")==src["index"]]
            if not scoped:
                raise RuntimeError("no scoped visible fixture window")
            evidence.capture(stage,windows=scoped,context={"space_ids":list(expected.values())})
        except (RuntimeError,OSError,ValueError,KeyError,subprocess.SubprocessError) as exc:
            evidence._record({"stage":stage,"status":"unavailable","reason":str(exc)[:200]})
    def interrupt(signum,frame):
        raise KeyboardInterrupt
    signal.signal(signal.SIGTERM,interrupt)
    try:
        report["head"]=require("git","rev-parse","HEAD").strip()
        guide.emit("preflight","Stop existing yabai manually; use explicitly labeled disposable Spaces.",status="running")
        if not args.skip_build:
            for cmd in (("just","test-local"),("just","build")):
                require(*cmd,timeout=900)
        (folder/"preflight.log").write_text(require("python3","scripts/qualify_runtime.py","preflight",timeout=90))
        # No automatic service stop/start, no user configuration.
        proc=subprocess.Popen([str(BINARY),"--diagnostic","--config",str(CONFIG)],cwd=ROOT,
                              stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,start_new_session=True)
        wait_for_message_socket(proc,folder)
        (folder/"running.log").write_text(require("python3","scripts/qualify_runtime.py","running",timeout=90))
        guide.emit("prepare",f"Select source Space {args.source} with all declared fixture windows in the two test Spaces.")
        guide.prepare(lambda:readiness(args.source,False),countdown=args.countdown,timeout=args.prepare_timeout)
        if not all(r.ready for r in readiness(args.source,False)):
            raise RuntimeError("final setup guard failed")
        pair=guard()
        original={s["index"]:(s["id"],s["type"]) for s in pair}
        for index in original:
            guard()
            set_layout(index,"bsp")
        guard(bsp=True)
        for trial in range(1,args.trials+1):
            src_idx,dst_idx=(args.destination,args.source) if args.reverse and trial%2==0 else (args.source,args.destination)
            prefix=f"trial-{trial:02d}"
            guide.emit(prefix,f"Select source Space {src_idx}; after countdown drag exactly ONE test window in Mission Control to Space {dst_idx}.")
            guide.prepare(lambda:readiness(src_idx,True),countdown=args.countdown,timeout=args.prepare_timeout)
            pair=guard(bsp=True)
            capture(prefix+"-before",pair)
            if not all(r.ready for r in readiness(src_idx,True)):
                raise RuntimeError("final drag prerequisite changed")
            snapshot(folder,prefix+"-before",(src_idx,dst_idx))
            before=json.loads((folder/f"{prefix}-before-spaces.json").read_text())
            src0=set(next(s for s in before if s["index"]==src_idx)["windows"])
            dst0=set(next(s for s in before if s["index"]==dst_idx)["windows"])
            guide.emit(prefix,f"DRAG NOW: move one window from Space {src_idx} to {dst_idx}, exit Mission Control.",status="waiting")
            end=time.monotonic()+args.prepare_timeout
            stable_since=None
            moved=None
            while time.monotonic()<end:
                pair=guard(bsp=True)
                src=set(next(s for s in pair if s["index"]==src_idx)["windows"])
                dst=set(next(s for s in pair if s["index"]==dst_idx)["windows"])
                candidate=src0-src
                valid=len(candidate)==1 and src==src0-candidate and dst==dst0|candidate
                if valid:
                    if moved!=candidate:
                        stable_since=time.monotonic()
                        moved=candidate
                    if time.monotonic()-stable_since>=args.settle:
                        break
                elif src==src0 and dst==dst0:
                    stable_since=None
                    moved=None
                else:
                    raise RuntimeError("unexpected or reversed transfer; refusing to accept")
                guide.emit(prefix,"Waiting for exact transfer and settlement",requirements=[
                    requirement("transfer","Move exactly one source window",True,valid)],
                    remaining=end-time.monotonic(),status="waiting")
                time.sleep(.5)
            else:
                raise RuntimeError("manual transfer deadline expired")
            snapshot(folder,prefix+"-after",(src_idx,dst_idx))
            after=json.loads((folder/f"{prefix}-after-spaces.json").read_text())
            windows=json.loads((folder/f"{prefix}-after-windows.json").read_text())
            dumps={expected[i]:json.loads((folder/f"{prefix}-after-bsp-{i}.json").read_text()) for i in (src_idx,dst_idx)}
            result=assess_transfer(before,after,windows,dumps,expected[src_idx],expected[dst_idx])
            report["phases"][prefix]={"result":"passed","witness":result}
            guide.emit(prefix,"Exact transfer and BSP assertions passed",status="passed")
            capture(prefix+"-after",guard(bsp=True))
        report["result"]="passed"
    except (Exception,KeyboardInterrupt) as exc:
        report.update(result="failed",error=str(exc) or type(exc).__name__)
        guide.emit("failure",report["error"],status="failed")
        if proc is not None:
            try:
                capture("failure",guard())
            except Exception:
                pass
    finally:
        errors=[]
        if proc is not None:
            try:
                if original:
                    guard()
                    for index,(_,layout) in original.items():
                        pair=guard()
                        current=next(s for s in pair if s["index"]==index)
                        if current["type"]!=layout:
                            set_layout(index,layout)
                    if any(s["type"]!=original[s["index"]][1] for s in guard()):
                        raise RuntimeError("layout restoration not verified")
            except (Exception,KeyboardInterrupt) as exc:
                errors.append(str(exc) or type(exc).__name__)
            try:
                stop_daemon(proc)
            except (Exception,KeyboardInterrupt) as exc:
                errors.append(str(exc) or type(exc).__name__)
        report["cleanup"]={"result":"failed" if errors else "passed","errors":errors}
        if errors:
            report["result"]="failed"
        try:
            archive=evidence.finalize(report,archive=not args.no_archive)
            print(f"Evidence: {archive or folder}")
        except (OSError,ValueError) as exc:
            print(f"Packaging failed: {exc}; directory: {folder}",file=sys.stderr)
    return 0 if report["result"]=="passed" else 1


if __name__=="__main__":
    raise SystemExit(main())
