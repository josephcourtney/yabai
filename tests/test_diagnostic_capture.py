import importlib.util
from pathlib import Path

import pytest

spec = importlib.util.spec_from_file_location("diagnostic_capture", Path(__file__).parents[1]/"scripts/diagnostic_capture.py")
m = importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)


def snapshot(revision, ns=1):
    return {"session":"test","snapshot":{"revision":revision,"epoch":1,"ns":ns,
             "truncated":False,"windows":[],"views":[],"nodes":[]}}


def observation():
    return {"start_ns":2,"end_ns":3,"cg_available":True,"cg_incomplete":False,
            "cg_windows":[{"id":5,"pid":6,"layer":0,"frame":[1,2,3,4]}]}


def test_comparable_candidate_is_not_violation():
    result = m.compare(snapshot(1), observation(), snapshot(2,4))
    assert result["outcome"] == "candidates"
    assert result["eligibility"] == "unobservable"
    assert result["candidates"][0]["kind"] == "visible_cg_not_registered"


def test_intervening_event_is_unobservable():
    assert m.compare(snapshot(1),observation(),snapshot(3,4))["outcome"] == "unobservable"


def test_partial_cg_is_unobservable():
    observed=observation()
    observed["cg_incomplete"]=True
    assert m.compare(snapshot(1),observed,snapshot(2,4))["outcome"] == "unobservable"


def test_private_export_and_cap(tmp_path, monkeypatch):
    d=tmp_path/"captures"
    path=m.private_write(d,{"schema":1})
    assert path.stat().st_mode & 0o777 == 0o600
    assert d.stat().st_mode & 0o777 == 0o700
    monkeypatch.setattr(m,"MAX_FILES",1)
    with pytest.raises(ValueError):
        m.private_write(d,{"schema":1})


def test_refuse_public_directory(tmp_path):
    d=tmp_path/"public"
    # A qualification shell uses umask 077. Explicitly create the negative
    # control inside pytest's private parent even under that restrictive mask.
    d.mkdir(mode=0o700)
    d.chmod(0o755)
    assert d.stat().st_mode & 0o777 == 0o755
    with pytest.raises(PermissionError):
        m.private_write(d,{})


def test_transition_not_comparable():
    a=snapshot(1)
    a["snapshot"]["gesture"]=True
    assert m.compare(a,observation(),snapshot(2,4))["outcome"]=="unobservable"


def test_stale_tmp_consumes_retention(tmp_path,monkeypatch):
    d=tmp_path/"captures"
    d.mkdir(mode=0o700)
    (d/".abandoned.tmp").write_text("partial")
    monkeypatch.setattr(m,"MAX_FILES",1)
    with pytest.raises(ValueError):
        m.private_write(d,{"schema":1})

def test_management_capture_requires_one_session():
    snapshot_record = {"schema": 1, "session": "s", "snapshot": {}}
    history_record = {"schema": 1, "session": "s", "events": [{"window_id": 23638}]}
    records = {"--snapshot": snapshot_record, "--management-history": history_record}
    capture = m.capture_management(records.__getitem__)
    assert capture["kind"] == "management"
    assert capture["snapshot"] == snapshot_record
    assert capture["management_history"] == history_record
    records["--management-history"] = dict(history_record, session="other")
    try:
        m.capture_management(records.__getitem__)
    except ValueError:
        pass
    else:
        raise AssertionError("mixed daemon sessions accepted")


def witnessed_geometry():
    from copy import deepcopy
    start = snapshot(1)
    model = start["snapshot"]
    model.update(structural_violations=0, views=[{"sid": 9, "layout": 1, "flags": 0x200}])
    obs = observation()
    obs.update(ax_trusted=True, ax_id_available=True, ax_outcome="partial",
               ax_windows=[], cg_windows=[])
    for wid, x in [(5, 0), (6, 420)]:
        frame = [x, 0, 500, 800]
        model["windows"].append({"id": wid, "pid": 10, "managed_space": 9,
                                 "generation": wid, "application_generation": 13,
                                 "cached_frame": frame})
        model["nodes"].append({"sid": 9, "windows": [wid], "zoom": -1,
                               "raw_area": [x, 0, 420, 800]})
        obs["cg_windows"].append({"id": wid, "pid": 10, "layer": 0, "frame": frame})
        obs["ax_windows"].append({"pid": 10, "id": wid, "frame": frame,
                                  "start_ns": 2, "end_ns": 3})
    end = deepcopy(start)
    end["snapshot"].update(revision=2, ns=4)
    return start, obs, end


