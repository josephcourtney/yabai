"""Shared qualification controller. Presentation never authorizes a mutation."""
from __future__ import annotations

from dataclasses import asdict, dataclass
from enum import Enum
import json
import math
import sys
import time


class State(str, Enum):
    SATISFIED = "SATISFIED"
    UNSATISFIED = "UNSATISFIED"
    PENDING = "PENDING"
    UNOBSERVABLE = "UNOBSERVABLE"
    NOT_APPLICABLE = "NOT_APPLICABLE"


@dataclass(frozen=True)
class Requirement:
    id: str
    instruction: str
    expected: object
    observed: object
    state: State
    mandatory: bool = True
    source: str = "qualification observer"

    @property
    def ready(self):
        return not self.mandatory or self.state in (State.SATISFIED, State.NOT_APPLICABLE)


def requirement(id, instruction, expected, observed, *, mandatory=True, source="qualification observer"):
    return Requirement(id, instruction, expected, observed,
                       State.SATISFIED if observed == expected else State.UNSATISFIED,
                       mandatory, source)


class NotReady(RuntimeError):
    pass


class Guide:
    def __init__(self, *, sink=None, stream=None, mode="plain", clock=time.monotonic,
                 sleep=time.sleep, audible=False):
        self.sink = sink
        self.stream = sys.stderr if stream is None else stream
        self.mode = mode
        self.clock, self.sleep = clock, sleep
        self.started = clock()
        self.last = None
        self.audible = audible

    def emit(self, phase, message, *, requirements=(), remaining=None, status=None):
        rows = [asdict(r) for r in requirements]
        record = {"monotonic_ns": time.monotonic_ns(), "wall_ns": time.time_ns(),
                  "elapsed_s": round(self.clock()-self.started, 3), "phase": phase,
                  "message": message, "requirements": rows,
                  "remaining_s": None if remaining is None else max(0, math.ceil(remaining)),
                  "status": status}
        key = (phase, message, json.dumps(rows, sort_keys=True), record["remaining_s"], status)
        if key == self.last:
            return
        prior = self.last
        self.last = key
        if self.audible and self.mode != "json" and status in ("countdown","ready","failed","passed") and (prior is None or prior[-1]!=status):
            print("\a",end="",file=self.stream,flush=True)
        if self.sink:
            self.sink(record)
        if self.mode == "json":
            print(json.dumps(record), file=self.stream, flush=True)
        elif self.mode != "quiet":
            heading = f"[{phase}] {message}"
            if remaining is not None:
                heading += f" ({record['remaining_s']} s remaining)"
            print(heading, file=self.stream, flush=True)
            for row in rows:
                print(f"  {row['id']}: {row['state']} | expected={row['expected']} | observed={row['observed']}",
                      file=self.stream, flush=True)
                if row["state"] not in ("SATISFIED", "NOT_APPLICABLE"):
                    print(f"    {row['instruction']}", file=self.stream, flush=True)

    def prepare(self, evaluate, *, countdown=15, stability=1, timeout=120, interval=.25):
        """Repeatedly read the SAME predicates used by the final execution guard.

        evaluate must only observe. Unknown mandatory observations never authorize.
        Returns the final requirement snapshot. Caller must recheck before mutation.
        """
        for value in (countdown, stability, timeout, interval):
            if not math.isfinite(value) or value < 0:
                raise ValueError("invalid readiness duration")
        if interval <= 0 or timeout <= 0:
            raise ValueError("readiness interval and timeout must be positive")
        deadline = self.clock() + timeout
        ready_since = None
        signature = None
        while self.clock() < deadline:
            rows = tuple(evaluate())
            now = self.clock()
            ready = bool(rows) and all(r.ready for r in rows)
            if now >= deadline:
                break
            current = json.dumps([asdict(r) for r in rows if r.mandatory],sort_keys=True)
            if not ready:
                ready_since = None
                signature = None
                self.emit("prepare", "Countdown paused; satisfy mandatory requirements",
                          requirements=rows, remaining=deadline-now, status="waiting")
            else:
                if ready_since is None or signature != current:
                    ready_since = now
                    signature = current
                elapsed = now-ready_since
                remaining = stability+countdown-elapsed
                if elapsed < stability:
                    self.emit("prepare", "Verifying stable readiness", requirements=rows,
                              remaining=remaining, status="stabilizing")
                elif remaining > 0:
                    self.emit("prepare", "Ready. Leave keyboard and mouse untouched",
                              requirements=rows, remaining=remaining, status="countdown")
                else:
                    final = tuple(evaluate())
                    final_signature=json.dumps([asdict(r) for r in final if r.mandatory],sort_keys=True)
                    if final and all(r.ready for r in final) and final_signature==signature and self.clock() < deadline:
                        self.emit("prepare", "Final guard passed", requirements=final, status="ready")
                        return final
                    ready_since = None
                    self.emit("prepare", "Final guard changed; countdown reset",
                              requirements=final, status="waiting")
            self.sleep(min(interval, max(0, deadline-self.clock())))
        self.emit("prepare", "Preparation deadline expired", status="failed")
        raise NotReady("qualification preparation deadline expired")


def add_options(parser):
    parser.add_argument("--countdown", type=float, default=15, help="continuous ready countdown in seconds")
    parser.add_argument("--prepare-timeout", type=float, default=120, help="bounded operator preparation interval")
    parser.add_argument("--progress", choices=("plain", "json", "quiet"), default="plain")
    parser.add_argument("--audible", action="store_true", help="emit terminal bell at readiness/result transitions")
    parser.add_argument("--noninteractive", action="store_true", help="no countdown; same immediate safety guards")
    parser.add_argument("--screenshots", choices=("off", "window", "display", "all"), default="window",
                        help="capture scope; display/all explicitly authorize broader desktop pixels")
    parser.add_argument("--no-archive", action="store_true", help="retain private directory without archive")
