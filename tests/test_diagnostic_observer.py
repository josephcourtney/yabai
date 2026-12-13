"""Synthetic observation adapters only. Never inspect the test machine's desktop."""
import json
import re
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
pytestmark = pytest.mark.skipif(sys.platform != "darwin", reason="requires macOS frameworks")


@pytest.fixture(scope="module")
def observe(tmp_path_factory):
    directory = tmp_path_factory.mktemp("observer")
    flags = ["xcrun", "clang", "-Wall", "-Wextra", "-Werror", "-framework", "Cocoa",
             "-framework", "ApplicationServices", "-framework", "CoreGraphics"]
    # Link production but never run it. Only execute the synthetic adapter.
    subprocess.run([*flags, "-O2", ROOT/"scripts/diagnostic_observer.m", "-o", directory/"production"],
                   check=True, timeout=60)
    production = subprocess.check_output(["nm", "-u", directory/"production"], text=True, timeout=10)
    assert not re.search(r"^_+SLS", production, re.M)
    binary = directory / "fixture"
    subprocess.run([*flags, "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-Wl,-dead_strip",
                    ROOT/"tests/native/observer.m", "-o", binary], check=True, timeout=60)

    imports = subprocess.check_output(["nm", "-u", binary], text=True, timeout=10)
    forbidden = re.compile(r"^_+(?:SLS|SLPS|AXUIElement|AXIs|CGWindow|CGDisplay|CGPreflight|CGGetActive|"
                           r"dlsym|socket|connect|send|recv|OBJC_CLASS_\$_NSWorkspace)")
    assert not [line for line in imports.splitlines() if line.strip() and forbidden.match(line.split()[-1])]

    def run(mode):
        if mode == "cli_both":
            rejected = subprocess.run([binary, mode], capture_output=True, timeout=8)
            assert rejected.returncode == 2 and not rejected.stdout
            return
        result = subprocess.run([binary, mode], capture_output=True, text=True, check=True, timeout=8)
        assert "private" not in result.stdout
        row = json.loads(result.stdout)
        assert row["ax_scope"] == "regular_running_applications"
        if mode.startswith("cli_"):
            return row
        if mode.startswith("vis_"):
            value = row["visibility"]
            assert set(value) == {"outcome","start_ns","end_ns","visible","user_spaces","windows"}
            assert row["cg_end_ns"] <= value["start_ns"]
            if value["outcome"] == "complete":
                assert value["start_ns"] <= value["end_ns"] < value["start_ns"] + 1_000_000_000
            else:
                assert not value["visible"] and not value["user_spaces"] and not value["windows"]
            return row
        assert "visibility" not in row
        if mode in ("unavailable_cg","wrong_list"):
            assert row["cg_available"] is False and row["cg_incomplete"] is True
            assert not row["cg_windows"]
            return row
        assert row["cg_available"] is True
        assert row["cg_windows"] == [dict(pid=101, id=10100, layer=0, frame=[5,17,700,350])]
        for w in row["ax_windows"]:
            assert set(w) == {"pid","id","frame","start_ns","end_ns"}
            assert w["frame"] == [-140.25,120.5,500,640]
            assert row["ax_start_ns"] <= w["start_ns"] <= w["end_ns"]
        return row

    return run


def test_pages_are_bounded_and_each_frame_is_bracketed_by_identity(observe):
    data = observe("pages")
    assert data["calls"] == [1,2,2,10,20]
    assert data["ax_success"] == data["ax_attempted"] == data["ax_eligible"] == 1
    assert data["ax_partial"] is False
    assert data["ax_outcome"] == "complete"
    assert [(w["pid"],w["id"]) for w in data["ax_windows"]] == [(101,i) for i in range(10100,10110)]
    assert data["ax_apps"] == [dict(pid=101,count=10,status=0,complete=True,sampled=10,
                                    errors=[],outcome="complete")]
    empty = observe("empty")
    assert empty["ax_outcome"] == "complete" and not empty["ax_windows"]
    assert empty["calls"] == [1,2,0,0,0]


