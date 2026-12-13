#!/usr/bin/env python3
"""Fixture-only Zen characterization; no yabai daemon, IPC, or Space mutation."""
from __future__ import annotations
import argparse
import json
import math
import os
from pathlib import Path
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import uuid

from qualify_interactive import (DRIVER, CAPTURE, Refused, Pending, converge, json_run,
                                 add_zen_options, create_profile, validate_executable, dock_pid, write_json)
from qualify_runtime import yabai_pids, find_scroot, process_executable, borders_pids
from qualification_guidance import permission, Guide, Requirement, State, add_options, requirement
from qualification_evidence import Evidence, digest, valid_rect


def display_scope(desktop, target):
    """Return exact target, topology and all intersecting ordinary windows.
    Other displays may host the terminal. A straddling foreign window is not exempt.
    Mirrored/ambiguous/invalid geometry cannot establish isolation.
    """
    displays=desktop["displays"]
    if len(displays)!=desktop["display_count"] or len({d["id"] for d in displays})!=len(displays):
        raise Refused("display inventory incomplete or duplicate")
    if not all(valid_rect(d["bounds"]) for d in displays):
        raise Refused("invalid display bounds")
    if target is None:
        if len(displays)!=1:
            raise Refused("multiple displays: specify --display-id from qualification-capture-probe")
        target=displays[0]["id"]
    matches=[d for d in displays if d["id"]==target]
    if len(matches)!=1:
        raise Refused("specified display not available")
    bounds=matches[0]["bounds"]
    def intersects(a,b):
        return min(a[0]+a[2],b[0]+b[2])>max(a[0],b[0]) and min(a[1]+a[3],b[1]+b[3])>max(a[1],b[1])
    if any(d["id"]!=target and intersects(bounds,d["bounds"]) for d in displays):
        raise Refused("overlapping display geometry")
    windows=desktop["windows"]
    if any(not valid_rect(w.get("frame")) for w in windows) or len({w["id"] for w in windows})!=len(windows):
        raise Refused("incomplete or ambiguous desktop window geometry")
    scoped=[w for w in windows if intersects(bounds,w["frame"])]
    topology=sorted((d["id"],tuple(d["bounds"])) for d in displays)
    return target,bounds,topology,scoped


def inside(bounds,frame):
    x,y,w,h=bounds
    a,b,c,d=frame
    return a>=x and b>=y and a+c<=x+w and b+d<=y+h


