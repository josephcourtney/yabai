"""Compare owner captures and worker rendering with the existing list queries."""
import subprocess
import sys
from pathlib import Path

import pytest


@pytest.mark.skipif(sys.platform != "darwin", reason="requires macOS frameworks")
def test_query_ids(tmp_path):
    fixture = Path(__file__).parent / "native" / "query_ids.m"
    binary = tmp_path / "query_ids"
    subprocess.run([
        "clang", "-DTESTS", "-DPROFILE=1", "-fsanitize=address,undefined",
        "-fno-sanitize-recover=all", str(fixture), "-o", str(binary),
        "-F/System/Library/PrivateFrameworks", "-framework", "Carbon",
        "-framework", "Cocoa", "-framework", "CoreServices", "-framework",
        "CoreVideo", "-framework", "SkyLight",
    ], check=True, timeout=90)
    subprocess.run([binary], check=True, timeout=15)