@pytest.mark.parametrize("mode,stage,valid", [
    ("zero","identity",[]), ("reused","identity",[10101]), ("wrong_pid","owner",[10100]),
    ("wrong_type","element",[10100]), ("count_error","count",[]),
    ("page_error","page",[]), ("short","page",[]), ("unstable","recount",[]),
    ("duplicate","duplicate",[]), ("nan","geometry",[]), ("zero_size","geometry",[]),
    ("wrong_value","size",[]), ("ax_error","size",[]), ("frame_error","frame",[]),
])
def test_bad_samples_do_not_fabricate_observations(observe,mode,stage,valid):
    row = observe(mode)
    assert row["ax_partial"] is True and row["ax_outcome"] == "partial"
    app = row["ax_apps"][0]
    assert app["complete"] is False and app["outcome"] == "error"
    assert [w["id"] for w in row["ax_windows"]] == valid
    assert app["errors"][0]["stage"] == stage
    if mode == "ax_error":
        assert app["errors"][0]["status"] == -25212  # kAXErrorNoValue


@pytest.mark.parametrize("mode", ["untrusted","skipped","unsupported"])
def test_missing_capability_is_explicit_and_never_reads_frame(observe,mode):
    row = observe(mode)
    assert row["ax_outcome"] == mode and row["ax_partial"] is True
    assert not row["ax_windows"] and row["calls"][2:] == [0,0,0]
    if mode == "unsupported":
        assert row["ax_id_available"] is False and row["ax_success"] == 1
    else:
        assert row["ax_attempted"] == 0


def test_latency_caps_discard_late_samples_and_stop_further_reads(observe):
    for mode,outcome in [("late","partial"),("deadline","deadline")]:
        row = observe(mode)
        assert row["ax_outcome"] == outcome and not row["ax_windows"]
        assert row["calls"] == [1,1,1,1,1]
        assert row["ax_apps"][0]["outcome"] == "deadline"


def test_application_and_window_budgets_and_malformed_cg(observe):
    row = observe("app_cap")
    assert row["ax_eligible"] == 12 and row["ax_attempted"] == 8 and row["ax_partial"]
    row = observe("cap")
    assert len(row["ax_windows"]) == 128 and row["ax_partial"]
    assert row["calls"] == [4,8,16,128,256]
    assert all(a["sampled"] == 32 and a["outcome"] == "limit" for a in row["ax_apps"])
    assert observe("bad_cg")["cg_incomplete"] is True


@pytest.mark.parametrize("case", ["unavailable_cg","wrong_list"])
def test_bad_inventory_cannot_imply_empty_desktop(observe, case):
    assert observe(case)["ax_windows"]


@pytest.mark.parametrize("case,count", [("normal",1),("multi",1),("no_type",1),("empty",0),("limit",64)])
def test_visibility_checks_both_sides_of_cg_without_guessing(observe,case,count):
    row = observe("vis_" + case)
    assert row["sample_counts"] == [2,2,2*count]
    result = row["visibility"]
    assert result["outcome"] == "complete"
    assert result["visible"] == [4294967297,8589934593]
    assert result["user_spaces"] == ([4294967297] if case == "no_type" else [4294967297,17])
    spaces = [17,8589934593] if case == "multi" else [17]
    assert result["windows"] == [
        dict(id=10100+i, pid=101, spaces=spaces, bounds=[-12,15,1000,640], screen=[5,17,700,350])
        for i in range(count)
    ]


@pytest.mark.parametrize("case", [
    "no_uuid", "zero_uuid", "bad_uuid", "duplicate_uuid", "duplicate_did", "excess", "active_error",
    "topology_type", "bad_type", "bad_sid", "dup_sid", "sls_dup_uuid", "sls_no_uuid",
    "sls_bad_uuid", "bad_spaces", "empty_spaces", "missing_current", "missing_display",
    "no_current", "unavailable", "connection", "unreadable", "unsupported",
])
def test_unobservable_topology_never_implies_hidden_space(observe,case):
    row = observe("vis_" + case)
    assert row["sample_counts"][2] == 0
    assert row["visibility"]["outcome"] == ("unsupported" if case == "unsupported" else "unobservable")


