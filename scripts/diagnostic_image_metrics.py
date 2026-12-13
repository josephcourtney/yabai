"""GQ5 console observations only. No image access, control commands or acceptance verdict."""
from collections import Counter, deque
import hashlib
import math
import resource
import sys
import time

from diagnostic_capture import PinnedExecutable, private_directory, private_write
from diagnostic_console import ERRORS, PROFILES, VIEWS, require, unsigned
from diagnostic_history import checkpoint, encoded, identity

KINDS = ("sample", "manual", "incident")


class Jobs:
    """Called under the session lock. One outcome per admitted image job."""

    def __init__(self):
        self.counts = {kind: Counter() for kind in KINDS}
        self.wait = deque(maxlen=512)
        self.total = deque(maxlen=512)
        self.peak_bytes = 0

    def count(self, kind, event):
        if kind in self.counts:
            self.counts[kind][event] += 1

    def complete(self, kind, queued, started, finished, delivered):
        self.count(kind, "delivered" if delivered else "failed")
        if not (0 <= queued <= started <= finished and math.isfinite(finished)):
            self.count(kind, "bad_clock")
            return
        self.wait.append(round(1e9*(started-queued)))
        self.total.append(round(1e9*(finished-queued)))

    def report(self):
        return {"triggers":{k:dict(v) for k,v in self.counts.items()},
                "peak_sampled_storage_bytes":self.peak_bytes,
                "recent_queue_ns":list(self.wait), "recent_end_to_end_ns":list(self.total)}


def usage():
    result = {}
    for name, who in (("console", resource.RUSAGE_SELF), ("reaped_children", resource.RUSAGE_CHILDREN)):
        row = resource.getrusage(who)
        result[name] = {"cpu_ns":round(1e9*(row.ru_utime+row.ru_stime)),
                        "maxrss":row.ru_maxrss}
    return result


def endpoint(sample):
    status = sample.status
    profile = status.get("profile")
    return {"session_sha256":hashlib.sha256(status["session"].encode()).hexdigest(),
            "profile":profile if unsigned(profile) and profile<len(PROFILES) else None}


def workload(sample, view):
    """Hash complete live identity sets only. Incident snapshots can be historical."""
    if view not in ("overview","topology","windows","bsp"):
        return None
    try:
        record = checkpoint({"schema":1, "session":sample.status["session"], "snapshot":sample.snapshot})
        snap = record["snapshot"]
        if snap["truncated"] or snap["structural_violations"]:
            return None
        values = (record["session"],snap["epoch"],sorted(identity(w) for w in snap["windows"]),
                  sorted(v["sid"] for v in snap["views"]))
        return hashlib.sha256(encoded(values)).hexdigest()
    except ERRORS:
        return None


class Refreshes:
    """Same event-loop thread as the dashboard. Never schedule a query."""

    def __init__(self, sample, view):
        self.initial = endpoint(sample)
        self.baseline = workload(sample,view)
        self.counts = Counter()
        self.recent = deque(maxlen=512)

    def finish(self, view, control, elapsed, sample):
        self.counts["attempts"] += 1
        if sample is None:
            self.counts["incomplete"] += 1
            return
        if endpoint(sample)!=self.initial:
            self.counts["endpoint_changed"] += 1
        key = workload(sample,view)
        if key is None or self.baseline is None:
            self.counts["unobservable"] += 1
        elif key!=self.baseline:
            self.counts["workload_changed"] += 1
        if control:
            self.counts["controls"] += 1
        elif view in VIEWS:
            self.recent.append((view,elapsed))

    def report(self):
        return {"initial_workload_sha256":self.baseline, "counts":dict(self.counts),
                "recent_refresh_ns":list(self.recent)}


def measure(dashboard, binary, directory):
    """Bracket an ordinary live UI run. Preserve the off path without an image owner."""
    with private_directory(directory):
        pass
    executable = PinnedExecutable(binary)
    digest = executable.digest()
    if dashboard.images:
        dashboard.images.jobs = Jobs()
    before = endpoint(dashboard.current)
    dashboard.refresh_metrics = Refreshes(dashboard.current,dashboard.view_name)
    initial = usage()
    start = time.monotonic_ns()
    returned = False
    try:
        dashboard.run()
        returned = True
    finally:
        elapsed = time.monotonic_ns()-start
        final = usage()
        images = dashboard.images
        report = {"schema":1, "kind":"image_metrics", "binary_sha256":digest,
                  "platform":sys.platform, "duration_ns":elapsed, "usage_start":initial, "usage_end":final,
                  "status_start":before, "status_last":endpoint(dashboard.current),
                  "refreshes":dashboard.refresh_metrics.report(),
                  "interval_s":dashboard.interval, "ui_returned":returned,
                  "stale":bool(dashboard.stale), "mode":images.mode if images else "off"}
        if images:
            report.update(armed=images.started, worker_alive=images.worker.is_alive())
            # No scope, PID, window, filename, settings, review code, title or pixels.
            state = images.status()
            report["jobs"] = state["jobs"]
            report["recorder"] = {k:v for k,v in state["metrics"].items() if unsigned(v)}
            report["drops"] = state["drops"]
            report["helper_latency_ns"] = state.get("recent_latency_ns",{})
        try:
            executable.verify()
            report["binary_unchanged"] = True
        except OSError:
            report["binary_unchanged"] = False
        path = private_write(directory,report)
        print(f"Console measurements saved in {path.name}")
    require(report["binary_unchanged"] and not report.get("worker_alive"),
            "incomplete console measurements")
