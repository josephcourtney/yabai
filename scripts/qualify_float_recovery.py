#!/usr/bin/env python3
"""Scoped F1 live qualification; owns only a fresh inert-config daemon and fixture."""
from __future__ import annotations

import argparse
import json
import math
import os
from pathlib import Path
import re
import select
import signal
import subprocess
import sys
import time
import uuid

from qualification_build_stamp import ROOT, BINARY, STAMP, fingerprint
from qualification_evidence import Evidence, json_write
from qualification_guidance import permission, Guide, requirement, add_options
from qualify_runtime import qualification_environment, yabai_pids, find_scroot, process_executable, borders_pids
from qualify_interactive import (DRIVER, CAPTURE, Refused, Pending, run, json_run,
    dock_pid, space_for, scope, converge, inspect_before_action,
    verify_observations, verify_recovery_witness)
from qualify_zen_fixture import display_scope, inside
from measure_c2_attribution import wait_ready, stop_child

FIXTURE = ROOT / "bin/FloatQualification.app/Contents/MacOS/float-fixture"
PHASES = {
    "FQ1": "same-window automatic recovery",
    "FQ2": "persistent automatic exclusion",
    "FQ3": "explicit user floating",
    "FQ4": "manage=off rule",
    "FQ5": "scratchpad assignment",
    "FQ6": "global management toggle (isolated desktop)",
    "FQ7": "destroy/recreate; in-flight race coverage separate",
    "FQ8": "human gesture/Mission Control",
    "FQ9": "classification and recovery history",
    "FQ10": "latency and AX work comparison",
    "FQ11": "Claude and Zen application regression",
    "FQ12": "recovery with recording off",
}
AUTOMATED = ("FQ2","FQ1","FQ9","FQ3","FQ5","FQ4","FQ7","FQ12")
FIXED_REASON = 1 << 5
RQ_LABEL = "yabai-registration-qualification"


def verify_r1_history(data, pid, generation, sid, wid):
    r=data["registration"]
    if r["history_overwritten"]:
        raise Refused("registration history overwritten")
    events=[e for e in r["events"] if (e["pid"],e["application_generation"],e["sid"],e["id"])==
            (pid,generation,sid,wid)]
    index=0
    wanted=("missing","ax_found","registered")
    for e in events:
        if index<len(wanted) and e["reason"]==wanted[index]:
            index+=1
    if index!=len(wanted):
        raise Refused("no complete exact registration ledger witness")
    if any(c["id"]==wid and c["pid"]==pid for c in r["candidates"]):
        raise Refused("recovered window remains a missing candidate")
    return events


def verify_recording(start, end, expected):
    """Require both the chosen profile and its observable recorder behavior."""
    for status in (start, end):
        if (type(status.get("profile")) is not int or status["profile"] != expected or
            type(status.get("sequence")) is not int or status["sequence"] < 0):
            raise Refused("invalid recording profile or recorder sequence")
    if start["session"] != end["session"]:
        raise Refused("recording session changed")
    delta = end["sequence"] - start["sequence"]
    if (expected == 0 and delta != 0) or (expected == 2 and delta <= 0):
        raise Refused("recorder sequence contradicts requested profile")
    return {"profile":expected,"start":start["sequence"],"end":end["sequence"]}


def verify_registration_trial(history, lease, pid, generation, sid, wid, path, cause):
    witness = verify_recovery_witness(lease,pid,generation,sid,wid,path)
    if cause != "missed" or lease.get("retired_ns") != 0:
        raise Refused("wrong admission cause or retired observer")
    events = verify_r1_history(history,pid,generation,sid,wid)
    ledger = history["registration"]
    if ledger.get("history_sequence") != len(ledger["events"]) or any(
        type(row.get("seq")) is not int or row["seq"] != i
        for i,row in enumerate(ledger["events"],1)):
        raise Refused("registration ledger sequence gap")
    if any(type(e.get("ns")) is not int or e["ns"] < lease["armed_ns"] for e in events):
        raise Refused("invalid registration event time")
    suppressed = [e for e in events if e["reason"] == "qualification_suppressed"]
    registered = [e for e in events if e["reason"] == "registered"]
    if (not suppressed or len(suppressed) != lease["suppressed_count"] or
        any(not lease["suppressed_ns"] <= e["ns"] <= lease["recovered_ns"] for e in suppressed) or
        len(registered) != 1 or registered[0]["ns"] < lease["recovered_ns"]):
        raise Refused("registration ledger contradicts suppression lease")
    # A scan can detect the target before an AX callback. Require the successful
    # AX lookup after suppression and before the unique registration.
    missing = next(e for e in events if e["reason"] == "missing")
    if not any(e["reason"] == "ax_found" and
               max(suppressed[0]["seq"],missing["seq"]) < e["seq"] < registered[0]["seq"] and
               max(suppressed[0]["ns"],missing["ns"]) <= e["ns"] <= lease["recovered_ns"]
               for e in events):
        raise Refused("missing post-suppression AX lookup")
    return witness, events


def verify_registration_sample(s, tracked, snap, native, pid, titles):
    if native.get("pid") != pid:
        raise Refused("independent fixture PID changed")
    key, result = verify_observations(s,tracked,snap,native,2,set(titles),titles)
    rows = [r for r in snap["windows"] if r["id"] in titles]
    if len(rows) != 2 or any(r["generation"] <= 0 for r in rows):
        raise Refused("duplicate or invalid internal fixture identities")
    if any(w["pid"] != pid or not w.get("root-window") or w["title"] != titles[w["id"]]
           for w in result["windows"]):
        raise Refused("daemon fixture identity mismatch")
    for row in result["ax"]:
        if row["title"] != titles[row["id"]] or (row["role"],row["subrole"]) != ("AXWindow","AXStandardWindow"):
            raise Refused("fixture AX title or standard role mismatch")
        require_ax_capability(row,"move",True)
        require_ax_capability(row,"resize",True)
    result["admission_causes"] = {str(r["id"]):r["admission_cause"] for r in rows}
    return key, result


