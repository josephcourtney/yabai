"""No desktop calls. Only symbol lookup and an injected synthetic provider."""
import json
from pathlib import Path
import subprocess
import sys

import pytest

ROOT = Path(__file__).resolve().parents[1]
pytestmark = pytest.mark.skipif(sys.platform != "darwin", reason="macOS Cocoa ABI probe")


def compile_probe(source, binary):
    subprocess.run(["clang", "-Wall", "-Wextra", "-Werror", "-fobjc-arc",
                    ROOT / source, "-framework", "Cocoa", "-o", binary],
                   check=True, timeout=90)
    return binary


def test_capabilities_are_not_abi_evidence(tmp_path):
    probe = compile_probe("scripts/constraint_probe.m", tmp_path / "probe")
    result = subprocess.run([probe, "--capabilities"], capture_output=True, check=True, timeout=10)
    data = json.loads(result.stdout)
    assert data["abi"] == ("unverified" if data["dependencies_present"] else "unsupported")
    assert data["observations"] == [] and data["os_build"]
    assert isinstance(data["symbol_present"], bool)
    for args in [[], ["--verify-fixture", "wrong-build"], ["--verify-deferred-fixture","wrong-build"],
                 ["--verify-visible-fixture","wrong-build"], ["--verify-visible-fixture"],
                 ["--verify-deferred-fixture"], ["--wid", "42"]]:
        assert subprocess.run([probe, *args], timeout=10).returncode == 2


@pytest.fixture(scope="module")
def cases(tmp_path_factory):
    probe = compile_probe("tests/native/constraint_probe.m",
                          tmp_path_factory.mktemp("constraints") / "synthetic")
    result = subprocess.run([probe], capture_output=True, check=True, timeout=10)
    return json.loads(result.stdout, parse_constant=lambda s: pytest.fail(f"invalid number {s}"))


def test_exact_identity_and_iterator_required(cases):
    failures = {"missing": "unsupported", "query": "query_failed", "iterator": "iterator_failed",
                "duplicate": "ambiguous_count", "advance": "advance_failed",
                "wrong_id": "identity_mismatch"}
    for name, state in failures.items():
        row = cases[name]["row"]
        assert cases[name]["calls"] == 0
        assert row["state"] == state and not row["matches_control"]
        assert row["width"] is None and row["height"] is None


def test_output_integrity_and_exact_controls(cases):
    for name in ["guard", "shifted", "partial"]:
        row = cases[name]["row"]
        assert cases[name]["calls"] == 1
        assert row["state"] == ("guard_changed" if name == "guard" else "unexpected_writes")
        assert row["width"] is None and not row["matches_control"]
    row = cases["positive"]["row"]
    assert cases["positive"]["calls"] == 1 and row["matches_control"]
    assert row["revision"] == 77 and row["ended_ns"] >= row["started_ns"] > 0
    assert row["width"]["minimum"] == {"state": "finite", "raw": 201}
    assert row["height"]["maximum"] == {"state": "finite", "raw": 541}
    assert row["width"]["observed_comparison"] == "within_reported_bounds"
    assert row["observed_size"] == [521, 337]
    assert cases["swapped"]["row"]["width"]["observed_comparison"] == "conflict"
    assert not cases["swapped"]["row"]["matches_control"]


def test_unpublished_invalid_and_unlimited_are_distinct(cases):
    zero = cases["zero"]["row"]
    fixed = cases["fixed"]["row"]
    assert zero["width"]["minimum"]["state"] == "unpublished"
    assert zero["width"]["observed_comparison"] == "unknown"
    assert zero["fixed_size"] is None and not zero["matches_control"]
    assert fixed["fixed_size"] == [521, 337] and fixed["matches_control"]
    assert fixed["height"]["maximum"]["state"] == "unpublished"
    invalid = cases["invalid"]["row"]
    for axis in ["width", "height"]:
        assert invalid[axis]["observed_comparison"] == "invalid"
        sentinel = cases["sentinels"]["row"][axis]
        assert sentinel["maximum"]["state"] == "unlimited_candidate"
        assert sentinel["observed_comparison"] == "unknown"
    assert invalid["width"]["minimum"]["raw"] is None
    mixed = cases["mixed"]["row"]
    assert mixed["width"]["maximum"]["state"] == "unknown"
    assert mixed["height"]["observed_comparison"] == "outside_reported_bounds"
