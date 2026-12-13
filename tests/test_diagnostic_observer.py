"""Synthetic observation adapters only. Never inspect the test machine's desktop."""
import json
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
    binary = directory / "fixture"
    subprocess.run([*flags, "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                    ROOT/"tests/native/observer.m", "-o", binary], check=True, timeout=60)

    def run(mode):
        result = subprocess.run([binary, mode], capture_output=True, text=True, check=True, timeout=8)
        assert "private" not in result.stdout
        row = json.loads(result.stdout)
        assert row["ax_scope"] == "regular_running_applications"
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
