"""Portable behavioral tests; native capture and UI effects have separate gates."""
import io
import json
from pathlib import Path
import subprocess
import sys
import tarfile

import pytest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
from qualification_guidance import Guide, State, Requirement, requirement, NotReady
from qualification_evidence import Evidence, display_for_window, inventory, archive_directory, annotate_capture


class Clock:
    t=0.0
    def now(self):
        return self.t
    def sleep(self,duration):
        self.t+=duration


def test_countdown_resets_on_unsatisfied_and_requires_final_guard():
    clock=Clock()
    events=[]
    def observe():
        ready=clock.t<1.0 or clock.t>=2.0
        return [requirement("space","select disposable",True,ready)]
    guide=Guide(clock=clock.now,sleep=clock.sleep,sink=events.append,mode="quiet")
    final=guide.prepare(observe,countdown=2,stability=.5,timeout=8,interval=.25)
    assert clock.t>=4.5
    assert final[0].ready
    assert any(e["status"]=="waiting" for e in events)
    assert events[-1]["status"]=="ready"


def test_mandatory_unobservable_never_ready_but_optional_unobservable_does_not_block():
    clock=Clock()
    guide=Guide(clock=clock.now,sleep=clock.sleep,mode="quiet")
    unknown=Requirement("permission","grant permission",True,None,State.UNOBSERVABLE)
    with pytest.raises(NotReady):
        guide.prepare(lambda:[unknown],countdown=0,stability=0,timeout=1)
    opt=Requirement("capture","optional capture",True,None,State.UNOBSERVABLE,False)
    assert guide.prepare(lambda:[opt],countdown=0,stability=0,timeout=1)==(opt,)


def test_final_guard_change_restarts_countdown():
    clock=Clock()
    n=0
    def observe():
        nonlocal n
        n+=1
        return [requirement("scope","same scope",True,n!=3)]
    guide=Guide(clock=clock.now,sleep=clock.sleep,mode="quiet")
    guide.prepare(observe,countdown=.25,stability=0,timeout=3,interval=.25)
    assert clock.t>=.75


def test_json_progress_is_machine_readable():
    out=io.StringIO()
    guide=Guide(stream=out,mode="json")
    guide.emit("prepare","Select Space",requirements=[requirement("space","select",1,2)],remaining=5)
    row=json.loads(out.getvalue())
    assert row["remaining_s"]==5 and row["requirements"][0]["state"]=="UNSATISFIED"


def test_display_scope_with_negative_origins_and_ambiguous_tie():
    displays=[{"id":1,"bounds":[-100,0,100,100]},{"id":2,"bounds":[0,0,100,100]}]
    assert display_for_window([-90,0,80,100],displays)==1
    assert display_for_window([-10,0,20,100],displays) is None
    assert display_for_window([200,0,10,10],displays) is None
    assert display_for_window(None,displays) is None


def test_window_capture_no_broad_fallback(tmp_path):
    helper=tmp_path/"helper"
    helper.touch()
    root=tmp_path/"run"
    root.mkdir()
    calls=[]
    def execute(argv,**kw):
        calls.append(argv)
        return subprocess.CompletedProcess(argv,0,stdout=json.dumps({"authorized":True,"supported":True,
                                                                    "displays":[{"id":1,"bounds":[0,0,100,100]}]}),stderr="")
    ev=Evidence(root,helper,"window",execute=execute)
    rows=ev.capture("before")
    assert rows[0]["status"]=="unavailable"
    assert len(calls)==1 and calls[0][-1]=="probe"


def test_capture_metadata_mismatch_rejects_and_removes_png(tmp_path):
    helper=tmp_path/"helper"
    helper.touch()
    root=tmp_path/"run"
    root.mkdir()
    def execute(argv,**kw):
        if argv[1]=="probe":
            payload={"authorized":True,"supported":True}
        else:
            Path(argv[-1]).write_bytes(b"\x89PNG\r\n\x1a\nfixture")
            payload={"kind":"window","pid":999,"window_id":42}
        return subprocess.CompletedProcess(argv,0,stdout=json.dumps(payload),stderr="")
    ev=Evidence(root,helper,"window",execute=execute)
    rows=ev.capture("before",pid=100,windows=[{"id":42}])
    assert rows[0]["status"]=="unavailable"
    assert list(ev.capture_dir.iterdir())==[]


