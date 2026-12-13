"""O8 deterministic offline replay of retained diagnostic evidence. No live targets."""
import argparse
from copy import deepcopy
import math
import sys

import diagnostic_capture as capture
import diagnostic_history as history
import diagnostic_stream as stream
from diagnostic_console import require, rows, stats, unsigned

EVENT_FAULTS = ("drop-event", "duplicate-event", "swap-events", "regress-clock")
OBS_FAULTS = ("observer-timeout", "cg-partial", "ax-denied", "late-read", "reused-window")
ASSUMPTIONS = {
    "observation": "Recorded samples only. Candidate evidence cannot establish eligibility or settlement.",
    "incident": "Incident sequence is the delivery order. Timing rows cannot supply missing state or OS effects.",
}


class RecordedObserver:
    """An observation is consumed between its own immutable bracketing checkpoints."""
    def __init__(self, record):
        self.record = record
        self.before, self.after = history.checkpoints(record)
        history.continuity(self.before, self.after)

    def run(self, fault):
        require(fault is None or fault in OBS_FAULTS, "wrong observation fault")
        after = deepcopy(self.after)
        observed = deepcopy(self.record.get("observation"))
        if observed is None or fault == "observer-timeout":
            return {"outcome":"unobservable", "reason":"observation_missing"}
        history.schema(observed)
        require(unsigned(observed.get("start_ns")) and unsigned(observed.get("end_ns"))
                and 0 < observed["start_ns"] <= observed["end_ns"], "invalid observer interval")
        for key in ("cg_available","cg_incomplete"):
            require(type(observed.get(key)) is bool, "missing CG coverage")
        for key in ("ax_trusted","ax_id_available"):
            require(key not in observed or type(observed[key]) is bool, "invalid AX capability")
        require(observed.get("ax_outcome", "unobservable") in
                ("unobservable","complete","partial","skipped","deadline","untrusted","unsupported"),
                "unknown AX outcome")
        for source in ("cg_windows","ax_windows"):
            if source == "ax_windows" and source not in observed:
                continue
            for row in rows(observed, source, 1024):
                require(unsigned(row.get("id")) and row["id"] and unsigned(row.get("pid")) and row["pid"],
                        "invalid observed identity")
                if source == "cg_windows":
                    require(type(row.get("layer")) is int, "invalid CG layer")
                else:
                    require(unsigned(row.get("start_ns")) and unsigned(row.get("end_ns")), "invalid AX time")
        if fault == "cg-partial":
            observed["cg_incomplete"] = True
        elif fault == "ax-denied":
            require(observed.get("ax_trusted") and observed.get("ax_id_available")
                    and observed.get("ax_windows"), "no positive AX read to deny")
            observed.update(ax_trusted=False, ax_windows=[], ax_outcome="untrusted")
        elif fault == "late-read":
            observed["end_ns"] = after["snapshot"]["ns"] + 1
        elif fault == "reused-window":
            windows = after["snapshot"]["windows"]
            require(windows and windows[0]["generation"] < 2**64-1, "no generation to replace")
            windows[0]["generation"] += 1
        for point in (self.before, after):
            _, issue = history.tree_index(point["snapshot"])
            if issue:
                return {"outcome":"unobservable","reason":issue}
        # Run the same passive predicates as the external observer. Never read
        # the original comparison field as a decision or expected outcome.
        comparison = capture.compare(self.before, observed, after)
        result = {k:comparison[k] for k in ("comparable","outcome","membership","eligibility",
                  "geometry_convergence","coverage","candidates","visibility") if k in comparison}
        result["geometry"] = [{k:item[k] for k in ("sid","result","reason","feasibility") if k in item}
                              for item in comparison.get("raw_geometry", [])]
        if not comparison["comparable"]:
            result["reason"] = "incompatible_bracket"
        elif not observed["cg_available"] or observed["cg_incomplete"]:
            result["reason"] = "incomplete_cg"
        return result


