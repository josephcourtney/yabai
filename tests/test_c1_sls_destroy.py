"""Synthetic late SLS destruction with an independently controlled query."""
from pathlib import Path
import subprocess
import sys

import pytest


@pytest.mark.skipif(sys.platform != "darwin", reason="requires CoreFoundation")
def test_late_destroy(tmp_path):
    loop = (Path(__file__).parents[1] / "src/event_loop.c").read_text()
    start = loop.index("static EVENT_HANDLER(SLS_WINDOW_DESTROYED)")
    (tmp_path / "destroy.inc").write_text(loop[start:loop.index("static void mission_control_finish(", start)])
    binary = tmp_path / "destroy"
    subprocess.run(["clang", "-I", tmp_path, "-fsanitize=address,undefined",
                    "-fno-sanitize-recover=all", Path(__file__).parent / "native/c1_sls_destroy.m",
                    "-o", binary, "-framework", "CoreFoundation"], check=True, timeout=45)
    subprocess.run([binary], check=True, timeout=5)