def test_annotation_is_derived_and_handles_negative_origin(tmp_path):
    image=tmp_path/"capture.png"
    image.write_bytes(b"raw")
    item={"metadata":{"kind":"display","bounds_points":[-100,0,100,50],"width":200,"height":100},
          "context":{"layout_geometry":{"windows":{"42":{"actual":[-90,0,80,50],"target":[-100,0,100,50]}}}}}
    svg=annotate_capture(image,item)
    assert svg.is_file()
    assert 'x="20.00"' in svg.read_text()
    assert "Not atomic" in svg.read_text()
    assert image.read_bytes()==b"raw"


def test_manifest_archive_and_escape(tmp_path):
    root=tmp_path/"run"
    root.mkdir(mode=0o700)
    ev=Evidence(root,tmp_path/"missing","off")
    ev.event({"phase":"prepare"})
    archive=ev.finalize({"result":"failed","error":"<script>unsafe</script>","phases":{}})
    assert archive.is_file()
    assert "&lt;script&gt;" in (root/"report.html").read_text()
    manifest=json.loads((root/"manifest.json").read_text())
    assert {r["path"] for r in manifest["files"]}=={"report.json","report.html","timeline.jsonl","environment.json"}
    with tarfile.open(archive) as tar:
        assert set(tar.getnames())=={"run/report.json","run/report.html","run/timeline.jsonl","run/manifest.json","run/environment.json"}
    with pytest.raises(FileExistsError):
        archive_directory(root)


def test_archive_rejects_symlink_and_hardlink(tmp_path):
    root=tmp_path/"run"
    root.mkdir()
    outside=tmp_path/"outside"
    outside.write_text("private")
    link=root/"link"
    link.symlink_to(outside)
    with pytest.raises(ValueError,match="unsafe"):
        inventory(root)
    link.unlink()
    import os
    os.link(outside,link)
    with pytest.raises(ValueError,match="unsafe"):
        inventory(root)


def test_timeline_io_error_does_not_change_qualification(tmp_path):
    root=tmp_path/"run"
    root.mkdir()
    ev=Evidence(root,tmp_path/"missing","off")
    ev.timeline.mkdir()
    ev.event({"phase":"prepare"})
    assert ev.dropped_events==1


def test_display_scoping_preserves_other_display_terminal_and_rejects_straddler():
    from qualify_zen_fixture import display_scope, inside
    from qualify_interactive import Refused
    desktop={"display_count":2,"displays":[{"id":1,"bounds":[0,0,100,100]},
                                        {"id":2,"bounds":[0,-100,200,100]}],
             "windows":[{"id":3,"pid":20,"frame":[0,-80,50,50]}]}
    with pytest.raises(Refused,match="specify --display-id"):
        display_scope(desktop,None)
    target,bounds,topology,windows=display_scope(desktop,1)
    assert target==1 and windows==[]
    desktop["windows"].append({"id":4,"pid":30,"frame":[0,-10,50,50]})
    assert [w["id"] for w in display_scope(desktop,1)[-1]]==[4]
    assert not inside(bounds,desktop["windows"][-1]["frame"])
    assert inside(bounds,[1,1,98,98])


def test_spoken_countdown_and_post_cleanup_result():
    class FakeSpeech:
        error=None
        def __init__(self):
            self.calls=[]
        def say(self,message,*,final=False):
            self.calls.append((message,final))
    audio=FakeSpeech()
    events=[]
    guide=Guide(speech=audio,mode="quiet",sink=events.append)
    req=[requirement("display","Select empty Space",0,1)]
    guide.emit("prepare","Waiting",requirements=req,remaining=100,status="waiting")
    guide.emit("prepare","Waiting",requirements=req,remaining=99,status="waiting")
    assert "Select empty Space" in audio.calls[0][0]
    guide.emit("prepare","Ready",remaining=15,status="countdown")
    guide.emit("prepare","Ready",remaining=10,status="countdown")
    assert audio.calls[-1][0]=="10"
    guide.emit("failure","foreign window",status="failed")
    assert "Do not interact" in audio.calls[-1][0]
    guide.finish("failed","foreign window",{"result":"failed"})
    assert audio.calls[-1][1] and "Cleanup incomplete" in audio.calls[-1][0]
    assert events[-1]["phase"]=="failure"  # do not change finalized archive