class RecordedEvents:
    """Bounded fake O5 page source, with a clock driven by retained events."""
    def __init__(self, report):
        self.report = report
        self.context = history.incident_context(report)
        self.first = report["pre_lost"] + 1
        self.items = report["pre"] + report["post"]
        self.last = self.items[-1]["seq"]
        self.session = report["session"]
        self.fault = None
        self.injected = False

    def status(self):
        return {"schema":1,"session":self.session,"sequence":self.last}

    def query(self, operation, cursor):
        require(operation == "--history", "only retained history can be delivered")
        offset = int(cursor) + 1 - self.first
        require(0 <= offset < len(self.items), "out of range cursor")
        batch = self.items[offset:offset+stream.PAGE]
        if offset == 0:
            if self.fault == "drop-event":
                batch.pop(0)
            elif self.fault == "duplicate-event":
                batch[1] = batch[0]
            elif self.fault == "swap-events":
                batch[0], batch[1] = batch[1], batch[0]
            elif self.fault == "regress-clock":
                batch[1] = dict(batch[1], ns=batch[0]["ns"] - 1)
            self.injected = self.fault is not None
        # The synthetic ring covers the retained interval only. Its floor is
        # not evidence for the daemon recorder's actual overwrite counter.
        return dict(self.status(), first=self.first, overwritten=self.first-1, gap=False, events=batch)

    def run(self, fault):
        require(fault is None or fault in EVENT_FAULTS, "wrong event fault")
        if fault in ("duplicate-event", "swap-events", "regress-clock"):
            require(len(self.items) >= 2, "need two retained events")
        if fault == "regress-clock":
            require(self.items[0]["ns"] > 0, "cannot regress zero clock")
        self.fault = fault
        feed = stream.Feed(self)
        cursor = self.first - 1
        delivered = []
        try:
            for _ in range(math.ceil(len(self.items) / stream.PAGE)):
                (kind, session, through, data, gap), = feed.sample([(self.session, cursor, ())])
                require(kind == "events" and session == self.session and through > cursor and not gap,
                        "unavailable event span")
                delivered.extend(data["events"])
                cursor = through
            require(cursor == self.last, "short replay")
            cut = len(self.report["pre"])
            history.incident_context(dict(self.report, pre=delivered[:cut], post=delivered[cut:]))
        except ValueError:
            if not self.injected:
                raise
            return {"outcome":"unobservable","reason":"event_discontinuity"}
        require(not fault, "fault escaped detection")
        return {"outcome":"retained_events", "order":[row["seq"] for row in delivered],
                "elapsed_ns":delivered[-1]["ns"] - delivered[0]["ns"],
                "retained_stats":stats(delivered), "complete":self.context["complete"],
                "pre_lost":self.context["pre_lost"], "post_lost":self.context["post_lost"],
                "post_profile_changed":self.context["post_profile_changed"],
                "post_recording_interrupted":self.context["post_recording_interrupted"],
                "state_after_mark":"unobservable", "cause":"unobservable"}


def replay(record, fault=None):
    history.schema(record)
    require(len(history.encoded(record)) <= capture.MAX_CAPTURE, "oversize input")
    if record.get("kind") == "replay_fixture":
        require(record.get("sha256") == history.digest(record["record"]), "fixture digest mismatch")
        record = record["record"]
        history.schema(record)
    kind = record.get("kind")
    require(kind in ASSUMPTIONS, "unsupported capture")
    if fault is not None:
        # A malformed or already missing control cannot prove injection.
        baseline = replay(record)["decision"]
        require(baseline["outcome"] != "unobservable", "no usable baseline")
    if kind == "incident":
        history.checkpoints(record)
        decision = RecordedEvents(record["incident"]).run(fault)
    else:
        decision = RecordedObserver(record).run(fault)
    return {"schema":1,"kind":kind,"fault":fault,"assumptions":ASSUMPTIONS[kind],"decision":decision}


def numbers(data, keys):
    """Allow only scalar measurements and short numeric vectors in reduced input."""
    selected = {}
    for key in keys:
        if key not in data:
            continue
        value = data[key]
        parts = value if isinstance(value, list) else [value]
        require(len(parts) <= 32 and all(x is None or type(x) in (bool,int,float) for x in parts),
                "invalid numeric evidence")
        selected[key] = value
    return selected


