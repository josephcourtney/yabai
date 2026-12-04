#!/usr/bin/env python3
"""Guarded live GUI qualification: one isolated Zen process, two optional disposable Spaces.

Run on an unlocked desktop, with no human input during the test. No service,
Dock, SIP, normal browser profile or ordinary Space configuration is modified.
"""
from __future__ import annotations

import argparse
import json
import math
import os
from pathlib import Path
import plistlib
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import uuid

from qualify_runtime import find_scroot, process_executable, yabai_pids, borders_pids
from qualification_build_stamp import BINARY, ROOT, STAMP, fingerprint
from measure_c2_attribution import wait_ready, stop_child
from qualification_guidance import Guide, Requirement, State, requirement, add_options
from qualification_evidence import Evidence

DRIVER = ROOT / "bin" / "qualification-ui-driver"
CAPTURE = ROOT / "bin" / "qualification-capture"
DOCK = Path("/System/Library/CoreServices/Dock.app/Contents/MacOS/Dock")
SOURCE_LABEL = "yabai-zen-qualification"
RETURN_LABEL = "yabai-zen-qualification-return"


class Refused(RuntimeError):
    """A safety precondition or invariant failed; do not retry mutations."""


class Pending(RuntimeError):
    """An observation is not yet converged; read-only polling is safe."""


def run(*argv, timeout=8):
    result = subprocess.run([str(v) for v in argv], capture_output=True,
                            text=True, timeout=timeout)
    if result.returncode:
        raise Refused(f"{Path(str(argv[0])).name} {argv[1]} failed ({result.returncode}): "
                      f"{(result.stderr or result.stdout).strip()[:400]}")
    return result.stdout


def dock_pid():
    # Require one exact same-user native Dock process, not a name-only match.
    raw=run("pgrep","-x","-u",str(os.getuid()),"Dock")
    ids=[int(s) for s in raw.split()]
    if len(ids)!=1 or process_executable(ids[0])!=DOCK.resolve():
        raise Refused("cannot establish unique Dock process identity")
    return ids[0]


def json_run(*argv, timeout=8):
    return json.loads(run(*argv, timeout=timeout))


def inspect_before_action(pid, *, execute=subprocess.run):
    """Retryable status is reserved for read-only AX cannot-complete or timeout."""
    try:
        result=execute([str(DRIVER),"inspect",str(pid)],capture_output=True,text=True,timeout=2)
    except subprocess.TimeoutExpired as exc:
        raise Pending("native action preflight inspection timed out") from exc
    if result.returncode==75 and result.stderr.strip()=="AX window inventory error=-25204":
        raise Pending("native action preflight AX inventory temporarily unavailable")
    if result.returncode:
        raise Refused(f"native action preflight refused ({result.returncode}): {result.stderr.strip()[:400]}")
    return json.loads(result.stdout)


def verify_action_inventory(native, ws, pid, wid):
    if native.get("pid")!=pid:
        raise Refused("native action preflight fixture PID mismatch")
    ax=[w["id"] for w in native["ax"]]
    cg=[w["id"] for w in native["cg"]]
    if len(ax)!=len(set(ax)) or len(cg)!=len(set(cg)):
        raise Refused("native action preflight duplicate window IDs")
    if (set(ax)|set(cg))-set(ws):
        raise Refused("native action preflight unexpected window outside verified inventory")
    if not native.get("complete") or set(ax)!=set(ws) or set(cg)!=set(ws) or wid not in ax:
        raise Pending("native action preflight inventory incomplete")
    return tuple(sorted(ws)),native


def write_json(path, value):
    """Private atomic checkpoint; interrupted runs retain the last complete report."""
    with tempfile.NamedTemporaryFile(mode="w", dir=path.parent, prefix=".report-",
                                     delete=False) as f:
        tmp = Path(f.name)
        try:
            json.dump(value, f, indent=2, sort_keys=True, allow_nan=False)
            f.write("\n")
            f.flush()
            os.fsync(f.fileno())
            os.replace(tmp, path)
        finally:
            tmp.unlink(missing_ok=True)


def converge(read, timeout=15, *, stable=2, clock=time.monotonic, sleep=time.sleep):
    """Never repeat a UI action: only poll the observation until two equal keys."""
    end = clock() + timeout
    previous = None
    consecutive = 0
    attempts = 0
    last = "no observation"
    while clock() < end:
        attempts += 1
        try:
            key, value = read()
        except Pending as exc:
            last = str(exc)
            previous = None
            consecutive = 0
        else:
            consecutive = consecutive + 1 if key == previous else 1
            previous = key
            if consecutive >= stable and clock() < end:
                return value, {"attempts": attempts, "stable_samples": consecutive}
            last = "awaiting consecutive matching observations"
        sleep(.2)
    raise Refused(f"convergence deadline ({attempts} samples): {last}")


def space_for(spaces, index, sid, label=None):
    matches = [s for s in spaces if s.get("index") == index]
    if len(matches) != 1 or matches[0].get("id") != sid:
        raise Refused("Space identity/index changed")
    s = matches[0]
    if s.get("is-native-fullscreen") or s.get("type") not in ("float", "bsp"):
        raise Refused("unsupported or fullscreen Space")
    if label is not None and s.get("label") != label:
        raise Refused(f"Space must be explicitly labeled {label}")
    return s


def focus_sample(spaces, target):
    """Distinguish actual visible Space (SLS) from cached daemon focus."""
    focused=[s["id"] for s in spaces if s.get("has-focus") is True]
    visible=[s["id"] for s in spaces if s.get("display")==target["display"] and s.get("is-visible") is True]
    return {"focused":focused,"visible_on_display":visible,"target":target["id"],
            "target_index":target["index"],"display":target["display"]}


def keyboard_route(spaces,target):
    """Plan adjacent steps on one display; reject topology ambiguity."""
    if len({s.get("display") for s in spaces})!=1 or target.get("display") is None:
        raise Refused("keyboard navigation requires a single display; choose an explicit alternative")
    sample=focus_sample(spaces,target)
    if len(sample["focused"])!=1 or sample["focused"]!=sample["visible_on_display"]:
        raise Pending("cached focus and visible Space disagree")
    ordered=sorted(spaces,key=lambda s:s["index"])
    if len({s["index"] for s in ordered})!=len(ordered) or len({s["id"] for s in ordered})!=len(ordered):
        raise Refused("ambiguous Space ordering")
    start=next(i for i,s in enumerate(ordered) if s["id"]==sample["focused"][0])
    end=next(i for i,s in enumerate(ordered) if s["id"]==target["id"])
    direction=1 if end>start else -1
    route=[]
    for i in range(start+direction,end+direction,direction):
        s=ordered[i]
        if s.get("is-native-fullscreen") or s.get("type") not in ("float","bsp"):
            raise Refused("keyboard navigation crosses unsupported Space")
        if s["index"]!=ordered[i-direction]["index"]+direction:
            raise Refused("nonconsecutive Space indexes")
        route.append(("right" if direction>0 else "left",s["index"],s["id"]))
    return route


def scope_evidence(space, windows, pid):
    """Preserve the exact membership sample, not a later re-query.
    
    Bound retained rows and omit unrelated window titles.
    """
    members=set(space["windows"])
    relevant=[w for w in windows if w["id"] in members or w.get("pid")==pid]
    foreign=[w for w in relevant if w["id"] in members and w.get("pid")!=pid]
    owned=[w for w in relevant if w.get("pid")==pid]
    keys=("id","pid","app","space","display","role","subrole","frame","layer",
          "sub-layer","level","is-floating","is-sticky","is-visible","has-ax-reference")
    def rows(items):
        return [{k:w.get(k) for k in keys} for w in items[:64]]
    unresolved=sorted(members-{w["id"] for w in relevant})
    return {"space":{k:space.get(k) for k in ("id","index","display","type","label","has-focus","is-visible")},
            "member_count":len(members),"members":sorted(members)[:128],
            "foreign_count":len(foreign),"foreign":rows(foreign),
            "owned_count":len(owned),"owned":rows(owned),
            "unresolved_count":len(unresolved),"unresolved":unresolved[:128],
            "truncated":len(members)>128 or len(foreign)>64 or len(owned)>64}


