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


def test_resume_retains_complete_block_and_archives_interrupted():
    protocol = {"samples_per_round": 2, "seed": 123}
    host = {"model":"test"}
    counts = {"displays":3,"spaces":5,"windows":7}
    config = {"manage":"on"}
    rows = [{"mode": mode, "domain": domain, "measurements":
             {"total_ms": 1.0, **({"count":counts[domain]} if mode!="version" else {})}}
            for mode, domain in m.schedule(m.VARIANTS["c0"][1], 2, 123)]
    block = {"round":1,"variant":"c0","status":"measured","counts":counts,
             "config":config,"rows":rows,"summary":m.summarize(rows)}
    partial = {"round":1,"variant":"c1","status":"incomplete","rows":[]}
    report = {"schema":1,"status":"incomplete","host":host,"protocol":protocol,
              "builds":{name:{"checkout":ref} for name,(ref,_) in m.VARIANTS.items()},
              "counts":counts,"config":config,"blocks":[block,partial]}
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
