"""GQ4/GQ5 offline controls. No screenshot, helper, desktop, or live authorization probe."""
import base64
from dataclasses import replace
import json
from pathlib import Path
import struct
import subprocess
import zlib

import pytest


@pytest.fixture
def images(monkeypatch):
    monkeypatch.syspath_prepend(str(Path(__file__).resolve().parents[1]/"scripts"))
    import diagnostic_images
    def forbidden(*args, **kwargs):
        pytest.fail("attempted live operation")
    monkeypatch.setattr(diagnostic_images.capture, "invoke", forbidden)
    monkeypatch.setattr(subprocess, "Popen", forbidden)
    return diagnostic_images


def sample_png():
    def chunk(name,data):
        return struct.pack(">I", len(data)) + name + data + struct.pack(">I", zlib.crc32(name+data))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR",struct.pack(">IIBBBBB",40,20,8,2,0,0,0)) +
            chunk(b"IDAT",zlib.compress(bytes(20*(1+40*3)))) + chunk(b"IEND",b""))


def metadata():
    return {"kind":"window","pid":42,"window_id":99,"bounds_points":[-100,10,20,10],
            "filter_content_rect":[0,0,20,10],"point_pixel_scale":2,"width":40,"height":20,
            "ignored_title":"confidential-fixture-899"}


class Fake:
    def __init__(self, module, mode="manual"):
        self.module = module
        self.now = 5 * module.SECOND
        self.next = 20
        self.scope = module.Scope("aabc",3,42,1,99,7,2)
        self.rec = module.Recorder(lambda: self.now)
        if mode:
            self.rec.enable(mode,self.scope,consent=True)

    def point(self, rev, ns):
        return {"schema":1,"session":"aabc","snapshot":{
            "revision":rev,"sequence":rev,"ns":ns,"epoch":3,"truncated":False,
            "structural_violations":0,"gesture":False,"mission_control":False,
            "windows":[{"id":99,"generation":7,"pid":42,"application_generation":1,
                        "managed_space":0,"title":"confidential-fixture-899"}],"views":[],"nodes":[]}}

    def evidence(self):
        self.next += 2
        return {"before":self.point(self.next-1,self.now-6),"after":self.point(self.next,self.now-1),
                "observation":{"schema":1,"start_ns":self.now-5,"end_ns":self.now-2,
                               "cg_available":True, "cg_incomplete":False, "cg_windows":[
                                   {"id":99,"pid":42,"layer":0,"frame":[-100,10,20,10]}]},
                "probe":{"authorized":True,"supported":True,
                         "displays":[{"id":2,"bounds":[-500,0,500,300]},
                                     {"id":3,"bounds":[0,0,500,300]}]},
                "probe_ns":self.now-3}

    def incident(self):
        n = self.next
        return {"schema":1,"session":"aabc","snapshot":self.point(n,self.now-12)["snapshot"],
                "id":n+1,"complete":False,"pre_lost":n,"post_lost":0,"post":[],
                "pre":[{"seq":n+1,"kind":4,"name":"mark","ns":self.now-10,"revision":n}]}

    def finish(self, ticket, **changes):
        self.now += 20
        params = {"metadata":metadata(),"end_ns":self.now-10,"evidence":self.evidence(),"png":sample_png()}
        params.update(changes)
        return self.rec.finish(ticket,**params)

    def run(self,kind="manual"):
        report = self.incident() if kind=="incident" else None
        ticket = self.rec.request(kind,self.evidence(),incident=report)
        assert ticket
        return self.finish(ticket)


def test_explicit_scope_consent_and_default_off(images):
    f = Fake(images,None)
    assert f.rec.status()["mode"] == "off"
    for kind in ("manual","incident","sample"):
        assert f.rec.request(kind,None) is None
    for mode, consent in (("manual",False),("buffered",1),("display",True),("all",True)):
        with pytest.raises(ValueError):
            f.rec.enable(mode,f.scope,consent=consent)
    with pytest.raises(ValueError):
        replace(f.scope,wid=True)
    f.rec.enable("manual",f.scope,consent=True)
    assert f.rec.request("sample",None) is None
    assert f.rec.request("incident",None) is None
    ticket = f.rec.request("manual",f.evidence())
    assert ticket.helper_scope() == ("window","42","99")
    assert f.rec.request("manual",f.evidence()) is None
    assert f.rec.status()["metrics"]["busy"] == 1
    assert f.finish(ticket) == 1


@pytest.mark.parametrize("error", ["revoked","unsupported","pid","id","generation","app","session","epoch",
                                   "straddle","mirrored","display","incomplete","duplicate","late","transition"])
def test_preflight_never_broadens_scope(images,error):
    f = Fake(images)
    evidence = f.evidence()
    cg = evidence["observation"]
    row = cg["cg_windows"][0]
    point = evidence["after"]["snapshot"]
    if error == "revoked":
        evidence["probe"]["authorized"] = False
    elif error == "unsupported":
        evidence["probe"]["supported"] = False
    elif error == "pid":
        row["pid"] += 1
    elif error == "id":
        row["id"] += 1
    elif error == "generation":
        point["windows"][0]["generation"] += 1
    elif error == "app":
        point["windows"][0]["application_generation"] += 1
    elif error == "epoch":
        point["epoch"] += 1
    elif error == "session":
        evidence["before"]["session"] = "other"
    elif error == "straddle":
        row["frame"][0] = -1
    elif error == "mirrored":
        evidence["probe"]["displays"][1]["bounds"][0] = -500
    elif error == "display":
        row["frame"][0] = 20
    elif error == "incomplete":
        cg["cg_incomplete"] = True
    elif error == "duplicate":
        cg["cg_windows"].append(row)
    elif error == "late":
        f.now += images.SECOND
    elif error == "transition":
        point["mission_control"] = True
    assert not f.rec.request("manual",evidence)
    assert f.rec.status()["mode"] == "off" and not f.rec.timeline()


