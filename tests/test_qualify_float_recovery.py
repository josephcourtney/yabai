import sys
from pathlib import Path
from copy import deepcopy

import pytest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
from qualify_float_recovery import (verify_sample, verify_history, check_successor,
    FIXED_REASON, require_ax_capability, cleanup_scope, verify_r1_history)
from qualify_interactive import Pending, Refused


def fixture(origin="automatic", resizable=False):
    wid,pid,sid,gen=4,5,6,700
    frame=[0,0,360,240]
    s={"id":sid}
    tracked={wid:{"id":wid,"pid":pid,"title":"test","root-window":True,
                   "has-ax-reference":True,"is-floating":origin!="none"}}
    snap={"truncated":False,"structural_violations":0,"active_space":sid,"revision":1,"epoch":1,
          "windows":[{"id":wid,"pid":pid,"generation":gen,"eligible":True,
                      "float_origin":origin,"float_initial_reasons":FIXED_REASON,
                      "managed_space":0 if origin!="none" else sid,"cached_frame":frame}],
          "nodes":[] if origin!="none" else [{"sid":sid,"windows":[wid]}]}
    native={"complete":True,"pid":pid,"ax":[{"id":wid,"title":"test","frame":frame,
            "role":"AXWindow","subrole":"AXStandardWindow","move_status":0,"move_settable":True,
            "resize_status":0,"resize_settable":resizable}],"cg":[{"id":wid,"frame":frame}]}
    kw={"pid":pid,"wid":wid,"title":"test","origin":origin,"resizable":resizable,
        "generation":gen,"initial_reason":FIXED_REASON}
    return s,tracked,snap,native,kw


def sample(data):
    return verify_sample(*data[:4],**data[4])[1]


def test_fixed_and_recovered():
    assert sample(fixture())["internal"]["float_origin"]=="automatic"
    assert sample(fixture("none",True))["leaves"]==[4]


@pytest.mark.parametrize("field,value",[("resize_status",-1),("resize_settable",True),
    ("subrole","AXDialog"),("move_settable",False),("title","wrong")])
def test_independent_ax_witness_is_mandatory(field,value):
    data=fixture()
    data[3]["ax"][0][field]=value
    with pytest.raises(Pending):
        sample(data)


def test_reused_identity_and_wrong_tree():
    data=fixture("none",True)
    data[2]["windows"][0]["generation"]=701
    with pytest.raises(Refused):
        sample(data)
    data=fixture("none",True)
    data[2]["nodes"][0]["windows"]=[4,4]
    with pytest.raises(Pending):
        sample(data)


def test_wrong_origin_or_missing_initial_reason():
    data=fixture()
    data[2]["windows"][0]["float_origin"]="user"
    with pytest.raises(Pending):
        sample(data)
    data=fixture()
    data[2]["windows"][0]["float_initial_reasons"]=0
    with pytest.raises(Pending):
        sample(data)


def test_exact_history_generation_and_order():
    initial={"window_id":4,"window_token":700,"seq":1,"new_origin":"automatic",
             "reasons":FIXED_REASON,"source":"automatic"}
    recovery={"window_id":4,"window_token":700,"seq":2,"old_origin":"automatic",
              "new_origin":"none","reasons":0,"source":"recovery"}
    history={"overwritten":0,"events":[initial,recovery]}
    assert len(verify_history(history,wid=4,generation=700))==2
    for bad in (dict(history,overwritten=1),dict(history,events=[initial,dict(recovery,window_token=701)]),
                dict(history,events=[initial,dict(recovery,seq=0)])):
        with pytest.raises(Refused):
            verify_history(bad,wid=4,generation=700)


def test_successor_requires_new_generation():
    old=sample(fixture())
    new=deepcopy(old)
    with pytest.raises(Refused):
        check_successor(old,new)
    new["internal"]["generation"]+=1
    check_successor(old,new)



@pytest.mark.parametrize("value,expected",[(True,True),(False,False),(1,True),(0,False)])
def test_ax_binary_json_encoding(value,expected):
    require_ax_capability({"move_status":0,"move_settable":value},"move",expected)


@pytest.mark.parametrize("status,value",[(0,2),(0,"1"),(0,1.0),(0,None),(-25204,True),(False,True),(0,False)])
def test_ax_malformed_or_unavailable_is_not_admitted(status,value):
    with pytest.raises(Pending):
        require_ax_capability({"move_status":status,"move_settable":value},"move",True)


def test_numeric_capabilities_pass_full_independent_witness():
    data=fixture()
    data[3]["ax"][0].update(move_settable=1,resize_settable=0)
    assert sample(data)["internal"]["float_origin"]=="automatic"