def test_speech_does_not_replace_terminal_message():
    class FakeSpeech:
        error=None
        def say(self,message,*,final=False):
            pass
    out=io.StringIO()
    guide=Guide(stream=out,speech=FakeSpeech())
    guide.emit("prepare","Ready. Leave keyboard and mouse untouched",remaining=15,status="countdown")
    guide.emit("prepare","Ready. Leave keyboard and mouse untouched",remaining=14,status="countdown")
    assert "Ready. Leave keyboard and mouse untouched (14 s remaining)" in out.getvalue()
    assert "[prepare] None" not in out.getvalue()
    assert "Requirements satisfied. Starting" not in out.getvalue()


@pytest.mark.parametrize("failure",["signal","timeout"])
def test_capture_circuit_breaker_is_run_scoped_and_no_fallback(tmp_path,failure):
    helper=tmp_path/"helper"
    helper.touch()
    root=tmp_path/"run"
    root.mkdir()
    calls=[]
    def execute(argv,**kw):
        calls.append(argv)
        if argv[1]=="probe":
            return subprocess.CompletedProcess(argv,0,stdout=json.dumps({"authorized":True,"supported":True}),stderr="")
        Path(argv[-1]).write_bytes(b"partial")
        if failure=="timeout":
            raise subprocess.TimeoutExpired(argv,8)
        return subprocess.CompletedProcess(argv,-6,stdout="",stderr="")
    ev=Evidence(root,helper,"window",execute=execute)
    first=ev.capture("before",pid=100,windows=[{"id":42},{"id":43}])
    assert len(first)==1 and first[0]["status"]=="unavailable"
    if failure=="signal":
        assert first[0]["signal"]==6 and first[0]["returncode"]==-6
    assert ev.capture_disabled_reason
    assert not list(ev.capture_dir.iterdir())
    assert len(calls)==2 and calls[-1][1]=="window"
    later=ev.capture("after",pid=100,windows=[{"id":42}])
    assert later[0]["reason"]==ev.capture_disabled_reason
    assert len(calls)==2
    fresh_root=tmp_path/"fresh"
    fresh_root.mkdir()
    fresh=Evidence(fresh_root,helper,"window",execute=execute)
    assert fresh.capture_disabled_reason is None


@pytest.mark.parametrize("code,stdout,expected",[(0,"1057\n2048\n",[1057,2048]),(1,"",[])])
def test_borders_process_inventory(monkeypatch,code,stdout,expected):
    import qualify_runtime
    def command(*args,**kw):
        assert args==("pgrep","-x","borders")
        assert kw=={"check":False,"timeout":3}
        return subprocess.CompletedProcess(args,code,stdout=stdout,stderr="")
    monkeypatch.setattr(qualify_runtime,"command",command)
    assert qualify_runtime.borders_pids()==expected


def test_borders_inventory_failure_is_not_treated_as_absence(monkeypatch):
    import qualify_runtime
    monkeypatch.setattr(qualify_runtime,"command",lambda *args,**kw:
                        subprocess.CompletedProcess(args,2,stdout="",stderr="failure"))
    with pytest.raises(RuntimeError,match="borders process inventory failed"):
        qualify_runtime.borders_pids()


def test_capture_initialization_precedes_framework_calls():
    source=(Path(__file__).resolve().parents[1]/"scripts/qualification_capture.swift").read_text()
    assert "@MainActor" in source
    assert source.index("CGMainDisplayID()") < source.index("SCShareableContent.excludingDesktopWindows")
    assert source.index("CGWindowListCopyWindowInfo") < source.index("SCContentFilter(desktopIndependentWindow:")