@pytest.mark.parametrize("case", [
    "cap", "duplicate", "cg_float", "cg_negative", "cg_boolean", "cg_zero", "cg_drift",
    "stale_type", "stale_current", "owner_change", "owner_error", "pid_change", "pid_error",
    "members_unavailable", "members_type", "members_change", "members_dup", "members_unknown",
    "members_zero", "members_float", "members_bool", "members_empty", "bounds_missing",
    "bounds_change", "bounds_nan", "bounds_error", "screen_change", "screen_zero", "screen_error",
])
def test_visibility_discards_incomplete_or_changed_evidence(observe,case):
    row = observe("vis_" + case)
    assert row["visibility"]["outcome"] == "partial"
    if case in ("cap","duplicate","cg_float","cg_negative","cg_boolean","cg_zero"):
        assert row["sample_counts"] == [1,0,0]


@pytest.mark.parametrize("case", ["late","row_late","screen_late","regressed"])
def test_visibility_stops_at_deadline_or_clock_regression(observe,case):
    row = observe("vis_" + case)
    assert row["visibility"]["outcome"] == "deadline"
    assert row["sample_counts"] == [1,1,0 if case == "late" else 1]


def test_visibility_cli_is_opt_in_and_keeps_full_ax(observe):
    observe("cli_both")
    for mode in ("cli_default", "cli_cg", "cli_visibility"):
        row = observe(mode)
        assert row["sls"] == "unobservable"
        assert row["ax_skipped"] == (mode == "cli_cg")
        assert bool(row["ax_windows"]) == (mode != "cli_cg")
        assert ("visibility" in row) == (mode == "cli_visibility")
    v = row["visibility"]
    assert row["start_ns"] <= row["cg_end_ns"] <= v["start_ns"] <= v["end_ns"] <= row["end_ns"]
    hidden = observe("vis_hidden")["visibility"]
    for result in (v, hidden):
        assert result["outcome"] == "complete"
        assert result["visible"] == [4294967297,8589934593]
        assert result["user_spaces"] == [4294967297,17,8589934593]
        assert result["windows"] == [dict(pid=101,id=10100,spaces=[17],bounds=[5,17,700,350],screen=[5,17,700,350])]


@pytest.mark.parametrize("case,topologies", [("second_late",1), ("finish_late",2)])
def test_stale_bracket_never_exposes_earlier_rows(observe,case,topologies):
    row = observe("vis_" + case)
    assert row["visibility"]["outcome"] == "deadline"
    assert row["sample_counts"] == [2,topologies,2]


def test_native_visibility_to_comparison(observe, monkeypatch):
    from copy import deepcopy
    monkeypatch.syspath_prepend(str(ROOT / "scripts"))
    import diagnostic_capture

    raw = observe("cli_visibility")
    window = dict(pid=101, id=10100, generation=8, application_generation=9,
                  managed_space=17, eligible=True, flags=1, layout_effect={"state": 2},
                  cached_frame=[5, 17, 700, 350])
    model = dict(ns=raw["start_ns"]-1, revision=1, epoch=1, active_space=4294967297,
                 gesture=False, mission_control=False, structural_violations=0, truncated=False,
                 windows=[window], views=[dict(sid=17, layout=2, flags=0)], nodes=[])
    start = dict(session="fixture", snapshot=model)
    end = deepcopy(start)
    end["snapshot"].update(ns=raw["end_ns"]+1, revision=2)
    candidate = dict(kind="on_screen_only_hidden_membership", id=10100, pid=101, sid=17,
                     generation=8, application_generation=9)
    assert candidate in diagnostic_capture.compare(start, raw, end)["candidates"]
    for side in (start, end):
        side["snapshot"]["windows"][0]["flags"] |= 0x10
    exempt = diagnostic_capture.compare(start, raw, end)
    assert candidate not in exempt["candidates"]
    assert exempt["visibility"]["windows"][0]["outcome"] == "exempt_or_unconfirmed"
