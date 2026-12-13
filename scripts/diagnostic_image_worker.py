"""Single-owner GQ4 observer adapter. No background polling, automatic enable or file output."""
import base64
import subprocess
import threading
import time

import diagnostic_capture as capture
from diagnostic_images import Recorder, MAX_PNG, SECOND, MODES, INVALID, FREQUENCY
from diagnostic_console import require, unsigned

# Darwin daemon and CG observer timestamps use clock_gettime(CLOCK_MONOTONIC).
def system_ns():
    return time.clock_gettime_ns(time.CLOCK_MONOTONIC)


class WindowObserver:
    """Run on one external worker. Only withdrawal is intended for other threads."""

    def __init__(self, binary, observer, helper, *, clock=system_ns, invoke=None, expected_sha256=None):
        self.recorder = Recorder(clock)
        paths = {"binary": binary, "observer": observer, "helper": helper}
        self.pins = {}
        # An injected adapter supplies synthetic replies. Real subprocesses
        # require independent build digests before any consent can be armed.
        if invoke is None or invoke is capture.invoke or expected_sha256 is not None:
            require(type(expected_sha256) is dict and expected_sha256.keys() == paths.keys()
                    and all(type(v) is str and len(v) == 64 for v in expected_sha256.values()),
                    "trusted binary, observer and helper digests required")
            self.pins = {role: capture.PinnedExecutable(path, expected_sha256[role])
                         for role, path in paths.items()}
            paths = {role: pin.path for role, pin in self.pins.items()}
        self.binary, self.observer, self.helper = map(str, paths.values())
        self.invoke = capture.invoke if invoke is None else invoke
        self.withdrawn = threading.Event()
        self.expires_ns = None
        self.last_attempt = {}
        self.collecting = threading.Lock()

    def withdraw(self):
        # One-way cancellation, including when a child has closed stdout.
        self.withdrawn.set()

    def tick(self):
        if self.withdrawn.is_set():
            self.recorder.disable()
        return self.recorder.tick()

    def _run(self, args, deadline, limit):
        if self.expires_ns is not None:
            deadline = min(deadline, self.expires_ns)
        for pin in self.pins.values():
            pin.verify()
        now = self.tick()
        if self.recorder.mode == "off" or now >= deadline:
            raise InterruptedError("capture unavailable")
        result = self.invoke(args, timeout=(deadline-now)/SECOND, limit=limit,
                             cancelled=self.withdrawn)
        for pin in self.pins.values():
            pin.verify()
        if self.tick() >= deadline or self.recorder.mode == "off":
            raise InterruptedError("observation expired")
        return result

    def _evidence(self, deadline):
        probe = self._run([self.helper, "probe"], deadline, 16384)
        probe_ns = self.tick()
        require(probe.get("authorized") is True and probe.get("supported") is True,
                "window capture unavailable")
        query = [self.binary, "-m", "diagnostics", "--snapshot"]
        before = self._run(query, deadline, capture.MAX_REPLY)
        observed = self._run([self.observer, "--cg-only"], deadline, capture.MAX_REPLY)
        after = self._run(query, deadline, capture.MAX_REPLY)
        return {"before": before, "observation": observed, "after": after,
                "probe": probe, "probe_ns": probe_ns}

    def collect(self, kind, *, incident=None):
        # The recorder ticket starts only after corroboration. Refuse a second
        # request during that first second too, even for another trigger kind.
        if not self.collecting.acquire(blocking=False):
            return self.recorder._drop("busy")
        try:
            return self._collect(kind, incident)
        finally:
            self.collecting.release()

    def _collect(self, kind, incident):
        rec = self.recorder
        now = self.tick()
        if kind not in MODES[rec.mode]:
            return rec._drop("off_or_wrong_trigger")
        if rec.pending:
            return rec._drop("busy")
        # Enforce a ceiling even on failed and duplicate requests before
        # spending subprocess and snapshot work on corroboration.
        prior = self.last_attempt.get(kind)
        if prior is not None and now-prior < FREQUENCY[kind]:
            return rec._drop("rate_limit")
        self.last_attempt[kind] = now
        try:
            evidence = self._evidence(now + SECOND)
            ticket = rec.request(kind, evidence, incident=incident)
            if not ticket:
                return None
            scope = ticket.scope
            # Budget includes the second permission and identity witnesses.
            data = self._run([self.helper, "window-pipe", str(scope.pid), str(scope.wid),
                              str(scope.display)], ticket.deadline_ns, 4*((MAX_PNG+2)//3)+4096)
            end_ns = self.tick()
            require(unsigned(data["display_id"]) and data["display_id"] == scope.display,
                    "display changed")
            encoded = data.pop("png_base64")
            require(type(encoded) is str and len(encoded) <= 4*((MAX_PNG+2)//3), "invalid image data")
            png = base64.b64decode(encoded, validate=True)
            require(0 < len(png) <= MAX_PNG, "invalid PNG size")
            after = self._evidence(ticket.deadline_ns)
            if self.withdrawn.is_set() or (self.expires_ns is not None and self.tick() >= self.expires_ns):
                raise InterruptedError("consent withdrawn or expired")
            serial = rec.finish(ticket, metadata=data, png=png, end_ns=end_ns, evidence=after)
            # Validation can overlap withdrawal or cross the deadline. The
            # single owner must not expose a just-completed still in that case.
            if serial is not None:
                finished = rec.clock()
                if unsigned(finished) and self.expires_ns is not None and finished >= self.expires_ns:
                    rec.delete(serial)
                    rec.counts["discarded_after_validation"] += 1
                    return rec._drop("session_expired", True)
                if self.withdrawn.is_set() or not unsigned(finished) or not rec.last_time <= finished < ticket.deadline_ns:
                    rec.delete(serial)
                    rec.counts["discarded_after_validation"] += 1
                    return rec._drop("withdrawn" if self.withdrawn.is_set() else "timeout", True)
            return serial
        except INVALID + (AttributeError, OSError, subprocess.SubprocessError):
            if self.expires_ns is not None and self.tick() >= self.expires_ns:
                return rec._drop("session_expired", True)
            return rec._drop("withdrawn" if self.withdrawn.is_set() else "helper_failed", True)
        except BaseException:
            rec.disable()
            raise