@pytest.mark.parametrize("changes", [{"kind":"display"},{"pid":100},{"window_id":22},
                                     {"bounds_points":[0,0,20,10]}, {"point_pixel_scale":float("nan")},
                                     {"width":42},{"height":1},{"filter_content_rect":[0,0,1,1]}])
def test_metadata_mismatch_disables_capture(images,changes):
    f = Fake(images)
    ticket = f.rec.request("manual",f.evidence())
    assert f.finish(ticket,metadata=dict(metadata(),**changes)) is None
    assert f.rec.status()["mode"] == "off" and not f.rec.timeline()


@pytest.mark.parametrize("fault", ["moved","reused","revoked","timeout","disabled","crash","truncated","corrupt","huge"])
def test_pending_request_rechecks_and_purges(images,fault):
    f = Fake(images,"buffered")
    assert f.run("sample")
    f.now += 4 * images.SECOND
    ticket = f.rec.request("sample",f.evidence())
    f.now += 100
    evidence = f.evidence()
    raw = sample_png()
    if fault == "moved":
        evidence["observation"]["cg_windows"][0]["frame"][0] += 1
    elif fault == "reused":
        evidence["after"]["snapshot"]["windows"][0]["generation"] = 8
    elif fault == "revoked":
        evidence["probe"]["authorized"] = False
    elif fault == "timeout":
        f.now += images.REQUEST_TIMEOUT
    elif fault == "disabled":
        f.rec.disable()
    elif fault == "crash":
        f.rec.fail(ticket)
    elif fault == "truncated":
        raw = raw[:-1]
    elif fault == "corrupt":
        raw = raw[:24]+b"x"+raw[25:]
    elif fault == "huge":
        raw += bytes(images.MAX_PNG)
    assert not f.rec.finish(ticket,metadata=metadata(),png=raw,end_ns=f.now-20,evidence=evidence)
    status = f.rec.status()
    assert status["mode"] == "off" and not status["pending"]
    assert status["storage"]["rolling"]["count"] == 0 and not f.rec.timeline()


def test_buffered_correlation_quota_and_private_selection(images,tmp_path):
    f = Fake(images,"buffered")
    for _ in range(4):
        assert f.run("sample")
        f.now += 3*images.SECOND
    assert f.rec.status()["storage"]["rolling"]["count"] == 3
    assert not f.rec.timeline()
    assert f.run("incident") == 5
    timeline = f.rec.timeline()
    assert [row["phase"] for row in timeline] == ["before","before","before","after"]
    assert len({row["incident"] for row in timeline}) == 1
    assert all(row["end_ns"] <= row["mark_ns"] for row in timeline[:-1])
    assert timeline[-1]["start_ns"] > timeline[-1]["mark_ns"]
    public = json.dumps(f.rec.status())
    assert all(token not in public for token in ("confidential-fixture-899","aabc","base64","window_id","scope"))
    folder = tmp_path/"exports"
    assert not json.loads(f.rec.export(folder).read_text())["images"]
    with pytest.raises(ValueError):
        f.rec.export(folder,selected=[5])
    raw = f.rec.review(5)
    path = f.rec.export(folder,selected=[5],reviewed=True)
    assert path.stat().st_mode & 0o777 == 0o600
    text = path.read_text()
    assert "confidential-fixture-899" not in text
    image, = json.loads(text)["images"]
    assert base64.b64decode(image["png_base64"]) == raw == sample_png()
    f.rec.pin(5)
    f.now += 300*images.SECOND
    assert [row["tier"] for row in f.rec.timeline()] == ["pinned"]
    f.rec.delete(5)
    assert not f.rec.timeline()


def test_incident_bursts_refusals_and_disabled_late_result(images):
    f = Fake(images,"incident")
    report = f.incident()
    ticket = f.rec.request("incident",f.evidence(),incident=report)
    assert f.finish(ticket)
    assert not f.rec.request("incident",f.evidence(),incident=report)
    burst = f.incident()
    assert not f.rec.request("incident",f.evidence(),incident=burst)
    for _ in range(3):
        f.now += 6*images.SECOND
        assert f.run("incident")
    f.now += 6*images.SECOND
    incident = f.incident()
    assert not f.rec.request("incident",f.evidence(),incident=incident)
    metrics = f.rec.status()["metrics"]
    assert metrics["duplicate_or_stale"] == metrics["rate_limit"] == metrics["incident_limit"] == 1
    f.now += 60*images.SECOND
    assert f.run("incident")
    for i in range(1,5):
        f.rec.pin(i)
    with pytest.raises(ValueError):
        f.rec.pin(5)
    assert f.rec.review(5)
    assert f.rec.finish(ticket,metadata=None,png=None,end_ns=0,evidence=None) is None


