"""Read-only diagnostic capture and explicit local incident export.

The external process is the bounded observer/writer. It never calls a
management command or automatically clears an incident.
"""
import argparse
import fcntl
import json
import math
import os
from pathlib import Path
import stat
import subprocess
import tempfile
import time
import uuid

MAX_REPLY = 8 * 1024 * 1024
MAX_FILES = 64
MAX_TOTAL = 64 * 1024 * 1024
MAX_CAPTURE = 4 * 1024 * 1024


def invoke(argv, timeout=10):
    # Trusted local binaries; stdout to a temporary file, capped on read.
    # Daemon itself bounds responses; observer has explicit record caps.
    with tempfile.TemporaryFile() as out:
        subprocess.run(argv, stdout=out, stderr=subprocess.DEVNULL,
                       timeout=timeout, check=True)
        out.seek(0)
        raw = out.read(MAX_REPLY + 1)
    if len(raw) > MAX_REPLY:
        raise ValueError("reply exceeds limit")
    data = json.loads(raw, parse_constant=lambda s: (_ for _ in ()).throw(ValueError(s)))
    if not isinstance(data, dict) or data.get("schema") != 1:
        raise ValueError("unexpected schema")
    return data


def capture_management(query):
    # Two distinct owner observations; not an atomic state/history pair.
    snapshot = query("--snapshot")
    history = query("--management-history")
    if not snapshot.get("session") or snapshot["session"] != history.get("session"):
        raise ValueError("daemon session changed during management capture")
    return {"schema": 1, "kind": "management", "snapshot": snapshot,
            "management_history": history}


def compare(before, observed, after):
    a, b = before["snapshot"], after["snapshot"]
    # Dispatch revisions include the snapshot requests themselves. Require
    # adjacent revisions: intervening notifications make the witness stale,
    # even if the counts and cached geometry happen to be identical.
    comparable = (before["session"] == after["session"]
                  and a["epoch"] == b["epoch"]
                  and b["revision"] == a["revision"] + 1
                  and not a["truncated"] and not b["truncated"]
                  and not a.get("gesture") and not b.get("gesture")
                  and not a.get("mission_control") and not b.get("mission_control")
                  and a["windows"] == b["windows"]
                  and a["views"] == b["views"] and a["nodes"] == b["nodes"]
                  and a["ns"] <= observed["start_ns"] <= observed["end_ns"] <= b["ns"])
    result = {"comparable": comparable, "outcome": "unobservable",
              "membership": "unobservable", "eligibility": "unobservable",
              "geometry_convergence": "unobservable", "candidates": []}
    if not comparable or not observed["cg_available"] or observed["cg_incomplete"]:
        return result
    internal = {(w["pid"], w["id"]): w for w in a["windows"]}
    for cg in observed["cg_windows"]:
        if cg["layer"] != 0:
            continue
        key = cg["pid"], cg["id"]
        model = internal.get(key)
        if model is None:
            result["candidates"].append({"kind": "visible_cg_not_registered",
                                         "pid": key[0], "id": key[1]})
        elif model["cached_frame"] is not None:
            delta = max(abs(x-y) for x, y in zip(model["cached_frame"], cg["frame"]))
            if math.isfinite(delta) and delta > 1.5:
                result["candidates"].append({"kind": "cg_cached_frame_difference",
                                             "pid": key[0], "id": key[1],
                                             "max_point_delta": delta})
    # These are witnesses, not violations: CG does not establish AX
    # eligibility or independent Space membership, nor feasible target.
    result["outcome"] = "candidates" if result["candidates"] else "no_candidates_in_scope"
    return result


def private_write(directory, record):
    directory = Path(directory).expanduser()
    directory.mkdir(mode=0o700, parents=True, exist_ok=True)
    fd = os.open(directory, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW)
    try:
        st = os.fstat(fd)
        if st.st_uid != os.geteuid() or stat.S_IMODE(st.st_mode) != 0o700:
            raise PermissionError("incident directory must be owner-only mode 0700")
        # Serialize writers; keep a private lock file separate from capture quota.
        lock = os.open('.capture.lock', os.O_CREAT | os.O_RDWR | os.O_NOFOLLOW, 0o600, dir_fd=fd)
        try:
            lock_info = os.fstat(lock)
            if (not stat.S_ISREG(lock_info.st_mode) or lock_info.st_uid != os.geteuid()
                    or stat.S_IMODE(lock_info.st_mode) != 0o600 or lock_info.st_nlink != 1):
                raise PermissionError('unsafe capture lock')
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            return _write_locked(directory, fd, record)
        finally:
            os.close(lock)
    finally:
        os.close(fd)