def reduced_visibility(probe):
    require(isinstance(probe, dict) and probe.get("outcome") in
            ("complete", "partial", "unobservable", "deadline", "unsupported"),
            "unknown visibility outcome")
    result = numbers(probe, ("start_ns", "end_ns"))
    result["outcome"] = probe["outcome"]

    def ids(values, limit):
        require(isinstance(values, list) and len(values) <= limit and
                all(type(x) is int and 0 < x < 2**63 for x in values),
                "invalid visibility Space list")
        return values

    result["visible"] = ids(probe.get("visible"), 32)
    result["user_spaces"] = ids(probe.get("user_spaces"), 512)
    result["windows"] = [dict(numbers(row, ("id","pid","bounds","screen")),
                              spaces=ids(row.get("spaces"), 512))
                         for row in rows(probe, "windows", 64)]
    return result


def reduced_snapshot(snap, visibility=False):
    body = numbers(snap, ("revision","sequence","epoch","ns","gesture","mission_control",
                          "truncated","structural_violations"))
    body["windows"] = [numbers(w, (*history.IDENTITY,"managed_space","cached_frame","learned_minimum"))
                       for w in snap["windows"]]
    if visibility:
        body.update(numbers(snap, ("active_space",)))
        for source, window in zip(snap["windows"], body["windows"]):
            window.update(numbers(source, ("flags", "eligible")))
            if "layout_effect" in source:
                require(isinstance(source["layout_effect"], dict), "invalid effect")
                window["layout_effect"] = numbers(source["layout_effect"], ("state",))
    body["nodes"] = [numbers(n, ("sid","parent","left","right","zoom","count","raw_area","windows"))
                     for n in snap["nodes"]]
    body["views"] = [numbers(v, ("sid","layout","root","flags")) for v in snap["views"]]
    return body


def extract(record, directory):
    """Persist only if reduction gives the same decision on this implementation."""
    baseline = replay(record)
    kind = baseline["kind"]
    require(record.get("kind") == kind, "extract from original evidence only")
    reduced = {"schema":1,"kind":kind}
    if kind == "observation":
        observed = record.get("observation")
        visibility = observed is not None and "visibility" in observed
        for key in ("before","after"):
            reduced[key] = {"schema":1,"session":"fixture",
                            "snapshot":reduced_snapshot(record[key]["snapshot"], visibility)}
        reduced["observation"] = None
        if observed is not None:
            sample = numbers(observed, ("schema","start_ns","end_ns","cg_available","cg_incomplete",
                                        "ax_trusted","ax_id_available"))
            if visibility:
                sample.update(numbers(observed, ("cg_end_ns",)))
                sample["visibility"] = reduced_visibility(observed["visibility"])
            if "ax_outcome" in observed:
                sample["ax_outcome"] = observed["ax_outcome"]
            for source in ("cg_windows","ax_windows"):
                if source in observed:
                    sample[source] = [numbers(w, ("pid","id","layer","frame","start_ns","end_ns"))
                                      for w in observed[source]]
            reduced["observation"] = sample
    else:
        report = record["incident"]
        compact = numbers(report, ("schema","id","complete","pre_lost","post_lost",
                                   "post_profile_changed","post_recording_interrupted"))
        compact.update(session="fixture", snapshot=reduced_snapshot(report["snapshot"]))
        for section in ("pre","post"):
            compact[section] = [dict(numbers(row, ("seq","ns","revision","kind","code","wall_ns",
                                                    "wait_ns","cpu_ns","queue_depth","result")),
                                     name="mark" if row["kind"] == 4 else "retained")
                                for row in report[section]]
        reduced["incident"] = compact
    require(history.encoded(replay(reduced)) == history.encoded(baseline),
            "reduction changes replay decision")
    fixture = {"schema":1, "kind":"replay_fixture", "record":reduced,
               "sha256":history.digest(reduced), "assumptions":ASSUMPTIONS[kind]}
    return capture.private_write(directory, fixture)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("file")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--fault", choices=EVENT_FAULTS+OBS_FAULTS)
    mode.add_argument("--extract", metavar="PRIVATE_DIRECTORY")
    args = parser.parse_args(argv)
    try:
        record = history.load(args.file)
        if args.extract:
            print(extract(record, args.extract).name)
            return 0
        result = replay(record,args.fault)
        print(history.encoded(result).decode("ascii"))
        return 1 if result["decision"]["outcome"] == "unobservable" else 0
    except (ValueError, KeyError, TypeError, OSError, RecursionError, OverflowError) as exc:
        print(f"Replay refused ({type(exc).__name__}). Check capture, fault and limits.", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