def test_independent_geometry_preserves_uncertainty(monkeypatch):
    monkeypatch.syspath_prepend(str(Path(__file__).parents[1] / "scripts"))
    a, obs, b = witnessed_geometry()
    result = m.compare(a, obs, b)
    assert result["coverage"]["registered_ax_cg_agreement"] == 2
    geometry = result["raw_geometry"][0]
    assert geometry["result"] == "overlap"
    assert geometry["overlaps"][0]["width"] == 80
    assert geometry["feasibility"] == result["geometry_convergence"] == "unobservable"
    for s in (a, b):
        s["snapshot"]["windows"][0]["learned_minimum"] = [500, 0]
    assert m.compare(a, obs, b)["raw_geometry"][0]["result"] == "known_minimum_conflict"
    obs["ax_windows"][1]["frame"] = [420, 0, 420, 800]
    result = m.compare(a, obs, b)
    assert result["raw_geometry"][0]["result"] == "unobservable"
    assert result["candidates"][-1]["kind"] == "ax_cg_disagreement"


def test_ax_gap_and_stale_incarnation(monkeypatch):
    monkeypatch.syspath_prepend(str(Path(__file__).parents[1] / "scripts"))
    a, obs, b = witnessed_geometry()
    obs["ax_windows"].append({"pid": 17, "id": 19, "frame": [0, 0, 12, 12],
                              "start_ns": 2, "end_ns": 3})
    assert m.compare(a, obs, b)["candidates"][0] == {
        "kind": "ax_not_registered", "pid": 17, "id": 19, "visible_cg": False}
    b["snapshot"]["windows"][0]["generation"] += 1
    assert m.compare(a, obs, b)["outcome"] == "unobservable"


@pytest.mark.parametrize("bad", ["duplicate", "time", "nan", "zero", "untrusted"])
def test_invalid_ax_never_proves_geometry(bad):
    a, obs, b = witnessed_geometry()
    row = obs["ax_windows"][0]
    if bad == "duplicate":
        obs["ax_windows"].append(row)
    elif bad == "time":
        row["start_ns"] = 1
    elif bad == "nan":
        row["frame"] = [0, 0, float("nan"), 1]
    elif bad == "zero":
        row["id"] = 0
    else:
        obs["ax_trusted"] = False
    result = m.compare(a, obs, b)
    assert "raw_geometry" not in result and not result["candidates"]


def test_subprocess_budget(monkeypatch):
    import subprocess
    import sys
    monkeypatch.setattr(m, "MAX_REPLY", 64)
    def run(source, timeout=3):
        return m.invoke([sys.executable, "-c", source], timeout=timeout)
    assert run('print(\'{"schema":1}\')') == {"schema": 1}
    with pytest.raises(ValueError, match="exceeds"):
        run("print('a' * 1000000)")
    with pytest.raises(subprocess.TimeoutExpired):
        run("import time; time.sleep(10)", timeout=0.1)
    with pytest.raises(subprocess.CalledProcessError):
        run("raise SystemExit(3)")


@pytest.mark.parametrize("state", ["absent", "unobservable", "ambiguous", "different_executable"])
def test_watchdog_never_queries_unidentified_daemon(state):
    report, reply = m.watchdog_probe(lambda: (state, None), lambda: pytest.fail("queried"))
    assert report["state"] == state and reply is None


def test_watchdog_timeout_restart_and_recovery():
    import subprocess
    def identity():
        return "present", 14
    def timeout():
        raise subprocess.TimeoutExpired("probe", 2)
    report, reply = m.watchdog_probe(identity, timeout)
    assert report["state"] == "timeout" and reply is None
    status = {"daemon_pid": 14, "session": "A", "incident": 0, "incident_complete": False}
    changing = iter([identity(), ("present", 15)])
    report, reply = m.watchdog_probe(lambda: next(changing), lambda: status)
    assert report["state"] == "identity_changed" and reply is None
    times = iter([17, 114])
    report, reply = m.watchdog_probe(identity, lambda: status, lambda: next(times))
    assert report["state"] == "responsive" and reply == status and report["elapsed_ns"] == 97


