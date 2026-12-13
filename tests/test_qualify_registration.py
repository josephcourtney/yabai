"""Offline registration harness controls. No process launch or desktop access."""
import json
import sys
import tarfile
from pathlib import Path
from types import SimpleNamespace

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import qualify_float_recovery as rq
from qualification_evidence import Evidence


def trial():
    lease = dict(pid=5, generation=6, sid=7, armed_ns=100, suppressed_id=8,
                 recovered_id=8, suppressed_count=1, suppressed_ns=102,
                 recovered_ns=110, retired_ns=0)
    events = [dict(pid=5, application_generation=6, sid=7, id=8,
                   reason=reason, seq=i, ns=ns)
              for i, (ns, reason) in enumerate([
                  (103, "qualification_suppressed"), (104, "missing"),
                  (105, "ax_found"), (111, "registered")], 1)]
    history = {"registration":dict(history_overwritten=0, history_sequence=4,
                                    candidates=[], events=events)}
    return history, lease, 5, 6, 7, 8, 3, "missed"


def test_registration_requires_exact_lease_and_actual_recovery():
    args = trial()
    witness, events = rq.verify_registration_trial(*args)
    assert witness["window_id"] == 8 and len(events) == 4
    for path, cause in [(1, "ax_created"), (3, "refresh"), (2, "missed")]:
        with pytest.raises(rq.Refused):
            rq.verify_registration_trial(*args[:-2], path, cause)


@pytest.mark.parametrize("index,change", [
    (0, {"pid":9}), (0, {"reason":"qualification_scope_rejected"}),
    (1, {"seq":8}), (2, {"ns":101}), (3, {"ns":109}),
    (2, {"application_generation":7}), (3, {"id":10}),
])
def test_rejects_unrelated_stale_or_incomplete_ledger(index, change):
    args = trial()
    args[0]["registration"]["events"][index].update(change)
    with pytest.raises(rq.Refused):
        rq.verify_registration_trial(*args)


@pytest.mark.parametrize("profile,start,end,ok", [
    (0, 40, 40, True), (2, 40, 41, True), (0, 40, 41, False),
    (2, 40, 40, False), (0, 40, 0, False), (0, 40, False, False),
])
def test_recorder_sequence_is_independent_of_recovery_ledger(profile, start, end, ok):
    before = dict(session="x", profile=profile, sequence=start)
    after = dict(before, sequence=end)
    if ok:
        assert rq.verify_recording(before, after, profile)["end"] == end
    else:
        with pytest.raises(rq.Refused):
            rq.verify_recording(before, after, profile)
    with pytest.raises(rq.Refused):
        rq.verify_recording(before, dict(after, session="y"), profile)


def sample():
    titles = {8:"fixture-1", 9:"fixture-2"}
    frames = {8:[0,0,360,240], 9:[360,0,360,240]}
    tracked = {i:{"id":i,"title":title,"pid":5,"has-ax-reference":True,
                  "root-window":True,"is-floating":False} for i,title in titles.items()}
    snap = dict(truncated=False, structural_violations=0, active_space=7, revision=8, epoch=1,
                windows=[dict(id=i, pid=5, generation=i+100, eligible=True, managed_space=7,
                              cached_frame=frames[i], admission_cause=cause)
                         for i,cause in [(8,"launch"),(9,"missed")]],
                nodes=[dict(sid=7, windows=[i], raw_area=frames[i]) for i in titles])
    native = dict(pid=5, complete=True, cg=[dict(id=i,frame=frames[i]) for i in titles],
                  ax=[dict(id=i,title=title,frame=frames[i],role="AXWindow",
                           subrole="AXStandardWindow",move_status=0,resize_status=0,
                           move_settable=True,resize_settable=True) for i,title in titles.items()])
    return {"id":7},tracked,snap,native,5,titles


def test_exact_native_fixture_identity_and_independent_geometry():
    data = sample()
    _, result = rq.verify_registration_sample(*data)
    assert result["admission_causes"] == {"8":"launch","9":"missed"}
    data[3]["ax"][0]["title"] += "-other"
    with pytest.raises(rq.Refused):
        rq.verify_registration_sample(*data)
    data = sample()
    data[2]["windows"].append(data[2]["windows"][0])
    with pytest.raises(rq.Refused):
        rq.verify_registration_sample(*data)
    data = sample()
    data[3]["pid"] = 6
    with pytest.raises(rq.Refused):
        rq.verify_registration_sample(*data)


def test_failure_archive_survives_refused_capture_and_failed_read(tmp_path):
    out = tmp_path / "failed"
    out.mkdir(mode=0o700)
    session = object.__new__(rq.Session)
    session.out = out
    session.session = "owned"
    session.evidence = Evidence(out, tmp_path / "missing", policy="off")
    session.report = {"result":"failed"}
    session.daemon = SimpleNamespace(poll=lambda:None)
    session.fixture = SimpleNamespace(current={"id":8})
    session.identity = lambda **kw:{"session":"owned"}
    def query(_, cmd):
        if cmd == "--snapshot":
            return {"session":"replaced", "private":"foreign"}
        if cmd == "--management-history":
            raise rq.Refused("read failed")
        return {"session":"owned", **trial()[0]}
    def refused():
        raise rq.Refused("scope changed")
    session.query = query
    session.guard = refused
    session.save_failure_evidence()
    assert set(session.report["failure_evidence_errors"]) == {"capture","snapshot","management-history"}
    assert not (out / "failure-snapshot.json").exists()
    archive = session.evidence.finalize(session.report)
    assert archive.stat().st_mode & 0o077 == 0
    with tarfile.open(archive) as packed:
        assert "failed/failure-status.json" in packed.getnames()
        assert "failed/failure-snapshot.json" not in packed.getnames()
        history = json.load(packed.extractfile("failed/failure-registration-history.json"))
        assert history["registration"]["history_sequence"] == 4


def test_exact_async_observer_retirement():
    session = object.__new__(rq.Session)
    session.report = {"armed":{"pid":5,"application_generation":6,"sid":7}}
    lease = trial()[1]
    session.identity = lambda:{"qualification_recovery":lease}
    with pytest.raises(rq.Pending):
        session.retirement()
    lease["retired_ns"] = 109
    with pytest.raises(rq.Refused):
        session.retirement()
    lease["retired_ns"] = 111
    assert session.retirement()[0] == 111
    lease["generation"] = 9
    with pytest.raises(rq.Refused):
        session.retirement()


def test_guard_rechecks_display_even_when_space_id_and_index_are_unchanged():
    session = object.__new__(rq.Session)
    session.a = SimpleNamespace(space_id=7,space_index=2,display_id=99)
    session.topology = "stable"
    target = dict(id=7,index=2,display=3,type="bsp")
    session.query = lambda _, cmd: [target] if cmd == "--spaces" else [dict(id=99,index=3)]
    assert session.space() == target
    target["display"] = 4
    with pytest.raises(rq.Refused):
        session.space()


def test_cleanup_does_not_pass_after_daemon_disappears():
    session = object.__new__(rq.Session)
    session.fixture = session.original = None
    session.daemon = SimpleNamespace(poll=lambda:1)
    session.provisioned = False
    session.expected_label = ""
    session.log_files = []
    assert session.cleanup()["result"] == "failed"
