"""O7 read-only reconstruction from exact internal checkpoints and verified deltas."""
import argparse
from copy import deepcopy
import hashlib
import json
import math
import os
import stat
import sys

from diagnostic_capture import MAX_CAPTURE
from diagnostic_console import checked, incident, require, snapshot, unsigned

MAX_RECORDS = 32
MAX_INPUT = 16 * 1024 * 1024
MAX_CHANGES = 128
SECTIONS = ("windows", "views", "nodes")
IDENTITY = ("pid", "application_generation", "id", "generation")


def encoded(data):
    return json.dumps(data, sort_keys=True, separators=(",", ":"), allow_nan=False).encode("ascii")


def unique(pairs):
    result = dict(pairs)
    require(len(pairs) == len(result), "duplicate JSON key")
    return result


def load(path):
    fd = os.open(path, os.O_RDONLY | os.O_NONBLOCK | os.O_NOFOLLOW)
    with os.fdopen(fd, "rb") as file:
        info = os.fstat(fd)
        require(stat.S_ISREG(info.st_mode) and info.st_uid == os.geteuid() and not info.st_mode & 0o077,
                "expected a private regular file")
        raw = file.read(MAX_CAPTURE + 1)
    require(len(raw) <= MAX_CAPTURE, "record exceeds byte limit")
    data = json.loads(raw.decode("utf-8"), object_pairs_hook=unique)
    require(len(encoded(data)) <= MAX_CAPTURE, "oversize record")
    return data


def schema(record):
    require(isinstance(record, dict) and type(record.get("schema")) is int and record["schema"] == 1,
            "incompatible history schema")


def identity(row):
    values = tuple(row.get(k) for k in IDENTITY)
    require(all(unsigned(v) and v > 0 for v in values) and values[0] < 2**31 and values[2] < 2**32,
            "missing window incarnation")
    return values


def checkpoint(record, session=None):
    checked(record, session)
    snap = snapshot(record["snapshot"])
    require(all(unsigned(snap.get(k)) for k in ("epoch","ns","structural_violations"))
            and snap["ns"] > 0, "invalid checkpoint metadata")
    ids = set()
    for row in snap["windows"]:
        wid = identity(row)[2]
        require(wid not in ids and unsigned(row.get("managed_space")), "ambiguous window")
        ids.add(wid)
        for key in ("cached_frame","last_live_requested","learned_minimum"):
            frame = row.get(key)
            if frame is not None:
                require(isinstance(frame, list) and len(frame) == (2 if key == "learned_minimum" else 4)
                        and all(type(v) in (float,int) and math.isfinite(v) for v in frame), "invalid geometry")
    spaces = set()
    for view in snap["views"]:
        sid = view.get("sid")
        require(unsigned(sid) and sid and sid not in spaces and type(view.get("root")) is int,
                "ambiguous view")
        spaces.add(sid)
    for node in snap["nodes"]:
        require(unsigned(node.get("sid")) and all(type(node.get(k)) is int for k in
                ("parent","left","right","zoom","count")) and isinstance(node.get("windows"),list)
                and len(node["windows"]) <= 32 and all(unsigned(w) and w for w in node["windows"]),
                "invalid node")
    result = {"schema":1,"session":record["session"],"snapshot":snap}
    require(len(encoded(result)) <= MAX_CAPTURE, "oversize checkpoint")
    return result


def incident_context(report):
    history = incident(report)
    first, last = report.get("pre_lost"), report.get("post_lost")
    require(unsigned(first) and unsigned(last) and report["pre"], "missing incident coverage")
    mark = report["pre"][-1]
    snap = report["snapshot"]
    require(mark["seq"] == report["id"] and mark["kind"] == 4 and mark["name"] == "mark"
            and mark.get("revision") == snap["revision"] and unsigned(mark.get("ns"))
            and mark["ns"] >= snap["ns"]
            and ("sequence" not in snap or snap["sequence"] + 1 == mark["seq"]), "wrong incident anchor")
    previous_ns = previous_revision = 0
    for seq, row in enumerate(history, first + 1):
        require(row["seq"] == seq and unsigned(row.get("revision")) and unsigned(row.get("ns"))
                and previous_revision <= row["revision"] and previous_ns <= row["ns"],
                "incident event discontinuity")
        previous_ns, previous_revision = row["ns"], row["revision"]
    # Neighboring events are temporal context. They do not establish cause.
    offset = len(report["pre"]) - 1
    return {"id":report["id"], "complete":report["complete"], "pre_lost":first, "post_lost":last,
            "post_profile_changed":report.get("post_profile_changed"),
            "post_recording_interrupted":report.get("post_recording_interrupted"),
            "nearby":[{k:row[k] for k in ("seq","ns","revision","kind","name")}
                      for row in history[max(0,offset-4):offset+5]], "cause":"unobservable"}