def test_incident_dedup_even_when_observer_fails():
    saved, state = [], {}
    current = {"session": "A", "incident": 19, "incident_complete": True}
    def query(token):
        assert token == "--incident"
        return {"session": "A", "id": 19, "complete": True}
    def observe(cg_only):
        assert cg_only
        return {"before": {"session": "A"}, "after": {"session": "B"}}
    for _ in range(2):
        with pytest.raises(ValueError, match="session changed"):
            m.watch_cycle(current, observe, query, saved.append, state, False, True)
    assert len(saved) == 1 and saved[0]["kind"] == "incident"
    assert state["last_incident"] == ("A", 19)


def test_cancellable_diagnostic_child():
    import subprocess
    import sys
    import threading
    import time
    stop = threading.Event()
    for source in ("import time; time.sleep(10)", "import os,time; os.close(1); time.sleep(10)"):
        stop.clear()
        timer = threading.Timer(0.15, stop.set)
        timer.start()
        started = time.monotonic()
        try:
            with pytest.raises(InterruptedError):
                m.invoke([sys.executable,"-c",source], timeout=4, cancelled=stop)
            assert time.monotonic()-started < 3
        finally:
            timer.cancel()
            timer.join()
    with pytest.raises(InterruptedError):
        m.invoke(["must-not-launch"],cancelled=stop)
    with pytest.raises(ValueError,match="exceeds"):
        m.invoke([sys.executable,"-c","print('x'*8192)"],limit=64)
    with pytest.raises(ValueError,match="duplicate"):
        m.invoke([sys.executable,"-c",'''print('{"schema":1,"schema":1}')'''])


@pytest.mark.parametrize("kwargs", [
    {"timeout":float("nan")}, {"timeout":float("inf")}, {"timeout":False},
    {"timeout":-1}, {"timeout":61}, {"limit":True}, {"limit":1.5}, {"limit":0},
])
def test_invalid_probe_budget_never_spawns(kwargs, monkeypatch):
    monkeypatch.setattr(m.subprocess, "Popen", lambda *a, **k: pytest.fail("launched"))
    with pytest.raises(ValueError):
        m.invoke(["synthetic"], **kwargs)


def test_invalid_numeric_and_nested_replies():
    import sys
    with pytest.raises(ValueError, match="nonfinite"):
        m.invoke([sys.executable, "-c", '''print('{"schema":1,"value":1e999}')'''])
    with pytest.raises(ValueError, match="deeply nested"):
        m.invoke([sys.executable, "-c", '''print('['*10000+'0'+']'*10000)'''])


def test_withdrawal_during_decode(monkeypatch):
    import sys
    import threading
    event = threading.Event()
    decode = m.json.loads
    def withdraw(*args, **kwargs):
        result = decode(*args, **kwargs)
        event.set()
        return result
    monkeypatch.setattr(m.json, "loads", withdraw)
    with pytest.raises(InterruptedError):
        m.invoke([sys.executable, "-c", '''print('{"schema":1}')'''], cancelled=event)


def test_failed_helper_with_inherited_stdout(tmp_path):
    import subprocess
    import sys
    import time
    # Leader exits immediately. Its child holds stdout after the leader exits.
    marker = tmp_path / "survived"
    script = """import subprocess,sys
subprocess.Popen([sys.executable,"-c",
    "import pathlib,sys,time; time.sleep(0.6); pathlib.Path(sys.argv[1]).touch()",sys.argv[1]])
"""
    with pytest.raises(subprocess.TimeoutExpired):
        m.invoke([sys.executable, "-c", script, str(marker)], timeout=0.3)
    time.sleep(0.8)
    assert not marker.exists()


def test_pin_rejects_substitution_during_or_before_command(monkeypatch, tmp_path):
    target = tmp_path / "helper"
    target.write_bytes(b"fixture")
    target.chmod(0o700)
    alias = tmp_path / "alias"
    alias.symlink_to(target)
    pin = m.PinnedExecutable(alias)
    replacement = tmp_path / "replacement"
    replacement.write_bytes(b"fixture")
    replacement.chmod(0o700)
    calls = []
    def changed(argv, **kwargs):
        calls.append(argv)
        replacement.replace(target)
        return {"schema":1}
    monkeypatch.setattr(m, "invoke", changed)
    with pytest.raises(PermissionError, match="changed"):
        pin.run("probe")
    with pytest.raises(PermissionError, match="changed"):
        pin.run("probe")
    assert calls == [[str(target.resolve()),"probe"]]


