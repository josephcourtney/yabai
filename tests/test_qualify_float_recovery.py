import sys
from pathlib import Path
from copy import deepcopy

import pytest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
from qualify_float_recovery import verify_sample, verify_history, check_successor, FIXED_REASON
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
