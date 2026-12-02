"""Bounded, privacy-preserving stderr stage collector for local qualification."""
from collections import deque
from threading import Lock, Thread

STAGES = frozenset(["root_check","accessibility_check","space_mode_check","storage_init","lock","event_loop_init","workspace_init","process_manager_init","display_manager_init","mouse_handler_init","window_manager_init","space_manager_begin","window_manager_begin","message_loop_begin","diagnostics_init","event_loop_activate","config_exec","run_loop"])
PREFIX = b"YABAI_STARTUP_STAGE "
KNOWN_FAILURES = {
    b"yabai: could not access accessibility features! abort..": "accessibility_denied",
    b"yabai: 'display has separate spaces' is disabled! abort..": "separate_spaces_disabled",
    b"yabai: could not acquire lock-file! abort..": "lock_failed",
    b"yabai: running as root is not allowed! abort..": "root_refused",
    b"yabai: could not start message loop! abort..": "message_loop_failed",
}
MAX_LINE = 256
MAX_EVENTS = 64

class StartupEvidence:
    def __init__(self, stream):
        self.stream = stream
        self.lock = Lock()
        self.events = deque(maxlen=MAX_EVENTS)
        self.total = 0
        self.unrecognized = 0
        self.oversize = 0
        self.thread = Thread(target=self._drain, daemon=True)
        self.thread.start()

    def _line(self, line):
        with self.lock:
            self._record_line(line)

    def _record_line(self, line):
        if line.startswith(PREFIX):
            name = line[len(PREFIX):].decode("ascii", errors="replace")
            if name in STAGES:
                self.events.append({"stage":name})
                self.total += 1
                return
        if line in KNOWN_FAILURES:
            self.events.append({"failure":KNOWN_FAILURES[line]})
            self.total += 1
            return
        self.unrecognized += 1

    def _drain(self):
        line = bytearray()
        dropping = False
        while True:
            chunk = self.stream.read(4096)
            if not chunk:
                if line and not dropping:
                    self._line(bytes(line))
                return
            for byte in chunk:
                if byte == 10:
                    if not dropping:
                        self._line(bytes(line))
                    line.clear()
                    dropping = False
                elif not dropping:
                    if len(line) == MAX_LINE:
                        with self.lock:
                            self.oversize += 1
                        line.clear()
                        dropping = True
                    else:
                        line.append(byte)

    def finish(self):
        # The caller must stop/reap its owned daemon first. A descendant
        # retaining stderr must not block qualification indefinitely.
        self.thread.join(timeout=1)
        complete = not self.thread.is_alive()
        with self.lock:
            return {"events":list(self.events), "total":self.total,
                    "omitted":max(0,self.total-MAX_EVENTS),
                    "unrecognized_lines":self.unrecognized,
                    "oversize_lines":self.oversize, "complete":complete}