def test_byte_limit_and_export_guards(images,monkeypatch,tmp_path):
    f = Fake(images)
    monkeypatch.setitem(images.BUDGETS,"retained",(12,len(sample_png()),300*images.SECOND))
    first = f.run()
    f.now += 2*images.SECOND
    second = f.run()
    assert [r["serial"] for r in f.rec.timeline()] == [second]
    with pytest.raises(ValueError):
        f.rec.review(first)
    directory = tmp_path/"public"
    directory.mkdir(mode=0o755)
    directory.chmod(0o755)
    with pytest.raises(ValueError):
        f.rec.export(directory,selected=[second],reviewed=True)
    f.rec.review(second)
    with pytest.raises(PermissionError):
        f.rec.export(directory,selected=[second],reviewed=True)


def test_disable_preserves_pins_and_ordinary_incident_but_purges_preimages(images):
    f = Fake(images,"buffered")
    f.run("sample")
    f.now += 4*images.SECOND
    f.run("sample")
    f.now += images.SECOND
    incident = f.run("incident")
    f.rec.pin(1)
    f.rec.disable()
    assert {row["serial"] for row in f.rec.timeline()} == {1,incident}
    assert f.rec.status()["recent_latency_ns"] == {"n":3,"p50":10,"p95":10,"p99":10}


def test_no_implicit_capture_or_cross_ticket_completion(images):
    f = Fake(images)
    ticket = f.rec.request("manual",f.evidence())
    assert f.finish(replace(ticket)) is None and f.rec.pending is ticket
    assert f.finish(ticket)
    scope = replace(f.scope,generation=f.scope.generation+1)
    f.rec.enable("manual",scope,consent=True)
    f.now += 2*images.SECOND
    assert not f.rec.request("manual",f.evidence())
    assert f.rec.status()["mode"] == "off"


def test_future_or_mismatched_mark_never_authorizes_new_capture(images):
    f = Fake(images,"incident")
    pre = f.evidence()
    assert not f.rec.request("incident",pre,incident=f.incident())
    assert f.rec.status()["mode"] == "off"
    f.rec.enable("incident",f.scope,consent=True)
    mark = f.incident()
    mark["session"] = "other"
    assert not f.rec.request("incident",f.evidence(),incident=mark)


@pytest.mark.parametrize("case", ["off","manual","sample","incident","denied","revoked","changed",
                                  "switched","bad_image","withdrawn","late","busy","timeout",
                                  "withdraw_finish","late_finish","oversized_encoded","expire_probe","expire_capture","expire_finish","just_inside"])
def test_external_observer_worker(images, case):
    import diagnostic_image_worker as worker
    mode = {"off":None, "incident":"incident", "sample":"buffered"}.get(case,"manual")
    f = Fake(images,mode)
    calls = []
    template = f.evidence()
    def invoke(args, *, timeout, limit, cancelled):
        assert not cancelled.is_set() and 0 < timeout <= 2
        calls.append(args)
        f.now += 100
        if case in ("expire_probe","expire_capture","expire_finish","just_inside"):
            assert timeout <= 0.1
            if (case=="expire_probe" and len(calls)==1) or (case=="expire_capture" and len(calls)==5):
                f.now = agent.expires_ns
        if args == ["helper","probe"]:
            response = dict(template["probe"])
            if case=="denied" or (case=="revoked" and len(calls)>5):
                response["authorized"] = False
            return response
        if args == ["daemon","-m","diagnostics","--snapshot"]:
            f.next += 1
            point = f.point(f.next,f.now)
            if case=="changed" and len(calls)>5:
                point["snapshot"]["windows"][0]["generation"] += 1
            return point
        if args == ["observer","--cg-only"]:
            return {**template["observation"],"start_ns":f.now,"end_ns":f.now}
        assert args == ["helper","window-pipe","42","99","2"] and limit<710000
        if case=="timeout":
            raise subprocess.TimeoutExpired(args,1)
        if case=="late":
            f.now += 2*images.SECOND
        if case=="withdrawn":
            cancelled.set()
        encoded = base64.b64encode(sample_png()).decode()
        if case=="oversized_encoded":
            encoded = "A"*limit
        return dict(metadata(),display_id=3 if case=="switched" else 2,
                    png_base64="!" if case=="bad_image" else encoded)
    agent = worker.WindowObserver("daemon","observer","helper",clock=lambda:f.now,invoke=invoke)
    agent.expires_ns = f.now + images.SECOND//10 if case.startswith("expire_") or case=="just_inside" else None
    if mode:
        agent.recorder.enable(mode,f.scope,consent=True)
    if case in ("withdraw_finish","late_finish","expire_finish"):
        finish = agent.recorder.finish
        def interrupted(*args, **kwargs):
            serial = finish(*args, **kwargs)
            assert serial == 1
            if case=="withdraw_finish":
                agent.withdraw()
            elif case=="expire_finish":
                f.now = agent.expires_ns
            else:
                f.now += 3*images.SECOND
            return serial
        agent.recorder.finish = interrupted
    if case=="busy":
        assert agent.recorder.request("manual",f.evidence())
    serial = agent.collect(case if case in ("sample","incident") else "manual",
                           incident=f.incident() if case=="incident" else None)
    if case.startswith("expire_"):
        assert serial is None and not agent.recorder.timeline()
        assert len(calls) == {"expire_probe":1,"expire_capture":5,"expire_finish":9}[case]
        assert agent.recorder.mode == "off"
        assert agent.recorder.counts["session_expired"] == 1
        assert agent.recorder.counts["discarded_after_validation"] == int(case == "expire_finish")
    elif case=="just_inside":
        assert serial == 1 and len(calls)==9
    elif case in ("manual","sample","incident"):
        assert serial == 1 and len(calls)==9
        assert agent.collect(case) is None and len(calls)==9
        assert agent.recorder.counts["rate_limit"]==1
        assert agent.recorder.counts["captured"]==1
        assert "confidential" not in json.dumps(agent.recorder.status())
        agent.withdraw()
        agent.tick()
        assert agent.recorder.mode=="off"
    elif case in ("withdraw_finish","late_finish"):
        assert serial is None and not agent.recorder.timeline()
        assert agent.recorder.mode=="off"
        assert agent.recorder.counts["withdrawn" if case=="withdraw_finish" else "timeout"] == 1
    else:
        assert serial is None and not agent.recorder.counts["captured"]
        assert case=="busy" or agent.recorder.mode=="off"
        if case in ("busy","off"):
            assert not calls
        if case=="denied":
            assert calls==[["helper","probe"]]