def test_private_export_stops_at_byte_quota(tmp_path, monkeypatch):
    monkeypatch.setattr(m, "MAX_CAPTURE", 80)
    class StopEarly(list):
        def __iter__(self):
            yield "x"*100
            pytest.fail("continued serializing an oversized capture")
    with pytest.raises(ValueError, match="retention cap"):
        m.private_write(tmp_path/"private", {"data":StopEarly([1,2])})
    assert not list((tmp_path/"private").glob("*.json"))

def test_quoted_structure_and_numeric_limits():
    import sys
    import json
    text = '"\\' + '['*100
    good = {"schema":1,"text":text,"sequence":2**64-1}
    def reply(value):
        return m.invoke([sys.executable,"-c",f"print({json.dumps(value)!r})"])
    assert reply(good) == good
    with pytest.raises(ValueError, match="oversized reply integer"):
        reply(dict(good,number=10**500))


def observed_membership():
    from copy import deepcopy
    start, obs = snapshot(1),observation()
    frame = [1,2,400,200]
    hidden = (1<<32)+9
    model = start["snapshot"]
    model.update(gesture=False,mission_control=False,structural_violations=0,active_space=9)
    model["windows"] = [dict(pid=6,id=5,eligible=True,generation=3,application_generation=4,
                             flags=1,managed_space=hidden,layout_effect={"state":2},cached_frame=frame)]
    model["views"] = [{"sid":hidden}]
    obs.update(cg_end_ns=3,end_ns=6)
    obs["cg_windows"][0]["frame"] = frame
    obs["visibility"] = dict(outcome="complete",start_ns=4,end_ns=5,visible=[9,10],
        user_spaces=[9,10,hidden],windows=[dict(pid=6,id=5,spaces=[hidden],bounds=frame,screen=frame[:])])
    end = deepcopy(start)
    end["snapshot"].update(revision=2,ns=7)
    return start,obs,end


def test_hidden_membership_is_only_a_candidate():
    start,obs,end = observed_membership()
    result = m.compare(start,obs,end)
    assert result["candidates"] == [dict(kind="on_screen_only_hidden_membership",pid=6,id=5,
                                         generation=3,application_generation=4,sid=(1<<32)+9)]
    assert result["membership"]=="unobservable" and result["geometry_convergence"]=="unobservable"
    # A non-focused display can still carry a visible membership.
    obs["visibility"]["visible"].append((1<<32)+9)
    result = m.compare(start,obs,end)
    assert not result["candidates"] and result["visibility"]["windows"][0]["outcome"]=="visible_membership"


