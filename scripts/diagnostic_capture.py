"""Read-only diagnostic capture and explicit local incident export.

The external process is the bounded observer/writer. It never calls a
management command or automatically clears an incident.
"""
import argparse
from contextlib import contextmanager
import fcntl
import hashlib
import json
import math
import os
from pathlib import Path
import stat
import sys
import subprocess
import selectors
import re
import signal
import time
import uuid

MAX_REPLY = 8 * 1024 * 1024
MAX_FILES = 64
MAX_TOTAL = 64 * 1024 * 1024
MAX_CAPTURE = 4 * 1024 * 1024
MAX_EXECUTABLE = 128 * 1024 * 1024


class PinnedExecutable:
    """Bind a user-selected command to one resolved file for this observer."""

    def __init__(self, path, expected_sha256=None):
        self.path = Path(path).resolve(strict=True)
        info = self.path.lstat()
        if (not stat.S_ISREG(info.st_mode) or not 0 < info.st_size <= MAX_EXECUTABLE
                or info.st_uid not in (0, os.geteuid()) or info.st_mode & 0o6022
                or not os.access(self.path, os.X_OK)):
            raise PermissionError("unsafe diagnostic executable")
        self.identity = self._identity(info)
        if expected_sha256 is not None and self.digest() != expected_sha256:
            raise PermissionError("unexpected diagnostic executable digest")

    def digest(self):
        digest = hashlib.sha256()
        fd = os.open(self.path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
        with os.fdopen(fd, "rb") as stream:
            info = os.fstat(fd)
            if self._identity(info) != self.identity:
                raise PermissionError("executable changed before verification")
            remaining = info.st_size
            while remaining:
                chunk = stream.read(min(remaining, 65536))
                if not chunk:
                    raise PermissionError("executable truncated")
                digest.update(chunk)
                remaining -= len(chunk)
        self.verify()
        return digest.hexdigest()

    @staticmethod
    def _identity(info):
        return (info.st_dev, info.st_ino, info.st_uid, info.st_mode, info.st_size,
                info.st_mtime_ns, info.st_ctime_ns)

    def verify(self):
        if self._identity(self.path.lstat()) != self.identity:
            raise PermissionError("diagnostic executable changed")

    def run(self, *args, **kwargs):
        self.verify()
        result = invoke([str(self.path), *args], **kwargs)
        self.verify()
        return result


def invoke(argv, timeout=10, *, limit=None, cancelled=None, failure_report=False):
    # Enforce the byte cap while reading. A stalled helper or a descendant
    # holding stdout open must not pin a probe or accumulate a temporary file.
    if type(timeout) not in (int, float) or not 0 < timeout <= 60:
        raise ValueError("invalid observation timeout")
    if limit is not None and (type(limit) is not int or limit < 1):
        raise ValueError("invalid output limit")
    deadline = time.monotonic() + timeout
    cap = MAX_REPLY if limit is None else min(limit, MAX_REPLY)

    def wait_budget():
        if cancelled is not None and cancelled.is_set():
            raise InterruptedError("observation cancelled")
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise subprocess.TimeoutExpired(argv, timeout)
        return min(remaining, 0.05) if cancelled is not None else remaining

    wait_budget()
    raw = bytearray()
    with subprocess.Popen(argv, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                          stderr=subprocess.DEVNULL, start_new_session=True) as child:
        try:
            with selectors.DefaultSelector() as poller:
                poller.register(child.stdout, selectors.EVENT_READ)
                while True:
                    if not poller.select(wait_budget()):
                        continue
                    chunk = os.read(child.stdout.fileno(), min(65536, cap + 1 - len(raw)))
                    if not chunk:
                        break
                    raw.extend(chunk)
                    if len(raw) > cap:
                        raise ValueError("reply exceeds limit")
            while child.poll() is None:
                try:
                    child.wait(timeout=wait_budget())
                except subprocess.TimeoutExpired:
                    wait_budget()
            if child.returncode and not (failure_report and child.returncode == 1):
                raise subprocess.CalledProcessError(child.returncode, argv)
        finally:
            # A failed read can leave stdout held by a helper's descendants.
            # Only signal the private group while its leader is still unreaped.
            if child.returncode is None:
                try:
                    os.killpg(child.pid, signal.SIGKILL)
                except OSError:
                    child.kill()
    wait_budget()

    def unique(pairs):
        result = dict(pairs)
        if len(result) != len(pairs):
            raise ValueError("duplicate reply key")
        return result

    def integer(value):
        if len(value.lstrip("-")) > 20:
            raise ValueError("oversized reply integer")
        return int(value)

    def finite(value):
        number = float(value)
        if not math.isfinite(number):
            raise ValueError("nonfinite reply number")
        return number

    # Some JSON decoders accept arbitrary depth. Count structure outside
    # strings before allocating the response tree, skipping escaped quotes.
    quoted = False
    depth = 0
    for index, token in enumerate(re.finditer(rb'\\.|["{}\[\]]', raw)):
        if index % 4096 == 0:
            wait_budget()
        char = token[0]
        if char == b'"':
            quoted = not quoted
        elif not quoted and char in (b"{", b"["):
            depth += 1
            if depth > 64:
                raise ValueError("reply too deeply nested")
        elif not quoted and char in (b"}", b"]"):
            depth -= 1
    try:
        data = json.loads(raw.decode("utf-8"), object_pairs_hook=unique,
                          parse_float=finite, parse_constant=finite, parse_int=integer)
    except RecursionError as exc:
        raise ValueError("reply too deeply nested") from exc
    wait_budget()
    if not isinstance(data, dict) or type(data.get("schema")) is not int or data["schema"] != 1:
        raise ValueError("unexpected schema")
    return (child.returncode, data) if failure_report else data


def capture_management(query):
    # Two distinct owner observations; not an atomic state/history pair.
    snapshot = query("--snapshot")
    history = query("--management-history")
    if not snapshot.get("session") or snapshot["session"] != history.get("session"):
        raise ValueError("daemon session changed during management capture")
    return {"schema": 1, "kind": "management", "snapshot": snapshot,
            "management_history": history}


def frame_valid(frame):
    return (isinstance(frame, list) and len(frame) == 4
            and all(type(x) in (float, int) and math.isfinite(x) for x in frame)
            and frame[2] > 0 and frame[3] > 0)


def compare_ax(snapshot, observed, internal, visible, result):
    """Use positive reads only. Partial AX coverage never establishes absence."""
    if (observed.get("ax_outcome") not in ("complete", "partial", "deadline")
            or not observed.get("ax_trusted") or not observed.get("ax_id_available")):
        return
    rows = observed.get("ax_windows", [])
    ax = {}
    ids = set()
    for row in rows:
        pid, wid = row["pid"], row["id"]
        if (type(pid) is not int or type(wid) is not int or min(pid, wid) <= 0
                or wid in ids or not frame_valid(row["frame"])
                or not observed["start_ns"] <= row["start_ns"] <= row["end_ns"] <= observed["end_ns"]):
            result["coverage"]["ax_outcome"] = "invalid"
            return
        ids.add(wid)
        ax[pid, wid] = row
    result["coverage"]["ax_positive"] = len(ax)
    agreed = {}
    for key, row in ax.items():
        pid, wid = key
        if key not in internal:
            result["candidates"].append({"kind": "ax_not_registered", "pid": pid,
                                         "id": wid, "visible_cg": key in visible})
        if key not in visible:
            continue
        delta = max(abs(x-y) for x, y in zip(row["frame"], visible[key]["frame"]))
        if delta > 1.5:
            result["candidates"].append({"kind": "ax_cg_disagreement", "pid": pid,
                                         "id": wid, "max_point_delta": delta})
        elif key in internal:
            agreed[key] = row
    result["coverage"]["registered_ax_cg_agreement"] = len(agreed)
    if snapshot.get("structural_violations") != 0:
        return
    # Correlate by immutable window token and application generation in both
    # bracketing snapshots. Do not infer visible Space from focus or frames.
    groups = {}
    for key, model in internal.items():
        sid = model.get("managed_space")
        if sid:
            groups.setdefault(sid, []).append(key)
    evidence = []
    for view in snapshot["views"]:
        sid = view["sid"]
        keys = groups.get(sid, [])
        if not keys or view["layout"] != 1:
            continue
        item = {"sid": sid, "result": "unobservable", "feasibility": "unobservable"}
        evidence.append(item)
        # Bound pairwise overlap analysis and the size of retained evidence.
        if (len(keys) > 32 or view["flags"] & 0x600 != 0x200
                or any(k not in agreed or not internal[k].get("generation")
                       or not internal[k].get("application_generation") for k in keys)):
            item["reason"] = "incomplete, invalid, dirty or over-budget view"
            continue
        from geometry_evidence import layout_geometry_evidence
        item.update(layout_geometry_evidence(sid, snapshot, {k[1]: agreed[k] for k in keys}))
        if item["result"] in ("target_mismatch", "overlap", "known_minimum_conflict"):
            result["candidates"].append({"kind": item["result"], "sid": sid})
    result["raw_geometry"] = evidence


def visibility_evidence(before, observed, after, visible):
    """Compare only stable, independently observed user-Space memberships."""
    probe = observed["visibility"]
    status = probe["outcome"]
    if status in ("unsupported","partial","unobservable","deadline"):
        return {"outcome":status}, []

    def valid(value, limit=2**63):
        return type(value) is int and 0 < value < limit

    def ids(values, cap):
        if not isinstance(values,list) or not 0<len(values)<=cap or not all(valid(x) for x in values):
            raise ValueError("invalid Space observation")
        items = set(values)
        if len(items)!=len(values):
            raise ValueError("duplicate Space")
        return items

    def unique(rows):
        result = {}
        for row in rows:
            if not (valid(row["pid"],2**31) and valid(row["id"],2**32)) or row["id"] in result:
                raise ValueError("invalid window identity")
            result[row["id"]] = row
        return result

    times = (before["ns"],observed["start_ns"],observed["cg_end_ns"],probe["start_ns"],
             probe["end_ns"],observed["end_ns"],after["ns"])
    if (status!="complete" or not all(valid(n,2**64) for n in times)
            or times!=tuple(sorted(times)) or probe["end_ns"]-probe["start_ns"]>=10**9
            or observed["cg_available"] is not True or observed["cg_incomplete"] is not False):
        raise ValueError("incomplete visibility bracket")
    active = ids(probe["visible"],32)
    user = ids(probe["user_spaces"],512)
    if not active<=user:
        return {"outcome":"transition_or_system_space"}, []
    for snapshot in (before, after):
        if any(type(snapshot[k]) is not int or not 0 <= snapshot[k] < 2**64
               for k in ("revision", "epoch")):
            raise ValueError("invalid owner revision")
        if (snapshot.get("gesture") is not False or snapshot.get("mission_control") is not False
                or snapshot.get("truncated") is not False or type(snapshot.get("structural_violations")) is not int
                or snapshot["structural_violations"]!=0 or not valid(snapshot.get("active_space"))
                or snapshot["active_space"] not in active or snapshot["active_space"]!=before["active_space"]):
            return {"outcome":"unobservable"}, []

    if not isinstance(probe["windows"],list) or len(probe["windows"])>64:
        raise ValueError("invalid visibility inventory")
    sampled = unique(probe["windows"])
    model = unique(before["windows"])
    # Python equality aliases True and 1. Validate both endpoints even
    # after the enclosing comparison established equal values.
    for snapshot in (before, after):
        views = [view["sid"] for view in snapshot["views"]]
        if not all(valid(sid) for sid in views) or len(set(views)) != len(views):
            raise ValueError("invalid owner views")
        for row in unique(snapshot["windows"]).values():
            if row["id"] in sampled and (
                    type(row.get("eligible")) is not bool
                    or any(type(row.get(k)) is not int for k in
                           ("generation", "application_generation", "managed_space", "flags"))
                    or type(row.get("layout_effect", {}).get("state")) is not int):
                raise ValueError("invalid owner window")
    unique([row for row in observed["cg_windows"] if row["layer"]==0])
    if {(row["pid"],row["id"]) for row in sampled.values()}!=set(visible):
        raise ValueError("incomplete visible set")
    witnesses, candidates = [], []
    for wid, row in sampled.items():
        pid = row["pid"]
        spaces = ids(row["spaces"],512)
        bounds, screen = row["bounds"],row["screen"]
        cg = visible[pid,wid]
        if type(cg["layer"]) is not int or not frame_valid(bounds) or not frame_valid(screen):
            raise ValueError("invalid composition geometry")
        w = model.get(wid)
        # A smaller composed rectangle also occurs during animations. It
        # exempts a row from the hidden-Space test, without proving PiP.
        smaller = any(bounds[i]-screen[i]>1 for i in (2,3))
        if not w or w["pid"]!=pid or not all(valid(w.get(k),2**64) for k in
                                              ("application_generation","generation")):
            outcome = "identity_unknown"
        elif smaller:
            outcome = "possible_pip_or_transform"
        elif any(abs(a-b)>1.5 for a,b in zip(bounds,screen)) or any(
                abs(a-b)>1.5 for a,b in zip(cg["frame"],screen)):
            outcome = "geometry_changed"
        elif spaces & active:
            outcome = "visible_membership"
        elif len(spaces)!=1 or not spaces<=user:
            outcome = "multiple_or_system_spaces"
        # window.h flags fullscreen, minimized, floating and sticky. Only
        # NONE and MATCH in layout_effect.h exclude an outstanding transition.
        elif (type(w.get("flags")) is not int or not 0<=w["flags"]<2**32 or w["flags"] & 0x1e
              or w.get("eligible") is not True or not valid(w.get("managed_space"))
              or w["managed_space"] not in spaces or w["managed_space"] not in views
              or w["layout_effect"]["state"] not in (0,2)):
            outcome = "exempt_or_unconfirmed"
        else:
            outcome = "on_screen_only_hidden_membership"
            candidates.append({"kind":outcome,"id":wid,"pid":pid,"sid":w["managed_space"],
                               "generation":w["generation"],"application_generation":w["application_generation"]})
        witnesses.append({"id":wid,"pid":pid,"outcome":outcome})
    return {"outcome":"sampled","windows":witnesses}, candidates


def compare(before, observed, after):
    a, b = before["snapshot"], after["snapshot"]
    # Dispatch revisions include the snapshot requests themselves. Require
    # adjacent revisions: intervening notifications make the witness stale,
    # even if the counts and cached geometry happen to be identical.
    comparable = (bool(before["session"]) and before["session"] == after["session"]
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
    if "visibility" in observed:
        result["visibility"] = {"outcome":"unobservable"}
    if not comparable or not observed["cg_available"] or observed["cg_incomplete"]:
        return result
    internal = {(w["pid"], w["id"]): w for w in a["windows"]}
    if (len(internal) != len(a["windows"]) or len(observed["cg_windows"]) > 1024 or
            len(observed.get("ax_windows", [])) > 1024):
        return result
    visible = {}
    for cg in observed["cg_windows"]:
        if cg["layer"] != 0:
            continue
        key = cg["pid"], cg["id"]
        if key in visible or not frame_valid(cg["frame"]):
            result["candidates"].clear()
            return result
        visible[key] = cg
        model = internal.get(key)
        if model is None:
            result["candidates"].append({"kind": "visible_cg_not_registered",
                                         "pid": key[0], "id": key[1]})
        elif frame_valid(model.get("cached_frame")):
            delta = max(abs(x-y) for x, y in zip(model["cached_frame"], cg["frame"]))
            if math.isfinite(delta) and delta > 1.5:
                result["candidates"].append({"kind": "cg_cached_frame_difference",
                                             "pid": key[0], "id": key[1],
                                             "max_point_delta": delta})
    result["coverage"] = {"visible_normal": len(visible), "registered": len(internal),
                          "ax_outcome": observed.get("ax_outcome", "unobservable")}
    compare_ax(a, observed, internal, visible, result)
    if "visibility" in observed:
        try:
            summary, candidates = visibility_evidence(a, observed, b, visible)
        except (ValueError, KeyError, TypeError, OverflowError, AttributeError):
            summary, candidates = {"outcome":"invalid"}, []
        result["visibility"] = summary
        result["candidates"].extend(candidates)
    # These are witnesses, not violations: CG does not establish AX
    # eligibility or independent Space membership, nor feasible target.
    result["outcome"] = "candidates" if result["candidates"] else "no_candidates_in_scope"
    return result


@contextmanager
def private_directory(directory):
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
            yield directory, fd, _private_budget(fd)
        finally:
            os.close(lock)
    finally:
        os.close(fd)


def _private_budget(fd):
    entries = []
    with os.scandir(fd) as directory_entries:
        for i, entry in enumerate(directory_entries):
            if i >= MAX_FILES * 2:
                raise ValueError("capture directory scan limit reached")
            if entry.name.endswith(('.json', '.tmp', '.html')):
                info = entry.stat(follow_symlinks=False)
                if stat.S_ISREG(info.st_mode):
                    entries.append(info.st_size)
    budget = min(MAX_CAPTURE, MAX_TOTAL - sum(entries))
    if len(entries) >= MAX_FILES or budget <= 0:
        raise ValueError("capture retention cap reached; archive files explicitly")
    return budget


def private_write(directory, record):
    with private_directory(directory) as (directory, fd, budget):
        raw = bytearray()
        try:
            for fragment in json.JSONEncoder(indent=2, allow_nan=False).iterencode(record):
                # The default encoder escapes non-ASCII, so lengths here are bytes.
                if len(raw) + len(fragment) + 1 > budget:
                    raise ValueError("capture retention cap reached; archive files explicitly")
                raw.extend(fragment.encode("ascii"))
        except RecursionError as exc:
            raise ValueError("capture too deeply nested") from exc
        raw.extend(b"\n")
        name = f"capture-{uuid.uuid4().hex}.json"
        publish_private(fd, name, raw)
        return directory / name


def publish_private(fd, name, raw):
    require_name = re.fullmatch(r"(?:capture-[a-f0-9]{32}\.json|review-[a-f0-9]{32}\.html)", name)
    if not require_name or len(raw) > MAX_CAPTURE:
        raise ValueError("invalid private output")
    tmp = "." + name + ".tmp"
    handle = os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW,
                     0o600, dir_fd=fd)
    try:
        with os.fdopen(handle, "wb") as file:
            file.write(raw)
            file.flush()
            os.fsync(file.fileno())
            identity = os.fstat(file.fileno())
        os.link(tmp, name, src_dir_fd=fd, dst_dir_fd=fd, follow_symlinks=False)
        os.fsync(fd)
    finally:
        os.unlink(tmp, dir_fd=fd)
    return identity


def daemon_identity(binary):
    """Read-only census. A failed inventory is distinct from an empty one."""
    from qualify_runtime import process_executable
    result = subprocess.run(["/usr/bin/pgrep", "-x", "yabai"], timeout=2,
                            stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
    if result.returncode == 1:
        return "absent", None
    if result.returncode:
        return "unobservable", None
    pids = [int(row) for row in result.stdout.split()]
    if len(pids) != 1:
        return "ambiguous", None
    if process_executable(pids[0]) != Path(binary).resolve():
        return "different_executable", None
    return "present", pids[0]


def watchdog_probe(identity, status, clock=time.monotonic_ns):
    """Bracket one bounded status request without launching or repairing a daemon."""
    start = clock()
    state, reply = "unobservable", None
    try:
        state, pid = identity()
        if state == "present":
            response = status()
            if (identity() != (state, pid) or response.get("daemon_pid") != pid
                    or not isinstance(response.get("session"), str) or not response["session"]):
                state = "identity_changed"
            elif (type(response.get("incident")) is not int
                  or type(response.get("incident_complete")) is not bool):
                state = "invalid_status"
            else:
                state, reply = "responsive", response
    except subprocess.TimeoutExpired:
        state = "timeout"
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError):
        state = "unobservable"
    return {"schema": 1, "kind": "watchdog", "state": state,
            "elapsed_ns": clock()-start}, reply


def watch_cycle(status, observe, query, persist, state, full, allow_candidate):
    """Never combine evidence across restarts or clear the retained slot."""
    identity = (status["session"], status["incident"])
    if status["incident"] and status["incident_complete"] and identity != state.get("last_incident"):
        data = query("--incident")
        if (data["session"], data["id"]) != identity or not data["complete"]:
            raise ValueError("incident changed while exporting")
        persist({"schema": 1, "kind": "incident", "incident": data})
        state["last_incident"] = identity
    record = observe(not full)
    if any(record[name]["session"] != status["session"] for name in ("before", "after")):
        raise ValueError("session changed during observation")
    candidate = record["comparison"]["outcome"] == "candidates"
    if full or (candidate and allow_candidate):
        persist(record)
    return candidate and allow_candidate


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--binary", type=Path, required=True)
    p.add_argument("--observer", type=Path)
    p.add_argument("--visibility", action="store_true",
                   help="request extra read-only Space and transform evidence on full observer samples")
    p.add_argument("--directory", type=Path, required=True)
    modes = p.add_mutually_exclusive_group()
    modes.add_argument("--incident", action="store_true", help="export current retained incident only")
    modes.add_argument("--management", action="store_true", help="export management history and cached snapshot")
    modes.add_argument("--watch", action="store_true", help="foreground serial observer and incident exporter")
    p.add_argument("--interval", type=float, default=5.0)
    args = p.parse_args()
    if not 5 <= args.interval <= 60 or (args.watch and not args.observer):
        p.error("watch needs an observer and an interval of 5–60 seconds")
    if args.visibility and (not args.observer or args.incident or args.management):
        p.error("--visibility requires a full observer sample")
    binary = PinnedExecutable(args.binary)
    observer = (PinnedExecutable(args.observer)
                if args.observer and not args.incident and not args.management else None)

    def query(*tokens):
        return binary.run("-m", "diagnostics", *tokens)

    def observe(cg_only):
        before = query("--snapshot")
        try:
            flags = ("--visibility",) if args.visibility else ()
            if cg_only:
                flags = ("--cg-only",)
            observed = observer.run(*flags, timeout=6) if observer else None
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
        state = {}
        last_state = None
        # One in-flight observation. Bound retries even when probe time exceeds
        # the sampling interval. A failed watcher never changes daemon state.
        try:
            while True:
                started = time.monotonic()
                health, status = watchdog_probe(
                    lambda: daemon_identity(binary.path),
                    lambda: binary.run("-m", "diagnostics", "--status", timeout=2))
                if status is not None:
                    full = started - last_full >= 60
                    if full:
                        last_full = started
                    try:
                        saved = watch_cycle(
                            status, observe, query, persist, state,
                            full, started - last_candidate >= 60)
                        if saved:
                            last_candidate = started
                    except (OSError, KeyError, TypeError, ValueError, subprocess.SubprocessError) as exc:
                        health.update(state="capture_failed", error=type(exc).__name__)
                if health["state"] != last_state:
                    print(json.dumps(health), file=sys.stderr, flush=True)
                    last_state = health["state"]
                time.sleep(max(1, args.interval - (time.monotonic() - started)))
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
