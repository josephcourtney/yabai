"""Deterministic O8 controls using only artificial captured records."""
from copy import deepcopy
import json
from pathlib import Path
import sys

import pytest


@pytest.fixture
def module(monkeypatch):
    monkeypatch.syspath_prepend(str(Path(__file__).parents[1]/"scripts"))
    import diagnostic_replay
    def forbidden(*args, **kwargs):
        pytest.fail("replay attempted a live operation")
    monkeypatch.setattr(diagnostic_replay.capture, "invoke", forbidden)
    monkeypatch.setattr(diagnostic_replay.capture, "daemon_identity", forbidden)
    monkeypatch.setattr(diagnostic_replay.stream, "connect", forbidden)
    return diagnostic_replay


def snapshot():
    return {"epoch":1, "revision":2, "sequence":8, "ns":20, "truncated":False,
            "structural_violations":0, "gesture":False,"mission_control":False,
            "windows":[{"id":4,"generation":6,"pid":7,"application_generation":9,
                        "cached_frame":[0,0,350,300],"managed_space":10,"title":"sensitive"}],
            "views":[{"sid":10,"layout":1,"flags":0x200,"root":0}],
            "nodes":[{"sid":10,"parent":-1,"left":-1,"right":-1,"zoom":-1,"count":1,
                      "windows":[4],"raw_area":[0,0,350,300]}]}


def observation():
    before = {"schema":1, "session":"private-session", "snapshot":snapshot()}
    after = deepcopy(before)
    after["snapshot"].update(revision=3,ns=50,sequence=11)
    observed = {"schema":1,"start_ns":21,"end_ns":42,"cg_available":True,"cg_incomplete":False,
                "ax_trusted":True,"ax_id_available":True,"ax_outcome":"partial",
                "cg_windows":[{"id":4,"pid":7,"layer":0,"frame":[0,0,350,300]}],
                "ax_windows":[{"id":4,"pid":7,"start_ns":22,"end_ns":41,"frame":[0,0,350,300]}]}
    return {"schema":1,"kind":"observation","before":before,"after":after,
            "observation":observed,"comparison":{"outcome":"manufactured"}}


