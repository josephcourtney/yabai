"""O05 offline analysis of isolated notification trials. See docs/o05-coverage.md."""
import argparse
import json
import stat
import sys
from pathlib import Path

MAX_BYTES = 4 << 20
MAX_WINDOWS = 4096
MAX_TIME = (1 << 63) - 1


def require(condition):
    if not condition:
        raise ValueError("invalid notification evidence")


def integer(value, low=1, high=MAX_TIME):
    require(type(value) is int and low <= value <= high)
    return value


def fields(value, keys):
    require(type(value) is dict and value.keys() == set(keys.split()))


def identities(values):
    require(type(values) is list and 0 < len(values) <= MAX_WINDOWS)
    ids = {integer(v, 1, 0xffffffff) for v in values}
    require(len(ids) == len(values))
    return ids


def phase(row, expected, previous_end):
    fields(row, "connection request error start_ns deadline_ns through_ns complete stimuli callbacks")
    integer(row["connection"])
    request = identities(row["request"])
    error = integer(row["error"], -(1 << 31), (1 << 31) - 1)
    start = integer(row["start_ns"], previous_end + 1)
    deadline = integer(row["deadline_ns"], start + 1)
    through = integer(row["through_ns"], start)
    require(type(row["complete"]) is bool)
    complete = row["complete"] and through >= deadline
    stimuli = {}
    callbacks = set()
    unexpected = late = duplicate = 0
    for key in ("stimuli", "callbacks"):
        rows = row[key]
        require(type(rows) is list and len(rows) <= 2 * MAX_WINDOWS + 1)
        last = start
        for pair in rows:
            require(type(pair) is list and len(pair) == 2)
            wid = integer(pair[0], 1, 0xffffffff)
            at = integer(pair[1], last, through)
            last = at
            if key == "stimuli":
                require(wid in expected and wid not in stimuli and at < deadline)
                stimuli[wid] = at
            elif wid not in stimuli or at <= stimuli[wid]:
                unexpected += 1
            elif at > deadline:
                late += 1
            elif wid in callbacks:
                duplicate += 1
            else:
                callbacks.add(wid)

    witnessed = request & stimuli.keys()
    missed = witnessed - callbacks
    clean = complete and not (unexpected or duplicate or late) and stimuli.keys() == expected
    return {
        "requested": len(request), "error": error, "request_accepted": error == 0,
        "accepted_identity_count": None, "witnessed": len(witnessed),
        "delivered": len(request & callbacks), "unwitnessed": len(request - witnessed),
        "missed_by_deadline": len(missed) if complete else None,
        "first_missing_request_index": next((i for i, wid in enumerate(row["request"])
                                             if wid in missed), None) if complete else None,
        "outside_request": len(callbacks - request), "unexpected": unexpected,
        "late": late, "duplicate": duplicate, "complete": complete,
        "missing_stimuli": len(expected - stimuli.keys()),
        "full_delivery": clean and not missed and not error,
    }, callbacks


def analyze(data):
    fields(data, "schema source event registration_error control phases")
    require(integer(data["schema"]) == 1 and data["source"] in ("synthetic", "observed"))
    event = integer(data["event"])
    require(event in (808, 804))
    registration = integer(data["registration_error"], -(1 << 31), (1 << 31) - 1)
    control = integer(data["control"], 1, 0xffffffff)
    phases = data["phases"]
    require(type(phases) is list and len(phases) in (1, 2))
    require(event == 808 or len(phases) == 1)
    requested = []
    for row in phases:
        require(type(row) is dict)
        ids = identities(row.get("request"))
        require(control not in ids)
        requested.append(ids)

    summaries = []
    mode = "unresolved" if len(phases) == 2 else "untested"
    expected = {control}
    previous_end = 0
    for row, ids in zip(phases, requested):
        expected |= ids
        require(len(expected) <= MAX_WINDOWS + 1)
        summary, callbacks = phase(row, expected, previous_end)
        previous_end = row["through_ns"]
        require(row["connection"] == phases[0]["connection"])
        summary["control_delivered"] = control in callbacks
        summary["full_delivery"] &= not registration and control not in callbacks
        summaries.append(summary)

    if len(phases) == 2:
        first, second = requested
        removed = first - second
        require(removed and first & second and second - first)
        retained = removed & callbacks
        summaries[-1].update(removed=len(removed), removed_delivered=len(retained))
        if all(row["full_delivery"] for row in summaries):
            if retained == removed:
                mode = "extension-consistent"
            elif not retained:
                mode = "replacement-consistent"
    return {"schema": 1, "source": data["source"], "event": event,
            "registration_error": registration, "phases": summaries, "pattern": mode}


def unique_object(pairs):
    result = dict(pairs)
    require(len(result) == len(pairs))
    return result


def read_trial(path):
    require(stat.S_ISREG(path.stat().st_mode))
    with path.open("rb") as stream:
        raw = stream.read(MAX_BYTES + 1)
    require(len(raw) <= MAX_BYTES)
    return analyze(json.loads(raw.decode("utf-8"), object_pairs_hook=unique_object))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trial", type=Path)
    try:
        print(json.dumps(read_trial(parser.parse_args().trial), sort_keys=True))
    except (ValueError, OSError, RecursionError):
        sys.exit("invalid or unreadable O05 trial")
