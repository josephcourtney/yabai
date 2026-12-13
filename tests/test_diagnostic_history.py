"""Portable reconstruction controls. No live probes or desktop commands."""
from copy import deepcopy
import json
from pathlib import Path

import pytest


@pytest.fixture
def history(monkeypatch):
    monkeypatch.syspath_prepend(str(Path(__file__).resolve().parents[1] / "scripts"))
    import diagnostic_history
    return diagnostic_history


def point(revision, sequence=None):
    return {"schema":1, "session":"one", "snapshot":{
        "ns":revision*10, "revision":revision, "epoch":9, "truncated":False,
        "sequence":sequence if sequence is not None else revision, "structural_violations":0,
        "active_space":77, "focused":2, "gesture":False, "mission_control":False,
        "windows":[{"pid":4, "application_generation":1, "id":2, "generation":5, "managed_space":77,
                    "cached_frame":[0,0,800,600]}],
        "views":[{"sid":77, "root":0, "layout":1}],
        "nodes":[{"sid":77, "windows":[2], "left":-1, "right":-1, "zoom":-1, "parent":-1, "count":1}]}}


def report():
    return {"schema":1, "kind":"incident", "incident":{
        "schema":1, "session":"one", "snapshot":point(10,5)["snapshot"], "id":6, "complete":False,
        "pre_lost":4, "post_lost":2,
        "pre":[{"seq":5, "ns":91, "revision":9, "kind":1, "name":"WINDOW_MOVED"},
               {"seq":6, "ns":101, "revision":10, "kind":4, "name":"mark"}],
        "post":[{"seq":7, "ns":110, "revision":11, "kind":1, "name":"WINDOW_DESTROYED"}]}}


def test_delta_round_trip_independence_and_comparison(history):
    a, b, c = point(10), point(11,17), point(12,17)
    b["snapshot"]["windows"][0]["cached_frame"][0] = 200
    saved = deepcopy([a,b,c])
    first, second = history.delta(a,b), history.delta(b,c)
    assert set(first["replace"]) == {"windows"}
    assert history.apply_delta(a, first) == b
    assert history.reconstruct([a,first,second],11)["checkpoint"] == b
    assert history.reconstruct([a,first,second])["checkpoint"] == c
    change = history.compare(a,b)
    assert change["changes"][0]["cached_frame"] == [[0,0,800,600],[200,0,800,600]]
    assert change["causality"] == "unobservable" and not change["gaps"]
    copy = history.apply_delta(a, first)
    copy["snapshot"]["nodes"].clear()
    first["replace"]["windows"].clear()
    assert [a,b,c] == saved


@pytest.mark.parametrize("bad", ["digest","session","revision","unknown","stale","without_base"])
def test_deltas_fail_closed(history, bad):
    a,b = point(10),point(11)
    delta = history.delta(a,b)
    if bad == "digest":
        delta["target_sha256"] = "0"*64
    if bad == "session":
        delta["session"] = "two"
    if bad == "revision":
        delta["metadata"]["revision"] = 13
    if bad == "unknown":
        delta["replace"]["side_effect"] = "disallowed"
    if bad == "stale":
        a["snapshot"]["windows"][0]["generation"] += 1
    with pytest.raises(ValueError):
        history.reconstruct(([a] if bad != "without_base" else []) + [delta])


def test_reused_id_has_no_cross_generation_diff(history):
    a,b = point(10),point(11)
    b["snapshot"]["windows"][0].update(application_generation=2, generation=6)
    assert [r["state"] for r in history.compare(a,b)["changes"]] == ["only_before","only_after"]
    b["snapshot"]["epoch"] += 1
    assert history.compare(a,b)["outcome"] == "unobservable"
    with pytest.raises(ValueError):
        history.delta(a,b)


def test_unobserved_interval_cannot_be_backfilled(history):
    a,b = point(10),point(14)
    obs = {"kind":"observation", "schema":1, "before":a,"after":b,"observation":None}
    result = history.reconstruct([obs],12)
    assert result["checkpoint"] is None and result["outcome"] == "unobservable"
    assert result["gaps"] == [{"from":10,"to":14,"reasons":["revision_gap"]}]
    assert history.compare(a,b)["gaps"] == ["revision_gap"]
    with pytest.raises(ValueError):
        history.delta(a,b)
    b["snapshot"]["truncated"] = True
    b["snapshot"]["windows"].clear()
    assert history.compare(a,b)["outcome"] == "unobservable"
    assert history.reconstruct([obs])["outcome"] == "partial"


def test_incident_preserves_mark_without_replaying_events(history):
    result = history.reconstruct([report()])
    context, = result["incident_context"]
    assert result["revision"] == 10 and result["checkpoint"] == point(10,5)
    assert context["pre_lost"] == 4 and context["post_lost"] == 2 and not context["complete"]
    assert context["cause"] == "unobservable"
    assert history.reconstruct([report()],11)["outcome"] == "unobservable"
    legacy = report()
    del legacy["incident"]["snapshot"]["sequence"]
    assert history.reconstruct([legacy, point(11)])["gaps"][0]["reasons"] == ["missing_watermark"]