def require_ax_capability(row, name, expected):
    status, value = row.get(name+"_status"), row.get(name+"_settable")
    # CF Boolean is an unsigned char; older helpers can serialize it as 0/1.
    # Reject missing, nonbinary, string, float and unsuccessful AX responses.
    if type(status) is not int or status != 0:
        raise Pending(f"AX {name} query failed: status={status!r}, settable={value!r}")
    if type(value) not in (bool,int) or value not in (0,1):
        raise Pending(f"AX {name} response invalid: status={status!r}, settable={value!r}")
    if bool(value) is not expected:
        raise Pending(f"AX {name} capability mismatch: expected={expected}, observed={value!r}")


def cleanup_scope(visible, members, retired, bounds):
    """No foreign windows tolerated; known retiring fixture may need time to disappear."""
    known = set(retired)
    if any((w.get("pid"),w.get("id")) not in known or not inside(bounds,w["frame"]) for w in visible):
        raise Refused("foreign or out-of-display ordinary window during cleanup")
    known_ids = {wid for _,wid in known}
    if set(members)-known_ids:
        raise Refused("foreign or unresolved Space membership during cleanup")
    if visible or members:
        raise Pending("known retiring fixture has not disappeared")


def verify_sample(s, tracked, snap, native, *, pid, wid, title, origin, resizable,
                  generation=None, initial_reason=0, scratchpad=None):
    """Exact identity + independent AX/CG + effective state, never a screenshot verdict."""
    if snap.get("truncated") or snap.get("structural_violations") != 0:
        raise Refused("invalid/truncated diagnostic structure")
    if snap.get("gesture") or snap.get("mission_control"):
        raise Pending("interaction not settled")
    if snap.get("active_space") != s["id"]:
        raise Pending("active Space not settled")
    if set(tracked) != {wid} or native.get("pid") != pid or not native.get("complete"):
        raise Pending("fixture inventory not converged")
    ax, cg = native["ax"], native["cg"]
    if len(ax)!=1 or len(cg)!=1 or ax[0]["id"]!=wid or cg[0]["id"]!=wid:
        raise Pending("independent window identities not converged")
    a, c, w = ax[0], cg[0], tracked[wid]
    if a.get("title")!=title or w.get("title")!=title or w.get("pid")!=pid:
        raise Pending("exact fixture title/PID not converged")
    if (a.get("role"),a.get("subrole"))!=("AXWindow","AXStandardWindow"):
        raise Pending("fixture is not independently an AX standard window")
    require_ax_capability(a,"move",True)
    require_ax_capability(a,"resize",resizable)
    rows=[r for r in snap["windows"] if r["id"]==wid and r["pid"]==pid]
    if len(rows)!=1:
        raise Pending("diagnostic identity not converged")
    row=rows[0]
    if generation is not None and row["generation"]!=generation:
        raise Refused("fixture registration generation changed")
    leaves=[x for n in snap["nodes"] if n["sid"]==s["id"] for x in n["windows"]]
    floating=origin!="none"
    if (not row["eligible"] or not w.get("has-ax-reference") or not w.get("root-window")
        or w.get("is-floating") is not floating or row["float_origin"]!=origin
        or row["managed_space"]!=(0 if floating else s["id"])
        or leaves!=([] if floating else [wid])):
        raise Pending("effective management state/origin/tree not converged")
    if initial_reason and row["float_initial_reasons"] & initial_reason != initial_reason:
        raise Pending("missing original classification reason")
    if scratchpad is not None and w.get("scratchpad")!=scratchpad:
        raise Pending("scratchpad label not established")
    frames=[a["frame"],c["frame"],row["cached_frame"]]
    if any(len(f)!=4 or not all(math.isfinite(x) for x in f) or min(f[2:])<=0 for f in frames):
        raise Refused("invalid independent frame")
    if max(abs(f[i]-frames[0][i]) for f in frames[1:] for i in range(4))>8:
        raise Pending("AX/CG/cache frames not converged")
    if not resizable and origin=="automatic" and min(a["frame"][2:])>500:
        raise Refused("fixed fixture is not undersized")
    return (wid,row["generation"],origin,resizable,tuple(a["frame"])), {
        "space":s["id"],"window":w,"internal":row,"ax":a,"cg":c,"leaves":leaves,
        "revision":snap["revision"],"epoch":snap["epoch"]}


def verify_history(history, *, wid, generation):
    if history.get("overwritten")!=0:
        raise Refused("management history overwritten")
    rows=[r for r in history["events"] if r.get("window_id")==wid and
          r.get("window_token")==generation]
    initial=[r for r in rows if r.get("new_origin")=="automatic" and
             r.get("reasons",0)&FIXED_REASON and r.get("source")=="automatic"]
    recovery=[r for r in rows if r.get("old_origin")=="automatic" and
              r.get("new_origin")=="none" and r.get("source")=="recovery" and
              r.get("reasons")==0]
    if not initial or not recovery or initial[0]["seq"]>=recovery[-1]["seq"]:
        raise Refused("missing ordered automatic exclusion/recovery witness")
    return rows


def check_successor(old,new):
    if old["internal"]["generation"]==new["internal"]["generation"]:
        raise Refused("recreated window retained old generation")