def checkpoints(record):
    """Extract full observations only. Management and general rings have different cursors."""
    schema(record)
    kind = record.get("kind")
    if kind == "incident" or (kind is None and "pre" in record):
        report = record["incident"] if kind else record
        point = checkpoint(report)
        incident_context(report)
        return [point]
    if kind == "observation":
        before = checkpoint(record["before"])
        return [before, checkpoint(record["after"], before["session"])]
    if kind == "management":
        point = checkpoint(record["snapshot"])
        checked(record["management_history"], point["session"])
        return [point]
    require(kind is None and "snapshot" in record and "events" not in record,
            "evidence does not contain a checkpoint")
    return [checkpoint(record)]


def tree_index(snap):
    """Resolve snapshot-local node references to (Space, path) without following cycles."""
    if snap["truncated"]:
        return None, "partial"
    nodes = snap["nodes"]
    paths, members = {}, {}
    stack = [(v["root"], -1, v["sid"], "") for v in snap["views"] if v["root"] != -1]
    while stack:
        index, parent, sid, path = stack.pop()
        if not 0 <= index < len(nodes) or index in paths or len(path) >= 64:
            return None, "invalid_node_reference"
        paths[index] = (sid,path)
        node = nodes[index]
        left, right = node["left"], node["right"]
        if (node["sid"] != sid or node["parent"] != parent or (left == -1) != (right == -1)
                or node["count"] != len(node["windows"]) or (left != -1 and node["count"])):
            return None, "malformed_tree"
        if left != -1:
            stack.extend([(left,index,sid,path+"L"), (right,index,sid,path+"R")])
        for wid in node["windows"]:
            if wid in members:
                return None, "duplicate_leaf_membership"
            members[wid] = sid
    if len(paths) != len(nodes):
        return None, "orphan_node"
    expected = {w["id"]:w["managed_space"] for w in snap["windows"] if w["managed_space"]}
    if members != expected:
        return None, "tree_map_disagreement"
    indexed = {}
    for index, node in enumerate(nodes):
        zoom = node["zoom"]
        if zoom != -1 and (zoom not in paths or paths[zoom][0] != node["sid"]):
            return None, "invalid_zoom"
        indexed[paths[index]] = {**node, **{k:paths.get(node[k]) for k in ("left","right","parent","zoom")}}
    return indexed, None


def continuity(before, after):
    require(before["session"] == after["session"], "different daemon sessions")
    a, b = before["snapshot"], after["snapshot"]
    require(b["revision"] > a["revision"], "duplicate or regressing revision")
    require(b["epoch"] >= a["epoch"] and b["ns"] >= a["ns"], "regressing time or epoch")
    reasons = []
    if "sequence" not in a or "sequence" not in b:
        reasons.append("missing_watermark")
    else:
        require(b["sequence"] >= a["sequence"], "regressing sequence")
    if b["revision"] != a["revision"] + 1:
        reasons.append("revision_gap")
    if b["epoch"] != a["epoch"]:
        reasons.append("topology_change")
    if a["truncated"] or b["truncated"]:
        reasons.append("partial")
    return reasons


def digest(point):
    return hashlib.sha256(encoded(point)).hexdigest()


def delta(before, after):
    """Encode only observed changes. Replace dependent tree sections as whole arrays."""
    a, b = checkpoint(before), checkpoint(after)
    require(not continuity(a,b), "delta requires adjacent complete checkpoints")
    for point in (a,b):
        require(tree_index(point["snapshot"])[1] is None, "invalid tree for delta")
    old, new = a["snapshot"], b["snapshot"]
    change = {"schema":1, "kind":"snapshot_delta", "session":a["session"],
              "base_sha256":digest(a), "target_sha256":digest(b),
              "metadata":{k:v for k,v in new.items() if k not in SECTIONS},
              "replace":{k:new[k] for k in SECTIONS if encoded(old[k]) != encoded(new[k])}}
    require(len(encoded(change)) <= MAX_CAPTURE, "oversize delta")
    return deepcopy(change)


def apply_delta(base, change):
    a = checkpoint(base)
    checked(change, a["session"])
    require(change.get("kind") == "snapshot_delta" and change.get("base_sha256") == digest(a),
            "wrong delta base")
    require(isinstance(change.get("metadata"), dict) and not set(change["metadata"]).intersection(SECTIONS)
            and isinstance(change.get("replace"), dict) and set(change["replace"]).issubset(SECTIONS),
            "invalid delta sections")
    body = {k:change["replace"].get(k, a["snapshot"][k]) for k in SECTIONS}
    b = checkpoint({"schema":1,"session":a["session"],"snapshot":{**body, **change["metadata"]}})
    require(encoded(delta(a,b)) == encoded(change), "delta content or digest mismatch")
    return deepcopy(b)


