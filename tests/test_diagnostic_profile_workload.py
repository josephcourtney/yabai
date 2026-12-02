"""Qualification count stabilization and unmatched workload accounting."""
import sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
import qualify_diagnostics as m
sys.path.pop(0)


def counts(windows):
    return {"displays":1,"spaces":3,"windows":windows}


def test_settle_accepts_three_consecutive_counts(monkeypatch):
    monkeypatch.setattr(m.time,"sleep",lambda _: None)
    values=iter(map(counts,[6,7,7,7,8]))
    result=m.settle_counts(lambda: next(values))
    assert result == {"stable":True,"observations":list(map(counts,[6,7,7,7])),"counts":counts(7)}


def test_settle_bounded_on_churn(monkeypatch):
    monkeypatch.setattr(m.time,"sleep",lambda _: None)
    values=iter(map(counts,[6,7,6,7]))
    result=m.settle_counts(lambda: next(values),samples=4)
    assert result["stable"] is False
    assert len(result["observations"]) == 4


def test_unmatched_retains_raw_samples_without_summary():
    block={"rows":[],"count_mismatches":0,"start_counts":counts(6)}
    assert m.record_sample(block,"windows","cli",{"count":6,"total_ms":1},6)
    assert not m.record_sample(block,"windows","framed",{"count":7,"total_ms":2},6)
    m.finish_profile(block,True,counts(6),counts(6))
    assert len(block["rows"]) == 2
    assert block["rows"][1]["expected_count"] == 6
    assert block["count_mismatches"] == 1
    assert block["outcome"] == "unmatched_workload"
    assert block["summary"] is None


def test_matched_profile_only_summarizes_complete_groups():
    block={"rows":[],"count_mismatches":0,"start_counts":counts(6)}
    for domain, count in counts(6).items():
        for mode in ("cli","framed"):
            m.record_sample(block,domain,mode,{"count":count,"total_ms":1},count)
    m.finish_profile(block,True,counts(6),counts(6))
    assert block["workload_matched"]
    assert block["summary"] is not None
    m.finish_profile(block,False,counts(6),counts(6))
    assert not block["workload_matched"]
    assert block["summary"] is None
    m.finish_profile(block,True,counts(6),counts(7))
    assert not block["workload_matched"]
