"""GQ4 external single-owner image policy. No capture executable or desktop access."""
import base64
from collections import Counter, deque
from dataclasses import asdict, dataclass, replace
import hashlib
import math
import struct
import time
import zlib

import diagnostic_capture as capture
import diagnostic_history as history
from diagnostic_console import require, rows, unsigned

SECOND = 10**9
REQUEST_TIMEOUT = 2 * SECOND
WITNESS_AGE = SECOND
INCIDENT_AGE = 5 * SECOND
MAX_PNG = 512 * 1024
MAX_PIXELS = 8_000_000
# Provisional offline ceilings. Runtime capture remains disabled.
BUDGETS = {"rolling":(3, MAX_PNG*3, 12*SECOND), "retained":(12, MAX_PNG*8, 300*SECOND),
           "pinned":(4, MAX_PNG*3, None)}
FREQUENCY = {"sample":3*SECOND, "manual":SECOND, "incident":5*SECOND}
MODES = {"off":(), "manual":("manual",), "incident":("incident",), "buffered":("sample","incident")}
WARNING = "Pixels may contain sensitive content. Review every selected image before export."
INVALID = (ValueError, KeyError, TypeError, OverflowError, RecursionError)


@dataclass(frozen=True)
class Scope:
    session: str
    epoch: int
    pid: int
    application_generation: int
    wid: int
    generation: int
    display: int

    def __post_init__(self):
        require(isinstance(self.session, str) and 0 < len(self.session) <= 64
                and self.session.isascii() and self.session.isalnum(), "invalid session")
        require(unsigned(self.epoch) and all(unsigned(v) and v for v in
                (self.pid,self.application_generation,self.wid,self.generation,self.display))
                and self.pid < 2**31 and max(self.display,self.wid) < 2**32, "invalid identity")


@dataclass(frozen=True)
class Witness:
    revision: int
    sequence: int
    ns: int
    bounds: tuple
    display_bounds: tuple
    intent: tuple | None = None


@dataclass(frozen=True)
class Request:
    serial: int
    scope: Scope
    witness: Witness
    kind: str
    start_ns: int
    deadline_ns: int
    incident: int = 0
    mark_ns: int = 0

    def helper_scope(self):
        return ("window", str(self.scope.pid), str(self.scope.wid))


@dataclass(frozen=True)
class Image:
    request: Request
    after: Witness
    end_ns: int
    content: tuple
    scale: float
    width: int
    height: int
    png: bytes
    phase: str
    incident: int
    mark_ns: int


def target(point, scope):
    snap = history.checkpoint(point, scope.session)["snapshot"]
    require(not snap["truncated"] and snap["epoch"] == scope.epoch and "sequence" in snap
            and snap.get("gesture") is False and snap.get("mission_control") is False, "unstable model")
    matches = [w for w in snap["windows"] if w["id"] == scope.wid]
    require(len(matches) == 1 and history.identity(matches[0]) ==
            (scope.pid,scope.application_generation,scope.wid,scope.generation), "incarnation changed")
    return snap


def recorded_intent(snapshot, scope):
    """Only an attempted layout effect can label intent. Cached frames are observations."""
    window = next(w for w in snapshot["windows"] if w["id"] == scope.wid)
    effect = window.get("layout_effect")
    if not isinstance(effect, dict):
        return None
    serial, started, attempted, epoch = (effect.get(k) for k in ("serial","started_ns","attempted","epoch"))
    frame = effect.get("target")
    # layout_effect.h retains serial and target after invalidation.
    state = effect.get("state")
    if (unsigned(state) and 1 <= state <= 4
            and unsigned(serial) and serial and unsigned(started) and 0 < started <= snapshot["ns"]
            and unsigned(attempted) and 0 < attempted < 32 and unsigned(epoch) and epoch == scope.epoch
            and capture.frame_valid(frame) and all(abs(v) <= 2**24 for v in frame)):
        return serial, started, tuple(frame)
    return None