def scope(space, windows, pid):
    """Require every visible membership ID to belong to our isolated process."""
    members = set(space["windows"])
    by_id = {w["id"]: w for w in windows}
    if len(by_id) != len(windows):
        raise Refused("duplicate IDs in queried inventory")
    if any(wid not in by_id for wid in members):
        raise Pending("Space membership not resolved in window inventory")
    if any(by_id[wid].get("pid") != pid for wid in members):
        raise Refused("foreign window in disposable Space")
    owned = {w["id"] for w in windows if w.get("pid") == pid}
    if any(w.get("space") != space["index"] for w in windows if w.get("pid")==pid):
        raise Refused("fixture window exists outside the disposable Space")
    if owned - members:
        raise Pending("fixture window membership has not converged")
    return {wid: by_id[wid] for wid in members}


def layout_geometry_evidence(sid, snapshot, ax, tolerance=1.5):
    """Report intended tile discrepancies separately from inventory convergence.

    Stacked/zoomed arrangements are explicit exemptions, not proof of fit.
    Known minima are lower bounds only; unknown minima never imply feasibility.
    """
    nodes=snapshot.get("nodes",[])
    internal={w["id"]:w for w in snapshot.get("windows",[])}
    targets={}
    exemptions=[]
    def valid_frame(frame):
        return isinstance(frame,(list,tuple)) and len(frame)==4 and all(
            isinstance(v,(int,float)) and math.isfinite(v) for v in frame
        ) and frame[2]>0 and frame[3]>0
    for index,node in enumerate(nodes):
        if node.get("sid")!=sid or not node.get("windows"):
            continue
        ids=node["windows"]
        if len(ids)!=1 or node.get("zoom",-1)!=-1:
            exemptions.extend(ids)
            continue
        wid=ids[0]
        area=node.get("raw_area")
        if wid in targets or not valid_frame(area):
            return {"result":"unobservable","reason":"duplicate or missing intended tile geometry"}
        targets[wid]=area
    if set(targets)|set(exemptions)!=set(ax) or set(targets)&set(exemptions):
        return {"result":"unobservable","reason":"intended tile identities incomplete"}
    if exemptions:
        return {"result":"unobservable","reason":"stack or zoom present","exemptions":sorted(exemptions)}
    rows={}
    for wid,target in targets.items():
        actual=ax[wid]["frame"]
        if not valid_frame(actual):
            return {"result":"unobservable","reason":"invalid actual frame"}
        minimum=internal.get(wid,{}).get("learned_minimum")
        known_conflicts=[]
        if isinstance(minimum,(list,tuple)) and len(minimum)==2:
            for axis,value,extent in zip(("width","height"),minimum,target[2:]):
                if isinstance(value,(int,float)) and math.isfinite(value) and value>extent+tolerance:
                    known_conflicts.append(axis)
        rows[str(wid)]={"target":target,"actual":actual,
            "target_delta":max(abs(a-b) for a,b in zip(actual,target)),
            "known_minimum_conflicts":known_conflicts,
            "observed_oversize":[max(0,actual[2]-target[2]),max(0,actual[3]-target[3])],
            "effect":internal.get(wid,{}).get("layout_effect")}
    overlaps=[]
    ids=sorted(targets)
    for i,first in enumerate(ids):
        a=ax[first]["frame"]
        for second in ids[i+1:]:
            b=ax[second]["frame"]
            w=min(a[0]+a[2],b[0]+b[2])-max(a[0],b[0])
            h=min(a[1]+a[3],b[1]+b[3])-max(a[1],b[1])
            if w>tolerance and h>tolerance:
                overlaps.append({"ids":[first,second],"width":w,"height":h,"area":w*h})
    conflicts=any(row["known_minimum_conflicts"] for row in rows.values())
    mismatch=any(row["target_delta"]>tolerance for row in rows.values())
    result="known_minimum_conflict" if conflicts else "overlap" if overlaps else "target_mismatch" if mismatch else "observed_fit"
    return {"result":result,"windows":rows,"overlaps":overlaps,"tolerance_points":tolerance}


def verify_observations(space, windows, snapshot, observed, expected_count,
                        expected_ids=None, titles=None, tolerance=8.0):
    """Strict fixture identity, independent AX/CG and exact BSP leaf membership.

    Frame comparison is between live public CG, AX and cached frame; it is
    not yet an assertion of exact tile geometry under minimum-size constraints.
    """
    if snapshot.get("truncated"):
        raise Refused("diagnostic snapshot truncated")
    if snapshot.get("structural_violations") != 0:
        raise Refused("diagnostic structural violation")
    if snapshot.get("gesture") or snapshot.get("mission_control"):
        raise Pending("gesture or Mission Control not settled")
    if snapshot.get("active_space") != space["id"]:
        raise Pending("diagnostic active Space not settled")
    ids = set(windows)
    if len(ids) != expected_count or (expected_ids is not None and ids != expected_ids):
        raise Pending("fixture window inventory has not converged")
    if any(not w.get("has-ax-reference") or w.get("is-floating") is not False
           for w in windows.values()):
        raise Pending("fixture AX registration/management incomplete")
    if not observed.get("complete"):
        raise Pending("independent AX/CG observation incomplete")
    ax = {w["id"]: w for w in observed["ax"]}
    cg = {w["id"]: w for w in observed["cg"]}
    if len(ax)!=len(observed["ax"]) or len(cg)!=len(observed["cg"]):
        raise Refused("duplicate independent observation IDs")
    internal = {w["id"]: w for w in snapshot["windows"] if w["id"] in ids}
    leaves = [wid for n in snapshot["nodes"] if n["sid"] == space["id"]
              for wid in n["windows"]]
    if set(ax)!=ids or set(cg)!=ids or set(internal)!=ids:
        raise Pending("independent AX/CG and tracked identities do not match")
    if len(leaves)!=len(ids) or set(leaves)!=ids:
        raise Pending("exact BSP leaf identities do not match")
    if any(not w["eligible"] or w["managed_space"] != space["id"]
           or w["pid"] != observed["pid"] for w in internal.values()):
        raise Pending("internal eligibility or managed Space not converged")
    for wid, token in (titles or {}).items():
        if wid not in ids:
            raise Pending("expected title target not present")
        if token not in ax[wid]["title"]:
            raise Pending("native fixture window title has not converged")
        if token not in windows[wid].get("title", ""):
            raise Pending("cached window title has not converged despite matching native title")
    differences = {}
    for wid in sorted(ids):
        frames = [ax[wid]["frame"], cg[wid]["frame"], internal[wid]["cached_frame"]]
        if any(len(f)!=4 or not all(math.isfinite(v) for v in f)
               or f[2]<=0 or f[3]<=0 for f in frames):
            raise Refused("invalid independent geometry")
        delta=max(abs(frames[i][j]-frames[0][j]) for i in (1,2) for j in range(4))
        differences[str(wid)] = delta
        if delta>tolerance:
            raise Pending("cached/AX/CG geometry differs beyond tolerance")
    key = tuple((wid,internal[wid]["generation"],windows[wid]["title"],
                 tuple(ax[wid]["frame"])) for wid in sorted(ids))
    return key, {"ids":sorted(ids), "generations":{str(w):internal[w]["generation"] for w in ids},
                 "windows":[windows[w] for w in sorted(ids)], "ax":list(ax.values()),
                 "cg":list(cg.values()), "geometry_delta":differences, "leaves":leaves,
                 "revision":snapshot["revision"],"epoch":snapshot["epoch"],
                 "application_generations":{str(w):internal[w].get("application_generation",0) for w in ids},
                 "observer_async":all(internal[w].get("observer_async") is True for w in ids),
                 "layout_geometry":layout_geometry_evidence(space["id"],snapshot,ax),
                 "creation_paths":{str(w):internal[w].get("creation_path",0) for w in ids}}


