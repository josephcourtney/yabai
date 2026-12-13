from copy import deepcopy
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
    resources = {"cpu_one_core_pct":2,"rss_mib":m.distribution([20,20]),"elapsed_s":18}
    idle = {"resources":resources,"latency_ms":{},"samples_ms":{},"counts":{}}
    samples = {q:[1]*20+[2]*18+[3]*2 for q in m.QUERIES}
    query = {"resources":deepcopy(resources),"samples_ms":samples,
             "latency_ms":{q:m.distribution(samples[q]) for q in m.QUERIES},
             "counts":{q:{"min":1,"max":1} for q in m.QUERIES}}
    return {"schema":1,"source_baseline":m.SOURCE_BASELINE,"macos_build":"test",
            "arch":"arm64","hardware_model":"test","memory_bytes":16,"macos":"test",
            "checkout":"a"*40,"binary_sha256":"b"*64,"version":"test","profile":"off",
            "matched_counts":True,"sip_status":"test",
            "protocol":{"queries":list(m.QUERIES),"repetitions":3,"requests":120,"period_s":.15,"idle_s":15},
            "config":{**{k:"on" for k in m.CONFIG_FLAGS},"window_reconciliation_interval":750},
            "status":"measured","repeats":[deepcopy({"idle":idle,"query":query}) for _ in range(3)]}


def test_budgets_and_comparison():
    reference = fixture_record()
    reference["proposed_standard_budgets"] = m.budget(reference["repeats"])
    assert reference["proposed_standard_budgets"]["query"]["cpu_one_core_pct_max"] == 3
    assert reference["proposed_standard_budgets"]["query"]["rss_mib_max"] == 28
    assert reference["proposed_standard_budgets"]["query"]["latency_ms_max"]["windows"]["p99"] == 4
    candidate = fixture_record()
    assert m.compare_records(reference, candidate)["status"] == "pass"
    query = candidate["repeats"][0]["query"]
    query["samples_ms"]["windows"][-1] = 5
    query["latency_ms"]["windows"] = m.distribution(query["samples_ms"]["windows"])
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

@pytest.mark.parametrize("case", [
    "empty", "missing_repeat", "missing_sample", "missing_domain", "drift", "swapped_count",
    "unstable_reference", "unmatched_counts", "summary_only", "forged_budget", "instrumented_baseline",
    "nan", "infinite", "negative", "boolean", "elapsed", "wrong_schema", "wrong_source", "wrong_protocol"])
def test_unmatched_measurements_are_never_accepted(case):
    ref, candidate = fixture_record(), fixture_record()
    ref["proposed_standard_budgets"] = m.budget(ref["repeats"])
    end = candidate["repeats"][-1]["query"]
    if case=="empty":
        candidate["repeats"]=[]
    if case=="missing_repeat":
        candidate["repeats"].pop()
    if case=="missing_sample":
        end["samples_ms"]["spaces"].pop()
    if case=="missing_domain":
        end["counts"].pop("spaces")
    if case=="drift":
        end["counts"]["spaces"]["max"]=2
    if case=="swapped_count":
        end["counts"]["spaces"]={"min":2,"max":2}
    if case=="unstable_reference":
        ref["repeats"][1]["query"]["counts"]["windows"]["min"]=0
    if case=="unmatched_counts":
        candidate["matched_counts"]=False
    if case=="summary_only":
        end["latency_ms"]["spaces"]["p99"]=4
    if case=="forged_budget":
        ref["proposed_standard_budgets"]["query"]["rss_mib_max"]=200
    if case=="instrumented_baseline":
        ref["profile"]="minimal"
    if case=="nan":
        end["resources"]["cpu_one_core_pct"]=float("nan")
    if case=="infinite":
        end["resources"]["rss_mib"]["max"]=float("inf")
    if case=="negative":
        end["resources"]["cpu_one_core_pct"]=-1
    if case=="boolean":
        end["samples_ms"]["spaces"][0]=True
    if case=="elapsed":
        end["resources"]["elapsed_s"]=0
    if case=="wrong_schema":
        ref["schema"]=candidate["schema"]=True
    if case=="wrong_source":
        ref["source_baseline"]=candidate["source_baseline"]="unapproved"
    if case=="wrong_protocol":
        ref["protocol"]["requests"]=candidate["protocol"]["requests"]=90
    assert m.compare_records(ref,candidate)["status"]=="unmatched"


