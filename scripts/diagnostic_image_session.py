"""One opt-in external image owner. Only a metadata snapshot crosses back to the UI."""
from collections import Counter
from copy import deepcopy
from dataclasses import asdict
import json
import threading
import time

from diagnostic_console import ERRORS, require, unsigned
from diagnostic_history import load, schema, encoded, MAX_CAPTURE
from diagnostic_image_worker import WindowObserver
from diagnostic_image_review import Review
from diagnostic_images import MODES, Scope, target, FREQUENCY, SECOND


def configured(binary, path, directory=None):
    settings = load(path)
    schema(settings)
    require(settings.keys() == {"schema","mode","scope","observer","helper","sha256"}
            and settings["mode"] in MODES and settings["mode"] != "off", "invalid image settings")
    scope = Scope(**settings["scope"])
    owner = WindowObserver(binary, settings["observer"], settings["helper"],
                           expected_sha256=settings["sha256"])
    return ImageSession(owner, settings["mode"], scope, directory=directory)


class ImageSession:
    """One active job plus one replaceable slot. No autonomous polling of the desktop."""

    def __init__(self, owner, mode, scope, *, clock=time.monotonic, directory=None):
        require(mode in MODES and mode != "off" and type(scope) is Scope, "invalid policy")
        self.owner, self.mode, self.scope, self.clock = owner, mode, scope, clock
        self.review = Review(directory)
        self.condition = threading.Condition()
        self.worker = threading.Thread(target=self._run, name="scoped-images", daemon=True)
        self.started = self.closed = False
        self.slot = None
        self.last_incident = 0
        self.next_sample = 0
        self.expires = 0
        self.drops = Counter()
        self.jobs = None
        self.state = {"mode":"off", "timeline":[], "metrics":{}}

    def check(self, sample):
        target({"schema":1, "session":sample.status["session"], "snapshot":sample.snapshot}, self.scope)

    def start(self, sample, *, consent=False):
        require(consent is True, "window consent required")
        self.check(sample)
        with self.condition:
            require(not self.started and not self.closed, "image session cannot restart")
            self.last_incident = sample.status["incident"]
            # The native evidence clock and Python monotonic clock can have
            # different origins. Bound both at consent, before starting work.
            self.owner.expires_ns = self.owner.recorder.tick() + 300 * SECOND
            self.expires = self.clock() + 300
            self.worker.start()
            self.started = True

    def close(self):
        self.owner.withdraw()
        with self.condition:
            self.closed = True
            if self.slot:
                self.drops["cancelled_queued"] += 1
                if self.jobs:
                    self.jobs.count(self.slot[0], "cancelled")
            self.slot = None
            self.condition.notify_all()

    def status(self):
        with self.condition:
            extra = {"jobs":self.jobs.report()} if self.jobs else {}
            return {**deepcopy(self.state), **extra, "closed":self.closed, "drops":dict(self.drops),
                    "seconds_left":max(0,int(self.expires-self.clock())),
                    "scope":asdict(self.scope), "queued":self.slot is not None}

    def submit(self, action, value=None, code=None):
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
            if now >= self.expires:
                return False
            if action in ("review","export") and self.review.directory is None:
                return False
            if action == "export" and (type(code) is not str or len(code) != 8):
                return False
            if action in ("delete","pin","review","export"):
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
                    if self.jobs:
                        self.jobs.count(action, "busy")
                    return False
                self.drops["sample_replaced"] += 1
                if self.jobs:
                    self.jobs.count("sample", "replaced")
            if action == "sample":
                self.next_sample = now + FREQUENCY["sample"]/SECOND
            elif action == "incident":
                self.last_incident = value["id"]
            if self.jobs:
                self.jobs.count(action, "admitted")
            self.slot = (action, value, now, code)
            self.condition.notify()
            return True

    def _run(self):
        recorder = self.owner.recorder
        try:
            recorder.enable(self.mode, self.scope, consent=True)
            while True:
                self.owner.tick()
                timeline = recorder.timeline()
                if self.review.name and not any(r["serial"] == self.review.serial for r in timeline):
                    self.review.clear()
                state = {**recorder.status(), "timeline":timeline,
                         "review":self.review.name, "saved":self.review.saved}
                with self.condition:
                    self.state = state
                    if self.jobs:
                        stored = sum(item["bytes"] for item in state["storage"].values())
                        self.jobs.peak_bytes = max(self.jobs.peak_bytes,stored)
                    if self.clock() >= self.expires:
                        self.drops["session_expired"] += 1
                        break
                    if self.closed or recorder.mode == "off":
                        break
                    if not self.slot:
                        self.condition.wait(timeout=0.5)
                        continue
                    action, value, queued, code = self.slot
                    self.slot = None
                    started = self.clock()
                    if not 0 <= started-queued <= (4 if action == "incident" else 1):
                        self.drops["expired"] += 1
                        if self.jobs:
                            self.jobs.count(action, "expired")
                        continue
                if action in ("delete","pin","review","export"):
                    try:
                        if action == "review":
                            self.review.show(recorder, value)
                        elif action == "export":
                            self.review.export(recorder, value, code)
                        else:
                            (recorder.delete if action == "delete" else recorder.pin)(value)
                    except (ValueError, OSError):
                        with self.condition:
                            self.drops["operation_refused"] += 1
                else:
                    serial = None
                    try:
                        serial = self.owner.collect(action, incident=value)
                    finally:
                        if self.jobs:
                            finished = self.clock()
                            with self.condition:
                                self.jobs.complete(action, queued, started, finished,
                                                   unsigned(serial) and serial > 0)
        except Exception:
            with self.condition:
                self.drops["worker_error"] += 1
        finally:
            self.close()
            try:
                self.review.clear()
            except (ValueError, OSError):
                with self.condition:
                    self.drops["cleanup_failed"] += 1
            recorder.disable()
            for bucket in recorder.buckets.values():
                bucket.clear()
            recorder.reviewed.clear()
            with self.condition:
                self.state = {**recorder.status(), "timeline":[], "saved":self.review.saved}


