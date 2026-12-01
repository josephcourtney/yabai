from pathlib import Path
import subprocess
import sys

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import c0_native_cases as m


def test_inventory_and_order():
    cases = m.parse_cases("first\nsecond\nthird\nfourth")
    order = m.orders(cases, 5, 3)
    assert order == m.orders(cases, 5, 3)
    assert all(sorted(o) == sorted(cases) for o in order)
    assert len({tuple(o) for o in order}) > 1
    for invalid in ("", "first\nfirst", "first;echo"):
        with pytest.raises(ValueError):
            m.parse_cases(invalid)


def test_one_case_per_process(monkeypatch):
    calls = []
    def fake(argv, **kwargs):
        calls.append(argv)
        assert kwargs["timeout"] == 15
        return subprocess.CompletedProcess(argv, 0, "(0.1234ms) success test\n", "")
    monkeypatch.setattr(m.subprocess, "run", fake)
    result = m.execute(Path("/test"), "one")
    assert calls == [["/test", "--case", "one"]]
    assert result["status"] == "pass" and result["case_ms"] == .1234


def test_timeout_is_not_pass(monkeypatch):
    def fake(*args, **kwargs):
        raise subprocess.TimeoutExpired(args[0], 15)
    monkeypatch.setattr(m.subprocess, "run", fake)
    assert m.execute(Path("/test"), "one")["status"] == "error"