@pytest.mark.parametrize("payload",['[{"id":1,"id":2}]','[{"id":1},{"id":1}]','[{"id":18446744073709551616}]'])
def test_ambiguous_ids_rejected(payload):
    with pytest.raises(ValueError):
        m.count_reply(payload)


def test_all_original_latency_limits_are_enforced_in_final_repeat():
    ref, candidate = fixture_record(), fixture_record()
    ref["proposed_standard_budgets"] = m.budget(ref["repeats"])
    candidate["profile"]="standard"
    sample=candidate["repeats"][-1]["query"]
    for q in m.QUERIES:
        sample["samples_ms"][q]=[100]*40
        sample["latency_ms"][q]=m.distribution(sample["samples_ms"][q])
    result=m.compare_records(ref,candidate)
    assert result["status"]=="fail"
    assert {v["metric"] for v in result["violations"]}=={
        f"{q}.{p}" for q in m.QUERIES for p in ("p50","p95","p99")}
    assert all(v["repeat"]==2 for v in result["violations"])


def test_collector_round_trip_retains_real_idle_shape(monkeypatch):
    import sys
    from types import SimpleNamespace
    monkeypatch.setitem(sys.modules,"qualify_runtime",SimpleNamespace(CANDIDATE=Path("unused")))
    now = 0
    def advance(seconds):
        nonlocal now
        now += seconds
    def request(*argv):
        assert argv[1:3] == ("-m","query")
        advance(.002)
        return '[{"id":1}]'
    monkeypatch.setattr(m,"time",SimpleNamespace(monotonic=lambda:now,sleep=advance))
    monkeypatch.setattr(m,"process_sample",lambda pid:{"t":now,"cpu_s":now/100,"rss_kib":20480})
    monkeypatch.setattr(m,"run",request)
    ref = fixture_record()
    ref["repeats"] = [{"idle":m.measure(1,15,0,.15),"query":m.measure(1,0,120,.15)}
                      for _ in range(3)]
    ref["proposed_standard_budgets"] = m.budget(ref["repeats"])
    candidate = json.loads(json.dumps(ref))
    assert candidate["repeats"][0]["idle"]["samples_ms"] == {k:[] for k in m.QUERIES}
    assert m.compare_records(ref,candidate)["status"]=="pass"
    bad = candidate["repeats"][-1]["idle"]
    for samples in ({"spaces":[]},dict.fromkeys(m.QUERIES,[0]),
                    {**dict.fromkeys(m.QUERIES,[]),"other":[]},dict.fromkeys(m.QUERIES,False)):
        bad["samples_ms"]=samples
        assert m.compare_records(ref,candidate)["status"]=="unmatched"


@pytest.mark.parametrize("field,value", [("schema",True),("session",""),("session","x"*32),
    ("daemon_pid",45),("daemon_pid",True),("profile",False),("profile",1),("profile","off")])
def test_observe_profile_without_changing_it(monkeypatch,field,value):
    raw = dict(schema=1,session="a"*32,daemon_pid=12,profile=0,ignored="private")
    def read(*args):
        assert args == ("candidate","-m","diagnostics","--status")
        return json.dumps(raw)
    monkeypatch.setattr(m,"run",read)
    before = m.profile_witness("candidate",12,"off")
    assert before == dict(session="a"*32,daemon_pid=12,profile=0)
    raw[field]=value
    with pytest.raises(ValueError):
        m.profile_witness("candidate",12,"off")


def test_recheck_profile_boundary_on_comparison():
    ref, candidate = fixture_record(), fixture_record()
    ref["proposed_standard_budgets"] = m.budget(ref["repeats"])
    candidate["profile_before"] = dict(session="f"*32,daemon_pid=12,profile=0)
    assert m.compare_records(ref,candidate)["status"]=="unmatched"
    candidate["profile_after"] = dict(candidate["profile_before"])
    assert m.compare_records(ref,candidate)["status"]=="pass"
    candidate["profile_after"]["session"]="0"*32
    assert m.compare_records(ref,candidate)["status"]=="unmatched"
    candidate["profile_before"]["session"]="0"*32
    candidate["profile"]="standard"
    assert m.compare_records(ref,candidate)["status"]=="unmatched"


