"""Matched diagnostic screening on synthetic C2 ID-only replies."""
import json
import sys
from pathlib import Path
import pytest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
import qualify_diagnostics as m
sys.path.pop(0)


def workload(windows=6, offset=0):
    return {domain:m.reply_metrics(json.dumps([{"id":i+1+offset} for i in range(count)]),True)
            for domain,count in zip(m.DOMAINS,(1,3,windows))}


def test_settle_requires_three_consecutive_sets(monkeypatch):
    monkeypatch.setattr(m.time,"sleep",lambda _: None)
    samples = [workload(7),workload(),workload(offset=1),workload(),workload(),workload()]
    values = iter(samples)
    assert m.settle_workload(lambda:next(values)) == {
        "stable":True,"observations":samples,"workload":workload()}


def test_settle_bounded_on_churn(monkeypatch):
    monkeypatch.setattr(m.time,"sleep",lambda _: None)
    values=iter(map(workload,[6,7,6,7]))
    result=m.settle_workload(lambda:next(values),samples=4)
    assert result["stable"] is False
    assert len(result["observations"]) == 4


@pytest.mark.parametrize("case", ["matched","churn","count","replaced","start","end","short","duplicate","order"])
def test_profile_screening(case):
    expected = workload()
    other = workload(offset=1)
    block = {"rows":[],"count_mismatches":0,"identity_mismatches":0,
             "start_workload":other if case=="start" else expected}
    for i in range(20):
        for domain in m.DOMAINS:
            for mode in ("cli","framed"):
                actual = expected
                if i==7 and domain=="windows" and mode=="framed":
                    if case=="replaced":
                        actual = other
                    if case=="count":
                        actual = workload(7)
                metrics = dict(actual[domain],total_ms=1)
                if mode=="framed":
                    metrics.update(connect_ms=.1,client_send_ms=.2,first_byte_ms=.8,receive_tail_ms=.2)
                assert m.record_sample(block,domain,mode,metrics,expected[domain]) == (actual==expected)
    rows = block["rows"]
    assert len(rows)==120
    if case=="short":
        rows.pop()
    if case=="duplicate":
        rows[-1]=rows[0]
    if case=="order":
        rows.reverse()
    m.finish_profile(block,case!="churn",expected,other if case=="end" else expected)
    assert block["count_mismatches"] == int(case=="count")
    assert block["identity_mismatches"] == int(case in ("count","replaced"))
    assert block["workload_matched"] == (case=="matched")
    assert (block["summary"] is not None) == (case=="matched")
    assert block["outcome"] == ("measured" if case=="matched" else "unmatched_workload")


@pytest.mark.parametrize("change", [{"schema":True},{"daemon_pid":12},{"profile":True},
                                    {"profile":0},{"session":"b"*32}])
def test_boundary(change):
    normal = dict(schema=1,daemon_pid=11,profile=1,session="a"*32)
    m.profile_boundary(normal,"minimal",11,"a"*32)
    with pytest.raises((ValueError,RuntimeError)):
        m.profile_boundary({**normal,**change},"minimal",11,"a"*32)


@pytest.mark.parametrize("code,out,err", [(1,"","rejected\n"),(0,"","rejected\n"),
    (1,"","connection failed\n"),(1,"success","rejected\n"),(-11,"","")])
def test_negative_control_requires_server_reason(code,out,err):
    result = m.subprocess.CompletedProcess([],code,out,err)
    if (code,out,err)==(1,"","rejected\n"):
        m.expect_rejection(result,"rejected")
    else:
        with pytest.raises(RuntimeError):
            m.expect_rejection(result,"rejected")


@pytest.mark.parametrize("code",[0,-2,-9,75,None])
def test_shutdown_evidence(monkeypatch,tmp_path,code):
    from types import SimpleNamespace
    def stop(child):
        if code is None:
            raise TimeoutError
        child.returncode=code
    monkeypatch.setattr(m,"stop_child",stop)
    capture=SimpleNamespace(finish=lambda:{"complete":True})
    report={"startup":{},"status":"incomplete"}
    path=tmp_path/"report.json"
    args=(SimpleNamespace(returncode=None),capture,report,path)
    if code in (0,-2):
        m.stop_and_record(*args)
    else:
        with pytest.raises((RuntimeError,TimeoutError)):
            m.stop_and_record(*args)
    assert json.loads(path.read_text())=={"startup":{"daemon_stderr":{"complete":True}},
                                          "status":"incomplete","daemon_exit":code}


def phases():
    return dict(schema=1,prepare_ns=1,connect_ns=1,send_ns=1,receive_ns=1,output_ns=1,
                client_wall_ns=5,client_cpu_ns=2,entry_to_client_ns=6)


@pytest.mark.parametrize("change",[{"client_wall_ns":6},{"client_cpu_ns":False},{"extra":0},
                                   {"entry_to_client_ns":-1},{"schema":True}])
def test_invalid_cli_phases(change):
    with pytest.raises(RuntimeError):
        m.client_phases(json.dumps({**phases(),**change}))


@pytest.mark.parametrize("case",["normal","replacement","observer_failure","bad_status","transport","violation","unobservable",
    "auto","wrong_session","not_final","recording_gap","bad_anchor","uncleared"])