def incident():
    data = snapshot()
    data.update(sequence=511, ns=1100, revision=100)
    pre = [{"seq":n,"ns":1+n//2,"revision":1,"kind":1,"name":"sensitive","wall_ns":n}
           for n in range(1,512)]
    pre.append({"seq":512,"ns":1100,"revision":100,"kind":4,"name":"mark"})
    post = [{"seq":n,"ns":1100,"revision":101,"kind":1,"name":"WINDOW_MOVED","wall_ns":n}
            for n in range(513,769)]
    return {"schema":1,"kind":"incident","incident":{"schema":1,"session":"private-session",
            "id":512,"complete":False,"pre_lost":0,"post_lost":12,"snapshot":data,
            "pre":pre,"post":post}}


def test_actual_observer_method_and_known_conflict(module,monkeypatch):
    record = observation()
    baseline = deepcopy(record)
    original = module.capture.compare
    calls = []
    def witness(*args):
        calls.append(True)
        return original(*args)
    monkeypatch.setattr(module.capture, "compare", witness)
    result = module.replay(record)["decision"]
    assert calls == [True] and result["outcome"] == "no_candidates_in_scope"
    assert result["geometry"][0]["result"] == "observed_fit"
    assert result["geometry_convergence"] == "unobservable" and record == baseline
    for endpoint in ["before","after"]:
        record[endpoint]["snapshot"]["windows"][0]["learned_minimum"] = [501,0]
    issue = module.replay(record)["decision"]
    assert issue["candidates"] == [{"kind":"known_minimum_conflict","sid":10}]
    assert issue["geometry"][0]["feasibility"] == "unobservable"


@pytest.mark.parametrize("fault", ["observer-timeout","cg-partial","late-read","reused-window"])
def test_no_inference_on_loss_delay_or_reuse(module,fault):
    record = observation()
    before = deepcopy(record)
    assert module.replay(record,fault)["decision"]["outcome"] == "unobservable"
    assert record == before
    assert module.replay(record)["decision"]["geometry"][0]["result"] == "observed_fit"


def test_ax_denial_does_not_invalidate_positive_cg_or_create_geometry(module):
    record = observation()
    record["observation"]["cg_windows"][0]["frame"][0] = 13
    result = module.replay(record, "ax-denied")["decision"]
    assert result["coverage"]["ax_outcome"] == "untrusted"
    assert not result["geometry"]
    assert [r["kind"] for r in result["candidates"]] == ["cg_cached_frame_difference"]
    record["observation"] = None
    assert module.replay(record)["decision"]["reason"] == "observation_missing"
    with pytest.raises(ValueError):
        module.replay(record, "ax-denied")


def test_event_delivery_order_uses_real_pages(module, monkeypatch):
    original = module.stream.page
    cursors = []
    def witness(data, session, after):
        cursors.append(after)
        return original(data, session, after)
    monkeypatch.setattr(module.stream, "page", witness)
    record = incident()
    result = module.replay(record)
    assert cursors == [0,256,512]
    assert result == module.replay(record)
    decision = result["decision"]
    assert decision["order"] == list(range(1,769))
    assert decision["post_lost"] == 12 and not decision["complete"]
    assert decision["retained_stats"]["wall_ns"]["n"] == 767
    assert decision["state_after_mark"] == decision["cause"] == "unobservable"


@pytest.mark.parametrize("fault", ["drop-event","duplicate-event","swap-events","regress-clock"])
def test_faults_cannot_silently_change_delivery_order(module,fault):
    record = incident()
    untouched = deepcopy(record)
    result = module.replay(record,fault)["decision"]
    assert result == {"outcome":"unobservable","reason":"event_discontinuity"}
    assert record == untouched
    assert module.replay(record)["decision"]["outcome"] == "retained_events"


@pytest.mark.parametrize("make", [observation,incident])
def test_private_fixture_replay_and_damage(module,make,tmp_path):
    source = make()
    path = module.extract(source, tmp_path/"private")
    assert path.stat().st_mode & 0o777 == 0o600
    assert path.parent.stat().st_mode & 0o777 == 0o700
    text = path.read_text()
    for forbidden in ("private-session","sensitive","manufactured","title"):
        assert forbidden not in text
    fixture = module.history.load(path)
    assert module.replay(fixture) == module.replay(source)
    fixture["record"]["kind"] = "altered"
    with pytest.raises(ValueError,match="digest"):
        module.replay(fixture)


def test_extraction_refuses_omitted_staleness_evidence(module,tmp_path):
    source = observation()
    source["after"]["snapshot"]["windows"][0]["float_revision"] = 2
    assert module.replay(source)["decision"]["outcome"] == "unobservable"
    with pytest.raises(ValueError,match="reduction"):
        module.extract(source,tmp_path/"fixtures")
    assert not (tmp_path/"fixtures").exists()


def test_cli_scope_and_refusal(module,tmp_path,capsys):
    source = tmp_path/"source"
    source.write_text(json.dumps(observation()))
    source.chmod(0o600)
    assert module.main([str(source)]) == 0
    assert json.loads(capsys.readouterr().out)["fault"] is None
    assert module.main([str(source),"--fault","late-read"]) == 1
    assert module.main([str(source),"--fault","duplicate-event"]) == 2
    source.chmod(0o644)
    assert module.main([str(source)]) == 2


def test_bad_baseline_is_not_an_injection_control(module):
    record = incident()
    record["incident"]["post"][2]["seq"] = 200
    with pytest.raises(ValueError):
        module.replay(record,"swap-events")
    bad = observation()
    bad["observation"]["cg_windows"] *= 1025
    with pytest.raises(ValueError):
        module.replay(bad,"observer-timeout")
    mixed = observation()
    mixed["after"]["session"] = "different"
    with pytest.raises(ValueError):
        module.replay(mixed)


def test_impossible_clock_injection_is_refused(module):
    record = incident()
    record["incident"]["pre"][0]["ns"] = 0
    with pytest.raises(ValueError, match="zero clock"):
        module.replay(record, "regress-clock")


def visibility():
    data = observation()
    for side in ("before", "after"):
        model = data[side]["snapshot"]
        model["active_space"] = 99
        model["windows"][0].update(eligible=True, flags=1, layout_effect={"state":2, "title":"sensitive"})
    data["observation"].update(cg_end_ns=22, visibility={
        "outcome":"complete", "start_ns":23, "end_ns":28, "visible":[99],
        "user_spaces":list(range(1,513)), "debug":"sensitive",
        "windows":[dict(id=4, pid=7, bounds=[0,0,350,300], screen=[0,0,350,300],
                        spaces=[10], title="sensitive", connection=1234567)]})
    return data


@pytest.mark.parametrize("case", ["hidden", "partial", "possible_pip", "sticky", "multiple"])
def test_visibility_reduction_preserves_decision(module, tmp_path, case):
    data = visibility()
    probe = data["observation"]["visibility"]
    if case == "partial":
        probe.update(outcome="partial", windows=[], visible=[], user_spaces=[])
    elif case == "possible_pip":
        probe["windows"][0]["screen"][2] -= 2
    elif case == "sticky":
        for side in ("before","after"):
            data[side]["snapshot"]["windows"][0]["flags"] |= 16
    elif case == "multiple":
        probe["windows"][0]["spaces"] = list(range(1,513))
    result = module.replay(data)
    decision = result["decision"]
    assert bool(decision["candidates"]) == (case == "hidden")
    path = module.extract(data, tmp_path/"private")
    assert decision["visibility"]["outcome"] == ("partial" if case == "partial" else "sampled")
    text = path.read_text()
    assert all(s not in text for s in ("sensitive", "private-session", "title", "connection", "1234567"))
    fixture = module.history.load(path)
    assert module.replay(fixture) == result
    for fault in ("cg-partial","reused-window","late-read"):
        assert module.replay(fixture, fault)["decision"]["visibility"]["outcome"] == "unobservable"


@pytest.mark.parametrize("case", ["outcome", "windows", "user_spaces", "spaces"])
def test_visibility_refuses_unsafe_reduction(module, tmp_path, case):
    data = visibility()
    probe = data["observation"]["visibility"]
    if case == "outcome":
        probe[case] = "sensitive"
    elif case == "windows":
        probe[case] *= 65
    elif case == "user_spaces":
        probe[case].append(513)
    else:
        probe["windows"][0][case] = ["sensitive"]
    with pytest.raises(ValueError):
        module.extract(data, tmp_path/"private")
    assert not (tmp_path/"private").exists()


@pytest.mark.parametrize("changed,interrupted", [(None,None), (True,True), (True,False), (False,False)])
def test_posthistory_profile_coverage(module, tmp_path, changed, interrupted):
    data = incident()
    data["incident"]["complete"] = True
    if changed is not None:
        data["incident"].update(post_profile_changed=changed, post_recording_interrupted=interrupted)
    fixture = module.history.load(module.extract(data, tmp_path/"private"))
    result = module.replay(fixture)["decision"]
    assert result["complete"]
    assert result["post_profile_changed"] is changed
    assert result["post_recording_interrupted"] is interrupted


@pytest.mark.parametrize("fields", [{"post_profile_changed":True},
    {"post_recording_interrupted":False}, {"post_profile_changed":False,"post_recording_interrupted":True},
    {"post_profile_changed":1,"post_recording_interrupted":0}])
def test_invalid_profile_coverage(module, fields):
    record = incident()
    record["incident"].update(fields)
    with pytest.raises(ValueError, match="recording coverage"):
        module.replay(record)
