"""Drive synthetic mouse input and real tap worker teardown without a desktop."""
import subprocess
import sys
from pathlib import Path

import pytest


@pytest.mark.skipif(sys.platform != "darwin", reason="requires macOS CoreFoundation")
def test_tap_lifecycle_and_revocation(tmp_path):
    fixture = Path(__file__).parent / "native" / "mouse_tap.m"
    binary = tmp_path / "tap"
    subprocess.run([
        "clang", "-DTESTS", "-DPROFILE=1", str(fixture), "-o", str(binary),
        "-F/System/Library/PrivateFrameworks", "-framework", "Carbon",
        "-framework", "Cocoa", "-framework", "CoreServices", "-framework",
        "CoreVideo", "-framework", "SkyLight",
    ], check=True, timeout=90)
    subprocess.run([binary], check=True, timeout=30)
    for mode, expected in [("absent", b""), ("timeout", b"disabled")]:
        result = subprocess.run([binary, mode], stdout=subprocess.PIPE, check=True, timeout=10)
        assert result.stdout == expected
