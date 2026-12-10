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
    d.mkdir(mode=0o755)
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
