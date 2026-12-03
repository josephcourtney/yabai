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
                                 create_profile, validate_executable, dock_pid, write_json)
from qualify_runtime import yabai_pids, find_scroot, process_executable
from qualification_guidance import Guide, add_options, requirement
from qualification_evidence import Evidence, digest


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
        return [requirement("display_count","Use one active display for independent fixture isolation",1,d["display_count"]),
                requirement("empty_desktop","Select an empty disposable Space",0,len(d["windows"])),
                requirement("accessibility","Authorize the native UI driver",True,bool(probe.get("ax_trusted"))),
                requirement("event_post","Authorize native event posting",True,bool(probe.get("event_post_allowed")))]

    def native(self):
        d=self.desktop()
        if d["display_count"]!=1 or any(w["pid"]!=self.browser.pid for w in d["windows"]):
            raise Refused("unexpected display or foreign visible window; no mutation")
        try:
            observed=json_run(DRIVER,"inspect",self.browser.pid,timeout=3)
        except (Refused,subprocess.TimeoutExpired) as exc:
            raise Pending("native fixture inventory unavailable") from exc
        ax={w["id"]:w for w in observed["ax"]}
        cg={w["id"] for w in observed["cg"]}
        visible={w["id"] for w in d["windows"]}
        if (observed.get("pid")!=self.browser.pid or not observed.get("complete") or
            len(ax)!=len(observed["ax"]) or len(cg)!=len(observed["cg"]) or len(visible)!=len(d["windows"]) or set(ax)!=cg or cg!=visible):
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
        self.checkpoint()
        self.capture("settled-"+name)
        return {w["id"] for w in observed["ax"]}

    def capture(self,stage,wid=None):
        if self.evidence.policy=="off":
            return
        try:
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
        self.guide.emit("prepare","Select a completely empty disposable Space on the single active display")
        if not self.args.noninteractive:
            self.guide.prepare(self.ready,countdown=self.args.countdown,timeout=self.args.prepare_timeout)
        if not all(r.ready for r in self.ready()):
            raise Refused("independent preparation requirements not satisfied")
        self.root=Path(tempfile.mkdtemp(prefix="yabai-zen-fixture-only-"))
        profile,self.pages=create_profile(self.root,uuid.uuid4().hex[:12])
        if not all(r.ready for r in self.ready()):
            raise Refused("desktop changed before fixture launch")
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
                ps=subprocess.check_output(["ps","-ww","-axo","pid=,command="],text=True,timeout=5)
                if any(str(self.root) in line and " -profile " in line for line in ps.splitlines()):
                    raise Refused("another process still references private fixture profile")
                shutil.rmtree(self.root)
            except (OSError,Refused,subprocess.SubprocessError) as exc:
                errors.append(str(exc))
        return {"result":"failed" if errors else "passed","errors":errors}


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--output",type=Path,required=True)
    p.add_argument("--zen-app",type=Path,default=Path("/Applications/Zen.app"))
    p.add_argument("--tab-backend",choices=("menu","keyboard"),default="menu")
    p.add_argument("--allow-ui",action="store_true")
    add_options(p)
    a=p.parse_args()
    if sys.platform!="darwin" or not a.allow_ui or not DRIVER.is_file():
        p.error("requires macOS, signed UI driver and explicit --allow-ui")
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
        if f.browser is not None:
            f.capture("failure")
    finally:
        f.report["cleanup"]=f.cleanup()
        if f.report["cleanup"]["result"]!="passed":
            f.report["result"]="failed"
        f.checkpoint()
        try:
            archive=f.evidence.finalize(f.report,archive=not a.no_archive)
            if archive:
                print(f"Evidence archive: {archive}")
        except (OSError,ValueError) as exc:
            f.report["packaging_error"]=str(exc)
            f.checkpoint()
    print(f"{f.report['result']}: {out/'report.json'}")
    return 0 if f.report["result"]=="passed" else 1


if __name__=="__main__":
    raise SystemExit(main())
