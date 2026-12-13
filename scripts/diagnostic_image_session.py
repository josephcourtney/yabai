"""One opt-in external image owner. Only a metadata snapshot crosses back to the UI."""
from collections import Counter
from copy import deepcopy
from dataclasses import asdict
import json
import threading
import time

from diagnostic_console import require, unsigned
from diagnostic_history import load, schema, encoded, MAX_CAPTURE
from diagnostic_image_worker import WindowObserver
from diagnostic_images import MODES, Scope, target, FREQUENCY, SECOND


def configured(binary, path):
    settings = load(path)
    schema(settings)
    require(settings.keys() == {"schema","mode","scope","observer","helper","sha256"}
            and settings["mode"] in MODES and settings["mode"] != "off", "invalid image settings")
    scope = Scope(**settings["scope"])
    owner = WindowObserver(binary, settings["observer"], settings["helper"],
                           expected_sha256=settings["sha256"])
    return ImageSession(owner, settings["mode"], scope)


class ImageSession:
    """One active job plus one replaceable slot. No autonomous polling of the desktop."""

    def __init__(self, owner, mode, scope, *, clock=time.monotonic):
        require(mode in MODES and mode != "off" and type(scope) is Scope, "invalid policy")
        self.owner, self.mode, self.scope, self.clock = owner, mode, scope, clock
        self.condition = threading.Condition()
        self.worker = threading.Thread(target=self._run, name="scoped-images", daemon=True)
        self.started = self.closed = False
        self.slot = None
        self.last_incident = 0
        self.next_sample = 0
        self.expires = 0
        self.drops = Counter()
        self.state = {"mode":"off", "timeline":[], "metrics":{}}

    def check(self, sample):
        target({"schema":1, "session":sample.status["session"], "snapshot":sample.snapshot}, self.scope)

    def start(self, sample, *, consent=False):
        require(consent is True, "window consent required")
        self.check(sample)
        with self.condition:
            require(not self.started and not self.closed, "image session cannot restart")
            self.last_incident = sample.status["incident"]
            self.expires = self.clock() + 300
            self.worker.start()
            self.started = True

    def close(self):
        self.owner.withdraw()
        with self.condition:
            self.closed = True
            self.slot = None
            self.condition.notify_all()

    def status(self):
        with self.condition:
            return {**deepcopy(self.state), "closed":self.closed, "drops":dict(self.drops),
                    "seconds_left":max(0,int(self.expires-self.clock())),
                    "scope":asdict(self.scope), "queued":self.slot is not None}

    def submit(self, action, value=None):
        if action == "incident":
            if not self.started or self.closed or self.mode == "manual":
                return False
            # Encode outside the lock and never borrow a mutable UI object.
            value = encoded(value)
            if len(value) > MAX_CAPTURE:
                return False
            value = json.loads(value)
        with self.condition:
            if self.closed or not self.started:
                return False
            now = self.clock()
            if action in ("delete","pin"):
                if not unsigned(value) or not value:
                    return False
            elif action not in MODES[self.mode]:
                return False
            elif action == "incident":
                # Sample is a validated console response. Freeze just the bounded
                # incident before delivery. The recorder verifies the mark again.
                if not isinstance(value, dict) or not unsigned(value.get("id")):
                    return False
                if value["id"] <= self.last_incident:
                    self.drops["duplicate"] += 1
                    return False
            elif value is not None:
                return False
            if action == "sample" and now < self.next_sample:
                return False
            if self.slot:
                if self.slot[0] != "sample" or action == "sample":
                    self.drops["busy"] += 1
                    return False
                self.drops["sample_replaced"] += 1
            if action == "sample":
                self.next_sample = now + FREQUENCY["sample"]/SECOND
            elif action == "incident":
                self.last_incident = value["id"]
            self.slot = (action, value, now)
            self.condition.notify()
            return True

    def _run(self):
        recorder = self.owner.recorder
        try:
            recorder.enable(self.mode, self.scope, consent=True)
            while True:
                self.owner.tick()
                state = {**recorder.status(), "timeline":recorder.timeline()}
                with self.condition:
                    self.state = state
                    if self.clock() >= self.expires:
                        self.drops["session_expired"] += 1
                        break
                    if self.closed or recorder.mode == "off":
                        break
                    if not self.slot:
                        self.condition.wait(timeout=0.5)
                        continue
                    action, value, queued = self.slot
                    self.slot = None
                    if not 0 <= self.clock()-queued <= (4 if action == "incident" else 1):
                        self.drops["expired"] += 1
                        continue
                if action in ("delete","pin"):
                    try:
                        (recorder.delete if action == "delete" else recorder.pin)(value)
                    except ValueError:
                        with self.condition:
                            self.drops["operation_refused"] += 1
                else:
                    self.owner.collect(action, incident=value)
        except Exception:
            with self.condition:
                self.drops["worker_error"] += 1
        finally:
            self.close()
            recorder.disable()
            for bucket in recorder.buckets.values():
                bucket.clear()
            recorder.reviewed.clear()
            with self.condition:
                self.state = {**recorder.status(), "timeline":[]}
