import importlib.util
from pathlib import Path
import struct
import sys

import pytest

SCRIPTS = Path(__file__).resolve().parents[1] / "scripts"
sys.path.insert(0, str(SCRIPTS))
SPEC = importlib.util.spec_from_file_location("c2_attribution", SCRIPTS / "measure_c2_attribution.py")
m = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(m)
sys.path.remove(str(SCRIPTS))


def frame(body, stamps=None):
    raw = struct.pack("=II", m.FRAME_MAGIC, len(body)) + body
    if stamps is not None:
        raw += struct.pack("=7Q", m.TIMING_MAGIC, *stamps)
    return raw


def test_timing_wire_and_phases():
    body = b'[{"id":1}]'
    count, phases = m.decode_reply(frame(body, [1000000*i for i in range(1,7)]), "timed")
    assert count == 1
    assert phases == {name: 1.0 for name in m.PHASES}
    assert m.decode_reply(body, "legacy") == (1, {})
    assert m.decode_reply(frame(body), "framed") == (1, {})


@pytest.mark.parametrize("stamps", [[0,1,2,3,4,5], [1,3,2,4,5,6]])
def test_invalid_timestamps(stamps):
    with pytest.raises(ValueError):
        m.decode_reply(frame(b"[]", stamps), "timed")


@pytest.mark.parametrize("raw", [b"", b"invalid", frame(b"[]")[:-1], frame(b"[]")+b"x"])
def test_bad_frame(raw):
    with pytest.raises(ValueError):
        m.decode_reply(raw, "framed")


def test_bad_query_domain():
    with pytest.raises(ValueError):
        m.query_body("window --close", "timed")
    assert m.query_body("windows", "timed") == m.TIMING + b"query\0--windows\0id\0\0"


def test_balanced_reproducible_order():
    from collections import Counter
    order = m.schedule(("cli","legacy"), 100, 123)
    assert order == m.schedule(("cli","legacy"), 100, 123)
    assert len(order) == 700
    assert set(Counter(order).values()) == {100}
    assert m.order_for(0) == list(reversed(m.order_for(1)))


def test_summary_and_count_match():
    rows = [{"mode":"cli","domain":"windows","measurements":{"total_ms":i,"count":7}} for i in range(1,201)]
    assert m.summarize(rows)["cli/windows"]["total_ms"]["p99"] == 198
    with pytest.raises(RuntimeError):
        m.check_counts({"windows":8}, {"windows":7})


def attribution_row(mode,domain,workload):
    values={"total_ms":1.0}
    if mode!="version":
        values.update(workload[domain])
    if mode not in ("version","cli"):
        values.update(connect_ms=.1,client_send_ms=.1,first_byte_ms=.8,receive_tail_ms=.2)
    if mode=="timed":
        values.update({phase:.1 for phase in m.PHASES})
    return {"mode":mode,"domain":domain,"measurements":values}


def prefix():
    protocol = {"samples_per_round": 2, "seed": 123}
    host = {"model":"test"}
    counts = {"displays":3,"spaces":5,"windows":7}
    workload={d:{"count":n,"ids_sha256":str(n)*64} for d,n in counts.items()}
    config = {**{k:"on" for k in m.CONFIG_FLAGS},"window_reconciliation_interval":750}
    rows = [attribution_row(mode, domain, workload)
            for mode, domain in m.schedule(m.VARIANTS["c0"][1], 2, 123)]
    block = {"round":1,"variant":"c0","status":"measured","counts":counts,
             "workload":workload,"end_workload":workload,"daemon_exit":-2,
             "config":config,"rows":rows,"summary":m.summarize(rows),"sa_status":{"exit":1,"message":"unavailable"}}
    partial = {"round":1,"variant":"c1","status":"incomplete","rows":[]}
    return {"schema":2,"status":"incomplete","host":host,"protocol":protocol,
            "builds":{name:{"checkout":ref,"binary_sha256":"c"*64} for name,(ref,_) in m.VARIANTS.items()},
            "counts":counts,"workload":workload,"config":config,"blocks":[block,partial]}