def test_cleanup_waits_only_for_exact_retiring_fixture():
    bounds=(0,0,800,600)
    old={"id":4,"pid":5,"frame":[0,0,360,240]}
    cleanup_scope([],[],{(5,4)},bounds)
    with pytest.raises(Pending):
        cleanup_scope([old],[4],{(5,4)},bounds)
    with pytest.raises(Refused):
        cleanup_scope([dict(old,pid=6)],[4],{(5,4)},bounds)
    with pytest.raises(Refused):
        cleanup_scope([],[7],{(5,4)},bounds)

def test_registration_history_requires_exact_ordered_identity():
    rows=[{"pid":5,"application_generation":6,"sid":7,"id":8,"reason":reason}
          for reason in ("missing","ax_found","registered")]
    data={"registration":{"history_overwritten":0,"events":rows,"candidates":[]}}
    assert verify_r1_history(data,5,6,7,8)==rows
    with pytest.raises(Refused):
        verify_r1_history(data,5,9,7,8)
    with pytest.raises(Refused):
        verify_r1_history({"registration":dict(data["registration"],events=rows[::-1])},5,6,7,8)
    with pytest.raises(Refused):
        verify_r1_history({"registration":dict(data["registration"],candidates=[{"id":8,"pid":5}])},5,6,7,8)


@pytest.mark.parametrize("delay", [12.1, 0.0])
def test_hold_rejects_blind_interval(monkeypatch, delay):
    import qualify_float_recovery as q
    from types import SimpleNamespace

    now = [0.0]
    def advance(seconds):
        now[0] += seconds
    def sample(*args):
        advance(delay)
    monkeypatch.setattr(q, "time", SimpleNamespace(monotonic=lambda: now[0],
                                                  sleep=lambda _: advance(12.1)))
    with pytest.raises(Refused, match="observation gap"):
        q.Session.hold(SimpleNamespace(sample=sample), {}, "user", True)


def test_hold_spans_completed_observations(monkeypatch):
    import qualify_float_recovery as q
    from types import SimpleNamespace

    now = [0.0]
    completed = []
    def advance(seconds):
        now[0] += seconds
    def sample(*args):
        advance(0.5)
        completed.append(now[0])
    monkeypatch.setattr(q, "time", SimpleNamespace(monotonic=lambda: now[0], sleep=advance))
    result = q.Session.hold(SimpleNamespace(sample=sample), {}, "user", True, seconds=6)
    assert completed[-1] - completed[0] >= 6
    assert result["samples"] == len(completed)
    assert result["span_seconds"] == pytest.approx(completed[-1] - completed[0])


def test_guard_retains_first_bounded_obstruction_without_titles():
    from types import SimpleNamespace
    from qualify_float_recovery import Session

    visible = [{"id":1, "pid":7, "frame":[0,0,100,100]},
               {"id":2, "pid":7, "frame":[-1,0,100,100]}]
    visible.extend({"id":i, "pid":8, "frame":[0,0,1,1], "title":"private"} for i in range(3,80))
    session = SimpleNamespace(identity=lambda:None, expected_label="abc", report={},
        space=lambda:{"id":3, "is-visible":True, "has-focus":True, "label":"abc", "type":"bsp"},
        desktop=lambda:(None,[0,0,100,100],None,visible), fixture=SimpleNamespace(p=SimpleNamespace(pid=7)))
    with pytest.raises(Refused, match="foreign or out-of-display"):
        Session.guard(session)
    record = session.report["scope_refusal"]
    assert record["blocked_count"] == 78 and len(record["windows"]) == 64
    assert record["windows"][0]["outside"] and not record["windows"][0]["foreign"]
    assert record["windows"][1]["foreign"] and not record["windows"][1]["outside"]
    assert "private" not in str(record)
    visible.pop(1)
    with pytest.raises(Refused):
        Session.guard(session)
    assert session.report["scope_refusal"]["windows"][0]["id"] == 2


def test_hold_poll_period_includes_probe_time(monkeypatch):
    import qualify_float_recovery as q
    from types import SimpleNamespace

    now = [0.]
    starts = []
    def advance(delay):
        now[0] += delay
    def sample(*args):
        starts.append(now[0])
        advance(1.4 if len(starts)==2 else .4)
    monkeypatch.setattr(q, "time", SimpleNamespace(monotonic=lambda:now[0], sleep=advance))
    result = q.Session.hold(SimpleNamespace(sample=sample), {}, "rule", True, seconds=6)
    assert starts[:4] == pytest.approx([0, .6, 2, 2.6])
    assert result["max_gap_seconds"] == pytest.approx(1.6)
    assert result["span_seconds"] >= 6
    assert len(starts) <= 12
