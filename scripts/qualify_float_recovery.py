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
from qualification_guidance import Guide, requirement, add_options
from qualify_runtime import yabai_pids, find_scroot, process_executable, borders_pids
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

    def identity(self):
        if (not self.daemon or self.daemon.poll() is not None or
            yabai_pids()!=[self.daemon.pid] or process_executable(self.daemon.pid)!=BINARY.resolve()
            or find_scroot() or borders_pids() or dock_pid()!=self.dock):
            raise Refused("daemon/Dock/external window manager identity changed")
        if self.fixture and (self.fixture.p.poll() is not None or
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
        return space_for(self.query("query","--spaces"),self.a.space_index,self.a.space_id)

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
            requirement("accessibility","Authorize the signed qualification UI driver",True,bool(json_run(DRIVER,"probe").get("ax_trusted"))),
        ]

    def guard(self, *, empty=False, allow_float_layout=False, cleanup=False):
        self.identity()
        s=self.space()
        if (not s.get("is-visible") or (not cleanup and not s.get("has-focus"))
            or s.get("label","")!=self.expected_label or (s["type"]!="bsp" and not allow_float_layout)):
            raise Refused("target Space focus/visibility/label/layout changed")
        _,bounds,_,visible=self.desktop()
        pid=self.fixture.p.pid if self.fixture else -1
        if any(w["pid"]!=pid or not inside(bounds,w["frame"]) for w in visible):
            raise Refused("foreign or out-of-display ordinary window")
        tracked=scope(s,self.query("query","--windows"),pid)
        if empty and (tracked or visible):
            raise Pending("target Space not empty")
        return s,tracked

    def start(self):
        if yabai_pids() or find_scroot() or borders_pids():
            raise Refused("stop the production daemon and borders/Scroot explicitly; no automatic service changes")
        run(sys.executable,ROOT/"scripts/qualify_runtime.py","preflight",timeout=65)
        run("codesign","--verify","--strict",FIXTURE.parents[2])
        self.dock=dock_pid()
        self.report["build"]=json.loads(STAMP.read_text())
        self.report["fixture_sha256"]=fingerprint(FIXTURE)
        self.report["driver_sha256"]=fingerprint(DRIVER)
        env=dict(os.environ)
        env.pop("YABAI_QUAL_RECOVERY",None)
        env.pop("YABAI_QUAL_REGISTRATION",None)
        if self.registration_only:
            env["YABAI_QUAL_REGISTRATION"]="1"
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
            if row["id"]<=0 or not row["title"].startswith("yabai-fq-"+self.nonce+"-"):
                raise Refused("fixture creation acknowledgement invalid")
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
        deadline=time.monotonic()+seconds
        samples=0; durations=[]
        while True:
            start=time.monotonic()
            # A missing or contradictory observation invalidates the hold,
            # rather than silently restarting its clock.
            self.sample(fixture,origin,resizable,**kwargs)
            durations.append(round((time.monotonic()-start)*1000,3));samples+=1
            if time.monotonic()>=deadline:
                break
            time.sleep(.6)
        return {"samples":samples,"minimum_seconds":seconds,"observation_ms":durations}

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
        first=self.fixture_action("normal",empty=True)
        before=self.await_state(first,"none",True)
        self.retired.add((self.fixture.p.pid,first["id"]))
        pid=self.fixture.p.pid
        generation=before["internal"]["application_generation"]
        if not generation:
            raise Refused("missing fixture application generation")
        if off:
            self.command("diagnostics","--profile","off")
        expected_profile=0 if off else 2
        if self.identity()["profile"]!=expected_profile:
            raise Refused("wrong recording profile")
        self.guard()
        arm=self.query("diagnostics","--qualification-arm-recovery",pid)
        if not arm.get("armed") or arm.get("pid")!=pid or arm.get("sid")!=self.a.space_id:
            raise Refused("fixture suppression lease was not established")
        self.report["armed"]=arm
        self.checkpoint()
        second=self.fixture_action("second")
        if second["id"]==first["id"]:
            raise Refused("duplicate fixture identity")
        ids={first["id"],second["id"]}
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
            return verify_observations(s,tracked,snap["snapshot"],native,2,ids,titles)
        result,timing=converge(observe,timeout=25)
        if result["generations"][str(first["id"])]!=before["internal"]["generation"]:
            raise Refused("anchor window generation changed")
        if any(g!=generation for g in result["application_generations"].values()):
            raise Refused("fixture application incarnation changed")
        for row in result["ax"]:
            if (row["role"],row["subrole"])!=("AXWindow","AXStandardWindow"):
                raise Refused("fixture is not an AX standard window")
            require_ax_capability(row,"move",True)
            require_ax_capability(row,"resize",True)
        status=self.identity()
        if status["profile"]!=expected_profile:
            raise Refused("recording profile changed during recovery")
        # Save the exact final witness before any validation can refuse it.
        self.report["registration_witness"]={
            "pid":pid,"application_generation":generation,"sid":self.a.space_id,
            "window_id":second["id"],"creation_path":result["creation_paths"][str(second["id"])],
            "lease":status["qualification_recovery"],"status":status}
        self.checkpoint()
        history=self.query("diagnostics","--registration-history")
        if history["session"]!=self.session:
            raise Refused("registration history session changed")
        json_write(self.out/"registration-history.json",history)
        witness=verify_recovery_witness(status["qualification_recovery"],pid,generation,
            self.a.space_id,second["id"],result["creation_paths"][str(second["id"])])
        events=verify_r1_history(history,pid,generation,self.a.space_id,second["id"])
        self.guard()
        self.evidence.capture(key+"-recovered",pid=pid,windows=result["windows"],
            context={"phase":key,"space":self.a.space_id})
        self.finish_phase(key,before=before,after=result,convergence=timing,witness=witness,
                          history=events,recording_profile=expected_profile)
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
        self.hold(new,"none",True,generation=new_state["internal"]["generation"],seconds=6)
        self.report["phases"]["FQ7"].update(result="partial",old=old_state,new=new_state,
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
        if self.identity()["profile"]!=0:
            raise Refused("diagnostic profile changed during recovery")
        self.finish_phase("FQ12",before=before,after=after)
        self.close()
        self.command("diagnostics","--profile","standard")
        self.report["final_status"]=self.identity()
        self.report["phases"]["FQ10"].update(result="pending",
            limitation="hold observation latencies retained; no controlled baseline or per-probe attribution")
        self.report["result"]="passed_partial_coverage"
        self.checkpoint()

    def cleanup_guard(self):
        self.identity()
        s=self.space()
        _,bounds,_,visible=self.desktop()
        # No titles or screenshots of foreign windows needed for this witness.
        rows=[{k:w.get(k) for k in ("id","pid","owner","frame","alpha")} for w in visible[:64]]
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
        if self.daemon and self.daemon.poll() is None:
            try:
                if self.provisioned or self.expected_label:
                    converge(self.cleanup_guard,timeout=12)
                    self.cleanup_guard()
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
    p.add_argument("--registration-only",action="store_true")
    p.add_argument("--recording-off",action="store_true")
    add_options(p)
    a=p.parse_args()
    if sys.platform!="darwin" or not a.allow_ui:
        p.error("macOS and explicit --allow-ui required")
    if a.recording_off and not a.registration_only:
        p.error("--recording-off requires --registration-only")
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
        s.guide.emit("failure",s.report["error"],status="failed")
        try:
            if s.fixture and s.fixture.current and s.fixture.current.get("id"):
                _,tracked=s.guard()
                wid=s.fixture.current["id"]
                if wid in tracked:
                    native=inspect_before_action(s.fixture.p.pid)
                    if native.get("complete") and {w["id"] for w in native["ax"]}=={wid} and {w["id"] for w in native["cg"]}=={wid}:
                        s.capture("failure",{"window":tracked[wid]})
            if s.daemon and s.daemon.poll() is None:
                failure_status=s.identity()
                json_write(out/"failure-status.json",failure_status)
                json_write(out/"failure-snapshot.json",s.query("diagnostics","--snapshot"))
                json_write(out/"failure-management-history.json",s.history())
                json_write(out/"failure-registration-history.json",s.query("diagnostics","--registration-history"))
        except Exception as evidence_error:
            s.report["failure_evidence_error"]=str(evidence_error)
    finally:
        s.guide.emit("cleanup","Stopping owned fixture and daemon only",status="running")
        s.report["cleanup"]=s.cleanup()
        if s.report["cleanup"]["result"]!="passed":
            s.report["result"]="failed"
        s.checkpoint()
        try:
            archive=s.evidence.finalize(s.report,archive=not a.no_archive)
            if archive: print("Evidence archive:",archive,flush=True)
        except Exception as exc:
            s.report["packaging_error"]=str(exc)
            s.report["result"]="failed"
            s.checkpoint()
        s.guide.finish(s.report["result"],s.report.get("error"),s.report["cleanup"],s.report.get("packaging_error"))
        print(s.report["result"],out/"report.json",flush=True)
    return 0 if s.report["result"]=="passed_partial_coverage" else 1


if __name__=="__main__":
    raise SystemExit(main())
