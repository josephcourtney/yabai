"""Attach to one existing yabai for finite inspection or the optional Textual console."""
import argparse
from dataclasses import dataclass, replace
import json
import math
import os
from pathlib import Path
import socket
import stat
import subprocess
import sys
import threading
import time

import diagnostic_capture as capture

VIEWS = ("overview", "topology", "windows", "bsp", "timeline", "incidents", "performance")
PROFILES = ("off", "minimal", "standard", "trace")
EVENT_CAP = 4096
MAX_LINES = 256
MAX_FILTER = 80
MAX_LINE = 1024
ERRORS = (ValueError, KeyError, TypeError, OSError, subprocess.SubprocessError, RecursionError, OverflowError)


def require(condition, message):
    if not condition:
        raise ValueError(message)


def unsigned(n):
    return type(n) is int and 0 <= n < 2**64


def checked(obj, session=None):
    require(isinstance(obj, dict) and type(obj.get("schema")) is int and obj["schema"] == 1,
            "incompatible schema")
    token = obj.get("session")
    require(isinstance(token, str) and 0 < len(token) <= 128 and token.isascii()
            and token.isprintable(), "invalid session")
    require(session is None or session == token, "daemon session changed")
    return obj


def rows(obj, key, limit):
    data = obj[key]
    require(isinstance(data, list) and len(data) <= limit
            and all(isinstance(row, dict) for row in data), "invalid or oversized rows")
    return data


def snapshot(data):
    require(isinstance(data, dict) and unsigned(data.get("revision"))
            and type(data.get("truncated")) is bool, "invalid snapshot")
    require(all(unsigned(data[k]) for k in ("sequence","epoch","ns","focused","active_space",
                "structural_violations") if k in data), "invalid snapshot metadata")
    for key, cap in (("views", 128), ("windows", 1024), ("nodes", 512)):
        rows(data, key, cap)
    return data


def events(data, key="events", limit=EVENT_CAP, after=0):
    result = rows(data, key, limit)
    for row in result:
        seq = row.get("seq")
        require(unsigned(seq) and seq > after and unsigned(row.get("kind"))
                and isinstance(row.get("name"), str) and len(row["name"]) <= 128
                and len(dump(row)) <= 2048, "invalid timeline")
        after = seq
    return tuple(result)


def incident(data, session=None):
    checked(data, session)
    require(unsigned(data.get("id")) and data["id"] > 0 and type(data.get("complete")) is bool,
            "invalid incident")
    if "post_profile_changed" in data or "post_recording_interrupted" in data:
        require(type(data.get("post_profile_changed")) is bool
                and type(data.get("post_recording_interrupted")) is bool
                and (not data["post_recording_interrupted"] or data["post_profile_changed"]),
                "invalid incident recording coverage")
    snapshot(data["snapshot"])
    before = events(data, "pre", 512)
    after = events(data, "post", 256, data["id"])
    require(not before or before[-1]["seq"] <= data["id"], "invalid incident boundary")
    return before + after


def dump(obj):
    return json.dumps(obj, ensure_ascii=True, allow_nan=False, separators=(",", ":"))


@dataclass(frozen=True)
class Sample:
    status: dict
    snapshot: dict | None = None
    events: tuple = ()
    incident: dict | None = None
    source: str = "finite"
    received: float = 0
    gaps: int = 0
    evicted: int = 0
    selection: dict | None = None
    comparison: dict | None = None


class Retained:
    """Keep bounded source records. O7 owns validation, navigation and comparison."""
    def __init__(self, paths):
        # O7 imports the shared console validators. Load it only for offline history.
        import diagnostic_history as history
        require(0 < len(paths) <= history.MAX_RECORDS, "history file limit")
        self.records = []
        total = 0
        for path in paths:
            record = history.load(path)
            total += len(history.encoded(record))
            require(total <= history.MAX_INPUT, "history byte limit")
            self.records.append(record)

    def select(self, revision=None, compare=None):
        import diagnostic_history as history
        result = history.reconstruct(self.records, revision)
        selected = result.pop("checkpoint")
        revision = result["revision"]
        diff = None
        if compare is not None:
            require(unsigned(compare) and compare < revision, "expected an earlier revision")
            base = history.reconstruct(self.records, compare)["checkpoint"]
            if selected and base:
                diff = history.compare(base, selected)
            else:
                diff = {"before":compare, "after":revision, "outcome":"unobservable",
                        "gaps":["missing_endpoint"]}
        status = {"session":result["session"], "revision":revision, "sequence":result["watermark"]}
        report = None
        for record in self.records:
            if record.get("kind") == "incident" or (record.get("kind") is None and "pre" in record):
                candidate = record["incident"] if record.get("kind") == "incident" else record
                if candidate["snapshot"]["revision"] == revision:
                    report = candidate
                    status.update(incident=report["id"], incident_complete=report["complete"])
                    break
        return Sample(status, selected["snapshot"] if selected else None,
                      incident(report) if report else (), report, "history",
                      selection=result, comparison=diff)


