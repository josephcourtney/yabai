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
    """Run on one external worker with preverified executables. Withdrawal is thread-safe."""

    def __init__(self, binary, observer, helper, *, clock=system_ns, invoke=capture.invoke):
        self.recorder = Recorder(clock)
        self.binary, self.observer, self.helper = map(str, (binary, observer, helper))
        self.invoke = invoke
        self.withdrawn = threading.Event()
        self.last_attempt = {}

    def withdraw(self):
        # One-way cancellation, including when a child has closed stdout.
        self.withdrawn.set()

    def tick(self):
        if self.withdrawn.is_set():
            self.recorder.disable()
        return self.recorder.tick()

    def _run(self, args, deadline, limit):
        now = self.tick()
        if self.recorder.mode == "off" or now >= deadline:
            raise InterruptedError("capture unavailable")
        result = self.invoke(args, timeout=(deadline-now)/SECOND, limit=limit,
                             cancelled=self.withdrawn)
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
            png = base64.b64decode(data.pop("png_base64"), validate=True)
            require(0 < len(png) <= MAX_PNG, "invalid PNG size")
            after = self._evidence(ticket.deadline_ns)
            if self.withdrawn.is_set():
                raise InterruptedError("consent withdrawn")
            return rec.finish(ticket, metadata=data, png=png, end_ns=end_ns, evidence=after)
        except INVALID + (AttributeError, OSError, subprocess.SubprocessError):
            return rec._drop("withdrawn" if self.withdrawn.is_set() else "helper_failed", True)
        except BaseException:
            rec.disable()
            raise