@pytest.mark.parametrize("change",["reorder","within","between"])
def test_collector_equal_count_churn(monkeypatch,change):
    import sys
    from types import SimpleNamespace
    monkeypatch.setitem(sys.modules,"qualify_runtime",SimpleNamespace(CANDIDATE=Path("unused")))
    now=0
    windows=0
    def advance(seconds):
        nonlocal now
        now+=seconds
    def request(*argv):
        nonlocal windows
        advance(.002)
        if argv[3]!="--windows":
            return '[{"id":1}]'
        windows+=1
        ids=[83918271,83918272]
        if (change=="within" and windows==12) or (change=="between" and windows>40):
            ids[1]+=1
        return json.dumps([{"id":i} for i in (ids if windows%2 else reversed(ids))])
    monkeypatch.setattr(m,"time",SimpleNamespace(monotonic=lambda:now,sleep=advance))
    monkeypatch.setattr(m,"process_sample",lambda pid:{"t":now,"cpu_s":now/100,"rss_kib":20480})
    monkeypatch.setattr(m,"run",request)
    initial={}
    data=fixture_record()
    data["repeats"]=[{"idle":m.measure(1,15,0,.15),"query":m.measure(1,0,120,.15,initial_ids=initial)}
                     for _ in range(3)]
    assert "8391827" not in json.dumps(data)
    assert all(r["query"]["counts"]["windows"]=={"min":2,"max":2} for r in data["repeats"])
    assert [r["query"]["stable_ids"]["windows"] for r in data["repeats"]]==[
        change!="within",change!="between",change!="between"]
    assert m.stable_workload(data["repeats"])==(change=="reorder")
    data["proposed_standard_budgets"]=m.budget(data["repeats"])
    assert m.compare_records(data,data)["status"]==("pass" if change=="reorder" else "unmatched")


@pytest.mark.parametrize("bad",[None,1,False,{},{"windows":True},dict.fromkeys(m.QUERIES,1)])
def test_partial_identity_results_cannot_pass_as_legacy(bad):
    data=fixture_record()
    data["proposed_standard_budgets"]=m.budget(data["repeats"])
    assert not m.stable_workload(data["repeats"])
    data["repeats"][0]["query"]["stable_ids"]=bad
    assert m.compare_records(data,data)["status"]=="unmatched"


@pytest.mark.parametrize("mode",["idle","query"])
def test_elapsed_must_cover_declared_schedule(mode):
    ref=fixture_record()
    ref["proposed_standard_budgets"]=m.budget(ref["repeats"])
    candidate=deepcopy(ref)
    for repeat in candidate["repeats"]:
        repeat["query"]["stable_ids"]=dict.fromkeys(m.QUERIES,True)
    assert m.compare_records(ref,candidate)["within_run_id_checks"]=={"reference":False,"candidate":True}
    candidate["repeats"][-1][mode]["resources"]["elapsed_s"]=14.99 if mode=="idle" else 17.84
    assert m.compare_records(ref,candidate)["status"]=="unmatched"


@pytest.mark.parametrize("count", [1, 4, True, 2.0, 0, None, "2"])
def test_cpu_count_mismatch_or_invalid(count):
    reference = fixture_record()
    reference["proposed_standard_budgets"] = m.budget(reference["repeats"])
    candidate = deepcopy(reference)
    reference["logical_cpus"] = 2
    candidate["logical_cpus"] = count
    assert m.compare_records(reference, candidate)["status"] == "unmatched"


def test_cpu_evidence_preserves_historical_comparison_only():
    reference = fixture_record()
    reference["proposed_standard_budgets"] = m.budget(reference["repeats"])
    candidate = deepcopy(reference)
    assert m.compare_records(reference, candidate)["cpu_count_verified"] is False
    candidate["logical_cpus"] = 2
    assert m.compare_records(reference, candidate)["status"] == "unmatched"
    reference["logical_cpus"] = 2
    assert m.compare_records(reference, candidate)["cpu_count_verified"] is True
    assert m.compare_records(reference, candidate)["status"] == "pass"
    del candidate["logical_cpus"]
    assert m.compare_records(reference, candidate)["status"] == "unmatched"
