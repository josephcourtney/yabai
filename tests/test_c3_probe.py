"""Exercise the real Space membership timer scheduling with a virtual queue."""
from pathlib import Path
import subprocess
import sys

import pytest


@pytest.mark.skipif(sys.platform != "darwin", reason="requires dispatch blocks")
def test_probe_burst(tmp_path):
    source = (Path(__file__).parents[1] / "src/event_loop.c").read_text()
    start = source.index("// A WindowServer order notification")
    (tmp_path / "probe.inc").write_text(
        source[start:source.index("static bool space_membership_probe_mismatch(", start)]
        + source[source.index("static void space_membership_probe_schedule(", start):
                 source.index("static EVENT_HANDLER(SLS_WINDOW_ORDERED)", start)])
    binary = tmp_path / "probe"
    subprocess.run(["clang", "-I", tmp_path, "-fsanitize=address,undefined",
                    "-fno-sanitize-recover=all", Path(__file__).parent / "native/c3_probe.m",
                    "-o", binary], check=True, timeout=45)
    subprocess.run([binary], check=True, timeout=10)