def test_disposable_smoke_adapters(monkeypatch,tmp_path,case):
    from types import SimpleNamespace
    report = tmp_path/"report"
    child = SimpleNamespace(pid=11,stderr=None,returncode=None)
    monkeypatch.setattr(m.sys,"argv",["smoke","--output",str(report)])
    monkeypatch.setattr(m.sys,"platform","darwin")
    monkeypatch.setattr(m.time,"sleep",lambda _:None)
    monkeypatch.setattr(m.subprocess,"Popen",lambda *a,**kw:child)
    monkeypatch.setattr(m,"StartupEvidence",lambda _:SimpleNamespace(finish=lambda:{"complete":True}))
    monkeypatch.setattr(m,"stop_child",lambda proc:setattr(proc,"returncode",-2))
    monkeypatch.setattr(m,"command",lambda *a,**kw:SimpleNamespace(stdout="abcd"))
    for name in ("inspect_idle","check_identity","wait_ready","config_snapshot","verify","file_digest"):
        monkeypatch.setattr(m,name,lambda *a,**kw:"fixed")
    monkeypatch.setattr(m,"workload_snapshot",workload)
    calls=[]
    def cli(binary,domain,*,identify):
        assert identify
        calls.append(domain)
        return dict(workload(offset=int(case=="replacement" and len(calls)==90))[domain],total_ms=1)
    def framed(domain,mode,*,identify):
        assert mode=="framed" and identify
        return dict(workload()[domain],total_ms=1,connect_ms=.1,client_send_ms=.2,
                    first_byte_ms=.8,receive_tail_ms=.2)
    monkeypatch.setattr(m,"cli_query",cli)
    monkeypatch.setattr(m,"socket_query",framed)
    def run(argv,**kw):
        if "--ipc-profile" in argv:
            output = json.dumps([{"id":i+1} for i in range(6)])
            return m.subprocess.CompletedProcess(argv,0,output,"YABAI_IPC_PROFILE "+json.dumps(phases()))
        reason = {"--profile":"invalid diagnostic profile","--check":"only structural checks implemented",
                  "--snapshot":"unexpected diagnostic argument","--mark":"enable recording before marking an incident"}[argv[3]]
        return m.subprocess.CompletedProcess(argv,1,"",("connection failed" if case=="transport" else reason)+"\n")
    monkeypatch.setattr(m.subprocess,"run",run)
    status = dict(schema=1,session="a"*32,daemon_pid=11,profile=0,incident=0,
                  reconciliation=dict.fromkeys("submitted completed registration_attempts registration_prepared registered registration_failed".split(),0),
                  title_observations=dict.fromkeys("submitted completed applied superseded expired failed gone".split(),0))
    clears = []
    invalid = case in ("wrong_session","not_final","recording_gap","bad_anchor","uncleared")
    def invoke(argv,**kw):
        if "diagnostics" not in argv:
            if case=="observer_failure" and "--cg-only" not in argv:
                raise OSError
            return {"schema":1}
        token = argv[3]
        if token=="--profile":
            status["profile"]=("off","minimal","standard","trace").index(argv[4])
        elif token=="--disable":
            status["profile"]=0
        elif token=="--status" and calls and case=="bad_status":
            return dict(status,daemon_pid=12)
        elif token=="--snapshot":
            return dict(status,snapshot={"truncated":False})
        elif token=="--check":
            if case=="violation":
                return dict(structural="structural_violation",snapshot={"structural_violations":1})
            return dict(structural="unobservable" if case=="unobservable" else "pass",
                        snapshot={"structural_violations":0})
        elif token=="--history":
            return {"events":[dict(kind=i,seq=i,name="event") for i in (1,2)]}
        elif token=="--status" and case=="auto" and status["profile"]==2:
            return dict(status,incident=7)
        elif token=="--mark":
            return dict(status,incident=1)
        elif token=="--incident":
            ident = 7 if case=="auto" and not clears else 1
            return dict(schema=1, session="other" if case=="wrong_session" else status["session"],
                        id=ident, complete=case!="not_final", pre_lost=ident-1, post_lost=0,
                        post_profile_changed=case=="recording_gap" or ident==7,
                        post_recording_interrupted=case=="recording_gap",
                        snapshot=dict(sequence=ident-1, ns=1, revision=2, truncated=False,
                                      windows=[],views=[],nodes=[]),
                        pre=[dict(kind=4,seq=ident,revision=3 if case=="bad_anchor" else 2,
                                  ns=1,name="mark")],post=[])
        elif token=="--clear-incident":
            saved=json.loads(report.read_text())["cases"]
            key="automatic_incident" if case=="auto" and not clears else "manual_incident"
            clears.append(saved[key]["id"])
            return dict(status,incident=int(case=="uncleared"))
        else:
            assert token in ("--status","--clear-incident")
        return dict(status)
    monkeypatch.setattr(m,"invoke",invoke)
    monkeypatch.setattr(m,"compare",lambda *a:{"outcome":"compared"})
    assert m.main()==int(invalid or case in ("transport","bad_status","replacement","violation","unobservable"))
    data=json.loads(report.read_text())
    assert data["daemon_exit"]==-2
    if case in ("transport","bad_status","violation","unobservable"):
        assert data["status"]=="incomplete" and "error" in data
        return
    if invalid:
        assert data["status"]=="incomplete" and "error" in data
        assert "manual_incident" in data["cases"]
        assert clears == ([1] if case=="uncleared" else [])
        return
    assert clears == ([7,1] if case=="auto" else [1])
    assert len(calls)==240
    assert data["status"]==("functional_measured_unmatched" if case=="replacement" else "measured")
    assert data["profiles"]["minimal"]["identity_mismatches"]==int(case=="replacement")
    obs=data["cases"]["observer"]
    assert obs["cg"]["comparison"]["outcome"]=="compared"
    assert obs["full"]["comparison"]["outcome"]==("unobservable" if case=="observer_failure" else "compared")