def witness(scope, evidence, now_ns, earliest=0):
    """Correlate O1 checkpoints, independent CG and a timestamped nonprompting GQ2 probe."""
    probe = evidence["probe"]
    require(probe.get("authorized") is True and probe.get("supported") is True, "missing permission")
    before, after = target(evidence["before"],scope), target(evidence["after"],scope)
    observed = evidence["observation"]
    history.schema(observed)
    require(all(unsigned(v) and v > 0 for v in (observed["start_ns"],observed["end_ns"],evidence["probe_ns"]))
            and earliest <= before["ns"] <= observed["start_ns"] <= observed["end_ns"] <= after["ns"] <= now_ns
            and earliest <= evidence["probe_ns"] <= now_ns
            and now_ns - min(before["ns"], evidence["probe_ns"]) <= WITNESS_AGE
            and after["revision"] == before["revision"] + 1
            and before["sequence"] <= after["sequence"], "stale evidence")
    require(observed["cg_available"] is True and observed["cg_incomplete"] is False, "incomplete CG")
    matches = [w for w in rows(observed,"cg_windows",1024) if w["id"] == scope.wid]
    require(len(matches) == 1, "ambiguous CG target")
    row = matches[0]
    require(unsigned(row["id"]) and unsigned(row["pid"]) and row["pid"] == scope.pid
            and type(row["layer"]) is int and row["layer"] == 0 and capture.frame_valid(row["frame"]),
            "wrong CG identity")
    x,y,w,h = row["frame"]
    displays = rows(probe,"displays",32)
    require(len({d["id"] for d in displays}) == len(displays), "duplicate display")
    containing = []
    for display in displays:
        require(unsigned(display["id"]) and display["id"] and capture.frame_valid(display["bounds"]),
                "invalid display")
        a,b,c,d = display["bounds"]
        if a <= x and b <= y and x+w <= a+c and y+h <= b+d:
            containing.append(display)
    require(len(containing) == 1 and containing[0]["id"] == scope.display, "uncertain display")
    intent = recorded_intent(before,scope)
    return Witness(after["revision"],after["sequence"],after["ns"],tuple(row["frame"]),
                   tuple(containing[0]["bounds"]), intent if intent == recorded_intent(after,scope) else None)


def verify_png(png, width, height):
    # Structural check only. No decompression, rendering or trust in pixel content.
    require(type(png) is bytes and len(png) <= MAX_PNG and png.startswith(b"\x89PNG\r\n\x1a\n"), "bad PNG")
    offset, has_data = 8, False
    for i in range(512):
        require(offset + 12 <= len(png), "truncated chunk")
        size, kind = struct.unpack_from(">I4s",png,offset)
        end = offset + 8 + size
        require(end + 4 <= len(png) and zlib.crc32(png[offset+4:end]) == struct.unpack_from(">I",png,end)[0],
                "invalid PNG chunk")
        if i == 0:
            require(kind == b"IHDR" and size == 13 and
                    struct.unpack_from(">II",png,offset+8) == (width,height), "wrong PNG size")
        else:
            require(kind not in (b"IHDR", b"acTL", b"fcTL", b"fdAT"), "unexpected PNG content")
        offset = end + 4
        if kind == b"IDAT" and size:
            has_data = True
        if kind == b"IEND":
            require(size == 0 and has_data and offset == len(png), "invalid PNG termination")
            return
    raise ValueError("too many chunks")


def validate_image(request, after, end_ns, metadata, png):
    scope, first = request.scope, request.witness
    require(after.revision > first.revision and after.sequence >= first.sequence
            and after.display_bounds == first.display_bounds and after.bounds == first.bounds,
            "target changed")
    require(metadata["kind"] == "window" and unsigned(metadata["pid"]) and unsigned(metadata["window_id"])
            and metadata["pid"] == scope.pid and metadata["window_id"] == scope.wid, "scope mismatch")
    bounds, content = metadata["bounds_points"], metadata["filter_content_rect"]
    width,height,scale = metadata["width"],metadata["height"],metadata["point_pixel_scale"]
    require(capture.frame_valid(bounds) and tuple(bounds) == first.bounds and capture.frame_valid(content)
            and abs(content[2]-bounds[2]) <= 2 and abs(content[3]-bounds[3]) <= 2
            and type(scale) in (int,float) and math.isfinite(scale) and 0 < scale <= 8
            and unsigned(width) and unsigned(height) and 0 < min(width,height) <= max(width,height) <= 8192
            and width*height <= MAX_PIXELS and abs(content[2]*scale-width) <= 0.5
            and abs(content[3]*scale-height) <= 0.5, "invalid transform")
    verify_png(png,width,height)
    return Image(request,after,end_ns,tuple(content),scale,width,height,png,
                 "after" if request.incident else request.kind,request.incident,request.mark_ns)