@pytest.mark.parametrize("bad", ["post_gap","misplaced_mark","bad_kind","clock","revision","loss"])
def test_incident_context_must_match(history, bad):
    obj = report()
    data = obj["incident"]
    if bad == "post_gap":
        data["post"][0]["seq"] += 1
    if bad == "misplaced_mark":
        data["snapshot"]["sequence"] += 1
    if bad == "bad_kind":
        data["pre"][-1]["kind"] = 1
    if bad == "clock":
        data["post"][0]["ns"] = 11
    if bad == "revision":
        data["pre"][0]["revision"] = 20
    if bad == "loss":
        data["pre_lost"] = -1
    with pytest.raises(ValueError):
        history.reconstruct([obj])


def test_first_observed_issue_and_tree_local_identity(history):
    a,b = point(10),point(11)
    for data in [a,b]:
        snap = data["snapshot"]
        snap["views"].append({"sid":99,"root":1})
        snap["nodes"].append(dict(snap["nodes"][0], sid=99, windows=[],count=0))
    b["snapshot"]["nodes"].reverse()
    for view in b["snapshot"]["views"]:
        view["root"] = 1-view["root"]
    assert history.compare(a,b)["changed_nodes"] == []
    b["snapshot"]["nodes"][0].update(windows=[2],count=1)
    issue = history.reconstruct([a,b])["first_observed_structural_issue"]
    assert issue["revision"] == 11 and issue["independent_tree_check"] == "duplicate_leaf_membership"
    assert history.compare(a,b)["outcome"] == "unobservable"
    with pytest.raises(ValueError):
        history.delta(a,b)
    b["snapshot"]["nodes"][0].update(left=0,right=0,windows=[],count=0)
    assert history.tree_index(b["snapshot"])[1] == "invalid_node_reference"


@pytest.mark.parametrize("bad", ["regression","same_revision","same_revision_different","session",
                                 "unknown_generation","duplicate","schema","frame","time","sequence"])
def test_invalid_chains_and_ambiguous_observations(history, bad):
    a,b = point(10),point(11)
    if bad == "regression":
        b = point(9)
    if bad.startswith("same_revision"):
        b = deepcopy(a)
        if bad.endswith("different"):
            b["snapshot"]["focused"] = 0
    if bad == "session":
        b["session"] = "restarted"
    if bad == "unknown_generation":
        b["snapshot"]["windows"][0]["generation"] = 0
    if bad == "duplicate":
        b["snapshot"]["windows"] *= 2
    if bad == "schema":
        b["schema"] = True
    if bad == "frame":
        b["snapshot"]["windows"][0]["cached_frame"][0] = float("nan")
    if bad == "time":
        b["snapshot"]["ns"] = 1
    if bad == "sequence":
        b["snapshot"]["sequence"] = 1
    with pytest.raises(ValueError):
        history.reconstruct([a,b],10)


def test_private_cli_limits(history,tmp_path,monkeypatch,capsys):
    first,second = tmp_path/"a",tmp_path/"b"
    for i,path in enumerate((first,second)):
        path.write_text(json.dumps(point(10+i)))
        path.chmod(0o600)
    assert history.main([str(first),str(second),"--delta","10"]) == 0
    delta = json.loads(capsys.readouterr().out)
    assert history.apply_delta(point(10),delta) == point(11)
    assert history.main([str(first),"--revision","9"]) == 1
    assert history.main([str(first),str(second),"--compare","10"]) == 0
    link = tmp_path/"link"
    link.symlink_to(first)
    assert history.main([str(link)]) == 2
    first.chmod(0o644)
    with pytest.raises(ValueError):
        history.load(first)
    second.write_text('{"schema":1,"schema":1}')
    with pytest.raises(ValueError):
        history.load(second)
    with pytest.raises(ValueError):
        history.reconstruct(point(n) for n in range(1,34))
    monkeypatch.setattr(history,"MAX_CAPTURE",4)
    with pytest.raises(ValueError):
        history.load(second)


def test_management_ring_is_not_a_model_delta(history):
    management = {"schema":1, "kind":"management", "snapshot":point(9),
                  "management_history":{"schema":1,"session":"one","sequence":700,"events":[]}}
    assert history.reconstruct([management])["watermark"] == 9
    management["management_history"]["session"] = "second"
    with pytest.raises(ValueError):
        history.reconstruct([management])
    with pytest.raises(ValueError):
        history.reconstruct([{"schema":1, "session":"one", "events":[]}])


def test_legacy_checkpoint_cannot_conceal_cursor_regression(history):
    bridge = point(11)
    del bridge["snapshot"]["sequence"]
    with pytest.raises(ValueError):
        history.reconstruct([point(10,20),bridge,point(12,19)])
    later = point(12)
    later["snapshot"]["views"][0]["gap"] = 14
    assert history.compare(bridge,later)["changed_views"] == [77]


def test_deterministic_chain_of_generated_changes(history):
    import random
    rng = random.Random(19)
    retained = [point(10)]
    records = [retained[0]]
    for revision in range(11, 40):
        before = retained[-1]
        after = deepcopy(before)
        s = after["snapshot"]
        s.update(revision=revision, sequence=s["sequence"] + rng.randrange(0,6), ns=10*revision)
        if rng.randrange(2):
            s["windows"][0]["cached_frame"][0] = rng.randrange(-1240,1440)
        if rng.randrange(2):
            s["views"][0]["gap"] = rng.randrange(0,18)
        if rng.randrange(2):
            s["nodes"][0]["raw_area"] = [0,0,rng.randrange(200,2000),900]
        retained.append(after)
        records.append(history.delta(before, after))
    for expected in retained:
        actual = history.reconstruct(records, expected["snapshot"]["revision"])
        assert actual["checkpoint"] == expected and not actual["gaps"]
