"""No running service, configuration or desktop is used."""
import subprocess
import sys
from pathlib import Path

import pytest


@pytest.mark.skipif(sys.platform != "darwin", reason="requires macOS frameworks")
def test_worker_timeout_and_snapshot(tmp_path):
    fixture = Path(__file__).parent / "native" / "ipc_lifetime.m"
    binary = tmp_path / "ipc"
    subprocess.run([
        "clang", "-DTESTS", "-DPROFILE=1", "-fsanitize=address,undefined",
        "-fno-sanitize-recover=all", str(fixture), "-o", str(binary),
        "-F/System/Library/PrivateFrameworks", "-framework", "Carbon",
        "-framework", "Cocoa", "-framework", "CoreServices", "-framework",
        "CoreVideo", "-framework", "SkyLight",
    ], check=True, timeout=90)
    subprocess.run([binary], check=True, timeout=15)