class Recorder:
    """Call from one external worker. No pending backlog or live capture loop."""
    def __init__(self, clock=time.monotonic_ns):
        self.clock = clock
        self.mode, self.scope, self.pending = "off", None, None
        self.buckets = {name:{} for name in BUDGETS}
        self.counts = Counter()
        self.reviewed = set()
        self.serial = 0
        self.last = {}
        self.incidents = deque(maxlen=4)
        self.latencies = deque(maxlen=64)
        self.last_time = 0

    def disable(self):
        self.mode, self.scope, self.pending = "off", None, None
        self.buckets["rolling"].clear()
        retained = self.buckets["retained"]
        for serial,image in list(retained.items()):
            if image.phase == "before":
                del retained[serial]
                self.reviewed.discard(serial)

    def enable(self, mode, scope, *, consent=False):
        self.disable()
        require(mode in MODES and mode != "off" and consent is True and type(scope) is Scope,
                "explicit per-window consent required")
        self.mode, self.scope = mode, scope

    def _drop(self, reason, stop=False):
        self.counts[reason] += 1
        if stop:
            self.disable()
        return None

    def tick(self):
        now = self.clock()
        if not unsigned(now) or now < self.last_time:
            self._drop("clock_changed", True)
            return self.last_time
        self.last_time = now
        if self.pending and now > self.pending.deadline_ns:
            self._drop("timeout", True)
        for name, bucket in self.buckets.items():
            age = BUDGETS[name][2]
            if age is not None:
                for serial,image in list(bucket.items()):
                    if now - image.end_ns >= age:
                        del bucket[serial]
                        self.counts["expired"] += 1
        self.reviewed.intersection_update(self.buckets["retained"].keys() | self.buckets["pinned"].keys())
        return now

    def request(self, kind, evidence, *, incident=None):
        now = self.tick()
        if kind not in MODES[self.mode]:
            return self._drop("off_or_wrong_trigger")
        try:
            fresh = witness(self.scope, evidence, now)
            mark_ns = identifier = 0
            if kind == "incident":
                snap = target(incident, self.scope)
                history.incident_context(incident)
                mark_ns, identifier = incident["pre"][-1]["ns"], incident["id"]
                require(snap["revision"] <= fresh.revision and identifier <= fresh.sequence
                        and mark_ns <= fresh.ns <= now and now - mark_ns <= INCIDENT_AGE, "stale trigger")
            else:
                require(incident is None, "wrong trigger")
        except INVALID + (AttributeError,):
            return self._drop("unobservable", True)
        if self.pending:
            return self._drop("busy")
        key = (self.scope.session, identifier or fresh.revision)
        if kind in self.last:
            prior, when = self.last[kind]
            if key[0] == prior[0] and key[1] <= prior[1]:
                return self._drop("duplicate_or_stale")
            if now - when < FREQUENCY[kind]:
                return self._drop("rate_limit")
        if kind == "incident":
            if len(self.incidents) == 4 and now - self.incidents[0] < 60*SECOND:
                return self._drop("incident_limit")
            self.incidents.append(now)
        self.last[kind] = (key,now)
        self.serial += 1
        self.pending = Request(self.serial,self.scope,fresh,kind,now,now+REQUEST_TIMEOUT,identifier,mark_ns)
        self.counts["requested"] += 1
        return self.pending

    def fail(self, ticket):
        if self.pending is ticket and ticket is not None:
            self._drop("helper_failed", True)

    def _retain(self, name, image):
        bucket = self.buckets[name]
        count, size, _ = BUDGETS[name]
        while len(bucket) >= count or sum(len(i.png) for i in bucket.values()) + len(image.png) > size:
            if name == "pinned":
                raise ValueError("pinned quota exhausted")
            # Discard opportunistic prehistory before direct incident or manual stills.
            prior = next((k for k,v in bucket.items() if v.phase == "before"), next(iter(bucket)))
            del bucket[prior]
            self.counts["evicted"] += 1
        bucket[image.request.serial] = image

    def finish(self, ticket, *, metadata, png, end_ns, evidence):
        now = self.tick()
        if ticket is None or self.pending is not ticket:
            return self._drop("stale_completion")
        self.pending = None
        try:
            require(unsigned(end_ns) and ticket.start_ns <= end_ns <= now, "invalid capture interval")
            after = witness(ticket.scope,evidence,now,end_ns)
            image = validate_image(ticket,after,end_ns,metadata,png)
        except INVALID + (AttributeError,):
            return self._drop("capture_rejected", True)
        if ticket.incident:
            rolling = self.buckets["rolling"]
            for serial,prior in list(rolling.items()):
                if prior.end_ns <= ticket.mark_ns:
                    self._retain("retained", replace(prior,phase="before",incident=ticket.incident,
                                                     mark_ns=ticket.mark_ns))
                    del rolling[serial]
        self._retain("rolling" if ticket.kind == "sample" else "retained", image)
        self.counts["captured"] += 1
        self.counts["captured_bytes"] += len(png)
        self.latencies.append(end_ns-ticket.start_ns)
        self.counts["max_latency_ns"] = max(end_ns-ticket.start_ns,self.counts["max_latency_ns"])
        return ticket.serial

    def status(self):
        self.tick()
        ordered = sorted(self.latencies)
        latency = {f"p{p}":ordered[math.ceil(len(ordered)*p/100)-1] for p in (50,95,99) if ordered}
        return {"mode":self.mode,"pending":self.pending is not None,"metrics":dict(self.counts),
                "recent_latency_ns":{"n":len(ordered), **latency},
                "storage":{name:{"count":len(bucket),"bytes":sum(len(i.png) for i in bucket.values())}
                           for name,bucket in self.buckets.items()}}

    def pin(self, serial):
        self.tick()
        require(unsigned(serial) and serial in self.buckets["retained"], "unknown retained image")
        self._retain("pinned",self.buckets["retained"][serial])
        del self.buckets["retained"][serial]

    def delete(self, serial):
        require(unsigned(serial), "invalid serial")
        for bucket in self.buckets.values():
            if serial in bucket:
                del bucket[serial]
                return
        raise ValueError("unknown image")

    def _selected(self, serial):
        self.tick()
        require(unsigned(serial), "invalid serial")
        image = self.buckets["retained"].get(serial) or self.buckets["pinned"].get(serial)
        require(image, "unknown retained image")
        return image

    def review(self, serial):
        image = self._selected(serial)
        self.reviewed.add(serial)
        return image.png

    def timeline(self):
        self.tick()
        return [{"serial":serial,"tier":tier,"phase":image.phase,"incident":image.incident,
                 "mark_ns":image.mark_ns,"start_ns":image.request.start_ns,"end_ns":image.end_ns,
                 "scope":asdict(image.request.scope),"uncertainty":"non_atomic"}
                for tier in ("retained","pinned") for serial,image in self.buckets[tier].items()]

    def export(self, directory, *, selected=(), reviewed=False):
        require(isinstance(selected,(tuple,list)) and len(selected) <= 4 and
                (not selected or reviewed is True) and len(set(selected)) == len(selected)
                and set(selected).issubset(self.reviewed), WARNING)
        images = []
        for serial in selected:
            image = self._selected(serial)
            entry = asdict(image)
            raw = entry.pop("png")
            entry.update(sha256=hashlib.sha256(raw).hexdigest(), png_base64=base64.b64encode(raw).decode("ascii"))
            images.append(entry)
        return capture.private_write(directory, {"schema":1,"kind":"diagnostic_images",
                                    "warning":WARNING,"status":self.status(),"images":images})
