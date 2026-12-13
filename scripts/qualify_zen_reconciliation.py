#!/usr/bin/env python3
"""Read-only, staged Zen window-discovery and BSP qualification on macOS.

The operator creates/closes windows and switches Spaces manually. The script
never creates windows, changes the active Space, or changes yabai settings.
"""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from qualification_guidance import Guide, Requirement, State, add_options, requirement
from qualification_evidence import Evidence

ROOT = Path(__file__).resolve().parents[1]
SPACE_LABEL = "yabai-zen-qualification"
PHASES = ("baseline", "ordinary", "detach1", "detach2", "returned", "closed")


class QualificationError(RuntimeError):
    """A precondition or an observed window-state invariant failed."""


def command(binary: Path, *args: str) -> str:
    try:
        result = subprocess.run(
            [str(binary), "-m", *args], capture_output=True, text=True,
            check=True, timeout=15,
        )
    except subprocess.CalledProcessError as exc:
        detail = (exc.stderr or exc.stdout or "").strip() or f"exit {exc.returncode}"
        raise QualificationError(
            f"yabai {' '.join(args)} failed: {detail}"
        ) from exc
    return result.stdout.strip()


def require_test_space(spaces: list[dict], space_index: int, space_id: int) -> dict:
    """Fail closed before querying a BSP tree or recording phase state."""
    matches = [s for s in spaces if s.get("index") == space_index]
    if len(matches) != 1:
        raise QualificationError("Space index missing or ambiguous")
    space = matches[0]
    if space.get("id") != space_id:
        raise QualificationError("Space ID changed; refusing to retarget")
    if space.get("label") != SPACE_LABEL:
        raise QualificationError("requires a Space labeled yabai-zen-qualification")
    if space.get("type") != "bsp":
        raise QualificationError(
            f"qualification Space must be active and BSP: Space {space_index} "
            f"(ID {space_id}) has layout {space.get('type')!r}; "
            "select a disposable BSP Space; do not convert a work Space"
        )
    if space.get("has-focus") is not True:
        raise QualificationError("qualification Space must be active and BSP (not focused)")
    return space


def read_snapshot(binary: Path, space_index: int, space_id: int) -> dict:
    """Validate Space identity/layout before reading its BSP tree."""
    spaces = json.loads(command(binary, "query", "--spaces"))
    require_test_space(spaces, space_index, space_id)
    windows = json.loads(command(binary, "query", "--windows"))
    if not any(w.get("app") == "Zen" and w.get("space") == space_index
               for w in windows):
        raise QualificationError(
            f"no registered Zen window on Space {space_index}; "
            "open a Zen window in the disposable BSP Space before baseline"
        )
    return {
        "spaces": spaces,
        "windows": windows,
        "layout": json.loads(command(binary, "space", str(space_index), "--dump-layout")),
        "reconciliation": command(binary, "config", "window_reconciliation"),
        "interval": int(command(binary, "config", "window_reconciliation_interval")),
    }


def leaf_apps(node: dict) -> list[str]:
    if node.get("type") == "leaf":
        return node.get("apps", [])
    if node.get("type") != "branch":
        raise QualificationError("invalid BSP dump node type")
    return leaf_apps(node["left"]) + leaf_apps(node["right"])


def observed_zen_ids(snapshot: dict, space_index: int, space_id: int) -> set[int]:
    if snapshot["reconciliation"] != "on":
        raise QualificationError("window_reconciliation is not enabled")
    if not 250 <= snapshot["interval"] <= 10000:
        raise QualificationError("invalid reconciliation interval")

    space = require_test_space(snapshot["spaces"], space_index, space_id)

    all_ids = [w["id"] for w in snapshot["windows"]]
    if len(all_ids) != len(set(all_ids)):
        raise QualificationError("duplicate window IDs in yabai inventory")

    registered = [w for w in snapshot["windows"]
                  if w.get("app") == "Zen" and w.get("space") == space_index]
    ids = {w["id"] for w in registered}
    space_ids = set(space.get("windows", []))
    for w in registered:
        if w["id"] not in space_ids:
            raise QualificationError(f"Zen {w['id']} absent from Space membership")
        if w.get("has-ax-reference") is not True:
            raise QualificationError(f"Zen {w['id']} missing AX reference")
        if w.get("is-floating") is not False:
            raise QualificationError(f"Zen {w['id']} is floating")

    layout = snapshot["layout"]
    if layout.get("layout") != "bsp":
        raise QualificationError("BSP dump has non-BSP layout")
    tree_zen_count = leaf_apps(layout["tree"]).count("Zen")
    if tree_zen_count != len(ids):
        raise QualificationError(
            f"BSP tree contains {tree_zen_count} Zen leaves, inventory contains {len(ids)}"
        )
    return ids