@pytest.mark.parametrize("fault", [
    "incomplete", "unsupported", "partial", "deadline", "missing", "moved", "postdating", "clock",
    "duplicate", "bool", "pid", "bad_frame", "shrunk", "animated", "system", "another_display",
    "omitted", "truncated", "epoch", "revision", "mission", "gesture", "focus", "sticky", "float",
    "minimized", "fullscreen", "ineligible", "superseded", "reused", "missing_token", "missing_app",
    "foreign", "pending", "zero", "ambiguous", "changed_model", "unmanaged", "empty", "duplicate_space"
])
def test_visibility_exemptions(fault):
    start,obs,end = observed_membership()
    data = obs["visibility"]
    row = data["windows"][0]
    for snap in (start["snapshot"],end["snapshot"]):
        w = snap["windows"][0]
        if fault=="truncated": snap["truncated"]=True
        if fault=="mission": snap["mission_control"]=True
        if fault=="gesture": snap["gesture"]=True
        if fault=="focus": snap["active_space"]=7
        if fault=="sticky": w["flags"]=16
        if fault=="float": w["flags"]=8
        if fault=="minimized": w["flags"]=4
        if fault=="fullscreen": w["flags"]=2
        if fault=="ineligible": w["eligible"]=False
        if fault=="missing_token": w["generation"]=0
        if fault=="missing_app": w.pop("application_generation")
        if fault=="foreign": w["pid"]=33
        if fault=="pending": w["layout_effect"]["state"]=1
        if fault=="superseded": w["layout_effect"]["state"]=5
        if fault=="unmanaged": w["managed_space"]=0
        if fault=="changed_model": w["managed_space"]=9
    if fault=="incomplete": obs["cg_incomplete"]=True
    if fault in ("unsupported","partial","deadline"): data["outcome"]=fault
    if fault=="missing": del obs["visibility"]
    if fault=="moved": row["screen"][0]+=100
    if fault=="postdating": data["end_ns"]=7
    if fault=="clock": data["start_ns"]=True
    if fault=="duplicate": data["windows"].append(row)
    if fault=="bool": row["spaces"]=[True]
    if fault=="pid": row["pid"]=60
    if fault=="bad_frame": row["screen"][3]=float("nan")
    if fault=="shrunk": row["screen"][3]-=1.01
    if fault=="animated": row["screen"][3]+=5
    if fault=="system": data["user_spaces"]=[9,10]
    if fault=="another_display": data["visible"].append(17)
    if fault=="omitted": data["windows"]=[]
    if fault=="epoch": end["snapshot"]["epoch"]+=1
    if fault=="revision": end["snapshot"]["revision"]+=1
    if fault=="reused": end["snapshot"]["windows"][0]["generation"]+=1
    if fault=="zero": row["spaces"]=[0]
    if fault=="empty": row["spaces"]=[]
    if fault=="ambiguous": row["spaces"].append(11)
    if fault=="duplicate_space": data["visible"].append(9)
    result = m.compare(start,obs,end)
    assert not any(r["kind"]=="on_screen_only_hidden_membership" for r in result["candidates"])
    if fault=="shrunk":
        assert result["visibility"]["windows"][0]["outcome"]=="possible_pip_or_transform"


@pytest.mark.parametrize("extra", [[],["--visibility"],["--visibility","--watch"]])
def test_visibility_routing(monkeypatch, extra, tmp_path):
    start,obs,end = observed_membership()
    calls = []
    replies = iter([start,obs,end,start,obs,end])
    class Pin:
        def __init__(self,path):
            self.path = str(path)
        def run(self,*args,**kwargs):
            calls.append((self.path,args))
            return next(replies)
    monkeypatch.setattr(m, "PinnedExecutable",Pin)
    saved=[]
    monkeypatch.setattr(m,"private_write",lambda directory,row:saved.append(row))
    monkeypatch.setattr(m.sys,"argv",["capture","--binary","client","--observer","probe",
                                      "--directory",str(tmp_path),*extra])
    def watch(status, observe, query, persist, state, full, allow_candidate):
        assert full
        observe(False)
        observe(True)
        raise KeyboardInterrupt
    monkeypatch.setattr(m,"watchdog_probe",lambda *_:({"state":"test"},{}))
    monkeypatch.setattr(m,"watch_cycle",watch)
    m.main()
    read = ("client",("-m","diagnostics","--snapshot"))
    expected = [read,("probe",("--visibility",) if extra else ()),read]
    if "--watch" in extra:
        expected.extend([read,("probe",("--cg-only",)),read])
    assert calls==expected


@pytest.mark.parametrize("flags",[[],["--observer","fake","--management"],["--observer","fake","--incident"]])
def test_visibility_requires_observer(monkeypatch,tmp_path,flags):
    monkeypatch.setattr(m.sys,"argv",["capture","--binary","client","--directory",str(tmp_path),
                                      "--visibility",*flags])
    monkeypatch.setattr(m,"PinnedExecutable",lambda *_:pytest.fail("should refuse before pinning"))
    with pytest.raises(SystemExit):
        m.main()


@pytest.mark.parametrize("case", ["missing_view", "duplicate_view", "bool_flag", "bool_revision", "bool_epoch"])
def test_visibility_requires_typed_stable_owner(case):
    start, obs, end = observed_membership()
    model = end["snapshot"]
    if case == "bool_revision":
        start["snapshot"]["revision"] = True
    elif case == "bool_epoch":
        model["epoch"] = True
    elif case == "bool_flag":
        model["windows"][0]["flags"] = True
    else:
        for side in (start, end):
            side["snapshot"]["views"] *= 0 if case == "missing_view" else 2
    assert not m.compare(start, obs, end)["candidates"]