def test_screenshots_require_explicit_selection(tmp_path):
    import argparse
    from qualification_guidance import add_options
    parser=argparse.ArgumentParser()
    add_options(parser)
    assert parser.parse_args([]).screenshots=="off"
    assert parser.parse_args(["--screenshots","window"]).screenshots=="window"
    helper=tmp_path/"helper"
    helper.touch()
    ev=Evidence(tmp_path,helper,execute=lambda *a,**k:pytest.fail("unexpected helper invocation"))
    assert ev.probe()=={"available":False,"reason":"disabled"}
    assert ev.capture("phase",pid=42,windows=[{"id":9}])==[]


def test_failure_does_not_announce_success():
    out=io.StringIO()
    Guide(stream=out,mode="json").finish("passed",packaging_error="disk full")
    row=json.loads(out.getvalue())
    assert row["status"]=="failed" and "archive failed" in row["message"]


@pytest.mark.parametrize("runner",["zen","fixture","registration","layer","manual"])
def test_archive_collision_is_a_failed_run(monkeypatch,tmp_path,runner,capsys):
    import os
    import signal
    import qualify_interactive as zen
    import qualify_zen_fixture as fixture
    import qualify_float_recovery as registration
    import qualify_layout_layers as layer
    import qualify_zen_reconciliation as manual
    monkeypatch.setattr(sys,"platform","darwin")
    monkeypatch.setattr(os,"umask",lambda mode:None)
    monkeypatch.setattr(signal,"signal",lambda *args:None)
    monkeypatch.setattr(subprocess,"Popen",lambda *a,**kw:pytest.fail("no processes"))
    fake=tmp_path/"fake"
    fake.touch()
    target=tmp_path/"target"
    archive=tmp_path/"target.tar.gz"
    archive.write_bytes(b"prior archive")
    for module in (zen,fixture,registration):
        monkeypatch.setattr(module,"DRIVER",fake)
        monkeypatch.setattr(module,"CAPTURE",fake)
    monkeypatch.setattr(registration,"FIXTURE",fake)
    for cls in (zen.Session,registration.Session):
        monkeypatch.setattr(cls,"start",lambda self:None)
        monkeypatch.setattr(cls,"scenario",lambda self:self.report.update(result="passed_partial_coverage"))
        monkeypatch.setattr(cls,"cleanup",lambda self:{"result":"passed"})
    monkeypatch.setattr(fixture.Fixture,"run",lambda self:self.report.update(result="passed"))
    monkeypatch.setattr(fixture.Fixture,"cleanup",lambda self:{"result":"passed"})
    monkeypatch.setattr(layer,"qualify_cycle",lambda *a,**k:0)
    monkeypatch.setattr(manual,"read_snapshot",lambda *a:dict(reconciliation="on",interval=1,spaces=[],windows=[]))
    monkeypatch.setattr(manual,"advance",lambda *a:{"phase":"baseline"})
    monkeypatch.setattr(manual,"require_test_space",lambda *a:{})
    monkeypatch.setattr(manual,"observed_zen_ids",lambda *a:[5])
    ids=["--space-index","1","--space-id","2"]
    entry,args={
        "zen":(zen,ids+["--allow-ui"]),
        "fixture":(fixture,["--allow-ui"]),
        "registration":(registration,ids+["--allow-ui","--registration-only","--display-id","3"]),
        "layer":(layer,["--allow-layout-mutation","--cycle-index","1","--expected-space-id","2",
                        "--test-window-ids","5","6"]),
        "manual":(manual,["baseline","--state",str(tmp_path/"state")]+ids),
    }[runner]
    monkeypatch.setattr(sys,"argv",[runner,*args,"--output",str(target),"--noninteractive"])
    assert entry.main()!=0
    output=capsys.readouterr()
    assert '"PASS"' not in output.out and "Qualification passed." not in output.err
    assert archive.read_bytes()==b"prior archive"
    report=json.loads((target/"report.json").read_text())
    assert report["result"]=="failed" and report["packaging_error"]
    manifest=json.loads((target/"manifest.json").read_text())
    assert manifest["result"]=="failed"
    assert manifest["files"]==inventory(target,exclude={"manifest.json"})


@pytest.mark.parametrize("kind,flag",[("zen",None),("zen_recovery","YABAI_QUAL_RECOVERY"),
                                      ("float",None),("registration","YABAI_QUAL_REGISTRATION")])
