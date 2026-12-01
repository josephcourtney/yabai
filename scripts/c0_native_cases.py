#!/usr/bin/env python3
"""Run each existing native fixture in a fresh process, in a reproducible order."""
from __future__ import annotations

import argparse
import hashlib
from pathlib import Path
import random
import re
import subprocess
import sys
import time

from measure_c0_baseline import ROOT, run, write_private


def parse_cases(text: str) -> list[str]:
    cases = text.splitlines()
    if not cases or len(cases) != len(set(cases)) or any(
            not re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]*", c) for c in cases):
        raise ValueError("invalid native fixture inventory")
    return cases


def orders(cases: list[str], seed: int, repeats: int) -> list[list[str]]:
    rng = random.Random(seed)
    result = []
    for _ in range(repeats):
        shuffled = list(cases)
        rng.shuffle(shuffled)
        result.append(shuffled)
    return result


def reported_ms(text: str) -> float:
    matches = re.findall(r"^\(([0-9]+\.[0-9]+)ms\) ", text, re.MULTILINE)
    if len(matches) != 1:
        raise ValueError("expected exactly one native fixture duration")
    return float(matches[0])


def execute(binary: Path, case: str) -> dict:
    start = time.monotonic()
    try:
        result = subprocess.run([str(binary), "--case", case], cwd=ROOT,
                                capture_output=True, text=True, timeout=15)
        row = {"case": case, "status": "pass" if result.returncode == 0 else "fail",
               "wall_ms": (time.monotonic()-start)*1000, "exit_code": result.returncode}
        if result.returncode == 0:
            row["case_ms"] = reported_ms(result.stdout)
        return row
    except (OSError, subprocess.SubprocessError, ValueError) as exc:
        return {"case": case, "status": "error", "error_type": type(exc).__name__}


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--output", required=True, type=Path)
    p.add_argument("--seed", type=int, default=20261201)
    p.add_argument("--repeats", type=int, default=3)
    a = p.parse_args()
    if not 1 <= a.repeats <= 10:
        p.error("repeats must be 1–10")
    if sys.platform != "darwin":
        p.error("native fixtures require macOS")
    binary = ROOT/"tests/bin/tests"
    try:
        if run("git", "status", "--porcelain", "--untracked-files=no"):
            raise RuntimeError("tracked files changed")
        digest = hashlib.sha256(binary.read_bytes()).hexdigest()
        head = run("git", "rev-parse", "HEAD")
        cases = parse_cases(run(str(binary), "--list"))
        data = {"schema": 1, "status": "incomplete", "checkout": head,
                "test_binary_sha256": digest, "seed": a.seed, "repeats": a.repeats,
                "case_count": len(cases), "runs": []}
        write_private(a.output, data)
        for order in orders(cases, a.seed, a.repeats):
            rows = []
            for case in order:
                row = execute(binary, case)
                rows.append(row)
                if row["status"] != "pass":
                    data["runs"].append(rows)
                    data["status"] = "fail"
                    write_private(a.output, data)
                    print(f"FAIL: {case}; reproduce with tests/bin/tests --case {case}", file=sys.stderr)
                    return 1
            data["runs"].append(rows)
            write_private(a.output, data)
        if (hashlib.sha256(binary.read_bytes()).hexdigest() != digest or
                run("git", "rev-parse", "HEAD") != head or
                run("git", "status", "--porcelain", "--untracked-files=no")):
            raise RuntimeError("test executable or checkout changed")
        data["status"] = "pass"
        write_private(a.output, data)
        print(f"PASS: {len(cases)} fixtures × {a.repeats} isolated runs: {a.output}")
        return 0
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError) as exc:
        print(f"FAIL: {type(exc).__name__}: native fixture run incomplete", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
