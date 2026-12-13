#!/usr/bin/env python3
"""Audit floating-Space sublayers; optionally test a BSP/stack -> float cycle.

Read-only by default. The opt-in cycle changes a Space's layout and may
rearrange its windows, so use only a disposable Space with a healthy Dock SA.
"""
import argparse
import json
from pathlib import Path
import subprocess
import sys
import time
import os
import tempfile
from qualification_guidance import Guide, Requirement, State, add_options, requirement
from qualification_evidence import Evidence


ROOT = Path(__file__).resolve().parents[1]


def command(binary, *args):
    result = subprocess.run(
        [str(binary), *args], capture_output=True, text=True, check=False, timeout=8
    )
    if result.returncode:
        raise RuntimeError(
            f"{binary} {' '.join(args)} failed ({result.returncode}): "
            f"{result.stderr.strip()} {result.stdout.strip()}"
        )
    return result.stdout


def snapshot(binary):
    return (
        json.loads(command(binary, "-m", "query", "--spaces")),
        json.loads(command(binary, "-m", "query", "--windows")),
    )


def float_space_anomalies(spaces, windows):
    """Potential stale auto-layers, not proof of a user-unrequested layer."""
    floating = {s["index"] for s in spaces if s.get("type") == "float"}
    return [
        {"space": w["space"], "id": w["id"], "app": w.get("app"),
         "sub_level": w.get("sub-level")}
        for w in windows
        if w.get("space") in floating
        and w.get("layer") == "normal"
        and w.get("sub-layer") == "below"
        and w.get("sub-level", 0) < 0
    ]


def managed_candidates(windows, space_index):
    """Windows lowered by yabai while in a managed layout."""
    return {
        w["id"]
        for w in windows
        if w.get("space") == space_index
        and not w.get("is-floating", False)
        and w.get("layer") == "normal"
        and w.get("sub-layer") == "below"
        and w.get("sub-level", 0) < 0
    }


def layer_results(windows, ids):
    by_id = {w["id"]: w for w in windows}
    return {
        wid: {
            "present": wid in by_id,
            "sub_level": by_id[wid].get("sub-level") if wid in by_id else None,
            "sub_layer": by_id[wid].get("sub-layer") if wid in by_id else None,
        }
        for wid in sorted(ids)
    }


DISPOSABLE_SPACE_LABEL = "yabai-layer-qualification"


def validate_disposable_space(space, windows, space_index, expected_space_id, expected_window_ids):
    """Fail closed before mutating any Space or any window layout."""
    if space["id"] != expected_space_id:
        raise RuntimeError("Space ID changed or wrong Space selected")
    if space.get("label") != DISPOSABLE_SPACE_LABEL:
        raise RuntimeError("Space lacks disposable qualification label")
    if not space.get("has-focus"):
        raise RuntimeError("Cycle test requires the selected Space to be active")
    if space.get("type") not in ("bsp", "stack"):
        raise RuntimeError("Cycle test requires an existing BSP or stack Space")

    expected = set(expected_window_ids)
    if len(expected) != len(expected_window_ids) or len(expected) != 2:
        raise RuntimeError("Supply exactly two distinct test window IDs")
    present = set(space.get("windows", []))
    if present != expected:
        raise RuntimeError("Space contains unexpected or missing windows: "
                           f"expected {sorted(expected)}, found {sorted(present)}")

    by_id = {w["id"]: w for w in windows}
    for wid in expected:
        window = by_id.get(wid)
        if window is None or window.get("space") != space_index or window.get("app") != "kitty":
            raise RuntimeError(f"window {wid} must be a visible Kitty test window")

    if managed_candidates(windows, space_index) != expected:
        raise RuntimeError("Test windows have not both been tiled into BELOW; "
                           "the transition would be inconclusive")

    return expected