@pytest.mark.parametrize("case", ["valid", "missing", "wrong", "writable", "symlink_swap",
                                   "oversized", "nonexec", "changed_observer", "changed_binary"])
def test_bound_executables(images, tmp_path, monkeypatch, case):
    import diagnostic_image_worker as worker
    import hashlib
    roles = ("binary","observer","helper")
    paths = [tmp_path / name for name in roles]
    for path in paths:
        path.write_bytes(path.name.encode())
        path.chmod(0o700)
    digests = {name:hashlib.sha256(name.encode()).hexdigest() for name in roles}
    if case=="wrong":
        digests["helper"] = digests["observer"]
    if case=="writable":
        paths[1].chmod(0o722)
    if case=="nonexec":
        paths[2].chmod(0o600)
    if case=="oversized":
        monkeypatch.setattr(worker.capture,"MAX_EXECUTABLE",5)
    if case=="missing":
        with pytest.raises(ValueError, match="digests"):
            worker.WindowObserver(*paths)
        return
    if case in ("wrong","writable","nonexec","oversized"):
        with pytest.raises(PermissionError):
            worker.WindowObserver(*paths,expected_sha256=digests)
        return
    f = Fake(images)
    calls = []
    def synthetic(argv, **kwargs):
        calls.append(argv)
        if case=="changed_observer":
            paths[1].write_bytes(b"replaced")
        return {"schema":1,"supported":True,"authorized":True}
    monkeypatch.setattr(worker.capture,"invoke",synthetic)
    agent = worker.WindowObserver(*paths,clock=lambda:f.now,expected_sha256=digests)
    agent.recorder.enable("manual", f.scope, consent=True)
    if case=="valid":
        assert agent._run([agent.helper,"probe"],f.now + images.SECOND,16384)["authorized"]
        assert len(calls)==1
        return
    if case=="symlink_swap":
        paths[2].unlink()
        paths[2].symlink_to(paths[0])
    if case=="changed_binary":
        paths[0].write_bytes(b"replaced")
    assert agent.collect("manual") is None
    assert agent.recorder.mode=="off" and not agent.recorder.timeline()
    assert len(calls)==(1 if case=="changed_observer" else 0)


def test_refuse_another_trigger_during_preflight(images):
    import diagnostic_image_worker as worker
    f = Fake(images)
    calls = []
    def probe(argv, **kwargs):
        calls.append(argv)
        assert len(calls)==1
        assert agent.collect("incident",incident=f.incident()) is None
        return {"schema":1,"authorized":False,"supported":True}
    agent = worker.WindowObserver("daemon","observer","helper",clock=lambda:f.now,invoke=probe)
    agent.recorder.enable("buffered",f.scope,consent=True)
    assert agent.collect("sample") is None
    assert calls == [["helper","probe"]] and agent.recorder.counts["busy"]==1
    assert agent.recorder.mode=="off"


class SyntheticOwner:
    def __init__(self, f):
        import threading
        self.f = f
        self.recorder = f.rec
        self.withdrawn = threading.Event()
        self.enter = threading.Event()
        self.release = threading.Event()
        self.calls = []

    def withdraw(self):
        self.withdrawn.set()
        self.release.set()

    def tick(self):
        if self.withdrawn.is_set():
            self.recorder.disable()
        return self.recorder.tick()

    def collect(self, kind, incident=None):
        self.calls.append((kind, incident))
        self.enter.set()
        if not self.release.wait(3):
            raise TimeoutError
        if not self.withdrawn.is_set():
            return self.f.run(kind)


def session_fixture(images, mode):
    import time
    import diagnostic_console as console
    from diagnostic_image_session import ImageSession
    f = Fake(images, None)
    owner = SyntheticOwner(f)
    current = console.Sample({"session":"aabc","profile":1,"incident":0,"sequence":20},
                             f.point(20,f.now)["snapshot"],received=time.monotonic())
    session = ImageSession(owner, mode, f.scope)
    return f, owner, current, session