def _write_locked(directory, fd, record):
    entries = []
    for name in os.listdir(fd):
        info = os.stat(name, dir_fd=fd, follow_symlinks=False)
        if (name.endswith('.json') or name.endswith('.tmp')) and stat.S_ISREG(info.st_mode):
            entries.append(info.st_size)
    raw = (json.dumps(record, indent=2, allow_nan=False) + "\n").encode()
    if len(entries) >= MAX_FILES or sum(entries) + len(raw) > MAX_TOTAL or len(raw) > MAX_CAPTURE:
        raise ValueError("capture retention cap reached; archive files explicitly")
    name = f"capture-{uuid.uuid4().hex}.json"
    tmp = "." + name + ".tmp"
    handle = os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW,
                     0o600, dir_fd=fd)
    try:
        with os.fdopen(handle, "wb") as file:
            file.write(raw)
            file.flush()
            os.fsync(file.fileno())
        os.link(tmp, name, src_dir_fd=fd, dst_dir_fd=fd, follow_symlinks=False)
        os.fsync(fd)
    finally:
        os.unlink(tmp, dir_fd=fd)
    return directory / name


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--binary", type=Path, required=True)
    p.add_argument("--observer", type=Path)
    p.add_argument("--directory", type=Path, required=True)
    modes = p.add_mutually_exclusive_group()
    modes.add_argument("--incident", action="store_true", help="export current retained incident only")
    modes.add_argument("--management", action="store_true", help="export management history and cached snapshot")
    modes.add_argument("--watch", action="store_true", help="foreground serial observer and incident exporter")
    p.add_argument("--interval", type=float, default=5.0)
    args = p.parse_args()
    binary = str(args.binary.resolve())
    def query(*tokens):
        return invoke([binary, "-m", "diagnostics", *tokens])
    if not 5 <= args.interval <= 60 or (args.watch and not args.observer):
        p.error("watch needs an observer and an interval of 5–60 seconds")

    def observe(cg_only):
        before = query("--snapshot")
        try:
            command = [str(args.observer.resolve())] if args.observer else []
            if cg_only and command:
                command.append("--cg-only")
            observed = invoke(command, timeout=6) if command else None
        except (OSError, ValueError, subprocess.SubprocessError) as exc:
            observed = None
            reason = type(exc).__name__
        else:
            reason = "observer_not_supplied" if observed is None else None
        after = query("--snapshot")
        try:
            comparison = compare(before, observed, after) if observed is not None else {"outcome":"unobservable","reason":reason}
        except (KeyError, TypeError, ValueError, IndexError):
            comparison = {"outcome":"unobservable","reason":"invalid_observation"}
        return {"schema":1,"kind":"observation","before":before,"after":after,
                "observation":observed,"comparison":comparison}

    def persist(record):
        record["captured_at_unix"] = time.time()
        print(private_write(args.directory, record), flush=True)

    if args.watch:
        last_full = float("-inf")
        last_candidate = float("-inf")
        last_incident = None
        # One in-flight observation; no catch-up bursts; never clear or repair.
        try:
            while True:
                started = time.monotonic()
                status = query("--status")
                identity = (status["session"], status["incident"])
                if status["incident"] and status["incident_complete"] and identity != last_incident:
                    data = query("--incident")
                    if (data["session"], data["id"]) == identity and data["complete"]:
                        persist({"schema":1,"kind":"incident","incident":data})
                        last_incident = identity
                full = started - last_full >= 60
                record = observe(not full)
                if full:
                    persist(record)
                    last_full = started
                elif (record["comparison"]["outcome"] == "candidates"
                      and started - last_candidate >= 60):
                    persist(record)
                    last_candidate = started
                time.sleep(max(0, args.interval - (time.monotonic() - started)))
        except KeyboardInterrupt:
            return
        return
    if args.management:
        record = capture_management(query)
    elif args.incident:
        data = query("--incident")
        record = {"schema": 1, "kind": "incident", "incident": data}
    else:
        record = observe(False)
    persist(record)


if __name__ == "__main__":
    main()