def verify_recovery_witness(witness, pid, generation, sid, wid, creation_path):
    """A global counter increment or an ordinary admission cannot qualify recovery."""
    if (witness.get("pid"),witness.get("generation"),witness.get("sid"))!=(pid,generation,sid):
        raise Refused("recovery fixture incarnation or Space differs")
    if (witness.get("suppressed_id")!=wid or witness.get("recovered_id")!=wid or
        witness.get("suppressed_count",0)<1 or creation_path!=3):
        raise Refused("exact suppressed creation was not admitted by periodic recovery")
    armed,suppressed,recovered=(witness.get(k,0) for k in ("armed_ns","suppressed_ns","recovered_ns"))
    if not 0<armed<=suppressed<=recovered<armed+20_000_000_000:
        raise Refused("recovery timestamps outside one-shot lease")
    return {"result":"passed","window_id":wid,"elapsed_ms":(recovered-suppressed)/1e6,
            "witness":witness}


def validate_executable(bundle):
    bundle = bundle.resolve(strict=True)
    with (bundle/"Contents/Info.plist").open("rb") as f:
        info=plistlib.load(f)
    executable=info["CFBundleExecutable"]
    if not isinstance(executable,str) or Path(executable).name!=executable:
        raise Refused("invalid browser bundle executable")
    binary=(bundle/"Contents/MacOS"/executable).resolve(strict=True)
    # Explicitly require Zen, not an arbitrary executable with browser flags.
    name=info.get("CFBundleName","")
    if "zen" not in str(name).lower() or "zen" not in str(info.get("CFBundleIdentifier","")).lower():
        raise Refused("selected bundle is not identifiable as Zen")
    if not binary.is_relative_to(bundle) or not os.access(binary,os.X_OK):
        raise Refused("Zen executable unavailable")
    return binary


def create_profile(root, nonce):
    profile=root/"profile"
    profile.mkdir(mode=0o700)
    # A disposable profile; never copy or modify the user's normal browser profile.
    prefs={
        "browser.shell.checkDefaultBrowser":False,
        "browser.aboutwelcome.enabled":False,
        # Zen has a separate first-run wizard, independent of Firefox AboutWelcome.
        "zen.welcome-screen.seen":True,
        "browser.startup.homepage_override.mstone":"ignore",
        "browser.startup.page":0,
        "browser.sessionstore.resume_from_crash":False,
        "browser.newtabpage.enabled":False,
        "browser.tabs.warnOnClose":False,
        "browser.tabs.warnOnCloseOtherTabs":False,
        "browser.tabs.closeWindowWithLastTab":False,
        "datareporting.policy.dataSubmissionEnabled":False,
        "toolkit.telemetry.enabled":False,
    }
    (profile/"user.js").write_text("".join(
        f"user_pref({json.dumps(k)}, {json.dumps(v)});\n" for k,v in prefs.items()))
    pages={}
    for name in ("base","ordinary","detach1","detach2","title-final"):
        title=f"yabai-qual-{nonce}-{name}"
        page=root/f"{name}.html"
        page.write_text(f"<!doctype html><meta charset=utf-8><title>{title}</title><h1>{title}</h1>\n")
        pages[name]={"title":title,"url":page.resolve().as_uri()}
    return profile,pages