def wait_until(predicate):
    import time
    for _ in range(200):
        if predicate():
            return
        time.sleep(0.01)
    raise AssertionError("worker did not reach expected state")


def test_session_priority_and_shutdown(images):
    f, owner, current, session = session_fixture(images, "buffered")
    assert not session.submit("sample")
    with pytest.raises(ValueError):
        session.start(current)
    with pytest.raises(ValueError):
        session.start(replace(current,status={"session":"wrong"}),consent=True)
    session.start(current,consent=True)
    try:
        assert not session.submit("manual")
        assert session.submit("sample") and owner.enter.wait(1)
        session.next_sample = 0
        assert session.submit("sample")
        event = f.incident()
        assert session.submit("incident", event)
        event["id"] += 100
        assert not session.submit("incident",f.incident())
        assert session.status()["drops"] == {"sample_replaced":1,"duplicate":1}
        owner.release.set()
        wait_until(lambda:len(owner.calls)==2)
        assert owner.calls[1][1]["id"] == 21
        wait_until(lambda:session.status()["metrics"].get("captured")==2)
        assert "png" not in json.dumps(session.status())
    finally:
        session.close()
        session.worker.join(2)
    assert not session.worker.is_alive() and session.status()["mode"] == "off"
    assert not any(f.rec.buckets.values()) and not session.submit("sample")
    with pytest.raises(ValueError):
        session.start(current,consent=True)


def test_session_withdraw_in_flight(images):
    _, owner, current, session = session_fixture(images, "manual")
    session.start(current,consent=True)
    assert owner.expires_ns == owner.f.now + 300*images.SECOND
    assert session.submit("manual") and owner.enter.wait(1)
    assert session.submit("manual") and not session.submit("manual")
    session.close()
    session.worker.join(2)
    assert not session.worker.is_alive() and len(owner.calls) == 1
    assert not session.status()["timeline"] and session.status()["drops"]["busy"] == 1
    assert session.status()["drops"]["cancelled_queued"] == 1


def test_session_textual_consent(images):
    pytest.importorskip("textual")
    import asyncio
    from diagnostic_ui import Dashboard
    from textual.widgets import Input

    async def pilot_test():
        _, owner, current, session = session_fixture(images, "manual")
        owner.release.set()
        app = Dashboard(object(), current, interval=60, images=session)
        async with app.run_test(size=(128,35)) as pilot:
            async def command(value):
                await pilot.press("i")
                app.query_one(Input).value = value
                await pilot.press("enter")
            await pilot.press("s")
            await command("allow manual 98")
            assert not session.started and not owner.calls
            await command("allow manual 99")
            assert session.started and not owner.calls
            await pilot.press("s")
            await asyncio.to_thread(wait_until,lambda:session.status()["timeline"])
            await command("pin 1")
            await asyncio.to_thread(wait_until,lambda:session.status()["timeline"][0]["tier"]=="pinned")
            await command("delete 1")
            await asyncio.to_thread(wait_until,lambda:not session.status()["timeline"])
            await pilot.press("x","s")
            assert session.closed and len(owner.calls)==1
        assert not session.worker.is_alive()
    asyncio.run(pilot_test())


def test_session_expiry_and_old_mark(images):
    f, owner, current, session = session_fixture(images, "incident")
    session.clock = lambda: f.now/images.SECOND
    current.status["incident"] = 21
    session.start(current, consent=True)
    assert not session.submit("incident", f.incident())
    f.now += 301*images.SECOND
    session.worker.join(2)
    assert not owner.calls and session.closed and session.status()["drops"]["session_expired"] == 1


@pytest.mark.parametrize("case", ["off", "bad_scope", "unknown", "unsafe", "ok"])
def test_private_window_settings(images, tmp_path, case):
    import hashlib
    from dataclasses import asdict
    from diagnostic_image_session import configured
    f = Fake(images, None)
    exe = tmp_path/"fake"
    exe.write_bytes(b"dummy")
    exe.chmod(0o700)
    settings = {"schema":1,"mode":"manual","scope":asdict(f.scope),
                "observer":str(exe),"helper":str(exe),
                "sha256":dict.fromkeys(("binary","observer","helper"),hashlib.sha256(b"dummy").hexdigest())}
    if case=="bad_scope":
        settings["scope"]["display"] = True
    if case=="unknown":
        settings["consent"] = True
    if case=="off":
        settings["mode"] = "off"
    path = tmp_path/"config.json"
    path.write_text(json.dumps(settings))
    path.chmod(0o644 if case=="unsafe" else 0o600)
    if case=="ok":
        session = configured(exe,path)
        assert session.status()["mode"]=="off" and not session.started
    else:
        with pytest.raises(ValueError):
            configured(exe,path)


@pytest.mark.parametrize("args", [["--offline","file","--ui"],["--binary","fake"],
                                  ["--binary","fake","--ui","--view","timeline"]])
def test_image_policy_requires_live_snapshot_ui(images,args):
    import diagnostic_console
    with pytest.raises(SystemExit) as error:
        diagnostic_console.main([*args,"--window-images","fake.json"])
    assert error.value.code==2