def test_resume_retains_complete_block_and_archives_interrupted():
    report=prefix()
    protocol,host=report["protocol"],report["host"]
    block,partial=report["blocks"]
    rows=block["rows"]
    assert m.completed_prefix(report, protocol, host) == ([block],[partial])
    with pytest.raises(ValueError):
        m.completed_prefix(report, protocol, {"model":"different"})
    block["rows"] = rows[:-1]
    with pytest.raises(ValueError):
        m.completed_prefix(report, protocol, host)


def test_readiness_timeout_records_probe_phase(monkeypatch):
    from types import SimpleNamespace
    import errno
    clock = [0.0]
    monkeypatch.setattr(m.time, "monotonic", lambda: clock[0])
    monkeypatch.setattr(m.time, "sleep", lambda seconds: clock.__setitem__(0, clock[0]+seconds))
    monkeypatch.setattr(m, "check_identity", lambda *args: None)
    def fail(*args, **kwargs):
        raise ConnectionRefusedError(errno.ECONNREFUSED, "private path")
    monkeypatch.setattr(m, "socket_query", fail)
    evidence = {}
    with pytest.raises(RuntimeError, match="socket_query"):
        m.wait_ready(SimpleNamespace(poll=lambda: None), Path("/tmp/test"), evidence=evidence)
    assert evidence["outcome"] == "timeout"
    assert evidence["last_probe_phase"] == "socket_query"
    assert evidence["last_probe_error"] == {"type":"ConnectionRefusedError","errno":errno.ECONNREFUSED}
    assert evidence["child_returncode"] is None
    assert evidence["elapsed_ms"] == 15000
    assert "private path" not in repr(evidence)


def test_readiness_records_early_exit(monkeypatch):
    from types import SimpleNamespace
    evidence = {}
    with pytest.raises(RuntimeError, match="exited during startup"):
        m.wait_ready(SimpleNamespace(poll=lambda: 1,returncode=1), Path("/tmp/test"), evidence=evidence)
    assert evidence["outcome"] == "exited"
    assert evidence["attempts"] == 0
    assert evidence["child_returncode"] == 1

def test_identity_digest_matches_order_but_detects_same_count_substitution():
    a=m.reply_metrics('[{"id":1},{"id":2}]',True)
    assert a==m.reply_metrics('[{"id":2},{"id":1}]',True)
    b=m.reply_metrics('[{"id":2},{"id":3}]',True)
    assert a["count"]==b["count"] and a["ids_sha256"]!=b["ids_sha256"]
    assert m.reply_metrics('[{"id":1}]',False)=={"count":1}
    assert m.decode_reply(frame(b'[{"id":1},{"id":2}]'),"framed",identify=True)==(2,{"ids_sha256":a["ids_sha256"]})


@pytest.mark.parametrize("case",["missing_metric","missing_total","extra_metric","boolean","identity",
                                 "end_changed","forced_exit","schema1","wrong_hash","timing","missing_sa","missing_config"])
def test_recomputed_summary_cannot_mask_broken_measurements(case):
    report=prefix()
    block=report["blocks"][0]
    values=next(r["measurements"] for r in block["rows"] if r["mode"]=="legacy")
    if case=="missing_metric":
        values.pop("connect_ms")
    if case=="missing_total":
        values.pop("total_ms")
    if case=="extra_metric":
        values["owner_ms"]=1
    if case=="boolean":
        values["total_ms"]=True
    if case=="identity":
        values["ids_sha256"]="d"*64
    if case=="end_changed":
        block["end_workload"]={}
    if case=="forced_exit":
        block["daemon_exit"]=-9
    if case=="schema1":
        report["schema"]=1
    if case=="wrong_hash":
        report["builds"]["c1"]["binary_sha256"]="not-a-digest"
    if case=="timing":
        values["receive_tail_ms"]=.4
    if case=="missing_sa":
        block.pop("sa_status")
    if case=="missing_config":
        report["config"].pop("manage")
    if case!="boolean":
        block["summary"]=m.summarize(block["rows"])
    with pytest.raises(ValueError):
        m.completed_prefix(report,report["protocol"],report["host"])


def test_timed_phases_are_complete_and_within_total():
    workload=prefix()["workload"]
    row=attribution_row("timed","windows",workload)
    m.check_row(row, workload)
    row["measurements"]["owner_ms"]=2
    with pytest.raises(ValueError):
        m.check_row(row, workload)
    row["measurements"].pop("owner_ms")
    with pytest.raises(ValueError):
        m.check_row(row,workload)