class Fixture:
    def __init__(self, args, out):
        self.args, self.out = args, out
        self.report = {"schema": 1, "kind": "fixture-only", "result": "incomplete",
                       "phases": {}, "actions": [], "driver_sha256": digest(DRIVER)}
        self.evidence = Evidence(out, CAPTURE, args.screenshots)
        self.guide = Guide(sink=self.evidence.event, mode=args.progress,audible=args.audible)
        self.browser = None
        self.root = None
        self.dock = None
        self.exe = None
        self.target = args.display_id
        self.topology = None

    def checkpoint(self):
        write_json(self.out/"report.json", self.report)

    def desktop(self):
        if yabai_pids() or find_scroot() or dock_pid()!=self.dock:
            raise Refused("fixture-only test requires no yabai/Scroot and unchanged Dock identity")
        if self.browser is not None and (self.browser.poll() is not None or
                                         process_executable(self.browser.pid)!=self.exe):
            raise Refused("owned browser identity changed")
        return json_run(DRIVER,"desktop",timeout=3)

    def ready(self):
        d=self.desktop()
        probe=json_run(DRIVER,"probe",timeout=3)
        try:
            target,bounds,topology,windows=display_scope(d,self.target)
        except Refused as exc:
            self.report["last_preparation"]={"display_count":d.get("display_count"),"displays":d.get("displays"),"error":str(exc)}
            return [Requirement("display_scope","Specify an exact available nonmirrored display","verified",str(exc),State.UNOBSERVABLE)]
        px,py=d["pointer"]
        x,y,w,h=bounds
        self.report["last_preparation"]={"display_id":target,"topology":topology,"scoped_windows":windows}
        return [requirement("borders","Stop the borders service temporarily before launching the fixture",[],borders_pids()),
                requirement("display_scope","Keep the chosen display and topology stable",topology,topology),
                requirement("empty_display_space","Select an empty disposable Space on the target display",0,len(windows)),
                requirement("pointer","Move pointer onto the target display",True,x<=px<x+w and y<=py<y+h),
                permission("accessibility","Authorize the native UI driver",probe,"ax_trusted"),
                permission("event_post","Authorize native event posting",probe,"event_post_allowed")]

    def native(self):
        d=self.desktop()
        target,bounds,topology,windows=display_scope(d,self.target)
        foreign=[w for w in windows if w["pid"]!=self.browser.pid]
        misplaced=[w for w in d["windows"] if w["pid"]==self.browser.pid and not inside(bounds,w["frame"])]
        if topology!=self.topology or foreign or misplaced:
            reasons=[]
            if topology!=self.topology:
                reasons.append("display topology changed")
            if foreign:
                reasons.append("foreign window intersects target: "+", ".join(
                    f"{w.get('owner','unknown')} #{w['id']} PID {w['pid']}" for w in foreign[:5]))
            if misplaced:
                reasons.append("fixture window outside target: "+", ".join(
                    f"#{w['id']} frame {w['frame']}" for w in misplaced[:5]))
            self.report["scope_refusal"]={"target":target,"target_bounds":bounds,"topology":topology,
                                          "expected_topology":self.topology,"reasons":reasons,
                                          "foreign_windows":foreign,"misplaced_fixture_windows":misplaced}
            self.checkpoint()
            raise Refused("; ".join(reasons)+"; no mutation")
        try:
            observed=json_run(DRIVER,"inspect",self.browser.pid,timeout=3)
        except (Refused,subprocess.TimeoutExpired) as exc:
            raise Pending("native fixture inventory unavailable") from exc
        ax={w["id"]:w for w in observed["ax"]}
        cg={w["id"] for w in observed["cg"]}
        visible={w["id"] for w in windows}
        if (observed.get("pid")!=self.browser.pid or not observed.get("complete") or
            len(ax)!=len(observed["ax"]) or len(cg)!=len(observed["cg"]) or len(visible)!=len(windows) or set(ax)!=cg or cg!=visible):
            raise Pending("independent AX/CG/desktop inventory not converged")
        return observed,ax

    def sample(self, name, count, *, ids=None, titles=None, timeout=15):
        end=time.monotonic()+timeout
        def read():
            observed,ax=self.native()
            matches=len(ax)==count and (ids is None or set(ax)==set(ids))
            matching_titles=all(ax.get(w,{}).get("title")==t for w,t in (titles or {}).items())
            rows=[requirement("window_count","Independent AX/CG window count",count,len(ax)),
                  requirement("window_identity","Preserve expected window identities",True,matches),
                  requirement("fixture_titles","Witness fixture page titles",True,matching_titles),
                  requirement("front","Keep isolated Zen frontmost",True,bool(observed.get("front")))]
            self.guide.emit(name,"Observing fixture state",requirements=rows,remaining=end-time.monotonic())
            if not all(r.ready for r in rows):
                raise Pending("fixture state not yet settled")
            return (tuple(sorted(ax)),tuple(sorted((w, v.get("title")) for w,v in ax.items()))),observed
        observed,timing=converge(read,timeout=timeout)
        self.report["phases"][name]={"result":"passed","native":observed,"polling":timing}
        self.guide.emit(name,"Phase verified",status="passed")
        self.checkpoint()
        self.capture("settled-"+name)
        return {w["id"] for w in observed["ax"]}

    def capture(self,stage,wid=None):
        if self.evidence.policy=="off":
            return
        try:
            if stage=="failure" and self.evidence.policy=="window":
                # A refused mutation does not forbid read-only capture of
                # independently verified fixture-owned windows. Never widen scope.
                self.desktop()
                obs=json_run(DRIVER,"inspect",self.browser.pid,timeout=3)
                if not obs.get("complete") or obs.get("pid")!=self.browser.pid:
                    raise Refused("fixture capture inventory unavailable")
                cg={w["id"] for w in obs["cg"]}
                # Do not invoke native capture for a placement-refused window.
                if self.report.get("scope_refusal",{}).get("misplaced_fixture_windows"):
                    raise Refused("window capture withheld after unverified fixture placement")
                ax={w["id"]:w for w in obs["ax"] if w["id"] in cg}
            else:
                _,ax=self.native()
            windows=[w for w in ax.values() if wid is None or w["id"]==wid]
            self.evidence.capture(stage,pid=self.browser.pid,windows=windows,
                                  context={"fixture_only":True})
        except (Refused,Pending,OSError,ValueError,KeyError,subprocess.SubprocessError) as exc:
            self.evidence._record({"stage":stage,"status":"unavailable","reason":str(exc)[:200]})

    def action(self,name,wid,*args):
        if name=="new-tab" and self.args.tab_backend=="keyboard":
            name="new-tab-keyboard"
        self.guide.emit(name,f"Native {name} on fixture window {wid}",status="running")
        self.capture("before-"+name,wid)
        # Recheck independent scope after optional capture.
        def ready():
            obs,ax=self.native()
            if wid not in ax or not obs.get("front") or (name not in ("select","close") and obs.get("focused")!=wid):
                raise Refused("exact focused fixture target not witnessed")
            return tuple(sorted(ax)),obs
        converge(ready,timeout=6,stable=1)
        row={"name":name,"id":wid,"result":"pending"}
        self.report["actions"].append(row)
        self.checkpoint()
        try:
            r=subprocess.run([str(DRIVER),name,str(self.browser.pid),str(wid),*args],
                             capture_output=True,text=True,timeout=40)
            logs=[]
            for line in r.stderr.splitlines():
                if line.startswith(("CHROME_BEFORE ","CHROME_AFTER ","CHROME_FINAL ")):
                    stage,payload=line.split(" ",1)
                    path=f"action-{len(self.report['actions']):02d}-{stage.lower()}.json"
                    write_json(self.out/path,json.loads(payload))
                    row.setdefault("chrome_witnesses",[]).append(path)
                elif line.startswith("NAVIGATION_WITNESS "):
                    try:
                        row.setdefault("navigation_witnesses",[]).append(json.loads(line.split(" ",1)[1]))
                    except ValueError as exc:
                        row.setdefault("evidence_errors",[]).append(str(exc))
                else:
                    logs.append(line)
            row["driver_stderr"]="\n".join(logs)[:4000]
            row["returncode"]=r.returncode
            if r.returncode or json.loads(r.stdout).get("submitted") is not True:
                raise Refused(f"fixture action failed: {row['driver_stderr']}")
            row["result"]="submitted"
            self.capture("after-"+name)
        except (Refused,OSError,ValueError,subprocess.SubprocessError) as exc:
            row.update(result="failed",error=str(exc))
            raise
        finally:
            self.checkpoint()

    def run(self):
        self.dock=dock_pid()
        self.exe=validate_executable(self.args.zen_app)
        self.guide.emit("prepare","Select an empty disposable Space on the target display. Keep the terminal on another display if available.",status="running")
        if not self.args.noninteractive:
            self.guide.prepare(self.ready,countdown=self.args.countdown,timeout=self.args.prepare_timeout)
        if not all(r.ready for r in self.ready()):
            raise Refused("independent preparation requirements not satisfied")
        prepared=self.report["last_preparation"]
        self.target=prepared["display_id"]
        self.topology=prepared["topology"]
        self.root=Path(tempfile.mkdtemp(prefix="yabai-zen-fixture-only-"))
        profile,self.pages=create_profile(
            self.root,uuid.uuid4().hex[:12],disable_split_drop=self.args.disable_split_drop,report=self.report)
        if not all(r.ready for r in self.ready()) or self.report["last_preparation"]["topology"]!=self.topology:
            raise Refused("desktop changed before fixture launch")
        self.guide.emit("launch","Launching isolated Zen. Leave keyboard and mouse untouched.",status="running")
        self.browser=subprocess.Popen([str(self.exe),"-no-remote","-profile",str(profile),
                                       "-new-window",self.pages["base"]["url"]],
                                      stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        self.report["fixture_pid"]=self.browser.pid
        self.report["fixture_root"]=str(self.root)
        base,=self.sample("baseline",1,timeout=45)
        self.sample("base-title",1,ids={base},titles={base:self.pages["base"]["title"]})
        for name in ("detach1","detach2"):
            self.action("new-tab",base,self.pages[name]["url"])
            self.sample("prepare-"+name,1,ids={base},titles={base:self.pages[name]["title"]})
        self.action("new-window",base)
        ids=self.sample("ordinary-created",2)
        added=ids-{base}
        if len(added)!=1 or base not in ids:
            raise Refused("ordinary creation did not preserve base window")
        ordinary=next(iter(added))
        self.action("navigate",ordinary,self.pages["ordinary"]["url"])
        self.sample("ordinary-title",2,ids=ids,titles={ordinary:self.pages["ordinary"]["title"]})
        detached=[]
        # Each native selection is verified by the active window's page title.
        for name in ("detach1","detach2"):
            # After first detachment the driver may need to focus the original
            # window. Never use a global shortcut; native adapter owns the target.
            self.action("select",base,self.pages[name]["title"])
            self.sample("select-"+name,len(ids),ids=ids,titles={base:self.pages[name]["title"]})
            self.action("detach",base,self.pages[name]["title"])
            actual=self.sample("detach-"+name,len(ids)+1)
            added=actual-ids
            if len(added)!=1 or not ids<=actual:
                raise Refused("native detachment failed to preserve prior window identities")
            wid=next(iter(added))
            self.sample("title-"+name,len(actual),ids=actual,titles={wid:self.pages[name]["title"]})
            ids=actual
            detached.append(wid)
        for wid in detached:
            self.action("close",wid)
            ids=ids-{wid}
            self.sample(f"closed-{wid}",len(ids),ids=ids)
        self.sample("final",2,ids={base,ordinary},titles={ordinary:self.pages["ordinary"]["title"]})
        self.report["result"]="passed"

    def cleanup(self):
        errors=[]
        if self.browser is not None:
            try:
                if self.browser.poll() is None:
                    self.browser.terminate()
                    try:
                        self.browser.wait(timeout=8)
                    except subprocess.TimeoutExpired:
                        self.browser.kill()
                        self.browser.wait(timeout=5)
            except (OSError,subprocess.SubprocessError) as exc:
                errors.append(str(exc))
        if self.root and (self.browser is None or self.browser.poll() is not None):
            try:
                deadline=time.monotonic()+10
                roots={str(self.root),str(self.root.resolve())}
                while True:
                    ps=subprocess.check_output(["ps","-ww","-axo","pid=,command="],text=True,timeout=3)
                    pids=[int(line.split(None,1)[0]) for line in ps.splitlines()
                          if " -profile " in line and any(root in line for root in roots)]
                    self.report["profile_reference_pids"]=pids
                    if not pids:
                        break
                    if time.monotonic()>=deadline:
                        raise Refused("another process still references private fixture profile; preserved")
                    time.sleep(.25)
                shutil.rmtree(self.root)
            except (OSError,Refused,subprocess.SubprocessError) as exc:
                errors.append(str(exc))
        return {"result":"failed" if errors else "passed","errors":errors}


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--output",type=Path,required=True)
    add_zen_options(p)
    p.add_argument("--display-id",type=int,help="exact CG display ID; required when multiple displays are active")
    p.add_argument("--tab-backend",choices=("menu","keyboard"),default="menu")
    p.add_argument("--allow-ui",action="store_true")
    add_options(p)
    a=p.parse_args()
    if sys.platform!="darwin" or not a.allow_ui or not DRIVER.is_file():
        p.error("requires macOS, signed UI driver and explicit --allow-ui")
    if a.display_id is not None and a.display_id<=0:
        p.error("positive display ID required")
    if not math.isfinite(a.countdown) or not math.isfinite(a.prepare_timeout) or not 0<=a.countdown<=300 or not 0<a.prepare_timeout<=900:
        p.error("invalid countdown or preparation timeout")
    os.umask(0o077)
    out=a.output.resolve()
    out.mkdir(mode=0o700)
    def interrupted(signum,frame):
        raise KeyboardInterrupt
    signal.signal(signal.SIGTERM,interrupted)
    f=Fixture(a,out)
    try:
        f.run()
    except (Exception,KeyboardInterrupt) as exc:
        f.report.update(result="failed",error=str(exc) or type(exc).__name__)
        f.guide.emit("failure",f.report["error"],status="failed")
        if f.browser is not None:
            f.capture("failure")
    finally:
        f.guide.emit("cleanup","Cleaning up fixture-owned resources. Do not interact yet.",status="running")
        try:
            f.report["cleanup"]=f.cleanup()
        except (Exception,KeyboardInterrupt) as exc:
            f.report["cleanup"]={"result":"failed","errors":[str(exc) or type(exc).__name__]}
        if f.report["cleanup"]["result"]!="passed":
            f.report["result"]="failed"
        f.guide.emit("cleanup","Cleanup finished",status=f.report["cleanup"]["result"])
        f.checkpoint()
        try:
            archive=f.evidence.finalize(f.report,archive=not a.no_archive)
            if archive:
                print(f"Evidence archive: {archive}")
        except (Exception,KeyboardInterrupt) as exc:
            f.report.update(result="failed",packaging_error=str(exc) or type(exc).__name__)
            f.checkpoint()
    f.guide.finish(f.report["result"], f.report.get("error"), f.report.get("cleanup"), f.report.get("packaging_error"))
    print(f"{f.report['result']}: {out/'report.json'}")
    return 0 if f.report["result"]=="passed" else 1


if __name__=="__main__":
    raise SystemExit(main())
