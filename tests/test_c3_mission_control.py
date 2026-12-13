"""Exercise the owner handlers without a Dock, AX observer or user desktop."""
from pathlib import Path
import subprocess
import sys

import pytest


@pytest.mark.skipif(sys.platform != "darwin", reason="requires macOS frameworks")
def test_mission_control_lifecycle(tmp_path):
    src = Path(__file__).resolve().parents[1] / "src"
    native = Path(__file__).parent / "native"
    manifest = (src / "manifest.m").read_text()
    owner = '#include "event_loop.c"'
    assert manifest.count(owner) == 1
    assert manifest.count('#include "message.c"') == 1
    # Interpose only external observations and effects in the owner handlers.
    (tmp_path / "manifest.m").write_text(
        manifest.replace(owner, '#include "c3_mission_control_adapters.h"').replace(
            '#include "message.c"', '#define CGWindowListCopyWindowInfo(options,wid) test_windows()\n'
            '#include "message.c"\n#undef CGWindowListCopyWindowInfo')
    )
    binary = tmp_path / "mission-control"
    subprocess.run([
        "clang", "-DTESTS", "-DPROFILE=1", "-I", str(tmp_path), "-I", str(src),
        "-I", str(native), "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
        str(native / "c3_mission_control.m"), "-o", str(binary),
        "-F/System/Library/PrivateFrameworks", "-framework", "Carbon",
        "-framework", "Cocoa", "-framework", "CoreServices", "-framework",
        "CoreVideo", "-framework", "SkyLight",
    ], check=True, timeout=90)
    subprocess.run([binary], check=True, timeout=20)