def terminal_reply(prompt):
    """Bound the terminal wait without accepting redirected authorization."""
    import os
    import select
    import sys
    import termios
    require(sys.stdin.isatty() and sys.stdout.isatty(), "terminal required")
    fd = sys.stdin.fileno()
    require(termios.tcgetattr(fd)[3] & termios.ICANON, "line input required")
    print(prompt, flush=True)
    if not select.select([fd], [], [], 90)[0]:
        raise TimeoutError("image prompt expired")
    line = os.read(fd, 96).decode("ascii")
    require(line.endswith("\n"), "incomplete confirmation")
    return line[:-1]


def manual_still(client, images):
    """Single manual job, same consent scope and review worker as the dashboard."""
    from diagnostic_capture import private_directory
    require(images.mode=="manual" and images.review.directory is not None, "manual policy required")
    scope = images.scope

    def current():
        sample = client.fetch("overview", scope.session)
        images.check(sample)
        return sample

    def wait_for(key):
        deadline = time.monotonic()+5
        while True:
            state = images.status()
            require(not state["closed"] and not state["drops"], "image job refused")
            if state.get(key):
                return state[key]
            if time.monotonic() >= deadline:
                raise TimeoutError("image job expired")
            time.sleep(.025)

    try:
        with private_directory(images.review.directory):
            pass
        current()
        phrase = f"allow manual {scope.wid}"
        answer = terminal_reply(
            f"PID {scope.pid}   Window {scope.wid}   Display {scope.display}\n"
            f"One sensitive image will be written to temporary private HTML. No redaction.\n"
            f"Type {phrase} within 90 seconds to capture, or press Enter to cancel.")
        if answer != phrase:
            print("Cancelled before capture.")
            return 1
        images.start(current(),consent=True)
        require(images.submit("manual"), "capture refused")
        serial = wait_for("timeline")[0]["serial"]
        require(images.submit("review",serial), "review refused")
        name = wait_for("review")
        reply = terminal_reply(
            f"Review {name} locally in the private directory.\n"
            "Enter the page's export command within 90 seconds to save pixels, or press Enter to discard.")
        if not reply:
            print("No export requested.")
        else:
            parts = reply.split()
            require(len(parts)==3 and parts[:2]==["export",str(serial)], "invalid confirmation")
            current()
            require(images.submit("export",serial,parts[2]), "export refused")
            print("Saved " + wait_for("saved"))
    except ERRORS + (KeyboardInterrupt,):
        print("Still request stopped. Inspect the private directory for residual files.")
        return 1
    finally:
        images.close()
        if images.started:
            images.worker.join(3)
    if images.worker.is_alive() or images.status()["drops"]:
        print("Cleanup unconfirmed. Inspect the private directory.")
        return 1
    print("Still session closed.")
    return 0