def advance(phase: str, state: dict | None, snapshot: dict,
            binary: Path, space_index: int, space_id: int) -> dict:
    """Pure phase transition; returns an updated state only on full success."""
    ids = observed_zen_ids(snapshot, space_index, space_id)
    binary_path = str(binary.resolve())
    if phase == "baseline":
        if not ids:
            raise QualificationError("open at least one ordinary Zen window first")
        return {
            "phase": phase, "space_index": space_index, "space_id": space_id,
            "binary": binary_path, "baseline": sorted(ids),
            "ordinary": None, "detach1": None, "detach2": None,
        }
    if state is None:
        raise QualificationError("missing baseline state")
    previous = PHASES[PHASES.index(phase) - 1]
    if state.get("phase") != previous:
        raise QualificationError(f"expected previous phase {previous}")
    if (state.get("space_index"), state.get("space_id"), state.get("binary")) != (
        space_index, space_id, binary_path
    ):
        raise QualificationError("binary or Space identity changed")

    expected = set(state["baseline"])
    for name in ("ordinary", "detach1", "detach2"):
        if state[name] is not None:
            expected.add(state[name])

    if phase in ("ordinary", "detach1", "detach2"):
        added = ids - expected
        if len(added) != 1 or not expected <= ids:
            raise QualificationError(
                f"{phase}: expected exactly one newly registered Zen window; "
                f"new={sorted(added)}, missing={sorted(expected - ids)}"
            )
        return {**state, "phase": phase, phase: added.pop()}
    if phase == "returned":
        if ids != expected:
            raise QualificationError("windows changed during Space switch/return")
    elif phase == "closed":
        expected -= {state["detach1"], state["detach2"]}
        if ids != expected:
            raise QualificationError(
                f"detached windows not fully removed, or baseline changed: "
                f"expected={sorted(expected)}, observed={sorted(ids)}"
            )
    return {**state, "phase": phase}