def history_lines(sample, view):
    result = sample.selection
    lines = [f'Revision {result["revision"]}   {result["outcome"].upper()}   '
             f'watermark {dump(result["watermark"])}',
             'Retained revisions   ' + ' '.join(map(str, result["retained"]))]
    if not sample.snapshot:
        lines.append("No exact checkpoint. No state inferred.")
    if result["watermark"] is None:
        lines.append("Event watermark unobservable.")
    for gap in result["gaps"]:
        lines.append(f'GAP {gap["from"]} to {gap["to"]}   ' + ", ".join(gap["reasons"]))
    if result["first_observed_structural_issue"]:
        lines.append("First observed structural issue   " + dump(result["first_observed_structural_issue"]))
    if sample.incident:
        report = sample.incident
        if not report["complete"] or report["pre_lost"] or report["post_lost"]:
            lines.append(f'PARTIAL event coverage   complete {dump(report["complete"])}   '
                         f'pre lost {report["pre_lost"]}   post lost {report["post_lost"]}')
    elif view in ("timeline", "incidents", "performance"):
        lines.append("No event evidence at this revision. Activity unobservable.")
    diff = sample.comparison
    if diff:
        lines.append(f'Compare {diff["before"]} to {diff["after"]}   {diff["outcome"].upper()}   '
                     'Causality unobservable.')
        if diff["gaps"]:
            lines.append("Endpoint limitations   " + ", ".join(diff["gaps"]))
        if diff.get("tree_errors"):
            lines.append("Endpoint tree checks   " + dump(diff["tree_errors"]))
        if diff.get("clipped"):
            lines.append("PARTIAL comparison   O7 change lists clipped.")
    return lines


def comparison_rows(diff):
    if diff["outcome"] != "endpoint_comparison":
        return []
    return ([{"focused":diff["focused"]}, {"active_space":diff["active_space"]}]
            + [{"window":row} for row in diff["changes"]]
            + [{"changed_view":sid} for sid in diff["changed_views"]]
            + [{"changed_node":path} for path in diff["changed_nodes"]])


def offline(path):
    fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
    with os.fdopen(fd, "rb") as handle:
        info = os.fstat(fd)
        require(stat.S_ISREG(info.st_mode) and info.st_uid == os.geteuid()
                and not info.st_mode & 0o077, "expected private regular file")
        raw = handle.read(capture.MAX_CAPTURE + 1)
    require(len(raw) <= capture.MAX_CAPTURE, "incident too large")
    data = json.loads(raw)
    require(isinstance(data, dict) and data.get("kind") == "incident"
            and type(data.get("schema")) is int and data["schema"] == 1, "expected incident export")
    report = data["incident"]
    history = incident(report)
    return Sample({"session":report["session"], "incident":report["id"],
                   "incident_complete":report["complete"]}, report["snapshot"], history, report, "offline")