@pytest.mark.parametrize("payload",['{"a":1,"a":2}','{"a":NaN}','{"a":1e400}'])
def test_refuses_ambiguous_resume_json(tmp_path,payload):
    path=tmp_path/"archive"
    path.write_text(payload)
    path.chmod(0o600)
    with pytest.raises(ValueError):
        m.read_resume(path)


def test_private_resume_digest_matches_parsed_bytes(tmp_path,monkeypatch):
    path=tmp_path/"archive"
    path.write_text('{"a":1}')
    path.chmod(0o600)
    assert m.read_resume(path)==({"a":1},m.digest(path))
    link=tmp_path/"link"
    link.symlink_to(path)
    with pytest.raises(OSError):
        m.read_resume(link)
    path.chmod(0o644)
    with pytest.raises(ValueError):
        m.read_resume(path)
    path.chmod(0o600)
    monkeypatch.setattr(m,"MAX_REPORT_BYTES",1)
    with pytest.raises(ValueError):
        m.read_resume(path)


@pytest.mark.parametrize("case",["matched","drift","final_drift","force_kill","cleanup_failed"])
def test_synthetic_measurement_block_retains_mismatches_and_requires_shutdown(monkeypatch,tmp_path,case):
    from types import SimpleNamespace
    import json
    report=prefix()
    report.update(blocks=[],counts=None,workload=None,config=None)
    workload=prefix()["workload"]
    child=SimpleNamespace(returncode=None)
    samples=[]
    observations=[]
    output=tmp_path/"report.json"

    def query(mode,domain,identify):
        values=attribution_row(mode,domain,workload)["measurements"]
        if identify:
            samples.append(domain)
            if case=="drift" and len(samples)==2:
                values["ids_sha256"]="a"*64
        return values

    def snapshot():
        observations.append(len(samples))
        if len(observations)==2 and case=="final_drift":
            return {**workload,"windows":{"count":7,"ids_sha256":"e"*64}}
        return workload

    def stop(owned):
        assert owned is child
        if case=="cleanup_failed":
            raise RuntimeError("synthetic cleanup failed")
        owned.returncode=-9 if case=="force_kill" else -2

    monkeypatch.setattr(m,"inspect_idle",lambda:None)
    monkeypatch.setattr(m,"verify",lambda *a:"c"*64)
    monkeypatch.setattr(m,"check_identity",lambda *a:None)
    monkeypatch.setattr(m,"wait_ready",lambda *a:None)
    monkeypatch.setattr(m,"workload_snapshot",snapshot)
    monkeypatch.setattr(m,"stop_child",stop)
    monkeypatch.setattr(m,"config_snapshot",lambda *a:prefix()["config"])
    monkeypatch.setattr(m.time,"sleep",lambda t:None)
    monkeypatch.setattr(m.subprocess,"Popen",lambda *a,**k:child)
    monkeypatch.setattr(m.subprocess,"run",lambda *a,**k:SimpleNamespace(returncode=1,stdout="unavailable"))
    monkeypatch.setattr(m,"socket_query",lambda domain,mode,identify=False:query(mode,domain,identify))
    monkeypatch.setattr(m,"cli_query",lambda binary,domain=None,identify=False:
                        query("cli",domain,identify) if domain else {"total_ms":1.0})
    args=SimpleNamespace(samples=2,seed=123,gap=.03)
    if case=="matched":
        m.run_block("c0",tmp_path,0,args,report,output)
    else:
        with pytest.raises((ValueError,RuntimeError)):
            m.run_block("c0",tmp_path,0,args,report,output)
    saved=json.loads(output.read_text())
    block,=saved["blocks"]
    complete,interrupted=m.completed_prefix(saved,report["protocol"],report["host"])
    if case=="matched":
        assert len(block["rows"])==14 and observations==[0,12]
        assert complete==[block] and not interrupted
    else:
        assert interrupted==[block] and not complete
        assert block["status"]=="incomplete" and "summary" not in block
        if case=="drift":
            assert block["rows"][-1]["measurements"]["ids_sha256"]=="a"*64
        if case=="final_drift":
            assert block["end_workload"]!=block["workload"]
