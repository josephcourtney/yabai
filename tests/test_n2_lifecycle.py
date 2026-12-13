"""Value-only tab lifecycle controls. No AX worker or window server."""
from pathlib import Path
import subprocess
import sys

import pytest


@pytest.mark.parametrize("observation", [False, pytest.param(True, marks=pytest.mark.skipif(
    sys.platform != "darwin", reason="macOS observation header"))], ids=["policy", "observation"])
def test_lifecycle(tmp_path, observation):
    root = Path(__file__).resolve().parents[1]
    binary = tmp_path / "lifecycle"
    flags = ["-DN2_OBSERVATION", "-fsanitize=address,undefined",
             "-fno-sanitize-recover=all"] if observation else ["-pedantic"]
    subprocess.run([
        "cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-I", str(root / "src"),
        *flags, str(root / "tests/portable/n2_lifecycle.c"), "-o", str(binary),
    ], check=True, timeout=45)
    subprocess.run([binary], check=True, timeout=15)