def test_private_pixel_review(images, tmp_path):
    import re
    f, owner, current, session = session_fixture(images, "manual")
    session.review.directory = tmp_path/"images"
    folder = session.review.directory
    owner.release.set()
    session.start(current,consent=True)
    try:
        assert session.submit("manual")
        wait_until(lambda:session.status()["timeline"])
        assert session.submit("review",1)
        wait_until(lambda:session.status().get("review"))
        path = folder/session.status()["review"]
        page = path.read_text()
        assert path.stat().st_mode & 0o777 == 0o600
        assert "confidential-fixture" not in page and "default-src 'none'" in page
        assert base64.b64encode(sample_png()).decode() in page
        code = re.search(r"export 1 ([a-f0-9]{8})",page).group(1)
        assert code not in json.dumps(session.status())
        assert session.submit("export",1,"invalid!")
        wait_until(lambda:session.status()["drops"].get("operation_refused"))
        assert not list(folder.glob("*.json"))
        assert session.submit("export",1,code)
        wait_until(lambda:session.status().get("saved"))
        assert not path.exists()
        saved = folder/session.status()["saved"]
        assert base64.b64decode(json.loads(saved.read_bytes())["images"][0]["png_base64"]) == sample_png()
        assert session.submit("export",1,code)
        wait_until(lambda:session.status()["drops"]["operation_refused"]==2)
        assert session.submit("review",1)
        wait_until(lambda:session.status().get("review"))
    finally:
        session.close()
        session.worker.join(2)
    assert list(folder.glob("*.json")) == [saved] and not list(folder.glob("*.html"))


@pytest.mark.parametrize("case", ["unconfigured","quota","replacement","deleted","unsafe"])
def test_review_refusal(images, tmp_path, monkeypatch, case):
    from diagnostic_image_review import Review
    f = Fake(images)
    serial = f.run()
    folder = tmp_path/"review"
    folder.mkdir(mode=0o700)
    review = Review(None if case=="unconfigured" else folder)
    if case=="unsafe":
        folder.chmod(0o755)
    if case=="quota":
        monkeypatch.setattr(images.capture,"MAX_TOTAL",32)
    if case in ("unconfigured","quota","unsafe"):
        with pytest.raises((ValueError, PermissionError)):
            review.show(f.rec,serial)
        assert not list(folder.glob("*.html"))
    else:
        review.show(f.rec,serial)
        path = folder/review.name
        code = review.code
        if case=="replacement":
            other = folder/"different"
            other.write_text("preserve")
            other.replace(path)
        else:
            path.unlink()
        with pytest.raises((ValueError,FileNotFoundError)):
            review.export(f.rec,serial,code)
        if case=="replacement":
            assert path.read_text()=="preserve"
        assert not list(folder.glob("*.json"))


@pytest.mark.parametrize("case", ["cancel","discard","export","bad_token","wrong_id","changed",
                                  "changed_on_export","interrupt","buffered","unsafe"])
def test_manual_terminal_session(images,tmp_path,monkeypatch,capsys,case):
    import re
    import diagnostic_image_session as live
    f,owner,current,session=session_fixture(images,"buffered" if case=="buffered" else "manual")
    owner.release.set()
    directory=session.review.directory=tmp_path/"private"
    if case=="unsafe":
        directory.mkdir()
        directory.chmod(0o755)
    reads=[]
    class Client:
        def fetch(self,view,expected):
            assert view=="overview" and expected==f.scope.session
            reads.append(view)
            if (case=="changed" and len(reads)==2) or (case=="changed_on_export" and len(reads)==3):
                current.snapshot["windows"][0]["generation"]+=1
            return current
    prompts=[]
    def reply(prompt):
        prompts.append(prompt)
        if len(prompts)==1:
            assert "allow manual 99" in prompt and not owner.calls
            return "" if case=="cancel" else "allow manual 99"
        path,=directory.glob("*.html")
        assert path.name in prompt
        if case=="interrupt":
            raise KeyboardInterrupt
        command=re.search(r"export 1 [a-f0-9]{8}",path.read_text()).group(0)
        return {"discard":"","bad_token":"export 1 XXXXXXXX","wrong_id":"export 2 ABCDEFGH"}.get(case,command)
    monkeypatch.setattr(live,"terminal_reply",reply)
    if case=="buffered":
        with pytest.raises(ValueError):
            live.manual_still(Client(),session)
    else:
        assert live.manual_still(Client(),session)==int(case not in ("export","discard"))
    assert len(owner.calls)==int(case not in ("cancel","changed","buffered","unsafe"))
    assert not session.worker.is_alive() and not session.status()["timeline"]
    assert not list(directory.glob("*.html"))
    saved=list(directory.glob("*.json"))
    assert len(saved)==int(case=="export")
    if saved:
        assert base64.b64decode(json.loads(saved[0].read_text())["images"][0]["png_base64"])==sample_png()
    output=capsys.readouterr().out
    assert "confidential" not in output and "base64" not in output


def test_still_requires_real_terminal(images,monkeypatch):
    import diagnostic_console as console
    import sys
    from types import SimpleNamespace
    monkeypatch.setattr(sys,"stdin",SimpleNamespace(isatty=lambda:False))
    with pytest.raises(SystemExit) as exc:
        console.main(["--binary","fake","--still","--window-images","settings","--directory","private"])
    assert exc.value.code==2