class Client:
    """No general-purpose command forwarding, automatic enable, clear or retry of controls."""
    def __init__(self, binary, identity=None, query=None):
        path = str(Path(binary).resolve())
        self.identity = identity or (lambda: capture.daemon_identity(path))
        self.query = query or (lambda *args: capture.invoke([path, "-m", "diagnostics", *args], timeout=3))

    def status(self):
        health, status = capture.watchdog_probe(self.identity, lambda: checked(self.query("--status")))
        require(status is not None, "attach failed: " + health["state"])
        require(unsigned(status["daemon_pid"]) and status["daemon_pid"] > 0
                and unsigned(status["incident"]) and unsigned(status.get("profile"))
                and status["profile"] < len(PROFILES), "incompatible status")
        return status

    def fetch(self, view, expected=None):
        require(view in VIEWS, "unknown view")
        state = self.status()
        session = state["session"]
        require(expected is None or expected == session, "daemon session changed")
        result = Sample(state)
        if view in ("timeline", "performance"):
            data = checked(self.query("--history"), session)
            history = events(data)
            if "sequence" in data:
                require(data.get("gap") is False and unsigned(data.get("first")) and data["first"] > 0
                        and unsigned(data["sequence"]) and data["sequence"] - data["first"] + 1 == len(history)
                        and all(row["seq"] == i for i,row in enumerate(history, data["first"])),
                        "incomplete history")
            result = replace(result, events=history)
        elif view == "incidents":
            if state["incident"]:
                data = checked(self.query("--incident"), session)
                require(data["id"] == state["incident"], "incident changed")
                result = replace(result, events=incident(data), incident=data, snapshot=data["snapshot"])
        else:
            data = checked(self.query("--snapshot"), session)
            result = replace(result, snapshot=snapshot(data["snapshot"]))
        return replace(result, received=time.monotonic())

    def control(self, action, expected, directory=None):
        require(action in PROFILES + ("mark", "export"), "unknown control")
        if action == "export":
            require(directory is not None, "export directory required")
            report = self.fetch("incidents", expected).incident
            require(report and report["complete"], "no complete incident")
            path = capture.private_write(directory, {"schema":1, "kind":"incident",
                                         "incident":report, "captured_at_unix":time.time()})
            return "Saved " + path.name
        state = self.status()
        require(state["session"] == expected, "attachment changed")
        if action == "mark":
            require(state["profile"] > 0 and not state["incident"], "recording off or slot occupied")
            reply = checked(self.query("--mark"), expected)
            require(reply.get("daemon_pid") == state["daemon_pid"] and unsigned(reply.get("incident"))
                    and reply["incident"], "mark unconfirmed")
            return f"Marked incident {reply['incident']}"
        reply = checked(self.query("--profile", action), expected)
        require(reply.get("daemon_pid") == state["daemon_pid"] and type(reply.get("profile")) is int
                and reply["profile"] == PROFILES.index(action), "profile unconfirmed")
        return "Profile " + action


def stats(history):
    # Retained event rows only. API spans are nested and would double count.
    out = {}
    for key in ("wall_ns", "wait_ns", "cpu_ns"):
        values = sorted(e[key] for e in history if e["kind"] == 1 and unsigned(e.get(key)))
        if values:
            out[key] = {"n":len(values), **{f"p{p}":values[math.ceil(len(values)*p/100)-1]
                                           for p in (50, 95, 99)}}
    return out


def describe(row, view):
    # Keep filter text machine-readable, but avoid repeating keys in dense rows.
    def field(key):
        return dump(row[key]) if row.get(key) is not None else "?"
    if view in ("timeline", "incidents"):
        return (f"#{field('seq'):<7}  {field('name'):<32}  kind {field('kind')}   "
                f"rev {field('revision')}   wall {field('wall_ns')} ns   "
                f"wait {field('wait_ns')} ns   result {field('result')}")
    if view == "topology":
        return (f"Space {field('sid'):<8}  layout {field('layout')}   root {field('root')}   "
                f"gap {field('gap')}   padding {field('padding')}   flags {field('flags')}")
    if view == "bsp":
        return (f"#{field('index'):<5}  Space {field('sid')}   parent {field('parent')}   "
                f"children {field('left')} / {field('right')}   ratio {field('ratio')}   "
                f"zoom {field('zoom')}   raw {field('raw_area')}   windows {field('windows')}")
    if view == "windows":
        effect = row.get("layout_effect") or {}
        require(isinstance(effect, dict), "invalid effect")
        return (f"Window {field('id')}   generation {field('generation')}   PID {field('pid')}   "
                f"Space {field('managed_space')}   eligible {field('eligible')}   admission {field('admission_cause')}\n"
                f"  Cached {field('cached_frame')}   learned min {field('learned_minimum')}   "
                f"float {field('float_origin')}   reasons {field('float_reasons')}\n"
                f"  Effect {dump(effect)}")
    return "   ".join(f"{key.replace('_', ' ').title()}   {dump(value)}" for key,value in row.items())