def qualify_cycle(binary, space_index, pause, expected_space_id, expected_window_ids, *, guide=None, args=None, evidence=None, report=None):
    # Guard against testing an installed or unexpectedly running daemon.
    if binary.resolve()!=(ROOT/"bin"/"yabai").resolve():
        raise RuntimeError("mutation requires exact qualification candidate")
    subprocess.run(
        [sys.executable, str(ROOT / "scripts" / "qualify_runtime.py"), "running"],
        check=True, timeout=65,
    )
    command(binary, "--check-sa")
    def read():
        spaces, windows = snapshot(binary)
        space = next((s for s in spaces if s["index"] == space_index), None)
        if space is None:
            raise RuntimeError(f"Space index {space_index} not found")
        ids = validate_disposable_space(space,windows,space_index,expected_space_id,expected_window_ids)
        return space,windows,ids

    def evaluate():
        try:
            s,ws,ids=read()
        except (RuntimeError,OSError,ValueError,KeyError,subprocess.SubprocessError) as exc:
            return [Requirement("disposable_scope","Select labeled Space with exactly two managed Kitty test windows",
                                "verified",str(exc),State.PENDING)]
        return [requirement("space_id","Select exact disposable Space",expected_space_id,s["id"]),
                requirement("windows","Keep exactly the two specified managed Kitty windows",sorted(expected_window_ids),sorted(ids)),
                requirement("focus","Select the Space",True,bool(s.get("has-focus"))),
                requirement("layout","Use BSP or stack",True,s["type"] in ("bsp","stack"))]
    if guide:
        guide.emit("prepare",f"Select Space {space_index} (ID {expected_space_id}) with the two specified disposable Kitty windows.")
        if not args.noninteractive:
            guide.prepare(evaluate,countdown=args.countdown,timeout=args.prepare_timeout)
    space,windows,ids=read()
    def capture(stage,windows):
        if evidence is not None and evidence.policy in ("display","all"):
            scoped=[{"id":w["id"],"frame":[w["frame"][k] for k in ("x","y","w","h")]}
                    for w in windows if w["id"] in ids and w.get("space")==space_index]
            if len(scoped)==len(ids):
                evidence.capture(stage,windows=scoped,context={"space_id":expected_space_id})
    capture("before-cycle",windows)
    # Recheck the exact mutation guard after capture and immediately before IPC.
    subprocess.run([sys.executable,str(ROOT/"scripts"/"qualify_runtime.py"),"running"],check=True,timeout=65)
    space,windows,ids=read()
    initial_layout = space["type"]

    float_windows = []
    did_change = False
    try:
        # An IPC failure may occur after the daemon applies the transition.
        # Attempt restoration even if the request itself reports an error.
        did_change = True
        command(binary, "-m", "space", str(space_index), "--layout", "float")
        if guide:
            guide.emit("float","Waiting for float layout settlement",remaining=pause,status="running")
        time.sleep(pause)
        mid_spaces, float_windows = snapshot(binary)
        current = next((s for s in mid_spaces if s["id"] == space["id"]), None)
        if not current or current.get("type") != "float":
            raise RuntimeError("Space did not enter float layout")
        if set(current.get("windows", [])) != ids:
            raise RuntimeError("Test Space window membership changed during cycle")
        capture("floating",float_windows)
    finally:
        if did_change:
            # Restore even if querying or the float-state assertion fails.
            # Restore only the original Space and exact owned window set.
            subprocess.run([sys.executable,str(ROOT/"scripts"/"qualify_runtime.py"),"running"],check=True,timeout=65)
            current_spaces,current_windows=snapshot(binary)
            current=next((s for s in current_spaces if s["index"]==space_index),None)
            if (current is None or current["id"]!=expected_space_id or
                current.get("label")!=DISPOSABLE_SPACE_LABEL or set(current.get("windows",[]))!=ids):
                raise RuntimeError("Space scope changed; refusing restoration")
            command(binary, "-m", "space", str(space_index), "--layout", initial_layout)
            time.sleep(pause)

    end_spaces, end_windows = snapshot(binary)
    restored = next((s for s in end_spaces if s["id"] == space["id"]), None)
    float_levels = layer_results(float_windows, ids)
    final_levels = layer_results(end_windows, ids)

    # All initially managed auto-layer windows should be normal when floating
    # and lowered again after retiling, provided the SA is working.
    float_ok = all(v["present"] and v["sub_level"] == 0 for v in float_levels.values())
    retile_ok = (
        restored is not None
        and restored.get("type") == initial_layout
        and all(v["present"] and v["sub_level"] < 0 for v in final_levels.values())
    )
    capture("restored",end_windows)
    result={
        "space_index": space_index, "space_id": space["id"],
        "initial_layout": initial_layout, "candidate_window_ids": sorted(ids),
        "while_floating": float_levels, "after_restore": final_levels,
        "float_layer_pass": float_ok, "retile_pass": retile_ok,
    }
    if report is not None:
        report["phases"]["cycle"]={"result":"passed" if float_ok and retile_ok else "failed",**result}
    if guide:
        guide.emit("cycle","Layout cycle evaluated",requirements=[
            requirement("float_layer","Restore normal layer when floating",True,float_ok),
            requirement("retile","Lower windows when retiled",True,retile_ok)],status="passed" if float_ok and retile_ok else "failed")
    print(json.dumps(result,indent=2))
    return 0 if float_ok and retile_ok else 1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", type=Path, default=ROOT / "bin" / "yabai")
    parser.add_argument("--cycle-index", type=int, metavar="N")
    parser.add_argument("--expected-space-id", type=int)
    parser.add_argument("--test-window-ids", nargs=2, type=int, metavar=("W1", "W2"))
    parser.add_argument("--allow-layout-mutation", action="store_true")
    parser.add_argument("--pause", type=float, default=1.0)
    add_options(parser)
    parser.add_argument('--output',type=Path,help='fresh private evidence directory')
    args = parser.parse_args()
    if args.cycle_index is not None:
        if not args.allow_layout_mutation:
            parser.error("--cycle-index requires --allow-layout-mutation")
        if args.expected_space_id is None or args.test_window_ids is None:
            parser.error("mutation requires --expected-space-id and --test-window-ids W1 W2")
        if args.expected_space_id <= 0 or any(w <= 0 for w in args.test_window_ids):
            parser.error("Space and window IDs must be positive")
        if args.pause < 0.2:
            parser.error("--pause must be at least 0.2 seconds")
        os.umask(0o077)
        out=args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix="yabai-layer-cycle-"))
        if args.output:
            out.mkdir(mode=0o700)
        evidence=Evidence(out,ROOT/"bin"/"qualification-capture","off" if args.screenshots=="window" else args.screenshots)
        guide=Guide(sink=evidence.event,mode=args.progress,audible=args.audible)
        report={"schema":1,"kind":"layer-cycle","result":"incomplete","phases":{}}
        try:
            code=qualify_cycle(args.binary,args.cycle_index,args.pause,args.expected_space_id,args.test_window_ids,
                               guide=guide,args=args,evidence=evidence,report=report)
            report["result"]="passed" if code==0 else "failed"
        except (OSError, ValueError, RuntimeError, subprocess.SubprocessError,KeyboardInterrupt) as exc:
            report.update(result="failed",error=str(exc) or type(exc).__name__)
            print(f"FAIL: {exc}",file=sys.stderr)
            code=2
        finally:
            try:
                archive=evidence.finalize(report,archive=not args.no_archive)
                print(f"Evidence: {archive or out}",file=sys.stderr)
            except (Exception,KeyboardInterrupt) as exc:
                print(f"Packaging failed: {exc}; evidence directory: {out}",file=sys.stderr)
                code=2
        return code

    try:
        spaces, windows = snapshot(args.binary)
        flagged = float_space_anomalies(spaces, windows)
        Guide(mode=args.progress,audible=args.audible).emit("layer-audit","Read-only audit completed",status="observed")
        print(json.dumps({"potential_stale_sublayers": flagged}, indent=2))
        return 0  # An audit finding is not proof of a defect or a test failure.
    except (OSError, ValueError, RuntimeError) as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