@pytest.mark.parametrize("case", ["accept","timeout","invalid","long","raw"])
def test_still_prompt(images,monkeypatch,case):
    import os
    import pty
    import select
    import sys
    import tty
    import diagnostic_image_session as live
    master,slave=pty.openpty()
    try:
        with os.fdopen(slave,"r") as terminal, os.fdopen(os.dup(slave),"w") as output:
            monkeypatch.setattr(sys,"stdin",terminal)
            monkeypatch.setattr(sys,"stdout",output)
            if case=="raw":
                tty.setraw(slave)
            if case=="timeout":
                monkeypatch.setattr(select,"select",lambda r,w,x,t: ([],[],[]) if t==90 else None)
            else:
                os.write(master, {"long":b"x"*96,"invalid":b"\xff"}.get(case,b"allow manual 99")+b"\n")
            if case=="accept":
                assert live.terminal_reply("test")=="allow manual 99"
            else:
                with pytest.raises(TimeoutError if case=="timeout" else ValueError):
                    live.terminal_reply("test")
    finally:
        os.close(master)


def test_still_dispatch(images,monkeypatch,tmp_path):
    import diagnostic_console as console
    import diagnostic_image_session as live
    from types import SimpleNamespace
    terminal=SimpleNamespace(isatty=lambda:True)
    monkeypatch.setattr(console,"sys",SimpleNamespace(stdin=terminal,stdout=terminal))
    f,owner,current,session=session_fixture(images,"manual")
    owner.binary="fake"
    session.review.directory=tmp_path/"private"
    monkeypatch.setattr(live,"configured",lambda binary,path,directory:session)
    monkeypatch.setattr(console,"Client",lambda binary:SimpleNamespace(fetch=lambda view,expected:current))
    monkeypatch.setattr(live,"terminal_reply",lambda prompt:"")
    assert console.main(["--binary","fake","--still","--window-images","settings",
                         "--directory",str(session.review.directory)])==1
    assert session.closed and not owner.calls


@pytest.mark.parametrize("case", ["mismatch","equal","superseded","stale","early","late","unattempted",
                                  "absent","offset","invalid","future","withdrawn","unknown","never"])
def test_review_comparison(images,case):
    from diagnostic_image_review import comparison
    f=Fake(images)
    first=f.evidence()
    ticket_time=f.now
    f.now+=20
    last=f.evidence()
    for i,point in enumerate((first["before"],first["after"],last["before"],last["after"])):
        window=point["snapshot"]["windows"][0]
        window["cached_frame"]=[1,2,3,4]
        if case=="absent":
            continue
        window["layout_effect"]={
            "state":{"withdrawn":5,"unknown":6,"never":0}.get(case,1 if i<2 else 3),
            "started_ns":f.now+1 if case=="future" else ticket_time-40,
            "epoch":2 if case=="stale" else 3,
            "attempted":0 if case=="unattempted" else 7,
            "serial":2 if ((case=="early" and i==0) or (case=="late" and i==3)
                           or (case=="superseded" and i>=2)) else 1,
            "target":{"equal":[-100,10,20,10],"invalid":[True,10,20,10]}.get(case,[-103,12,22,11])}
    f.now=ticket_time
    ticket=f.rec.request("manual",first)
    data=metadata()
    if case=="offset":
        data["filter_content_rect"][0]=1
    serial=f.finish(ticket,evidence=last,metadata=data)
    image=f.rec._selected(serial)
    text=comparison(image)
    assert image.png==sample_png()
    if case=="mismatch":
        assert 'viewBox="-6 0 46 26"' in text and 'x="-6" y="4" width="44" height="22"' in text
    elif case=="equal":
        assert "matches independent CG" in text
    else:
        assert "No comparison" in text and "<svg" not in text


@pytest.mark.parametrize("case", ["off", "unarmed", "delivered", "withdrawn", "interrupted", "changed"])
def test_private_ui_measurements(images, tmp_path, case):
    from types import SimpleNamespace
    from diagnostic_image_metrics import measure
    import hashlib
    binary = tmp_path/"fake-daemon"
    binary.write_bytes(b"inert")
    binary.chmod(0o700)
    directory = tmp_path/"results"
    _, owner, current, session = session_fixture(images,"manual")
    def run():
        if case=="off":
            return
        if case=="unarmed":
            session.close()
            return
        if case=="changed":
            binary.write_bytes(b"changed")
            return
        if case=="interrupted":
            raise KeyboardInterrupt
        session.start(current, consent=True)
        try:
            assert session.submit("manual") and owner.enter.wait(1)
            if case=="withdrawn":
                assert session.submit("manual") and not session.submit("manual")
            else:
                owner.release.set()
                wait_until(lambda:session.status()["timeline"])
        finally:
            session.close()
            session.worker.join(2)
    ui = SimpleNamespace(interval=5, view_name="overview", stale="", current=current, run=run,
                         images=None if case=="off" else session)
    if case in ("interrupted","changed"):
        with pytest.raises(KeyboardInterrupt if case=="interrupted" else ValueError):
            measure(ui,binary,directory)
    else:
        measure(ui,binary,directory)
    path, = directory.glob("capture-*.json")
    assert path.stat().st_mode & 0o777 == 0o600
    raw = path.read_text()
    assert not any(token in raw for token in ("confidential", "aabc", "window_id", "pid", "png", "scope",
                                              "fake-daemon", "review-", str(directory)))
    record = json.loads(raw)
    assert record["kind"]=="image_metrics" and record["ui_returned"]==(case!="interrupted")
    assert record["binary_sha256"]==hashlib.sha256(b"inert").hexdigest()
    assert record["binary_unchanged"]==(case!="changed")
    assert record["status_start"]==record["status_last"] and record["duration_ns"]>=0
    assert record["usage_end"]["console"]["cpu_ns"]>=record["usage_start"]["console"]["cpu_ns"]
    if case=="off":
        assert "jobs" not in record and record["mode"]=="off" and not owner.calls
    elif case=="delivered":
        assert record["jobs"]["triggers"]["manual"]=={"admitted":1,"delivered":1}
        assert record["jobs"]["peak_sampled_storage_bytes"]==len(sample_png())
        assert record["jobs"]["recent_end_to_end_ns"][0]>=record["jobs"]["recent_queue_ns"][0]
    elif case=="withdrawn":
        assert record["jobs"]["triggers"]["manual"]=={"admitted":2,"failed":1,"cancelled":1,"busy":1}
    else:
        assert not owner.calls and not record["armed"]