def render(sample, view, search=""):
    require(view in VIEWS and len(search) <= MAX_FILTER, "invalid view or filter")
    s, snap = sample.status, sample.snapshot
    lines = [f"{view.upper()}   {sample.source}   session {dump(s['session'])}"]
    if sample.selection:
        lines.extend(history_lines(sample, view))
    if sample.incident:
        if sample.incident.get("post_recording_interrupted"):
            lines.append("PARTIAL   Recording was disabled during posthistory.")
        elif sample.incident.get("post_profile_changed"):
            lines.append("Recording profile changed during posthistory.")
        elif "post_profile_changed" not in sample.incident:
            lines.append("Posthistory profile changes unobservable.")
    if snap:
        lines.append("Snapshot " + dump({k:snap.get(k) for k in
                     ("revision", "epoch", "ns", "focused", "active_space", "structural_violations")}))
        if snap["truncated"]:
            lines.append("PARTIAL   Truncated snapshot. Missing entries are unobservable.")
    lines.append("Independent membership, constraints and current AX/CG geometry are unobservable.")
    if search:
        lines.append("Literal filter   " + dump(search))
    if sample.comparison and view == "overview":
        data = comparison_rows(sample.comparison)
    elif sample.selection and not snap:
        data = []
    elif view == "overview":
        if snap:
            lines.append("Model   " + "   ".join(f"{len(snap[k])} {k}" for k in ("views","windows","nodes")))
        profile = s.get("profile")
        lines.append("Recording   " + (PROFILES[profile] if profile is not None else "unobservable"))
        data = [{key:s[key]} for key in ("daemon_pid", "revision", "epoch", "sequence", "mouse_tap",
                "incident", "incident_complete", "overwritten", "queue_high_water", "critical_overflow",
                "prior_critical_overflow", "window_subscription", "reconciliation",
                "application_observers", "layout_effects") if key in s]
    elif view in ("topology", "windows", "bsp"):
        key = {"topology":"views", "windows":"windows", "bsp":"nodes"}[view]
        data = snap[key] if snap else []
        if view == "topology":
            lines.append("Model layouts   1 BSP   2 stack   3 float   |   Display visibility unknown")
        if view == "windows":
            lines.append("Cached frames and requested targets are separate from observed settlement.")
        if view == "bsp":
            lines.append("Zero-based node indices   |   Raw areas before feasibility analysis")
            data = [dict(row, index=i) for i, row in enumerate(data)]
    elif view == "timeline":
        if sample.selection:
            lines.append("Retained incident events only   |   Newest first")
        else:
            lines.append(f"Ring overwritten {dump(s.get('overwritten'))}   Stream gaps {sample.gaps}"
                         f"   Client evictions {sample.evicted}   |   Newest first")
        data = reversed(sample.events)
    elif view == "incidents":
        if sample.incident:
            record = sample.incident
            lines.append("Incident " + dump({k:record.get(k) for k in ("id","complete","pre_lost","post_lost")}))
            data = reversed(sample.events)
        else:
            lines.append("No retained incident.")
            data = []
    else:
        lines.append("Nearest-rank percentiles over retained event samples only. RSS is unobservable.")
        data = [{key:value} for key,value in stats(sample.events).items()]
        data += [{key:s[key]} for key in ("queue_high_water","rejected_motion","rejected_ipc",
                 "critical_overflow","coalesced_motion","diagnostic_tick_skipped","overwritten") if key in s]
    total = 0
    words = search.casefold().split()
    for row in data:
        text = dump(row)
        if not all(word in text.casefold() for word in words):
            continue
        if total < MAX_LINES:
            text = describe(row, view)
            lines.append(text if len(text) <= MAX_LINE else text[:MAX_LINE] + " ... [clipped]")
        total += 1
    if sample.selection and total > MAX_LINES:
        lines.append("PARTIAL display   Narrow the filter to see more rows.")
    lines.append(f"Showing {min(total, MAX_LINES)} of {total} matching rows")
    return "\n".join(lines)


