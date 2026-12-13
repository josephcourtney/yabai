"""Only synthetic trials and a standalone, unlinked WindowServer substitute."""
import json
from pathlib import Path
import subprocess
import sys

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import notification_coverage as coverage


def test_real_list_builder_and_callback_with_fake_endpoints(tmp_path):
    src = ROOT / "src"
    header = (src / "diagnostics.h").read_text()
    (tmp_path / "subscription.inc").write_text(header[header.index("struct diag_subscription {"):
                                                      header.index("// Only mouse state")])
    builder = (src / "event_loop.c").read_text()
    (tmp_path / "builder.inc").write_text(builder[builder.index("static bool window_notification_append("):
                                                 builder.index("// Recover a missing/stale display")])
    callback = (src / "mission_control.c").read_text()
    macro = (src / "misc/extern.h").read_text().splitlines()[0]
    (tmp_path / "callback.inc").write_text(macro + "\n" + callback[callback.index("#pragma clang"):
                                                                 callback.index("static bool mission_control_destroy_subscribed")])
    binary = tmp_path / "o05"
    subprocess.run([
        "clang", "-std=c11", "-Wall", "-Wextra", "-Werror", "-I", src, "-I", tmp_path,
        "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
        ROOT / "tests/portable/o05_coverage.c", "-o", binary,
    ], check=True, timeout=60)
    run = subprocess.run([binary], text=True, capture_output=True, timeout=15)
    assert run.returncode == 0, run.stderr
    assert run.stderr.count("for 1024 windows is unverified") == 4
    assert run.stderr.count("is unverified") == 4
    assert run.stderr.count("failed (count=1024, error=1001)") == 4
    assert run.stderr.count("unable to allocate") == 8


def phase(ids, stimulated, received, start=100):
    return dict(connection=7, request=ids, error=0, start_ns=start, deadline_ns=start + 50,
                through_ns=start + 60, complete=True,
                stimuli=[[wid, start + 10] for wid in stimulated],
                callbacks=[[wid, start + 20] for wid in received])


def trial(*rows):
    return dict(schema=1, source="synthetic", registration_error=0, event=808,
                control=9999, phases=list(rows))


@pytest.mark.parametrize("count", [1023, 1024, 1025, 2049, 4096])
@pytest.mark.parametrize("event", [804, 808])
def test_request_result_is_not_delivery(count, event):
    ids = list(range(count, 0, -1))
    row = phase(ids, ids + [9999], ids)
    data = trial(row)
    data["event"] = event
    summary = coverage.analyze(data)["phases"][0]
    assert summary["full_delivery"] and summary["accepted_identity_count"] is None
    row["callbacks"] = row["callbacks"][:1023]
    summary = coverage.analyze(data)["phases"][0]
    assert summary["request_accepted"] and summary["missed_by_deadline"] == count - 1023
    assert summary["first_missing_request_index"] == (1023 if count > 1023 else None)
    row.update(error=1001, callbacks=[])
    summary = coverage.analyze(data)["phases"][0]
    assert not summary["request_accepted"] and not summary["full_delivery"]
    assert summary["missed_by_deadline"] == count


def pair():
    return trial(phase([1, 2, 3], [1, 2, 3, 9999], [1, 2, 3]),
                 phase([3, 4], [1, 2, 3, 4, 9999], [3, 4], 200))


def test_controlled_overlap():
    data = pair()
    assert coverage.analyze(data)["pattern"] == "replacement-consistent"
    row = data["phases"][1]
    row["callbacks"].append([1, 221])
    assert coverage.analyze(data)["pattern"] == "unresolved"
    row["callbacks"].append([2, 222])
    assert coverage.analyze(data)["pattern"] == "extension-consistent"
    row["error"] = 1
    assert coverage.analyze(data)["pattern"] == "unresolved"


@pytest.mark.parametrize("change", [
    dict(callbacks=[[3, 220]]), dict(callbacks=[[4, 220]]),
    dict(callbacks=[[3, 220], [4, 220], [9999, 220]]),
    dict(callbacks=[[3, 220], [4, 220], [3, 220]]),
    dict(callbacks=[[3, 220], [4, 220], [1, 251]]),
    dict(callbacks=[[1, 209], [3, 220], [4, 220]]),
    dict(callbacks=[[3, 220], [4, 220], [5, 220]]),
    dict(stimuli=[[1, 210], [3, 210], [4, 210], [9999, 210]]),
    dict(stimuli=[[1, 210], [2, 210], [3, 210], [4, 210]]),
    dict(complete=False), dict(through_ns=245),
])
def test_inconclusive(change):
    data = pair()
    data["phases"][1].update(change)
    info = coverage.analyze(data)
    assert info["pattern"] == "unresolved"
    if not info["phases"][1]["complete"]:
        assert info["phases"][1]["missed_by_deadline"] is None


def test_failed_baseline():
    data = pair()
    data["registration_error"] = 1
    assert coverage.analyze(data)["pattern"] == "unresolved"
    data["registration_error"] = 0
    data["phases"][0]["callbacks"].pop(0)
    assert coverage.analyze(data)["pattern"] == "unresolved"


@pytest.mark.parametrize("change", [
    dict(connection=8), dict(request=[3, 3]), dict(request=[3, 9999]), dict(request=[True, 3]),
    dict(request=list(range(1, 4098))), dict(start_ns=150), dict(error=False),
    dict(stimuli=[[3, 220], [3, 230]]), dict(callbacks=[[1, 221], [2, 220]]),
    dict(callbacks=[[2, 261]]), dict(title="private"),
])
def test_invalid(change):
    data = pair()
    data["phases"][1].update(change)
    with pytest.raises(ValueError):
        coverage.analyze(data)


def test_file_bounds_and_scope(tmp_path):
    path = tmp_path / "trial.json"
    path.write_text(json.dumps(pair()))
    assert coverage.read_trial(path)["source"] == "synthetic"
    for raw in ('{"schema":1,' + json.dumps(pair())[1:], " " * (coverage.MAX_BYTES + 1),
                json.dumps(dict(pair(), event=804))):
        path.write_text(raw)
        with pytest.raises(ValueError):
            coverage.read_trial(path)