def test_owned_launchers_select_one_lease(monkeypatch,tmp_path,kind,flag):
    from types import SimpleNamespace
    import qualify_interactive as zen
    import qualify_float_recovery as registration
    class LaunchIntercepted(Exception):
        pass
    module=zen if kind.startswith("zen") else registration
    monkeypatch.setenv("YABAI_QUAL_RECOVERY","1")
    monkeypatch.setenv("YABAI_QUAL_REGISTRATION","1")
    monkeypatch.setenv("YABAI_QUAL_NO_PROMPT","0")
    stamp=tmp_path/"stamp"
    stamp.write_text("{}")
    monkeypatch.setattr(module,"STAMP",stamp)
    monkeypatch.setattr(module,"fingerprint",lambda _: "synthetic")
    monkeypatch.setattr(module,"dock_pid",lambda:123)
    monkeypatch.setattr(module,"yabai_pids",lambda:[])
    monkeypatch.setattr(module,"find_scroot",lambda:[])
    monkeypatch.setattr(module,"borders_pids",lambda:[])
    calls=[]
    monkeypatch.setattr(module,"run",lambda *args,**kw:calls.append(args))
    def intercept(argv,**kw):
        assert calls[0][-1]=="preflight"
        assert argv==[str(module.BINARY),"--diagnostic","--config",str(module.ROOT/"scripts/qualification.yabairc")]
        expected={"YABAI_QUAL_NO_PROMPT":"1"}
        if flag:
            expected[flag]="1"
        assert {k:v for k,v in kw["env"].items() if k.startswith("YABAI_QUAL_")}==expected
        raise LaunchIntercepted
    monkeypatch.setattr(subprocess,"Popen",intercept)
    args=SimpleNamespace(space_index=1,space_id=8,display_id=3,progress="quiet",audible=False,
                         screenshots="off",registration_only=kind=="registration",
                         exercise_recovery=kind=="zen_recovery")
    session=module.Session(args,tmp_path,{}) if module==zen else module.Session(args,tmp_path)
    try:
        with pytest.raises(LaunchIntercepted):
            session.start()
    finally:
        for f in getattr(session,"log_files",[]):
            f.close()


@pytest.mark.parametrize("value", ["false",2,1.0,None,{},[],True,False,1,0])
def test_permission_witness(value):
    from qualification_guidance import permission
    row=permission("accessibility","driver",{"ax_trusted":value},"ax_trusted")
    if type(value) in (int,bool) and value in (0,1):
        assert row.ready is bool(value)
        assert row.state == (State.SATISFIED if value else State.UNSATISFIED)
    else:
        assert not row.ready and row.state==State.UNOBSERVABLE


@pytest.mark.parametrize("output", [
    '{"authorized":"false","supported":true}', '{"authorized":true,"supported":"no"}',
    '{"authorized":false,"authorized":true,"supported":true}', '[]', 'null',
    '{"authorized":true,"supported":true,"displays":[{"id":true}]}'])
def test_capture_probe_refuses_uncertain_authority(tmp_path,output):
    helper=tmp_path/"helper"
    helper.touch()
    def execute(argv,**kw):
        assert argv[1]=="probe"
        return subprocess.CompletedProcess(argv,0,stdout=output,stderr="")
    ev=Evidence(tmp_path,helper,"display",execute=execute)
    assert ev.probe()["available"] is False
    assert ev.capture("before")[0]["status"]=="unavailable"


@pytest.mark.parametrize("result,cleanup,status", [
    ("passed_partial_coverage","passed","partial"),("passed","passed","passed"),
    ("passed_partial_coverage","failed","failed"),("passed",None,"failed"),
    ("passed_unknown","passed","failed")])
def test_final_announcement_distinguishes_coverage(result,cleanup,status):
    stream=io.StringIO()
    Guide(stream=stream,mode="json").finish(result,cleanup={"result":cleanup} if cleanup else None)
    record=json.loads(stream.getvalue())
    assert record["status"]==status
    if status=="partial":
        assert "partial coverage" in record["message"].lower()
        assert "Qualification passed" not in record["message"]
