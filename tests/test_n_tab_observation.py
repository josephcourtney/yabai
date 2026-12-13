"""Compile and exercise the native AX read adapter without contacting any app."""
from pathlib import Path
import subprocess
import sys

import pytest


@pytest.mark.skipif(sys.platform != "darwin", reason="requires macOS frameworks")
def test_tab_observation(tmp_path):
    root = Path(__file__).resolve().parents[1]
    binary = tmp_path / "observation"
    subprocess.run([
        "clang", "-Wall", "-Wextra", "-Werror", "-I", str(root / "src"),
        "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
        "-framework", "Foundation", "-framework", "ApplicationServices",
        str(root / "tests/native/n_tab_observation.m"), "-o", str(binary),
    ], check=True, timeout=45)
    subprocess.run([binary], check=True, timeout=15)