def store_state(path: Path, state: dict) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(mode="w", dir=path.parent, prefix=".zen-",
                                     suffix=".json", delete=False) as file:
        temp_path = Path(file.name)
        os.chmod(temp_path, 0o600)
        json.dump(state, file, indent=2, sort_keys=True)
        file.write("\n")
    os.replace(temp_path, path)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("phase", choices=PHASES)
    parser.add_argument("--binary", type=Path, default=ROOT / "bin" / "yabai")
    parser.add_argument("--space-index", type=int, required=True)
    parser.add_argument("--space-id", type=int, required=True)
    parser.add_argument("--state", type=Path, required=True)
    add_options(parser)
    parser.add_argument("--output", type=Path, help="fresh private evidence directory")
    args = parser.parse_args()
    if sys.platform != "darwin":
        parser.error("live window qualification requires macOS")
    if args.space_index < 1 or args.space_id < 1:
        parser.error("Space index and persistent ID must be positive")
    os.umask(0o077)
    out=args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix="yabai-zen-stage-"))
    if args.output:
        out.mkdir(mode=0o700)
    evidence=Evidence(out,ROOT/"bin"/"qualification-capture","off" if args.screenshots=="window" else args.screenshots)
    guide=Guide(sink=evidence.event,mode=args.progress,audible=args.audible)
    report={"schema":1,"kind":"manual-staged-zen","result":"incomplete","phases":{}}
    instructions={"baseline":"Open an ordinary Zen window on the designated BSP Space.",
                  "ordinary":"Create exactly one additional ordinary Zen window.",
                  "detach1":"Drag one Zen tab into a new window.",
                  "detach2":"Drag a second Zen tab into a new window.",
                  "returned":"Switch away from the fixture Space and return.",
                  "closed":"Close both detached fixture windows; leave the baseline and ordinary window."}
    try:
        guide.emit(args.phase,instructions[args.phase],status="waiting")
        if args.phase == "baseline":
            if args.state.exists():
                raise QualificationError("state file already exists; use a fresh path")
            state = None
        else:
            if not args.state.is_file():
                raise QualificationError(
                    f"baseline state missing at {args.state}; "
                    "run baseline successfully on a disposable BSP Space "
                    "before attempting later phases"
                )
            state = json.loads(args.state.read_text())
        # The manual action is performed by the operator; only poll the actual
        # phase assertion. Do not advance or mutate the staged state until ready.
        def evaluate():
            try:
                snap=read_snapshot(args.binary,args.space_index,args.space_id)
                value=advance(args.phase,state,snap,args.binary,args.space_index,args.space_id)
            except (QualificationError,OSError,subprocess.SubprocessError,ValueError,KeyError,TypeError) as exc:
                return [Requirement("phase_assertion",instructions[args.phase],"valid phase",str(exc),State.PENDING)]
            observed_ids=sorted(observed_zen_ids(snap,args.space_index,args.space_id))
            return [requirement("phase_assertion",instructions[args.phase],"valid phase","valid phase"),
                    requirement("fixture_ids","Keep the verified phase identities stable",observed_ids,observed_ids)]
        if not args.noninteractive:
            guide.prepare(evaluate,countdown=args.countdown,timeout=args.prepare_timeout)
        snapshot=read_snapshot(args.binary,args.space_index,args.space_id)
        next_state=advance(args.phase,state,snapshot,args.binary,args.space_index,args.space_id)
        store_state(args.state,next_state)
        report["phases"][args.phase]={"result":"passed","state":next_state}
        from qualification_evidence import json_write
        json_write(out/"phase-observation.json",{"space":require_test_space(snapshot["spaces"],args.space_index,args.space_id),
                   "window_ids":sorted(observed_zen_ids(snapshot,args.space_index,args.space_id)),
                   "reconciliation":snapshot["reconciliation"],"interval":snapshot["interval"]})
        report["result"]="passed"
        guide.emit(args.phase,"Phase observed. Packaging evidence.",status="running")
    except (QualificationError, OSError, subprocess.SubprocessError,
            ValueError, KeyError, TypeError, RuntimeError, KeyboardInterrupt) as exc:
        report.update(result="failed",error=str(exc) or type(exc).__name__)
        print(f"FAIL: {exc}", file=sys.stderr)
    finally:
        # Manually operated Zen windows are not proven isolated-profile windows.
        # Do not capture their pixels by default. Explicit display/all consent
        # is still honored only on a positively verified visible test Space.
        if evidence.policy in ("display","all"):
            try:
                snap=read_snapshot(args.binary,args.space_index,args.space_id)
                ws=[{"id":w["id"],"frame":[w["frame"][k] for k in ("x","y","w","h")]}
                    for w in snap["windows"] if w.get("app")=="Zen" and w.get("space")==args.space_index]
                evidence.capture(args.phase,windows=ws,context={"manual_phase":args.phase})
            except (Exception,KeyboardInterrupt) as exc:
                evidence._record({"stage":args.phase,"status":"unavailable","reason":str(exc)[:200]})
        try:
            archive=evidence.finalize(report,archive=not args.no_archive)
            print(f"Evidence: {archive or out}",file=sys.stderr)
        except (Exception,KeyboardInterrupt) as exc:
            report["result"]="failed"
            print(f"Packaging failed: {exc}; evidence directory: {out}",file=sys.stderr)
    if report["result"]!="passed":
        return 1
    guide.emit(args.phase,"Phase passed",status="passed",persist=False)
    print(json.dumps({"result": "PASS", **next_state}, sort_keys=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