class Fixture:
    def __init__(self, display, nonce, log):
        self.p=subprocess.Popen([str(FIXTURE),str(display),nonce],stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,stderr=log,bufsize=0)
        self.buffer=b""
        self.current=None

    def read(self, command, timeout=8):
        end=time.monotonic()+timeout
        while b"\n" not in self.buffer:
            remaining=end-time.monotonic()
            if remaining<=0 or not select.select([self.p.stdout],[],[],remaining)[0]:
                raise Refused("fixture response deadline")
            chunk=os.read(self.p.stdout.fileno(),4096)
            if not chunk:
                raise Refused("fixture response EOF")
            self.buffer+=chunk
            if len(self.buffer)>8192:
                raise Refused("fixture reply exceeds cap")
        raw,self.buffer=self.buffer.split(b"\n",1)
        row=json.loads(raw)
        if row.get("command")!=command or row.get("pid")!=self.p.pid:
            raise Refused("fixture command acknowledgement mismatch")
        self.current=row
        return row

    def send(self, command):
        if self.p.poll() is not None:
            raise Refused("fixture exited")
        self.p.stdin.write((command+"\n").encode())
        self.p.stdin.flush()
        return self.read(command)


class Session:
    def __init__(self,a,out):
        self.a,self.out=a,out
        self.nonce=uuid.uuid4().hex
        self.report={"schema":1,"kind":"float-recovery","result":"incomplete",
            "phases":{k:{"description":v,"result":"pending"} for k,v in PHASES.items()},
            "source":{"id":a.space_id,"index":a.space_index,"display_id":a.display_id},
            "actions":[]}
        self.evidence=Evidence(out,CAPTURE,a.screenshots)
        self.guide=Guide(sink=self.evidence.event,mode=a.progress,audible=a.audible)
        self.daemon=self.fixture=None
        self.dock=self.session=self.topology=self.original=None
        self.provisioned=False
        self.inset_pending=False
        self.rule_label="yabai-fq-"+self.nonce
        self.scratch_label="yabai-fq-scratch-"+self.nonce
        self.active_phase=None
        self.log_files=[]
        self.retired=set()
        self.expected_label=""
        self.registration_only=getattr(a,"registration_only",False)
        if self.registration_only:
            self.report["kind"]="registration-recovery"
            self.report["phases"]={
                "RQ1":{"description":"exact non-Zen suppressed creation recovered","result":"pending"},
                "RQ2":{"description":"same scenario with recording off","result":"pending"},
                "RQ3":{"description":"real Tart/Obsidian launch and relaunch","result":"pending"},
                "RQ4":{"description":"transient AX errors and adversarial lifecycle/performance","result":"pending"},
            }

    def checkpoint(self):
        json_write(self.out/"report.json",self.report)

    def query(self,*args):
        return json_run(BINARY,"-m",*args)

    def command(self,*args):
        self.report["actions"].append({"argv":list(map(str,args)),"time_ns":time.monotonic_ns()})
        self.checkpoint()
        return run(BINARY,"-m",*args)

    def identity(self, *, check_fixture=True):
        if (not self.daemon or self.daemon.poll() is not None or
            yabai_pids()!=[self.daemon.pid] or process_executable(self.daemon.pid)!=BINARY.resolve()
            or find_scroot() or borders_pids() or dock_pid()!=self.dock):
            raise Refused("daemon/Dock/external window manager identity changed")
        if check_fixture and self.fixture and (self.fixture.p.poll() is not None or
            process_executable(self.fixture.p.pid)!=FIXTURE.resolve()):
            raise Refused("fixture process identity changed")
        status=self.query("diagnostics","--status")
        if status["session"]!=self.session or status["critical_overflow"] or status["rejected_ipc"]:
            raise Refused("diagnostic session or queue integrity changed")
        return status

    def desktop(self):
        raw=json_run(DRIVER,"desktop",timeout=3)
        target,bounds,topology,windows=display_scope(raw,self.a.display_id)
        if self.topology is not None and topology!=self.topology:
            raise Refused("display topology changed")
        return target,bounds,topology,windows

    def space(self):
        s=space_for(self.query("query","--spaces"),self.a.space_index,self.a.space_id)
        if self.topology is not None:
            displays=self.query("query","--displays")
            matches=[d for d in displays if d["id"]==self.a.display_id]
            if len(matches)!=1 or matches[0]["index"]!=s["display"]:
                raise Refused("disposable Space moved to another display")
        return s

    def prepare(self):
        self.identity()
        s=self.space()
        _,_,topology,windows=self.desktop()
        display=self.query("query","--displays")
        matches=[d for d in display if d["id"]==self.a.display_id]
        correct=len(matches)==1 and s["display"]==matches[0]["index"]
        return [
            requirement("display","Choose the exact disposable display and Space",True,correct),
            requirement("empty","Remove all windows from the target Space",0,len(s["windows"])),
            requirement("cg_empty","No ordinary window may intersect the test display",0,len(windows)),
            requirement("visible","Select the target Space on its display",True,s.get("is-visible") is True),
            requirement("focus","Click the empty desktop on the target display; terminal can remain on another display",True,s.get("has-focus") is True),
            requirement("label","Choose an unlabeled disposable Space","",s.get("label","")),
            requirement("layout","Use BSP or permit temporary BSP provisioning",True,s["type"]=="bsp" or self.a.provision_empty),
            permission("accessibility","Authorize the signed qualification UI driver",json_run(DRIVER,"probe"),"ax_trusted"),
        ]

    def guard(self, *, empty=False, allow_float_layout=False, cleanup=False):
        self.identity()
        s=self.space()
        if (not s.get("is-visible") or (not cleanup and not s.get("has-focus"))
            or s.get("label","")!=self.expected_label or (s["type"]!="bsp" and not allow_float_layout)):
            raise Refused("target Space focus/visibility/label/layout changed")
        _,bounds,_,visible=self.desktop()
        pid=self.fixture.p.pid if self.fixture else -1
        blocked=[w for w in visible if w["pid"]!=pid or not inside(bounds,w["frame"])]
        if blocked:
            # Cleanup can remove the evidence. Retain the original CG read
            # without titles or pixels, separately from the later inventory.
            self.report.setdefault("scope_refusal",{
                "time_ns":time.monotonic_ns(),"space_id":s["id"],"bounds":bounds,
                "fixture_pid":pid,"blocked_count":len(blocked),
                "windows":[{"id":w["id"],"pid":w["pid"],"frame":w["frame"],
                            "foreign":w["pid"]!=pid,"outside":not inside(bounds,w["frame"])}
                           for w in blocked[:64]]})
            raise Refused("foreign or out-of-display ordinary window")
        tracked=scope(s,self.query("query","--windows"),pid)
        if empty and (tracked or visible):
            raise Pending("target Space not empty")
        return s,tracked

    def padding(self):
        data=self.query("diagnostics","--snapshot")
        snap=data["snapshot"]
        views=[v for v in snap["views"] if v["sid"]==self.a.space_id]
        if (data["session"]!=self.session or snap["truncated"] is not False or
            snap["structural_violations"]!=0 or len(views)!=1 or
            not views[0]["flags"] & 0x080): # VIEW_ENABLE_PADDING
            raise Refused("unverified empty Space padding")
        root=views[0]["root"]
        if type(root) is not int or not 0<=root<len(snap["nodes"]):
            raise Refused("missing empty BSP root")
        node=snap["nodes"][root]
        if (node["sid"]!=self.a.space_id or node["windows"]!=[] or node["count"]!=0
            or any(node[k]!=-1 for k in ("parent","left","right"))):
            raise Refused("expected an empty BSP root")
        values=views[0]["padding"]
        if len(values)!=4 or any(type(v) is not int for v in values):
            raise Refused("invalid padding evidence")
        return values

    def inset(self, *, restore=False):
        # Only accept symmetric values. The CLI and snapshot order differ.
        guard=self.cleanup_guard if restore else lambda:self.guard(empty=True)
        guard()
        before=self.padding()
        if restore and before==[0]*4:
            self.inset_pending=False
            return
        if before!=[2 if restore else 0]*4:
            raise Refused("unexpected original or changed fixture padding")
        guard()
        self.inset_pending=True
        target=0 if restore else 2
        self.command("space",self.a.space_index,"--padding","abs:"+":".join([str(target)]*4))
        guard()
        if self.padding()!=[target]*4:
            raise Refused("fixture padding did not verify")
        self.report["padding_restored" if restore else "fixture_inset"]=target
        self.inset_pending=not restore

    def start(self):
        if yabai_pids() or find_scroot() or borders_pids():
            raise Refused("stop the production daemon and borders/Scroot explicitly; no automatic service changes")
        run(sys.executable,ROOT/"scripts/qualify_runtime.py","preflight",timeout=65)
        run("codesign","--verify","--strict",FIXTURE.parents[2])
        self.dock=dock_pid()
        self.report["build"]=json.loads(STAMP.read_text())
        self.report["fixture_sha256"]=fingerprint(FIXTURE)
        self.report["driver_sha256"]=fingerprint(DRIVER)
        env=qualification_environment(registration=self.registration_only)
        log=(self.out/"daemon.stderr").open("wb"); self.log_files.append(log)
        self.daemon=subprocess.Popen([str(BINARY),"--diagnostic","--config",
            str(ROOT/"scripts/qualification.yabairc")],stdout=subprocess.DEVNULL,stderr=log,env=env)
        wait_ready(self.daemon,BINARY,evidence=self.report.setdefault("startup",{}))
        status=self.query("diagnostics","--status")
        self.session=status["session"]
        self.report["initial_status"]=status
        if status["profile"]!=2 or self.query("rule","--list") or run(BINARY,"-m","config","manage").strip()!="on":
            raise Refused("fresh standard diagnostic daemon with no rules and management on required")
        self.report["capture_probe"]=self.evidence.probe()
        self.checkpoint()
        self.guide.prepare(self.prepare,countdown=0 if self.a.noninteractive else self.a.countdown,
                           timeout=self.a.prepare_timeout)
        self.topology=self.desktop()[2]
        s,_=self.guard(empty=True,allow_float_layout=True)
        self.original=s["type"]
        self.report["original_layout"]=self.original
        self.checkpoint()
        if self.original!="bsp":
            if not self.a.provision_empty:
                raise Refused("explicit temporary BSP provisioning required")
            self.provisioned=True
            self.command("space",self.a.space_index,"--layout","bsp")
        self.guard(empty=True)
        if self.a.fixture_inset:
            self.inset()
        if self.registration_only:
            if not self.a.provision_empty:
                raise Refused("registration-only requires explicit --provision-empty label authorization")
            if any(s.get("label")==RQ_LABEL for s in self.query("query","--spaces")):
                raise Refused("registration qualification label is already in use")
            self.command("space",self.a.space_index,"--label",RQ_LABEL)
            self.expected_label=RQ_LABEL
            self.guard(empty=True)
        log=(self.out/"fixture.stderr").open("wb");self.log_files.append(log)
        self.fixture=Fixture(self.a.display_id,self.nonce,log)
        self.fixture.read("ready")
        self.guard(empty=True)

    def fixture_action(self, command, *, empty=False):
        self.guard(empty=empty)
        self.report["actions"].append({"fixture":command,"time_ns":time.monotonic_ns()})
        self.checkpoint()
        previous=self.fixture.current
        row=self.fixture.send(command)
        if command=="close" and previous and previous.get("id",0)>0:
            self.retired.add((self.fixture.p.pid,previous["id"]))
        if command in ("fixed","normal","second"):
            serial=len(self.report.get("created",[]))+1
            if type(row["id"]) is not int or row["id"]<=0 or row["title"]!=f"yabai-fq-{self.nonce}-{serial}":
                raise Refused("fixture creation acknowledgement invalid")
            self.report.setdefault("created",[]).append({"id":row["id"],"title":row["title"],
                "pid":self.fixture.p.pid,"command":command,"ack_ns":time.monotonic_ns()})
            self.checkpoint()
        return row

    def sample(self, fixture, origin, resizable, *, generation=None, initial_reason=0,scratchpad=None):
        s,tracked=self.guard()
        native=inspect_before_action(self.fixture.p.pid)
        snap=self.query("diagnostics","--snapshot")
        if snap["session"]!=self.session:
            raise Refused("snapshot session changed")
        wid=fixture["id"]
        # Preserve the exact independent read even if validation raises Pending.
        witness={"phase":self.active_phase,"time_ns":time.monotonic_ns(),
            "expected":{"id":wid,"origin":origin,"resizable":resizable,"generation":generation},
            "native":native,"tracked":tracked.get(wid),
            "internal":[r for r in snap["snapshot"]["windows"] if r["id"]==wid],
            "space":{"id":s["id"],"members":s["windows"]},
            "snapshot_revision":snap["snapshot"]["revision"]}
        self.report["last_observation"]=witness
        try:
            result=verify_sample(s,tracked,snap["snapshot"],native,pid=self.fixture.p.pid,
                wid=wid,title=fixture["title"],origin=origin,resizable=resizable,
                generation=generation,initial_reason=initial_reason,scratchpad=scratchpad)
        except (Pending,Refused) as exc:
            self.evidence.event({"kind":"fixture-observation","result":"unverified",
                "reason":str(exc),**witness})
            raise
        self.evidence.event({"kind":"fixture-observation","result":"verified",**witness})
        return result

    def capture(self,stage,result):
        try:
            self.guard()
            self.evidence.capture(stage,pid=self.fixture.p.pid,
                windows=[result["window"]],context={"phase":self.active_phase,"space":self.a.space_id})
        except (Refused,Pending,OSError,ValueError,subprocess.SubprocessError) as exc:
            self.evidence._record({"stage":stage,"status":"unavailable","reason":str(exc)[:200]})

    def phase(self,key,message):
        self.active_phase=key
        self.report["phases"][key].update(result="running",message=message)
        self.guide.emit(key,message,status="running")
        self.checkpoint()

    def finish_phase(self,key,**data):
        self.report["phases"][key].update(result="passed",**data)
        self.guide.emit(key,"Verified",status="passed")
        self.checkpoint()

    def await_state(self,fixture,origin,resizable,**kwargs):
        result,timing=converge(lambda:self.sample(fixture,origin,resizable,**kwargs),timeout=25)
        result["convergence"]=timing
        self.capture(self.active_phase+"-"+origin,result)
        return result

    def hold(self,fixture,origin,resizable,seconds=12,**kwargs):
        first=None
        previous=time.monotonic()
        durations=[]
        max_gap=0
        while True:
            start=time.monotonic()
            # A missing or contradictory observation invalidates the hold,
            # rather than silently restarting its clock.
            self.sample(fixture,origin,resizable,**kwargs)
            completed=time.monotonic()
            gap=completed-previous
            # More than three polling intervals blind cannot witness continuity.
            if gap>1.8:
                raise Refused(f"hold observation gap of {gap:.3f}s "
                              f"(wait {start-previous:.3f}s, probe {completed-start:.3f}s)")
            max_gap=max(max_gap,gap)
            previous=completed
            durations.append(round((completed-start)*1000,3))
            if first is None:
                first=completed
            elif completed-first>=seconds:
                break
            # Space starts by at least 600 ms. A slow read already consumed
            # its interval. Do not add another full sleep or queue catch-up.
            delay=.6-(completed-start)
            if delay>0:
                time.sleep(delay)
        return {"samples":len(durations),"minimum_seconds":seconds,"observation_ms":durations,
                "span_seconds":completed-first,"max_gap_seconds":max_gap}

    def close(self):
        self.fixture_action("close")
        converge(lambda:((),self.guard(empty=True)),timeout=15)

    def exact_window_command(self,fixture,origin,resizable,*args,**kwargs):
        # Independent exact AX/CG + managed-state witness before each mutation.
        self.sample(fixture,origin,resizable,**kwargs)
        return self.command("window",fixture["id"],*args)

    def history(self):
        data=self.query("diagnostics","--management-history")
        if data["session"]!=self.session:
            raise Refused("history session changed")
        return data

    def registration_scenario(self):
        off=self.a.recording_off
        key="RQ2" if off else "RQ1"
        self.phase(key,"Create a native standard window, then suppress exactly one later creation notification")
        if off:
            self.command("diagnostics","--profile","off")
        expected_profile=0 if off else 2
        recording_start=self.identity()
        if recording_start["profile"]!=expected_profile:
            raise Refused("wrong recording profile")
        first=self.fixture_action("normal",empty=True)
        before=self.await_state(first,"none",True)
        if before["internal"]["admission_cause"] not in ("launch","ax_created"):
            raise Refused("anchor did not exercise ordinary admission")
        self.retired.add((self.fixture.p.pid,first["id"]))
        pid=self.fixture.p.pid
        generation=before["internal"]["application_generation"]
        if not generation:
            raise Refused("missing fixture application generation")
        self.guard()
        arm=self.query("diagnostics","--qualification-arm-recovery",pid)
        if not arm.get("armed") or arm.get("pid")!=pid or arm.get("sid")!=self.a.space_id:
            raise Refused("fixture suppression lease was not established")
        self.report["armed"]={**arm,"application_generation":generation,"anchor_id":first["id"]}
        self.checkpoint()
        second=self.fixture_action("second")
        if second["id"]==first["id"]:
            raise Refused("duplicate fixture identity")
        titles={first["id"]:first["title"],second["id"]:second["title"]}
        def observe():
            s,tracked=self.guard()
            native=inspect_before_action(pid)
            snap=self.query("diagnostics","--snapshot")
            if snap["session"]!=self.session:
                raise Refused("snapshot session changed")
            self.report["last_observation"]={"native":native,"space":s,"tracked":tracked}
            self.evidence.event({"kind":"registration-observation","native":native,
                                 "tracked":list(tracked),"space":s["id"]})
            return verify_registration_sample(s,tracked,snap["snapshot"],native,pid,titles)
        result,timing=converge(observe,timeout=25)
        if result["generations"][str(first["id"])]!=before["internal"]["generation"]:
            raise Refused("anchor window generation changed")
        if any(g!=generation for g in result["application_generations"].values()):
            raise Refused("fixture application incarnation changed")
        status=self.identity()
        # Save the exact final witness before any validation can refuse it.
        self.report["registration_witness"]={
            "pid":pid,"application_generation":generation,"sid":self.a.space_id,
            "window_id":second["id"],"creation_path":result["creation_paths"][str(second["id"])],
            "admission_cause":result["admission_causes"][str(second["id"])],
            "lease":status["qualification_recovery"],"status":status,"recording_start":recording_start}
        self.checkpoint()
        history=self.query("diagnostics","--registration-history")
        if history["session"]!=self.session:
            raise Refused("registration history session changed")
        json_write(self.out/"registration-history.json",history)
        recording=verify_recording(recording_start,status,expected_profile)
        witness,events=verify_registration_trial(history,status["qualification_recovery"],pid,generation,
            self.a.space_id,second["id"],result["creation_paths"][str(second["id"])],
            result["admission_causes"][str(second["id"])])
        self.guard()
        self.evidence.capture(key+"-recovered",pid=pid,windows=result["windows"],
            context={"phase":key,"space":self.a.space_id})
        self.finish_phase(key,before=before,after=result,convergence=timing,witness=witness,
                          history=events,recording_profile=expected_profile,recording=recording)
        self.report["result"]="passed_partial_coverage"
        self.checkpoint()

    def scenario(self):
        if self.registration_only:
            return self.registration_scenario()
        self.phase("FQ2","Create a real small fixed-size standard window and hold exclusion")
        f=self.fixture_action("fixed",empty=True)
        before=self.await_state(f,"automatic",False,initial_reason=FIXED_REASON)
        gen=before["internal"]["generation"]
        hold=self.hold(f,"automatic",False,generation=gen,initial_reason=FIXED_REASON)
        self.finish_phase("FQ2",before=before,hold=hold)

        self.phase("FQ1","Enable resize on the same AppKit window; no daemon management command")
        self.sample(f,"automatic",False,generation=gen,initial_reason=FIXED_REASON)
        unlocked=self.fixture_action("unlock")
        if unlocked["id"]!=f["id"] or unlocked["title"]!=f["title"]:
            raise Refused("AppKit changed fixture window identity; cannot prove same-window recovery")
        after=self.await_state(f,"none",True,generation=gen,initial_reason=FIXED_REASON)
        self.finish_phase("FQ1",before=before,after=after)

        self.phase("FQ9","Require ordered initial and recovery decisions for the exact generation")
        hist=self.history()
        json_write(self.out/"management-history.json",hist)
        transitions=verify_history(hist,wid=f["id"],generation=gen)
        self.finish_phase("FQ9",transitions=transitions)

        self.phase("FQ3","Explicitly float the recovered window; verify it remains excluded")
        self.exact_window_command(f,"none",True,"--toggle","float",generation=gen)
        user=self.await_state(f,"user",True,generation=gen)
        hold=self.hold(f,"user",True,generation=gen)
        self.finish_phase("FQ3",state=user,hold=hold)
        self.close()

        self.phase("FQ5","Assign an exact normal fixture window to a unique scratchpad")
        f=self.fixture_action("normal",empty=True)
        normal=self.await_state(f,"none",True)
        gen=normal["internal"]["generation"]
        self.exact_window_command(f,"none",True,"--scratchpad",self.scratch_label,generation=gen)
        scratch=self.await_state(f,"scratchpad",True,generation=gen,scratchpad=self.scratch_label)
        hold=self.hold(f,"scratchpad",True,generation=gen,scratchpad=self.scratch_label)
        self.finish_phase("FQ5",state=scratch,hold=hold)
        self.close()

        self.phase("FQ4","Register a new normal window under an exact fixture-only manage=off rule")
        self.guard(empty=True)
        # The next fixture title is deterministic, unique to this process.
        title="yabai-fq-"+self.nonce+"-3"
        self.command("rule","--add","label="+self.rule_label,
                     "app=^"+re.escape(normal["window"]["app"])+"$",
                     "title=^"+title+"$","manage=off")
        f=self.fixture_action("normal",empty=True)
        if f["title"]!=title:
            raise Refused("fixture sequence mismatch")
        rule=self.await_state(f,"rule",True)
        hold=self.hold(f,"rule",True,generation=rule["internal"]["generation"])
        self.finish_phase("FQ4",state=rule,hold=hold)
        self.close()
        self.guard(empty=True)
        self.command("rule","--remove",self.rule_label)
        if self.query("rule","--list"):
            raise Refused("unexpected rule inventory")

        self.phase("FQ7","Destroy an excluded window and verify distinct successor identity")
        old=self.fixture_action("fixed",empty=True)
        old_state=self.await_state(old,"automatic",False,initial_reason=FIXED_REASON)
        self.close()
        new=self.fixture_action("normal",empty=True)
        new_state=self.await_state(new,"none",True)
        check_successor(old_state,new_state)
        hold=self.hold(new,"none",True,generation=new_state["internal"]["generation"],seconds=6)
        self.report["phases"]["FQ7"].update(result="partial",old=old_state,new=new_state,hold=hold,
            limitation="destroy/recreate verified; no deterministic in-flight observation barrier")
        self.checkpoint()
        self.close()

        self.phase("FQ12","Disable recording; repeat same-window automatic recovery")
        self.guard(empty=True)
        self.command("diagnostics","--profile","off")
        status=self.identity()
        if status["profile"]!=0:
            raise Refused("recording did not disable")
        f=self.fixture_action("fixed",empty=True)
        before=self.await_state(f,"automatic",False,initial_reason=FIXED_REASON)
        gen=before["internal"]["generation"]
        unlocked=self.fixture_action("unlock")
        if unlocked["id"]!=f["id"] or unlocked["title"]!=f["title"]:
            raise Refused("AppKit changed fixture identity")
        after=self.await_state(f,"none",True,generation=gen,initial_reason=FIXED_REASON)
        recording=verify_recording(status,self.identity(),0)
        self.finish_phase("FQ12",before=before,after=after,recording=recording)
        self.close()
        self.command("diagnostics","--profile","standard")
        self.report["final_status"]=self.identity()
        self.report["phases"]["FQ10"].update(result="pending",
            limitation="hold observation latencies retained; no controlled baseline or per-probe attribution")
        self.report["result"]="passed_partial_coverage"
        self.checkpoint()

    def save_failure_evidence(self):
        # A refused screenshot or failed read must not erase the independent
        # ledger. Never probe a replaced daemon or save a different session.
        errors = {}
        if self.daemon and self.daemon.poll() is None:
            for name in ("status","registration-history","management-history","snapshot"):
                try:
                    status=self.identity(check_fixture=False)
                    data=status if name=="status" else self.query("diagnostics","--"+name)
                    if data.get("session")!=self.session:
                        raise Refused("failure evidence session changed")
                    json_write(self.out/("failure-"+name+".json"),data)
                except Exception as exc:
                    errors[name]=str(exc)[:400]
        if self.fixture and self.fixture.current and self.fixture.current.get("id"):
            try:
                _,tracked=self.guard()
                pid=self.fixture.p.pid
                titles={w["id"]:w["title"] for w in self.report.get("created",[])}
                current=self.fixture.current["id"]
                if current not in tracked or not set(tracked).issubset(titles):
                    raise Refused("fixture inventory unverified for failure capture")
                native=inspect_before_action(pid)
                if (native.get("pid")!=pid or not native.get("complete") or
                    len(native["ax"])!=len(tracked) or len(native["cg"])!=len(tracked) or
                    {w["id"] for w in native["cg"]}!=set(tracked) or
                    {w["id"]:w["title"] for w in native["ax"]}!={wid:titles[wid] for wid in tracked} or
                    any(w["title"]!=titles[wid] for wid,w in tracked.items())):
                    raise Refused("independent identity unverified for failure capture")
                self.guard()
                self.evidence.capture("failure",pid=pid,windows=list(tracked.values()),
                    context={"phase":self.active_phase,"space":self.a.space_id})
            except Exception as exc:
                errors["capture"]=str(exc)[:400]
        if errors:
            self.report["failure_evidence_errors"]=errors

    def retirement(self):
        armed=self.report["armed"]
        witness=self.identity()["qualification_recovery"]
        if (witness["pid"],witness["generation"],witness["sid"])!=(
            armed["pid"],armed["application_generation"],armed["sid"]):
            raise Refused("observer retirement identity changed")
        if not witness["retired_ns"]:
            raise Pending("exact observer retirement not yet witnessed")
        if witness["retired_ns"] < max(witness["armed_ns"],witness["recovered_ns"]):
            raise Refused("observer retirement ordering invalid")
        return witness["retired_ns"],witness

    def cleanup_guard(self):
        self.identity()
        s=self.space()
        _,bounds,_,visible=self.desktop()
        # No titles or screenshots of foreign windows needed for this witness.
        rows=[{k:w.get(k) for k in ("id","pid","frame","alpha")} for w in visible[:64]]
        witness={"space":{"id":s["id"],"index":s["index"],"type":s["type"],
                          "label":s.get("label"),"visible":s.get("is-visible"),
                          "members":s["windows"][:128]},
                 "visible_windows":rows,"visible_count":len(visible),
                 "member_count":len(s["windows"]),"retired":sorted(self.retired)}
        self.report["last_cleanup_observation"]=witness
        self.evidence.event({"kind":"cleanup-observation",**witness})
        if not s.get("is-visible") or s.get("label","")!=self.expected_label or s["type"] not in ("bsp",self.original):
            raise Refused("target Space visibility/label/layout changed during cleanup")
        # Confirm the daemon's current owner if a retiring ID still appears in
        # the Space: an ID reused by an unrelated process is not ours.
        if s["windows"]:
            owners={w["id"]:w["pid"] for w in self.query("query","--windows")}
            if any((owners.get(wid),wid) not in self.retired for wid in s["windows"]):
                raise Refused("foreign or unresolved daemon Space member during cleanup")
        cleanup_scope(visible,s["windows"],self.retired,bounds)
        return (),s

    def cleanup(self):
        errors=[]
        # Close gracefully through the owned fixture's private command channel.
        # No synthetic input or actions directed at unrelated applications.
        if self.fixture:
            f=self.fixture
            if f.current and f.current.get("id",0)>0:
                self.retired.add((f.p.pid,f.current["id"]))
            try:
                if f.p.poll() is None:
                    try:
                        f.send("quit")
                        f.p.wait(timeout=5)
                    except (OSError,ValueError,Refused,subprocess.SubprocessError):
                        stop_child(f.p)
                if f.p.poll() is None:
                    raise Refused("owned fixture did not exit")
            except Exception as exc:
                errors.append("fixture: "+str(exc))
            self.fixture=None
        restored=not self.provisioned
        label_restored=not self.expected_label
        if self.daemon and self.daemon.poll() is not None:
            errors.append("owned daemon exited before cleanup")
        elif self.daemon:
            try:
                if self.provisioned or self.expected_label or self.retired or self.inset_pending:
                    converge(self.cleanup_guard,timeout=12)
                    self.cleanup_guard()
                if self.inset_pending:
                    self.inset(restore=True)
                if self.provisioned:
                    self.command("space",self.a.space_index,"--layout",self.original)
                    _,s=self.cleanup_guard()
                    if s["type"]!=self.original:
                        raise Refused("restored layout did not verify")
                    restored=True
                if self.expected_label:
                    self.cleanup_guard()
                    self.command("space",self.a.space_index,"--label")
                    self.expected_label=""
                    self.cleanup_guard()
                    label_restored=True
            except Exception as exc:
                errors.append("Space restoration incomplete: "+str(exc))
            if self.report.get("armed"):
                try:
                    witness,timing=converge(self.retirement,timeout=10)
                    self.report["observer_retirement"]={"witness":witness,"polling":timing}
                except Exception as exc:
                    errors.append("observer retirement: "+str(exc))
            try:
                stop_child(self.daemon)
            except Exception as exc:
                errors.append("daemon: "+str(exc))
        if not restored:
            errors.append("Space layout restoration could not be verified")
        if not label_restored:
            errors.append("Space label restoration could not be verified")
        for log in self.log_files:
            log.close()
        return {"result":"failed" if errors else "passed","errors":errors,
                "original_layout":self.original,"layout_restored":restored,"label_restored":label_restored}


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--space-index",type=int,required=True)
    p.add_argument("--space-id",type=int,required=True)
    p.add_argument("--display-id",type=int,required=True)
    p.add_argument("--output",type=Path,required=True)
    p.add_argument("--allow-ui",action="store_true")
    p.add_argument("--provision-empty",action="store_true")
    p.add_argument("--fixture-inset",action="store_true",
                   help="temporarily inset an empty zero-padding BSP Space by two points for CG borders")
    p.add_argument("--registration-only",action="store_true")
    p.add_argument("--recording-off",action="store_true")
    add_options(p)
    a=p.parse_args()
    if sys.platform!="darwin" or not a.allow_ui:
        p.error("macOS and explicit --allow-ui required")
    if a.recording_off and not a.registration_only:
        p.error("--recording-off requires --registration-only")
    if a.fixture_inset and not a.provision_empty:
        p.error("--fixture-inset requires --provision-empty")
    if min(a.space_index,a.space_id,a.display_id)<1:
        p.error("positive exact Space and display IDs required")
    if not (math.isfinite(a.countdown) and math.isfinite(a.prepare_timeout) and
            0<=a.countdown<=300 and 0<a.prepare_timeout<=900):
        p.error("invalid preparation duration")
    if not DRIVER.is_file() or not FIXTURE.is_file():
        p.error("run just build-qualification-helpers and just build-float-fixture")
    os.umask(0o077)
    out=a.output.resolve()
    out.mkdir(mode=0o700,parents=False,exist_ok=False)
    s=Session(a,out)
    def interrupted(*_):
        raise KeyboardInterrupt
    signal.signal(signal.SIGTERM,interrupted)
    s.checkpoint()
    try:
        s.start()
        s.scenario()
    except (Exception,KeyboardInterrupt) as exc:
        s.report["result"]="failed"
        s.report["error"]=str(exc) or type(exc).__name__
        if s.active_phase:
            s.report["phases"][s.active_phase].update(result="failed",error=s.report["error"])
        try:
            s.guide.emit("failure",s.report["error"],status="failed")
        except OSError as progress_error:
            s.report["progress_error"]=str(progress_error)
        s.save_failure_evidence()
    finally:
        try:
            s.guide.emit("cleanup","Stopping owned fixture and daemon only",status="running")
        except OSError as exc:
            s.report["progress_error"]=str(exc)
        s.report["cleanup"]=s.cleanup()
        if s.report["cleanup"]["result"]!="passed":
            s.report["result"]="failed"
        s.checkpoint()
        try:
            archive=s.evidence.finalize(s.report,archive=not a.no_archive)
            if archive: print("Evidence archive:",archive,flush=True)
        except (Exception,KeyboardInterrupt) as exc:
            s.report["packaging_error"]=str(exc) or type(exc).__name__
            s.report["result"]="failed"
            s.checkpoint()
        s.guide.finish(s.report["result"],s.report.get("error"),s.report["cleanup"],s.report.get("packaging_error"))
        print(s.report["result"],out/"report.json",flush=True)
    return 0 if s.report["result"]=="passed_partial_coverage" else 1


if __name__=="__main__":
    raise SystemExit(main())