def compare(before, after):
    a, b = checkpoint(before), checkpoint(after)
    reasons = continuity(a,b)
    start, end = a["snapshot"], b["snapshot"]
    result = {"schema":1, "session":a["session"], "before":start["revision"], "after":end["revision"],
              "gaps":reasons, "causality":"unobservable"}
    old_tree, old_error = tree_index(start)
    new_tree, new_error = tree_index(end)
    if old_error or new_error or "topology_change" in reasons:
        return dict(result, outcome="unobservable", tree_errors=[old_error,new_error])
    old = {identity(w):w for w in start["windows"]}
    new = {identity(w):w for w in end["windows"]}
    changes = []
    for key in sorted(old.keys() | new.keys()):
        if key not in old:
            state = "only_after"
        elif key not in new:
            state = "only_before"
        elif encoded(old[key]) != encoded(new[key]):
            state = "row_changed"
        else:
            continue
        entry = dict(zip(IDENTITY,key), state=state)
        if state == "row_changed":
            for field in ("managed_space", "cached_frame", "float_origin", "eligible"):
                if old[key].get(field) != new[key].get(field):
                    entry[field] = [old[key].get(field),new[key].get(field)]
        changes.append(entry)
    def views_by_space(snap):
        return {row["sid"]:dict(row, root=row["root"] >= 0) for row in snap["views"]}
    old_views, new_views = views_by_space(start), views_by_space(end)
    changed_views = sorted(key for key in old_views.keys() | new_views.keys()
                           if encoded(old_views.get(key)) != encoded(new_views.get(key)))
    changed_paths = sorted(key for key in old_tree.keys() | new_tree.keys()
                           if encoded(old_tree.get(key)) != encoded(new_tree.get(key)))
    return dict(result, outcome="endpoint_comparison", changes=changes[:MAX_CHANGES],
                changed_nodes=changed_paths[:MAX_CHANGES], changed_views=changed_views[:MAX_CHANGES],
                clipped=max(len(changes),len(changed_paths),len(changed_views)) > MAX_CHANGES,
                focused=[start.get("focused"),end.get("focused")],
                active_space=[start.get("active_space"),end.get("active_space")])


def reconstruct(records, revision=None):
    """Select an exact checkpoint. Validate the entire chain even after a match."""
    require(revision is None or unsigned(revision), "invalid revision")
    total = count = watermark = 0
    selected = previous = first = None
    gaps, contexts, retained = [], [], []
    for count, record in enumerate(records, 1):
        require(count <= MAX_RECORDS, "too many records")
        schema(record)
        size = len(encoded(record))
        total += size
        require(size <= MAX_CAPTURE and total <= MAX_INPUT, "history byte limit")
        if record.get("kind") == "snapshot_delta":
            require(previous, "missing delta base")
            points = [apply_delta(previous, record)]
        else:
            points = checkpoints(record)
            if record.get("kind") == "incident" or "pre" in record:
                contexts.append(incident_context(record.get("incident", record)))
        for point in points:
            snap = point["snapshot"]
            current = snap["revision"]
            if "sequence" in snap:
                require(snap["sequence"] >= watermark, "regressing history watermark")
                watermark = snap["sequence"]
            if previous:
                reasons = continuity(previous, point)
                if reasons:
                    gaps.append({"from":retained[-1], "to":current, "reasons":reasons})
            retained.append(current)
            _, issue = tree_index(snap)
            if first is None and (snap["structural_violations"] or issue not in (None,"partial")):
                first = {"revision":current, "reported_violations":snap["structural_violations"],
                         "independent_tree_check":issue}
            if revision is None or revision == current:
                selected = point
            previous = point
    require(count > 0, "no records")
    outcome = "unobservable" if selected is None else "partial" if selected["snapshot"]["truncated"] else "retained"
    return {"schema":1, "session":previous["session"], "outcome":outcome,
            "revision":revision if revision is not None else retained[-1], "retained":retained,
            "checkpoint":deepcopy(selected), "gaps":gaps, "incident_context":contexts,
            "watermark":selected["snapshot"].get("sequence") if selected else None,
            "first_observed_structural_issue":first}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("files", nargs="+", help="ordered, owner-only JSON files")
    parser.add_argument("--revision", type=int, help="exact revision, default latest retained")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--compare", type=int, metavar="EARLIER", help="compare earlier revision to selected one")
    mode.add_argument("--delta", type=int, metavar="BASE", help="emit an adjacent checkpoint delta")
    args = parser.parse_args(argv)
    try:
        require(len(args.files) <= MAX_RECORDS, "too many input files")
        def read():
            total = 0
            for path in args.files:
                data = load(path)
                total += len(encoded(data))
                require(total <= MAX_INPUT, "history byte limit")
                yield data

        records = list(read())
        result = reconstruct(records, args.revision)
        selected = result["checkpoint"]
        start = args.compare if args.compare is not None else args.delta
        if start is not None and selected:
            before = reconstruct(records, start)
            if before["checkpoint"] is None:
                result = before
            elif args.delta is not None:
                result = delta(before["checkpoint"], selected)
            else:
                result = compare(before["checkpoint"], selected)
        print(encoded(result).decode("ascii"))
        return 1 if result.get("outcome") in ("partial","unobservable") else 0
    except (OSError, KeyError, TypeError, ValueError, RecursionError, OverflowError) as exc:
        print(f"History refused ({type(exc).__name__}). Check input schema, identity, order and limits.",
              file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