class Session:
    def __init__(self,args,out,report):
        self.args,self.out,self.report=args,out,report
        self.daemon=None
        self.daemon_pid=None
        self.browser=None
        self.browser_exe=None
        self.fixture_root=None
        self.original_space=None
        self.focus_requested=False
        self.navigation_failed=False
        self.dock_pid=None
        self.provisioned=[]
        self.known_generations={}
        self.session=None
        self.evidence=Evidence(out,CAPTURE,getattr(args,"screenshots","off"))
        self.guide=Guide(sink=self.evidence.event,mode=getattr(args,"progress","plain"),audible=getattr(args,"audible",False))
        self._last_phase=None

    def checkpoint(self):
        write_json(self.out/"report.json",self.report)
        phase=self.report.get("active_phase")
        if phase!=self._last_phase:
            self._last_phase=phase
            self.guide.emit(phase or "complete","Phase changed",status="running")

    def preparation_requirements(self):
        self.identity()
        self.check_session(self.query("diagnostics","--status"))
        spaces=self.spaces()
        s=space_for(spaces,self.args.space_index,self.args.space_id)
        label=s.get("label")
        permitted=label in ("",SOURCE_LABEL) if self.args.provision_empty else label==SOURCE_LABEL
        rows=[
            requirement("borders","Stop the borders service temporarily before launching the fixture",[],borders_pids()),
            requirement("source_space","Use the exact disposable Space",self.args.space_id,s["id"]),
            requirement("empty_space","Move all existing windows out of the disposable Space",0,len(s["windows"])),
            requirement("source_label","Use an unlabeled or explicitly authorized disposable Space",True,permitted),
            requirement("source_layout","Use BSP, or explicitly permit temporary provisioning",True,
                        self.args.provision_empty or s["type"]=="bsp"),
        ]
        if self.args.focus_backend=="preselected":
            rows.extend([
                requirement("focus","Select the requested disposable Space",True,s.get("has-focus") is True),
                requirement("visible","Make the requested Space visible on its display",True,s.get("is-visible") is True)])
        elif self.args.focus_backend=="keyboard":
            try:
                keyboard_route(spaces,s)
                route=True
            except Refused:
                route=False
            rows.append(requirement("keyboard_route","Select a supported single-display source route",True,route))
        if self.args.return_index is not None:
            dest=space_for(spaces,self.args.return_index,self.args.return_id)
            rows.extend([requirement("return_empty","Empty the return Space",0,len(dest["windows"])),
                         requirement("return_label","Use an authorized return Space",True,
                                     dest.get("label") in ("",RETURN_LABEL) if self.args.provision_empty else dest.get("label")==RETURN_LABEL)])
        return rows

    def capture(self,stage,wid=None):
        if self.evidence.policy=="off":
            return
        if self.report.get("recovery_arm") and not self.report.get("recovery"):
            # Do not insert screenshot waits into the one-shot recovery lease.
            self.evidence._record({"stage":stage,"status":"unavailable","reason":"deferred during exact recovery lease"})
            return
        try:
            self.identity()
            status=self.query("diagnostics","--status")
            self.check_session(status)
            windows=[]
            if self.browser is not None:
                observed=json_run(DRIVER,"inspect",self.browser.pid,timeout=3)
                if observed.get("pid")==self.browser.pid and observed.get("complete"):
                    cg={w["id"] for w in observed["cg"]}
                    windows=[w for w in observed["ax"] if w["id"] in cg and (wid is None or w["id"]==wid)]
            if self.evidence.policy=="window" and not windows:
                self.evidence._record({"stage":stage,"status":"unavailable","reason":"no independently verified fixture window"})
                return
            context={k:status.get(k) for k in ("session","sequence","revision","epoch","incident")}
            phase=self.report.get("phases",{}).get(self.report.get("active_phase"),{})
            phase_status=phase.get("status",{})
            if stage.startswith("settled-") and all(phase_status.get(k)==status.get(k) for k in ("session","revision","epoch")):
                context["layout_geometry"]=phase.get("layout_geometry")
                context["geometry_observation_sequence"]=phase_status.get("sequence")
            self.evidence.capture(stage,pid=self.browser.pid if self.browser else None,windows=windows,context=context)
        except (Refused,Pending,OSError,ValueError,KeyError,subprocess.SubprocessError) as exc:
            self.evidence._record({"stage":stage,"status":"unavailable","reason":str(exc)[:200]})


    def check_dock(self):
        if self.dock_pid is None:
            return
        try:
            actual=dock_pid()
        except (Refused,OSError,RuntimeError,ValueError,subprocess.SubprocessError) as exc:
            self.report["dock_failure"]={"expected":self.dock_pid,"error":str(exc)}
            self.checkpoint()
            raise Refused("Dock identity unavailable; refusing further desktop mutation") from exc
        if actual!=self.dock_pid:
            self.report["dock_failure"]={"expected":self.dock_pid,"observed":actual}
            self.checkpoint()
            raise Refused("Dock restarted; refusing further desktop mutation")

    def identity(self, *, check_browser=True):
        self.check_dock()
        if (self.daemon_pid is None or find_scroot() or yabai_pids()!=[self.daemon_pid]
            or process_executable(self.daemon_pid)!=BINARY.resolve()):
            raise Refused("candidate daemon identity or isolation changed")
        if check_browser and self.browser is not None:
            if self.browser.poll() is not None or process_executable(self.browser.pid)!=self.browser_exe:
                raise Refused("isolated Zen process identity changed or exited")

    def query(self,*args):
        return json_run(BINARY,"-m",*args)

    def spaces(self):
        return self.query("query","--spaces")

    def source(self,spaces):
        s=space_for(spaces,self.args.space_index,self.args.space_id,SOURCE_LABEL)
        if s["type"]!="bsp":
            raise Refused("source Space must be pre-provisioned as BSP")
        return s

    def destination(self,spaces):
        s=space_for(spaces,self.args.return_index,self.args.return_id,RETURN_LABEL)
        if s["windows"]:
            raise Refused("return Space must remain empty")
        return s

    def check_session(self,status):
        if self.session is None:
            self.session=status["session"]
        elif status["session"]!=self.session:
            raise Refused("daemon diagnostic session changed")
        if status["profile"]<2:
            raise Refused("requires standard or trace diagnostics")
        if status["critical_overflow"] or status["rejected_ipc"]:
            raise Refused("critical queue overflow or IPC rejection")

    def provision(self,index,sid,label,bsp):
        self.identity()
        original=space_for(self.spaces(),index,sid)
        if original["windows"] or original.get("label") not in ("",label):
            raise Refused("provisioning requires explicitly selected empty Space with no foreign label")
        if any(s.get("label")==label and s["id"]!=sid for s in self.spaces()):
            raise Refused("qualification label already belongs to another Space")
        record={"index":index,"id":sid,"label":original["label"],"type":original["type"],
                "assigned_label":label,"assigned_type":"bsp" if bsp else original["type"]}
        self.provisioned.append(record)
        self.report["provisioning"]=self.provisioned
        self.checkpoint()
        if original["label"]!=label:
            s=space_for(self.spaces(),index,sid)
            if s["windows"] or s["label"]!=original["label"]:
                raise Refused("Space changed before labeling")
            run(BINARY,"-m","space",index,"--label",label)
        if bsp and original["type"]!="bsp":
            s=space_for(self.spaces(),index,sid,label)
            if s["windows"] or s["type"]!=original["type"]:
                raise Refused("Space changed before layout mutation")
            run(BINARY,"-m","space",index,"--layout","bsp")
        s=space_for(self.spaces(),index,sid,label)
        if s["windows"] or s["type"]!=record["assigned_type"]:
            raise Refused("provisioned Space failed postcondition")

    def start(self):
        self.guide.emit("preflight",f"Prepare disposable Space {self.args.space_index} (ID {self.args.space_id}); no external sleep is needed.",status="running")
        # No automatic service changes. Start only our exact candidate when no daemon exists.
        pids=yabai_pids()
        if self.args.exercise_recovery and pids:
            raise Refused("recovery qualification requires an owned fresh daemon; stop existing daemon first")
        if not pids:
            run(sys.executable,ROOT/"scripts/qualify_runtime.py","preflight",timeout=65)
            env=dict(os.environ)
            env.pop("YABAI_QUAL_RECOVERY",None)
            if self.args.exercise_recovery:
                env["YABAI_QUAL_RECOVERY"]="1"
            self.daemon=subprocess.Popen([str(BINARY),"--diagnostic","--config",
                str(ROOT/"scripts/qualification.yabairc")],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,env=env)
            self.daemon_pid=self.daemon.pid
            wait_ready(self.daemon,BINARY,evidence=self.report.setdefault("startup",{}))
        else:
            run(sys.executable,ROOT/"scripts/qualify_runtime.py","running",timeout=65)
            if len(pids)!=1:
                raise Refused("requires one candidate daemon")
            self.daemon_pid=pids[0]
        self.identity()
        self.report["daemon_pid"]=self.daemon_pid
        self.report["build"]=json.loads(STAMP.read_text())
        self.report["driver_sha256"]=fingerprint(DRIVER)
        self.dock_pid=dock_pid()
        self.report["dock_pid"]=self.dock_pid
        self.checkpoint()
        if self.args.focus_backend=="yabai":
            self.report["sa_health"]=run(BINARY,"--check-sa").strip()
            self.checkpoint()
            self.check_dock()
        self.report["diagnostics_initial"]=self.query("diagnostics","--status")
        self.check_session(self.report["diagnostics_initial"])
        probe=json_run(DRIVER,"probe")
        self.report["permissions"]=probe
        self.checkpoint()
        reconciliation=run(BINARY,"-m","config","window_reconciliation").strip()
        self.report["capture_probe"]=self.evidence.probe()
        checks=[
            requirement("build_provenance","Rebuild the clean checked-out candidate",True,True),
            requirement("daemon_identity","Use the exact verified candidate",True,True),
            requirement("accessibility","Authorize the signed UI driver",True,bool(probe.get("ax_trusted"))),
            requirement("event_post","Authorize native event posting",True,bool(probe.get("event_post_allowed"))),
            requirement("reconciliation","Enable periodic reconciliation","on",reconciliation),
            requirement("screen_capture","Optionally authorize the capture helper",True,bool(self.report["capture_probe"].get("available")),mandatory=False)]
        self.guide.emit("preflight","Verified candidate and capabilities",requirements=checks,
                        status="passed" if all(r.ready for r in checks) else "failed")
        if not all(r.ready for r in checks):
            raise Refused("mandatory native preflight requirements not satisfied")
        self.guide.emit("prepare",f"Select disposable Space {self.args.space_index} (ID {self.args.space_id}); leave other windows outside it.")
        if not getattr(self.args,"noninteractive",False):
            self.guide.prepare(self.preparation_requirements,countdown=self.args.countdown,
                               timeout=self.args.prepare_timeout)
        rows=self.preparation_requirements()
        if not rows or not all(r.ready for r in rows):
            raise Refused("final preparation requirements not satisfied")
        self.guide.emit("prepare","Preparation requirements verified",requirements=rows,status="ready")
        spaces=self.spaces()
        focused=[s for s in spaces if s.get("has-focus") is True]
        if len(focused)!=1:
            raise Refused("cannot establish original focused Space")
        self.original_space=(focused[0]["index"],focused[0]["id"])
        space_for(spaces,*self.original_space)
        # Reject unsupported navigation before provisioning.
        target=space_for(spaces,self.args.space_index,self.args.space_id)
        if self.args.focus_backend=="keyboard":
            keyboard_route(spaces,target)
        elif self.args.focus_backend=="preselected" and (not target.get("has-focus") or not target.get("is-visible")):
            raise Refused("select the empty fixture Space before starting preselected mode")
        # Check all preconditions before any Space mutation. The caller must
        # authorize provisioning explicitly and provide both persistent IDs.
        self.browser_exe=validate_executable(self.args.zen_app)
        if self.args.provision_empty:
            source=space_for(spaces,self.args.space_index,self.args.space_id)
            if source["windows"] or source["label"] not in ("",SOURCE_LABEL):
                raise Refused("source Space is occupied or has a foreign label")
            if self.args.return_index is not None:
                dest=space_for(spaces,self.args.return_index,self.args.return_id)
                if dest["windows"] or dest["label"] not in ("",RETURN_LABEL):
                    raise Refused("return Space is occupied or has a foreign label")
            self.provision(self.args.space_index,self.args.space_id,SOURCE_LABEL,True)
            if self.args.return_index is not None:
                self.provision(self.args.return_index,self.args.return_id,RETURN_LABEL,False)
        spaces=self.spaces()
        source=self.source(spaces)
        if source["windows"]:
            raise Refused("source Space must be empty before isolated browser launch")
        if self.args.return_index is not None:
            self.destination(spaces)
        self.focus_space(source["index"],source["id"],SOURCE_LABEL)
        self.capture("pre-launch")
        self.fixture_root=Path(tempfile.mkdtemp(prefix="yabai-zen-fixture-"))
        profile,self.pages=create_profile(self.fixture_root,uuid.uuid4().hex[:12])
        # No remote forwarding, no existing profile, no killall or name-based cleanup.
        self.identity()
        source=self.source(self.spaces())
        if source["windows"] or not source.get("has-focus") or not source.get("is-visible"):
            raise Refused("fixture Space changed before browser launch")
        if borders_pids():
            raise Refused("borders started before fixture launch; stop it temporarily and retry")
        self.browser=subprocess.Popen([str(self.browser_exe),"-no-remote","-profile",
            str(profile),"-new-window",self.pages["base"]["url"]],
            stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        self.report["fixture_pid"]=self.browser.pid
        self.report["fixture_root"]=str(self.fixture_root)
        self.report["fixture_profile_policy"]={"zen.welcome-screen.seen":True,
                                               "browser.aboutwelcome.enabled":False}
        self.checkpoint()

    def focus_space(self,index,sid,label,*,cleanup=False):
        backend=self.args.focus_backend
        self.identity(check_browser=not cleanup)
        spaces=self.spaces()
        target=space_for(spaces,index,sid,label)
        record={"backend":backend,"target":sid,"initial":focus_sample(spaces,target),"steps":[]}
        self.report.setdefault("navigation",[]).append(record)
        self.checkpoint()

        def observe(step_index,step_sid,step_label,step_record):
            def read():
                self.identity(check_browser=not cleanup)
                current=self.spaces()
                step=space_for(current,step_index,step_sid,step_label)
                sample=focus_sample(current,step)
                step_record["last"]=sample
                if sample["focused"]!=[step_sid] or sample["visible_on_display"]!=[step_sid]:
                    raise Pending("Space visibility/focus not settled")
                return (step_sid,step["display"]),sample
            try:
                _,stats=converge(read,timeout=12)
                step_record.update(result="passed",polling=stats)
            except (Refused,Pending,OSError,ValueError,KeyError,subprocess.SubprocessError) as exc:
                self.navigation_failed=True
                step_record.update(result="failed",error=str(exc))
                raise
            finally:
                self.checkpoint()

        initial=record["initial"]
        if initial["focused"]==[sid] and initial["visible_on_display"]==[sid]:
            step={"requested":False,"expected":sid}
            record["steps"].append(step)
            observe(index,sid,label,step)
            return
        if backend=="preselected":
            raise Refused("preselected backend requires target Space already focused and visible")
        if backend=="keyboard":
            route=keyboard_route(spaces,target)
            expected=initial["focused"][0]
            topology=[(s["index"],s["id"],s["display"]) for s in sorted(spaces,key=lambda s:s["index"])]
            for direction,next_index,next_sid in route:
                self.identity(check_browser=not cleanup)
                current=self.spaces()
                if [(s["index"],s["id"],s["display"]) for s in sorted(current,key=lambda s:s["index"])]!=topology:
                    raise Refused("Space topology changed during navigation")
                step_target=space_for(current,next_index,next_sid,label if next_sid==sid else None)
                sample=focus_sample(current,step_target)
                if sample["focused"]!=[expected] or sample["visible_on_display"]!=[expected]:
                    raise Refused("unexpected Space before shortcut; refusing further input")
                step={"direction":direction,"from":expected,"expected":next_sid,"before":sample}
                record["steps"].append(step)
                self.focus_requested=True
                self.checkpoint()
                try:
                    json_run(DRIVER,"space-step",direction)
                    observe(next_index,next_sid,label if next_sid==sid else None,step)
                except (Refused,Pending,OSError,RuntimeError,ValueError,subprocess.SubprocessError) as exc:
                    self.navigation_failed=True
                    step.update(result="failed",error=str(exc))
                    self.checkpoint()
                    raise
                expected=next_sid
        else:
            step={"requested":True,"expected":sid}
            record["steps"].append(step)
            self.focus_requested=True
            self.checkpoint()
            try:
                # A matching payload is required on every explicitly privileged
                # transition; no implicit fallback on an unhealthy payload.
                step["sa_health"]=run(BINARY,"--check-sa").strip()
                self.check_dock()
                run(BINARY,"-m","space","--focus",index)
                observe(index,sid,label,step)
            except (Refused,Pending,OSError,RuntimeError,ValueError,subprocess.SubprocessError) as exc:
                self.navigation_failed=True
                step.update(result="failed",error=str(exc))
                self.checkpoint()
                self.check_dock()
                raise

    def fixture_scope(self):
        self.identity()
        s=self.source(self.spaces())
        if s.get("has-focus") is not True or s.get("is-visible") is not True:
            raise Refused("fixture Space is not focused and visible")
        inventory=self.query("query","--windows")
        try:
            ws=scope(s,inventory,self.browser.pid)
        except Refused as exc:
            self.report["scope_refusal"]={"reason":str(exc),"phase":self.report.get("active_phase"),
                                          **scope_evidence(s,inventory,self.browser.pid)}
            self.checkpoint()
            raise
        return s,ws

    def sample(self,count,ids=None,titles=None,*,timeout=15):
        deadline=time.monotonic()+timeout
        def read():
            s,ws=self.fixture_scope()
            snap=self.query("diagnostics","--snapshot")
            if snap["session"]!=self.session:
                raise Refused("diagnostic session changed")
            # Native process may be initializing: retry read only, never UI commands.
            try:
                observed=json_run(DRIVER,"inspect",self.browser.pid)
            except (Refused,subprocess.TimeoutExpired) as exc:
                raise Pending("fixture native inventory unavailable") from exc
            self.report["last_inventory_observation"]={
                "phase":self.report.get("active_phase"),"expected_count":count,
                "expected_ids":sorted(ids) if ids is not None else None,
                "cached_ids":sorted(ws),"ax_ids":sorted(w["id"] for w in observed.get("ax",[])),
                "cg_ids":sorted(w["id"] for w in observed.get("cg",[])),
                "native_complete":observed.get("complete"),"native_front":observed.get("front"),
                "native_focused":observed.get("focused")}
            try:
                result=verify_observations(s,ws,snap["snapshot"],observed,count,ids,titles)
            except (Pending,Refused) as exc:
                self.guide.emit(self.report.get("active_phase") or "observe",str(exc),
                    requirements=[requirement("cached_count","Expected fixture window count",count,len(ws)),
                                  requirement("ax_count","Expected AX window count",count,len(observed["ax"])),
                                  requirement("cg_count","Expected CG window count",count,len(observed["cg"])),
                                  Requirement("assertions","Converge exact identities and invariants",True,False,
                                              State.PENDING if isinstance(exc,Pending) else State.UNSATISFIED)],
                    remaining=deadline-time.monotonic(),status="waiting")
                raise
            self.guide.emit(self.report.get("active_phase") or "observe","Independent observation checks satisfied",
                requirements=[requirement("assertions","Exact fixture checks",True,True)],
                remaining=deadline-time.monotonic(),status="observed")
            return result
        return converge(read,timeout=timeout)

    def action(self,name,wid,*args):
        if name=="new-tab" and self.args.tab_backend=="keyboard":
            name="new-tab-keyboard"
        self.guide.emit(self.report.get("active_phase") or "action",f"Prepare {name} on fixture window {wid}",status="running")
        self.capture(f"before-{name}",wid)
        preflight={"name":name,"id":wid,"result":"pending","attempts":0}
        self.report["last_action_preflight"]=preflight
        self.checkpoint()
        def read():
            preflight["attempts"]+=1
            try:
                _,ws=self.fixture_scope()
                if wid not in ws or ws[wid].get("pid")!=self.browser.pid:
                    raise Refused("action target is not in fixture inventory")
                if not ws[wid].get("has-ax-reference"):
                    raise Refused("action target is not AX registered")
                self.check_session(self.query("diagnostics","--status"))
                native=inspect_before_action(self.browser.pid)
                return verify_action_inventory(native,ws,self.browser.pid,wid)
            except Pending as exc:
                preflight["last_pending"]=str(exc)
                self.checkpoint()
                raise
        try:
            _,timing=converge(read,timeout=6,stable=1)
            preflight.update(result="passed",polling=timing)
        except (Refused,OSError,ValueError,KeyError,subprocess.SubprocessError) as exc:
            preflight.update(result="failed",error=str(exc))
            raise
        finally:
            self.checkpoint()
        action={"name":name,"id":wid,"result":"pending"}
        if args:
            action["fixture_argument"]=args[0]
        self.report["last_action"]=action
        self.report.setdefault("actions",[]).append(action)
        self.checkpoint()
        self.identity()
        # Preserve the native adapter's stage-level evidence even on success.
        try:
            result=subprocess.run([str(DRIVER),name,str(self.browser.pid),str(wid),*args],
                                  capture_output=True,text=True,timeout=40 if name in ('new-tab','new-tab-keyboard') else 20)
            # Persist complete bounded chrome witnesses separately from concise errors.
            ordinary=[]
            for line in result.stderr.splitlines():
                if line.startswith(("CHROME_BEFORE ","CHROME_AFTER ","CHROME_FINAL ")):
                    stage,payload=line.split(" ",1)
                    try:
                        snapshot=json.loads(payload)
                        filename=f"action-{len(self.report['actions']):02d}-{stage.lower()}.json"
                        write_json(self.out/filename,snapshot)
                        action.setdefault("chrome_witnesses",[]).append(filename)
                    except (ValueError,OSError) as exc:
                        action.setdefault("evidence_errors",[]).append(str(exc))
                elif line.startswith("NAVIGATION_WITNESS "):
                    try:
                        action.setdefault("navigation_witnesses",[]).append(json.loads(line.split(" ",1)[1]))
                    except ValueError as exc:
                        action.setdefault("evidence_errors",[]).append(str(exc))
                else:
                    ordinary.append(line)
            action["driver_stderr"]="\n".join(ordinary)[:4000]
            action["returncode"]=result.returncode
            if result.returncode:
                raise Refused(f"native {name} failed: {action['driver_stderr']}")
            if json.loads(result.stdout).get("submitted") is not True:
                raise Refused("native action submission not confirmed")
            action["result"]="submitted"
            self.guide.emit(self.report.get("active_phase") or "action",f"{name} submitted; observing outcome",status="submitted")
            self.capture(f"after-{name}")
        except (Refused,OSError,ValueError,subprocess.SubprocessError) as exc:
            action.update(result="failed",error=str(exc))
            raise
        finally:
            self.checkpoint()

    def save_phase(self,name,result,timing):
        for wid,generation in result["generations"].items():
            if wid in self.known_generations and generation!=self.known_generations[wid]:
                raise Refused("window incarnation changed between phases")
        self.known_generations.update(result["generations"])
        generation=self.report.get("fixture_application_generation")
        if generation and (not result["observer_async"] or
            set(result["application_generations"].values())!={generation}):
            raise Refused("fixture application observer incarnation changed")
        status=self.query("diagnostics","--status")
        self.check_session(status)
        check=self.query("diagnostics","--check","structural")
        if check["session"]!=self.session or check["structural"]!="pass":
            raise Refused("structural check did not pass")
        history=self.query("diagnostics","--history")
        if history["session"]!=self.session:
            raise Refused("history session changed")
        # No unrelated window titles or full desktop inventory persisted.
        write_json(self.out/f"{name}-history.json",history)
        self.report["phases"][name]={"result":"passed",**result,
            "polling":timing,"status":status,"history_overwritten":history["overwritten"]}
        self.guide.emit(name,"Phase passed",status="passed")
        self.capture(f"settled-{name}")
        self.checkpoint()

    def phase(self,name,count,ids=None,titles=None,timeout=15):
        self.report["active_phase"]=name
        self.checkpoint()
        result,timing=self.sample(count,ids,titles,timeout=timeout)
        self.save_phase(name,result,timing)
        return set(result["ids"])

    def scenario(self):
        self.report["active_phase"]="baseline"
        self.checkpoint()
        result,timing=self.sample(1,timeout=45)
        base=result["ids"][0]
        ids=self.phase("baseline",1,{base},{base:self.pages["base"]["title"]})
        baseline=self.report["phases"]["baseline"]
        generation=baseline["application_generations"].get(str(base),0)
        if not generation or baseline.get("observer_async") is not True:
            raise Refused("fixture application did not use asynchronous observer admission")
        self.report["fixture_application_generation"]=generation
        self.checkpoint()
        # Use deterministic local pages; no external network or real browsing data.
        for name in ("detach1","detach2"):
            self.report["active_phase"]="prepare-"+name
            self.checkpoint()
            self.action("new-tab",base,self.pages[name]["url"])
            self.sample(1,ids,{base:self.pages[name]["title"]})
        self.report["active_phase"]="ordinary"
        self.checkpoint()
        self.action("new-window",base)
        result,timing=self.sample(2)
        new=set(result["ids"])-ids
        if len(new)!=1 or not ids<=set(result["ids"]):
            raise Refused("ordinary creation did not preserve exact prior IDs")
        ordinary=new.pop()
        self.report["ordinary_admission_before_navigation"]={"result":"passed",**result,"polling":timing}
        self.checkpoint()
        self.action("navigate",ordinary,self.pages["ordinary"]["url"])
        ids=self.phase("ordinary",2,ids|{ordinary},{ordinary:self.pages["ordinary"]["title"]})
        detached=[]
        for name in ("detach1","detach2"):
            self.report["active_phase"]=name
            self.checkpoint()
            self.action("select",base,self.pages[name]["title"])
            self.sample(len(ids),ids,{base:self.pages[name]["title"]})
            if self.args.exercise_recovery and name=="detach2":
                self.fixture_scope()
                armed=self.query("diagnostics","--qualification-arm-recovery",self.browser.pid)
                if armed!={"armed":True,"pid":self.browser.pid,"sid":self.args.space_id}:
                    raise Refused("recovery arm witness differs from fixture")
                self.report["recovery_arm"]=armed
                self.checkpoint()
            self.action("detach",base,self.pages[name]["title"])
            result,_=self.sample(len(ids)+1)
            new=set(result["ids"])-ids
            if len(new)!=1 or not ids<=set(result["ids"]):
                raise Refused("detachment did not preserve exact prior IDs")
            wid=new.pop()
            ids=self.phase(name,len(ids)+1,ids|{wid},{wid:self.pages[name]["title"]})
            if self.args.exercise_recovery and name=="detach2":
                phase=self.report["phases"][name]
                self.report["recovery"]=verify_recovery_witness(
                    phase["status"]["qualification_recovery"],self.browser.pid,generation,
                    self.args.space_id,wid,phase["creation_paths"].get(str(wid)))
                self.checkpoint()
                self.capture("settled-recovery")
            detached.append(wid)
        # Exercise title changes on an existing window and prove cache convergence.
        self.report["active_phase"]="titles"
        self.checkpoint()
        initial=self.query("diagnostics","--status")["title_observations"]["applied"]
        for name in ("base","title-final"):
            self.action("navigate",ordinary,self.pages[name]["url"])
            self.sample(len(ids),ids,{ordinary:self.pages[name]["title"]})
        ids=self.phase("titles",len(ids),ids,{ordinary:self.pages["title-final"]["title"]})
        final=self.report["phases"]["titles"]["status"]["title_observations"]["applied"]
        if final<=initial:
            raise Refused("title convergence did not exercise asynchronous title worker")
        if self.args.return_index is not None:
            self.destination(self.spaces())
            self.focus_space(self.args.return_index,self.args.return_id,RETURN_LABEL)
            self.focus_space(self.args.space_index,self.args.space_id,SOURCE_LABEL)
            self.phase("returned",len(ids),ids)
        else:
            self.report["phases"]["returned"]={"result":"unobservable","reason":"no second disposable Space"}
            self.checkpoint()
        for wid in detached:
            self.action("close",wid)
            ids=ids-{wid}
            self.sample(len(ids),ids)
        self.phase("closed",2,{base,ordinary})
        final_status=self.report["phases"]["closed"]["status"]
        before=self.report["diagnostics_initial"]["reconciliation"]
        after=final_status["reconciliation"]
        self.report["coverage"]={
            "title_worker":"exercised",
            "periodic_recovery":"exact_recovery_passed" if self.args.exercise_recovery else
                "observed_admission" if after["registered"]>before["registered"] else "unexercised",
            "deterministic_missed_notification":"passed" if self.args.exercise_recovery else "not_requested",
            "application_observer_admission":"exact_fixture_verified",
            "initial_metadata_prepared":"exercised" if baseline["creation_paths"].get(str(base))==5 else "not_exercised",
            "ordinary_metadata_prepared":"exercised" if self.report["phases"]["ordinary"]["creation_paths"].get(str(ordinary))==1 else "not_exercised",
            "first_detach_metadata_prepared":"exercised" if self.report["phases"]["detach1"]["creation_paths"].get(str(detached[0]))==1 else "not_exercised",
            "window_creation_paths":{name:phase.get("creation_paths",{}) for name,phase in self.report["phases"].items()},
            "space_round_trip":"exercised" if self.args.return_index is not None else "unobservable",
            "layout_geometry":{name:phase["layout_geometry"]["result"] for name,phase in self.report["phases"].items()
                               if "layout_geometry" in phase},
        }
        self.report["active_phase"]=None
        self.checkpoint()
        if self.args.require_feasible_layout:
            failures={name:result for name,result in self.report["coverage"]["layout_geometry"].items()
                      if result!="observed_fit"}
            if failures:
                raise Refused(f"strict intended-layout qualification failed: {failures}")

    def failure_evidence(self):
        if self.daemon_pid is None:
            return
        try:
            if yabai_pids()!=[self.daemon_pid] or process_executable(self.daemon_pid)!=BINARY.resolve():
                return
            status=self.query("diagnostics","--status")
            if self.session is not None and status["session"]!=self.session:
                return
            self.report["failure_status"]=status
            try:
                focus=self.query("diagnostics","--focus-state")
                if focus["session"]==status["session"]:
                    self.report["failure_focus_state"]=focus
            except (Refused,OSError,ValueError,KeyError,subprocess.SubprocessError) as exc:
                self.report["failure_focus_state_error"]=str(exc)
            history=self.query("diagnostics","--history")
            if history["session"]==status["session"]:
                write_json(self.out/"failure-history.json",history)
            if self.browser is not None and self.browser.poll() is None and process_executable(self.browser.pid)==self.browser_exe:
                try:
                    self.report["failure_fixture_native"]=json_run(DRIVER,"inspect",self.browser.pid)
                except (Refused,OSError,ValueError,subprocess.SubprocessError):
                    pass
                try:
                    self.report["failure_fixture_cached"]=[
                        {"id":w["id"],"title":w.get("title"),"space":w.get("space"),
                         "has-ax-reference":w.get("has-ax-reference"),"is-floating":w.get("is-floating")}
                        for w in self.query("query","--windows") if w.get("pid")==self.browser.pid]
                except (Refused,OSError,ValueError,subprocess.SubprocessError):
                    pass
        except (Refused,OSError,RuntimeError,ValueError,KeyError,subprocess.SubprocessError):
            pass

    def cleanup(self):
        errors=[]
        # Only the process we spawned, never any other Zen PID. A live child
        # cannot be confused with a reused PID while it remains unreaped.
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
                errors.append(f"fixture exit: {type(exc).__name__}")
        if self.fixture_root is not None and (self.browser is None or self.browser.poll() is not None):
            try:
                # If launch delegated to another process, preserve the profile
                # rather than removing files still in use. Never kill by name.
                process_list=run("ps","-ww","-axo","pid=,command=")
                if any(str(self.fixture_root) in line and " -profile " in line
                       for line in process_list.splitlines()):
                    raise Refused("another process still references fixture profile")
                shutil.rmtree(self.fixture_root)
            except (OSError,Refused,subprocess.SubprocessError) as exc:
                errors.append(f"fixture profile preserved at {self.fixture_root}: {exc}")
        # Restore only focus, and only if still on a test Space and the
        # original index/ID is unchanged. Do not move, destroy or relabel Spaces.
        if self.original_space is not None and (self.focus_requested or self.browser is not None or self.provisioned):
            try:
                self.check_dock()
                if find_scroot() or yabai_pids()!=[self.daemon_pid] or process_executable(self.daemon_pid)!=BINARY.resolve():
                    raise Refused("daemon identity changed before cleanup")
                spaces=self.spaces()
                if self.browser is not None:
                    # Require stable empty membership and no tracked fixture PID
                    # anywhere, rather than assuming one empty Space query proves cleanup.
                    def empty():
                        s=space_for(self.spaces(),self.args.space_index,self.args.space_id)
                        inventory=self.query("query","--windows")
                        evidence=scope_evidence(s,inventory,self.browser.pid)
                        self.report["cleanup_last_scope"]=evidence
                        if evidence["owned_count"]:
                            raise Pending("fixture PID still present in window inventory")
                        if evidence["foreign_count"]:
                            raise Pending("foreign window remains in disposable Space")
                        if evidence["member_count"]:
                            raise Pending("unresolved window membership remains in disposable Space")
                        return s["id"],s
                    try:
                        converge(empty,timeout=10)
                    finally:
                        self.checkpoint()
                # Restore provisioned layout and label only if the exact
                # Space is empty and its current properties are ours/original.
                for record in reversed(self.provisioned):
                    index,sid=record["index"],record["id"]
                    s=space_for(self.spaces(),index,sid)
                    if s["windows"] or s["label"] not in (record["label"],record["assigned_label"]) or s["type"] not in (record["type"],record["assigned_type"]):
                        raise Refused("provisioned Space changed; refusing restoration")
                    if s["type"]!=record["type"]:
                        run(BINARY,"-m","space",index,"--layout",record["type"])
                    s=space_for(self.spaces(),index,sid)
                    if s["windows"]:
                        raise Refused("Space occupied during restoration")
                    if s["label"]!=record["label"]:
                        if record["label"]:
                            run(BINARY,"-m","space",index,"--label",record["label"])
                        else:
                            run(BINARY,"-m","space",index,"--label")
                    s=space_for(self.spaces(),index,sid)
                    if (s["type"],s["label"])!=(record["type"],record["label"]):
                        raise Refused("Space restoration not verified")
                original=space_for(self.spaces(),*self.original_space)
                focused=[s for s in self.spaces() if s.get("has-focus")]
                if len(focused)==1 and focused[0]["id"] in {self.args.space_id,self.args.return_id} and not original.get("has-focus"):
                    if self.navigation_failed:
                        raise Refused("navigation failed; original focus requires manual restoration")
                    self.focus_space(*self.original_space,None,cleanup=True)
                elif not original.get("has-focus") or not original.get("is-visible"):
                    raise Refused("original focus not restored; unexpected active Space, no further input")
            except (Refused,Pending,OSError,ValueError,KeyError,subprocess.SubprocessError) as exc:
                errors.append(f"desktop cleanup: {exc}")
        if self.daemon is not None:
            if self.report.get("recovery_arm"):
                try:
                    def retirement():
                        self.identity(check_browser=False)
                        status=self.query("diagnostics","--status")
                        self.check_session(status)
                        witness=status["qualification_recovery"]
                        if (witness["pid"]!=self.browser.pid or
                            witness["generation"]!=self.report["fixture_application_generation"]):
                            raise Refused("retirement incarnation changed")
                        if not witness["retired_ns"] or witness["retired_ns"]<witness["armed_ns"]:
                            raise Pending("exact asynchronous fixture observer retirement not witnessed")
                        return witness["retired_ns"],status
                    status,timing=converge(retirement,timeout=10)
                    self.report["observer_retirement"]={"result":"passed","polling":timing,
                        "witness":status["qualification_recovery"]}
                    self.report["diagnostics_cleanup"]=status
                except (Refused,Pending,OSError,ValueError,KeyError,subprocess.SubprocessError) as exc:
                    errors.append(f"observer retirement qualification: {exc}")
            try:
                self.identity(check_browser=False)
                history=self.query("diagnostics","--history")
                if history["session"]!=self.session:
                    raise Refused("cleanup history session changed")
                write_json(self.out/"cleanup-history.json",history)
            except (Refused,OSError,ValueError,KeyError,subprocess.SubprocessError) as exc:
                self.report["cleanup_history_error"]=str(exc)
            try:
                stop_child(self.daemon)
            except (OSError,subprocess.SubprocessError) as exc:
                errors.append(f"owned daemon exit: {type(exc).__name__}")
        return {"result":"failed" if errors else "passed","errors":errors}


def classify_failure(report):
    """Conservative attribution: never infer a daemon defect from missing fixture evidence."""
    phase=report.get("active_phase")
    action=report.get("last_action") or {}
    preflight=report.get("last_action_preflight") or {}
    if phase=="preflight":
        return "BLOCKED_ENVIRONMENT"
    if action.get("result")=="failed" and preflight.get("result")=="passed":
        return "FAILED_FIXTURE_ACTION"
    if preflight.get("result")=="failed":
        return "FAILED_EXTERNAL_OBSERVATION"
    return "UNATTRIBUTED"


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--space-index",type=int,required=True)
    p.add_argument("--space-id",type=int,required=True)
    p.add_argument("--return-index",type=int)
    p.add_argument("--return-id",type=int)
    p.add_argument("--zen-app",type=Path,default=Path("/Applications/Zen.app"))
    p.add_argument("--output",type=Path,required=True,help="fresh private report directory")
    p.add_argument("--focus-backend",choices=("keyboard","yabai","preselected"),default="keyboard",
                   help="keyboard: adjacent Ctrl-arrow shortcuts on one display; yabai: explicit candidate focus test; preselected: no navigation")
    p.add_argument("--tab-backend",choices=("menu","keyboard"),default="menu",
                   help="one explicit new-tab stimulus; no automatic mutation fallback")
    p.add_argument("--exercise-recovery",action="store_true",
                   help="own a fresh daemon and deliberately suppress the second fixture detachment creation notification")
    p.add_argument("--require-feasible-layout",action="store_true",
                   help="after completing functional phases, require independently observed fit to each intended tile")
    p.add_argument("--allow-ui",action="store_true",help="explicitly permit fixture UI actions")
    p.add_argument("--provision-empty",action="store_true",help="temporarily label and set layout of explicitly selected empty Spaces; restore afterwards")
    add_options(p)
    a=p.parse_args()
    if not math.isfinite(a.countdown) or not math.isfinite(a.prepare_timeout) or not 0<=a.countdown<=300 or not 0<a.prepare_timeout<=900:
        p.error("invalid countdown or preparation timeout")
    if sys.platform!="darwin" or not a.allow_ui:
        p.error("macOS and explicit --allow-ui required")
    if min(a.space_index,a.space_id)<1 or (a.return_index is None)!=(a.return_id is None):
        p.error("positive source identity and paired return identity required")
    if a.return_index is not None and (min(a.return_index,a.return_id)<1 or
        a.return_index==a.space_index or a.return_id==a.space_id):
        p.error("return Space must be distinct and positive")
    if a.focus_backend=="preselected" and a.return_index is not None:
        p.error("preselected backend cannot exercise a Space round trip")
    if not DRIVER.is_file():
        p.error("run just build-qualification-ui-driver")
    os.umask(0o077)
    out=a.output.resolve()
    try:
        out.mkdir(mode=0o700,parents=False,exist_ok=False)
    except OSError as exc:
        p.error(f"new report directory required: {exc}")
    report={"schema":1,"result":"incomplete","phases":{},"active_phase":"preflight",
            "source":{"index":a.space_index,"id":a.space_id},
            "return":{"index":a.return_index,"id":a.return_id},
            "geometry_tolerance_points":8,"focus_backend":a.focus_backend,"exercise_recovery":a.exercise_recovery,
            "require_feasible_layout":a.require_feasible_layout,"tab_backend":a.tab_backend}
    s=Session(a,out,report)
    def on_term(signum,frame):
        raise KeyboardInterrupt
    signal.signal(signal.SIGTERM,on_term)
    s.checkpoint()
    try:
        s.start()
        s.scenario()
        report["result"]="passed" if a.return_index is not None else "passed_partial_coverage"
    except (Refused,Pending,KeyboardInterrupt,OSError,RuntimeError,ValueError,KeyError,subprocess.SubprocessError) as exc:
        report["result"]="failed"
        report["error"]=str(exc) or type(exc).__name__
        report["failure_class"]=classify_failure(report)
        s.guide.emit("failure",report["error"],status="failed")
        s.failure_evidence()
        s.capture("failure")
        s.checkpoint()
        print(f"FAIL: {report['error']}",file=sys.stderr)
    finally:
        s.guide.emit("cleanup","Restoring only owned resources",status="running")
        try:
            report["cleanup"]=s.cleanup()
        except (Exception,KeyboardInterrupt) as exc:
            report["cleanup"]={"result":"failed","errors":[str(exc) or type(exc).__name__]}
        if report["cleanup"]["result"]!="passed":
            report["result"]="failed"
        s.guide.emit("cleanup","Cleanup finished",status=report["cleanup"]["result"])
        s.checkpoint()
        try:
            archive=s.evidence.finalize(report,archive=not a.no_archive)
            if archive:
                print(f"Evidence archive: {archive}")
        except (OSError,ValueError,RuntimeError) as exc:
            report["packaging_error"]=str(exc)
            s.checkpoint()
            print(f"Evidence packaging failed; private directory retained: {out}",file=sys.stderr)
    s.guide.finish(report["result"],report.get("error"),report.get("cleanup"),report.get("packaging_error"))
    print(f"{report['result']}: {out/'report.json'}")
    return 0 if report["result"].startswith("passed") else 1


if __name__=="__main__":
    raise SystemExit(main())
