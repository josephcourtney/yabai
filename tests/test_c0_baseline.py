import importlib.util
import json
from pathlib import Path
import stat

import pytest

SPEC = importlib.util.spec_from_file_location(
    "c0_baseline", Path(__file__).resolve().parents[1] / "scripts/measure_c0_baseline.py")
m = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(m)


def test_percentiles_and_nonfinite():
    assert m.distribution(list(range(1, 101))) == {"n": 100, "p50": 50, "p95": 95, "p99": 99, "max": 100}
    for values in ([], [float("nan")], [-1]):
        with pytest.raises(ValueError):
            m.distribution(values)


def test_ps_resource_units_and_monotonicity():
    assert m.cpu_seconds("1:02:03.25") == 3723.25
    assert m.cpu_seconds("01:02.50") == 62.5
    with pytest.raises(ValueError):
        m.cpu_seconds("unknown")
    s = [{"t": 10, "cpu_s": 2, "rss_kib": 1024}, {"t": 20, "cpu_s": 3, "rss_kib": 2048}]
    assert m.summarize_resources(s)["cpu_one_core_pct"] == 10
    assert m.summarize_resources(s)["rss_mib"]["max"] == 2
    with pytest.raises(ValueError):
        m.summarize_resources(list(reversed(s)))


@pytest.mark.parametrize("reply", ['{}', '[{"id": true}]', '[{"id": 0}]', '[{"id": 1,"title":"secret"}]'])
def test_query_rejects_unexpected_fields(reply):
    with pytest.raises(ValueError):
        m.count_reply(reply)


def test_id_only_query():
    assert m.count_reply('[{"id":1},{"id":2}]') == 2
    assert m.count_reply('[]') == 0


def fixture_record():
    sample = {"resources": {"cpu_one_core_pct": 2, "rss_mib": {"max": 20}},
              "latency_ms": {q: {"p50": 1, "p95": 2, "p99": 3} for q in m.QUERIES},
              "counts": {q: {"min": 1, "max": 1} for q in m.QUERIES}}
    return {"schema": 1, "source_baseline": m.SOURCE_BASELINE, "macos_build": "test",
            "arch": "arm64", "hardware_model": "test", "memory_bytes": 16,
            "sip_status": "test", "protocol": {}, "config": {}, "status": "measured",
            "repeats": [{"idle": sample, "query": sample}]}


def test_budgets_and_comparison():
    reference = fixture_record()
    reference["proposed_standard_budgets"] = m.budget(reference["repeats"])
    assert reference["proposed_standard_budgets"]["query"]["cpu_one_core_pct_max"] == 3
    assert reference["proposed_standard_budgets"]["query"]["rss_mib_max"] == 28
    assert reference["proposed_standard_budgets"]["query"]["latency_ms_max"]["windows"]["p99"] == 4
    candidate = fixture_record()
    assert m.compare_records(reference, candidate)["status"] == "pass"
    candidate["repeats"][0]["query"]["latency_ms"]["windows"]["p99"] = 5
    assert m.compare_records(reference, candidate)["status"] == "fail"
    candidate["macos_build"] = "different"
    assert m.compare_records(reference, candidate)["status"] == "unmatched"


def test_probe_aggregate_only_and_coverage():
    sample = {"schema": 1, "cg_available": True, "screen_capture_allowed": False, "ax_trusted": False,
              "cg_records": 10, "cg_normal": 5, "cg_ms": 2.0, "ax_apps_total": 3,
              "ax_attempted": 0, "ax_success": 0, "ax_windows": 0, "ax_ms": 1.0, "title": "secret"}
    sanitized = m.validate_probe(sample)
    assert "title" not in sanitized and sanitized["ax_success"] == 0
    assert not sanitized["ax_trusted"]
    sample["ax_attempted"] = 9
    with pytest.raises(ValueError):
        m.validate_probe(sample)


def test_private_atomic_artifact(tmp_path):
    output = tmp_path / "nested" / "result.json"
    m.write_private(output, {"schema": 1})
    assert json.loads(output.read_text()) == {"schema": 1}
    assert stat.S_IMODE(output.stat().st_mode) == 0o600
    m.write_private(output, {"schema": 2})
    assert json.loads(output.read_text()) == {"schema": 2}
    assert list(output.parent.iterdir()) == [output]