class Feed:
    """One reconnecting O5 reader. Consumers take immutable copies, never a UI queue."""
    def __init__(self, client, path):
        self.client, self.path = client, path
        self.stop = threading.Event()
        self.ready = threading.Event()
        self.lock = threading.Lock()
        self.latest = None
        self.sequence = None
        self.gaps = 0
        self.health = "connecting"
        self.sock = None

    def start(self):
        self.worker = threading.Thread(target=self._run, daemon=True, name="diagnostic stream")
        self.worker.start()

    def close(self):
        self.stop.set()
        with self.lock:
            if self.sock:
                try:
                    self.sock.shutdown(socket.SHUT_RDWR)
                except OSError:
                    pass

    def read(self):
        with self.lock:
            require(self.latest and self.health == "connected", "stream " + self.health)
            require(time.monotonic() - self.latest.received <= 15, "stream stale")
            return self.latest

    def subscribe(self, status):
        request = {"schema":1, "op":"subscribe", "request_id":"console"}
        if self.latest and self.latest.status["session"] == status["session"] and self.sequence is not None:
            request.update(session=status["session"], after=self.sequence)
        elif self.latest and self.sequence is not None:
            self.sequence = None
            self.gaps += 1
        return (dump(request) + "\n").encode()

    def apply(self, frame, state):
        require(isinstance(frame, dict) and type(frame.get("schema")) is int and frame["schema"] == 1
                and frame.get("request_id") == "console", "incompatible stream")
        kind = frame["type"]
        if kind == "hello":
            return
        if kind in ("unavailable", "error"):
            raise ValueError("stream unavailable")
        if kind == "gap":
            self.gaps += 1
            self.sequence = None
            with self.lock:
                self.health = "gap"
            return
        checked(frame, state["session"])
        status = checked(frame["status"], state["session"])
        sequence = frame.get("sequence")
        require(status.get("daemon_pid") == state["daemon_pid"] and unsigned(sequence)
                and unsigned(status.get("overwritten", 0)), "invalid watermark")
        if kind == "snapshot":
            require(snapshot(frame["snapshot"]).get("sequence") == sequence, "wrong snapshot watermark")
            sample = Sample(status, source=f"stream since #{sequence}", gaps=self.gaps)
        else:
            require(kind == "events" and self.sequence is not None and self.latest
                    and sequence >= self.sequence, "stream needs snapshot")
            batch = events(frame, limit=256, after=self.sequence)
            # This client requests every kind, so a missing sequence is a gap.
            require(len(batch) == sequence - self.sequence
                    and all(row["seq"] == n for n,row in enumerate(batch, self.sequence+1)),
                    "incomplete event page")
            history = self.latest.events + batch
            sample = replace(self.latest, status=status, events=history[-EVENT_CAP:],
                             evicted=self.latest.evicted + max(0, len(history)-EVENT_CAP))
        with self.lock:
            self.latest = replace(sample, received=time.monotonic())
            self.sequence = sequence
            self.health = "connected"
            self.ready.set()

    def _run(self):
        import diagnostic_stream as stream
        delay = 5
        while not self.stop.is_set():
            try:
                state = self.client.status()
                with stream.connect(self.path, timeout=5) as sock:
                    with self.lock:
                        if self.stop.is_set():
                            return
                        self.sock = sock
                    sock.settimeout(12)
                    sock.sendall(self.subscribe(state))
                    pending = bytearray()
                    hello = False
                    while not self.stop.is_set():
                        deadline = time.monotonic() + 12
                        scanned = 0
                        while pending.find(b"\n", scanned) < 0:
                            scanned = len(pending)
                            remaining = deadline - time.monotonic()
                            require(remaining > 0 and len(pending) < stream.MAX_FRAME, "frame timeout or overflow")
                            sock.settimeout(remaining)
                            chunk = sock.recv(min(65536, stream.MAX_FRAME - len(pending)))
                            require(chunk, "socket closed")
                            pending.extend(chunk)
                        line, _, pending = pending.partition(b"\n")
                        frame = json.loads(line, object_pairs_hook=stream.unique_fields)
                        require(isinstance(frame, dict) and (frame.get("type") == "hello") != hello,
                                "invalid stream handshake")
                        self.apply(frame, state)
                        hello = True
                        if self.health == "connected":
                            delay = 5
            except ERRORS:
                with self.lock:
                    self.health = "disconnected"
                    self.sock = None
                self.stop.wait(delay)
                delay = min(30, delay * 2)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    target = parser.add_mutually_exclusive_group(required=True)
    target.add_argument("--binary", type=Path, help="executable of the already running daemon")
    target.add_argument("--offline", type=Path, help="private incident export")
    target.add_argument("--history", type=Path, nargs="+", help="ordered private O7 evidence files")
    parser.add_argument("--revision", type=int, help="exact retained revision for --history")
    parser.add_argument("--compare", type=int, help="earlier revision for --history overview")
    parser.add_argument("--view", choices=VIEWS, default="overview")
    parser.add_argument("--filter", default="", help="space-separated literal terms")
    parser.add_argument("--interval", type=int, choices=range(5,61), default=5, metavar="5..60")
    parser.add_argument("--image-metrics", type=Path, metavar="DIR",
                        help="record aggregate live UI measurements in a private directory, including capture-off")
    parser.add_argument("--window-images", type=Path, help="private window policy for --ui or --still, starts off")
    parser.add_argument("--socket", type=Path, help="optional existing O5 broker for live UI timeline")
    parser.add_argument("--directory", type=Path, help="private directory for explicit incident export")
    action = parser.add_mutually_exclusive_group()
    action.add_argument("--ui", action="store_true")
    action.add_argument("--still", action="store_true",
                        help="one interactive manual window capture with temporary private review")
    action.add_argument("--profile", choices=PROFILES)
    action.add_argument("--mark", action="store_true")
    action.add_argument("--export", action="store_true")
    args = parser.parse_args(argv)
    control = "export" if args.export else "mark" if args.mark else args.profile
    if (args.revision is not None or args.compare is not None) and not args.history:
        parser.error("--revision and --compare require --history")
    if args.compare is not None and args.view != "overview":
        parser.error("--compare requires the overview view")
    if (args.offline or args.history) and (control or args.socket):
        parser.error("offline mode is read-only")
    if args.export and not args.directory:
        parser.error("--export requires --directory")
    if args.still and not (args.binary and args.window_images and args.directory and args.view=="overview"
                           and not args.filter and sys.stdin.isatty() and sys.stdout.isatty()):
        parser.error("--still requires a live --binary, --window-images, --directory and interactive terminal")
    if args.window_images and not (args.binary and (args.ui or args.still) and args.view in ("overview","windows","bsp","topology")):
        parser.error("--window-images requires --ui or --still with a live snapshot view")
    if args.image_metrics and not (args.ui and args.binary):
        parser.error("--image-metrics requires --ui with a live --binary")
    if args.socket and not args.ui:
        parser.error("--socket requires --ui")
    if len(args.filter) > MAX_FILTER:
        parser.error("filter too long")
    try:
        images = None
        if args.window_images:
            from diagnostic_image_session import configured
            images = configured(args.binary, args.window_images, args.directory)
            args.binary = images.owner.binary
        client = Client(args.binary) if args.binary else None
        if args.still:
            from diagnostic_image_session import manual_still
            return manual_still(client,images)
        if control:
            print(client.control(control, client.status()["session"], args.directory))
            return 0
        retained = Retained(args.history) if args.history else None
        if retained:
            current = retained.select(args.revision, args.compare)
        else:
            current = client.fetch(args.view) if client else offline(args.offline)
        if args.ui:
            try:
                from diagnostic_ui import Dashboard
            except ImportError:
                parser.error("Textual unavailable. Use requirements-dashboard.txt for --ui")
            feed = Feed(client, args.socket) if args.socket else None
            if images:
                images.check(current)
            dashboard = Dashboard(client, current, args.view, args.interval, args.filter, args.directory,
                                  feed, retained, images=images)
            if args.image_metrics:
                from diagnostic_image_metrics import measure
                measure(dashboard,args.binary,args.image_metrics)
            else:
                dashboard.run()
        else:
            print(render(current, args.view, args.filter))
            if retained and (current.selection["outcome"] != "retained"
                             or current.comparison and current.comparison["outcome"] == "unobservable"):
                return 1
    except ERRORS as exc:
        if args.history:
            print(f"History refused ({type(exc).__name__}). Check schema, identity, order and limits.",
                  file=sys.stderr)
            return 2
        reason = str(exc) if isinstance(exc, ValueError) and str(exc).startswith("attach failed: ") else type(exc).__name__
        print("Diagnostic request failed: " + reason, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
