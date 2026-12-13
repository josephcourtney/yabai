"""Shared qualification controller. Presentation never authorizes a mutation."""
from __future__ import annotations

from dataclasses import asdict, dataclass
from enum import Enum
import json
import math
import sys
import subprocess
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


def unique_fields(pairs):
    result = dict(pairs)
    if len(result) != len(pairs):
        raise ValueError("duplicate observation field")
    return result


def permission(id, instruction, probe, key):
    value = probe.get(key) if isinstance(probe, dict) else None
    # Older Objective-C drivers box CF Boolean as 0 or 1.
    if type(value) not in (bool, int) or value not in (0, 1):
        return Requirement(id, instruction, True, None, State.UNOBSERVABLE)
    return requirement(id, instruction, True, bool(value))


class NotReady(RuntimeError):
    pass


class Speech:
    """Bounded, nonactivating audio. Never wait for speech during a test."""
    def __init__(self, *, spawn=subprocess.Popen):
        self.spawn=spawn
        self.child=None
        self.error=None

    def say(self, message, *, final=False):
        if self.error:
            return
        try:
            if self.child is not None and self.child.poll() is None:
                self.child.terminate()
            self.child=self.spawn(["/usr/bin/say", "-r", "205", message[:350]],
                                  stdin=subprocess.DEVNULL,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
            if final:
                try:
                    self.child.wait(timeout=18)
                except subprocess.TimeoutExpired:
                    self.child.terminate()
        except (OSError, subprocess.SubprocessError) as exc:
            self.error=str(exc)


def spoken_update(record, prior):
    """Speak transitions, changed blockers and countdown milestones, not every poll."""
    phase,status=record["phase"],record["status"]
    remaining=record["remaining_s"]
    rows=record["requirements"]
    previous_phase,previous_message,previous_rows,previous_remaining,previous_status=prior or (None,None,"[]",None,None)
    if phase=="complete":
        return record["message"]
    if status=="waiting" and phase=="prepare":
        blockers=[r["instruction"] for r in rows if r["mandatory"] and r["state"] not in (State.SATISFIED,State.NOT_APPLICABLE)]
        previous_blockers=[r["instruction"] for r in json.loads(previous_rows) if r["mandatory"] and r["state"] not in ("SATISFIED","NOT_APPLICABLE")]
        if status!=previous_status or blockers!=previous_blockers or (remaining is not None and previous_remaining is not None and remaining//20!=previous_remaining//20):
            return "Countdown paused. "+(" ".join(blockers) or record["message"])
    elif status=="countdown":
        if previous_status!="countdown":
            return f"Requirements satisfied. Starting in {remaining} seconds. Do not touch the keyboard or mouse."
        if remaining is not None and previous_remaining is not None:
            crossed=[m for m in (10,5,3,2,1) if remaining<=m<previous_remaining]
            if crossed:
                return str(min(crossed))
    elif status=="ready" and previous_status!="ready":
        return "Test starting. Do not interact with the desktop."
    elif status=="failed" and (phase!=previous_phase or status!=previous_status):
        return "Test error. Do not interact until cleanup finishes. "+record["message"][:160]
    elif status in ("running","passed","submitted") and (phase!=previous_phase or status!=previous_status):
        return (phase.replace("-"," ")+". "+record["message"])[:180]
    return None


class Guide:
    def __init__(self, *, sink=None, stream=None, mode="plain", clock=time.monotonic,
                 sleep=time.sleep, audible=False, speech=None):
        self.sink = sink
        self.stream = sys.stderr if stream is None else stream
        self.mode = mode
        self.clock, self.sleep = clock, sleep
        self.started = clock()
        self.last = None
        self.audible = audible
        self.speech = speech if speech is not None else (Speech() if audible else None)

    def emit(self, phase, message, *, requirements=(), remaining=None, status=None, persist=True):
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
        if self.speech:
            speech_message=spoken_update(record,prior)
            if speech_message:
                self.speech.say(speech_message,final=phase=="complete")
            if self.speech.error:
                record["audio_error"]=self.speech.error
        if self.audible and self.mode != "json" and status in ("countdown","ready","failed","passed") and (prior is None or prior[-1]!=status):
            print("\a",end="",file=self.stream,flush=True)
        if self.sink and persist:
            self.sink(record)
        if self.mode == "json":
            print(json.dumps(record), file=self.stream, flush=True)
        elif self.mode != "quiet":
            heading = f"[{phase}] {record['message']}"
            if remaining is not None:
                heading += f" ({record['remaining_s']} s remaining)"
            print(heading, file=self.stream, flush=True)
            for row in rows:
                print(f"  {row['id']}: {row['state'].value} | expected={row['expected']} | observed={row['observed']}",
                      file=self.stream, flush=True)
                if row["state"] not in ("SATISFIED", "NOT_APPLICABLE"):
                    print(f"    {row['instruction']}", file=self.stream, flush=True)

    def finish(self,result,error=None,cleanup=None,packaging_error=None):
        clean = isinstance(cleanup,dict) and cleanup.get("result")=="passed"
        status = "failed"
        if clean and not packaging_error and not error:
            status = {"passed":"passed","passed_partial_coverage":"partial"}.get(result,"failed")
        message = {"passed":"Qualification passed.", "failed":"Qualification failed.",
                   "partial":"Partial coverage. Review outstanding checks."}[status]
        if error:
            message+=" "+str(error)[:130]+"."
        if not clean:
            message+=" Cleanup incomplete or unverified. Review the report before continuing."
        else:
            message+=" Test and cleanup finished. You may return to the terminal."
        if packaging_error:
            message+=" Evidence archive failed."
        self.emit("complete",message,status=status,persist=False)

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
    parser.add_argument("--audible", action="store_true", help="speak readiness, countdown, phase changes and final outcome using macOS say")
    parser.add_argument("--noninteractive", action="store_true", help="no countdown; same immediate safety guards")
    parser.add_argument("--screenshots", choices=("off", "window", "display", "all"), default="off",
                        help="off by default. Choose a scope to authorize capture. Display/all include broader desktop pixels.")
    parser.add_argument("--no-archive", action="store_true", help="retain private directory without archive")