def test_measurement_limits(images, tmp_path):
    from diagnostic_image_metrics import Jobs, measure
    import diagnostic_console as console
    jobs = Jobs()
    for i in range(550):
        jobs.complete("manual",0,i,i+1,True)
    jobs.complete("manual",2,1,0,False)
    report = jobs.report()
    assert len(report["recent_queue_ns"])==len(report["recent_end_to_end_ns"])==512
    assert report["triggers"]["manual"]=={"delivered":550,"failed":1,"bad_clock":1}
    folder = tmp_path/"open"
    folder.mkdir(mode=0o755)
    folder.chmod(0o755)
    with pytest.raises(PermissionError):
        measure(None,None,folder)
    with pytest.raises(SystemExit):
        console.main(["--offline","fake","--ui","--image-metrics",str(folder)])
    assert not list(folder.iterdir())

def test_refresh_metrics_check_generations_and_profile(images):
    from diagnostic_image_metrics import Refreshes
    _, _, current, _ = session_fixture(images, "manual")
    metrics = Refreshes(current, "overview")
    assert metrics.baseline
    metrics.finish("overview",None,12,current)
    metrics.finish("incidents","mark",20,current)
    metrics.finish("windows",None,None,None)
    current.snapshot["windows"][0]["generation"] += 1
    metrics.finish("windows",None,21,current)
    current.status["profile"] = True
    current.snapshot["truncated"] = True
    metrics.finish("overview",None,35,current)
    result = metrics.report()
    assert result["counts"] == {"attempts":5, "controls":1, "incomplete":1,
                                "unobservable":2, "endpoint_changed":1, "workload_changed":1}
    assert result["recent_refresh_ns"] == [("overview",12), ("windows",21), ("overview",35)]
    assert "confidential" not in json.dumps(result)


def test_measurement_comparison(images, tmp_path):
    from types import SimpleNamespace
    from copy import deepcopy
    from diagnostic_image_metrics import measure, compare
    binary = tmp_path/"synthetic"
    binary.write_bytes(b"inert")
    binary.chmod(0o700)
    _, owner, current, session = session_fixture(images,"manual")
    def trial(mode):
        def run():
            for elapsed in range(1,21):
                ui.refresh_metrics.finish("overview",None,elapsed,current)
            if ui.images:
                session.start(current, consent=True)
                try:
                    owner.release.set()
                    assert session.submit("manual")
                    wait_until(lambda: session.status()["timeline"])
                finally:
                    session.close()
                    session.worker.join(2)
        ui = SimpleNamespace(interval=5, view_name="overview", stale="", current=current, run=run,
                             images=None if mode=="off" else session)
        measure(ui,binary,tmp_path/mode)
        path, = (tmp_path/mode).glob("capture-*.json")
        return images.history.load(path)

    off, on = trial("off"), trial("manual")
    report = compare(off,on)
    assert report["kind"]=="console_screening_only" and report["enabled"]["undelivered_admitted"]==0
    assert report["enabled"]["refresh_ns"]=={"n":20,"p50":10,"p95":19,"p99":20,"max":20}
    assert "aabc" not in json.dumps(report)
    for path, value in (
        (("mode",),"off"), (("armed",),False), (("worker_alive",),True), (("interval_s",),6),
        (("ui_returned",),False), (("binary_sha256",),"f"*64), (("stale",),True),
        (("status_last","profile"),True), (("status_last","session_sha256"),"a"*64),
        (("refreshes","initial_workload_sha256"),"a"*64), (("refreshes","counts","workload_changed"),1),
        (("refreshes","recent_refresh_ns",0,0),"windows"), (("refreshes","recent_refresh_ns",0,1),False),
        (("jobs","triggers","manual","delivered"),0), (("jobs","recent_queue_ns"),[2**63]),
        (("jobs","recent_end_to_end_ns"),[]), (("recorder","captured"),2),
        (("usage_end","console","cpu_ns"),-1), (("usage_end","console","maxrss"),False),
    ):
        broken = deepcopy(on)
        parent = broken
        for key in path[:-1]:
            parent = parent[key]
        parent[path[-1]] = value
        with pytest.raises(ValueError):
            compare(off,broken)
