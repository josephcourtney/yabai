"""Replay the AX collector, F1 owner and placement with fake desktop operations."""
from pathlib import Path
import subprocess
import sys

import pytest


@pytest.mark.skipif(sys.platform != "darwin", reason="requires macOS frameworks")
def test_f1_recovery_evidence(tmp_path):
    src = Path(__file__).resolve().parents[1] / "src"
    loop = (src / "event_loop.c").read_text()
    start = loop.index("static struct view *admission_insert(")
    placement = loop[start:loop.index("static void application_admit(", start)]
    manager = (src / "window_manager.c").read_text()
    start = manager.index("void window_manager_make_window_sticky(")
    sticky = manager[start:manager.index("void window_manager_toggle_window_shadow(", start)]
    start = loop.index("static bool float_recovery_candidate(")
    scope = loop[start:loop.index("static void float_recovery_pump(", start)]
    start = loop.index("static EVENT_HANDLER(FLOAT_RECOVERY_RESULT)")
    result = loop[start:loop.index("static EVENT_HANDLER(DIAGNOSTIC_TICK)", start)]
    (tmp_path / "f1.inc").write_text(sticky + placement + scope + result)
    binary = tmp_path / "f1"
    fixture = Path(__file__).parent / "native/f1_evidence.m"
    subprocess.run([
        "clang", "-DTESTS", "-DPROFILE=1", "-I", tmp_path, "-I", src,
        "-fsanitize=address,undefined", "-fno-sanitize-recover=all", fixture,
        "-o", binary, "-F/System/Library/PrivateFrameworks", "-framework", "Carbon",
        "-framework", "Cocoa", "-framework", "CoreServices", "-framework",
        "CoreVideo", "-framework", "SkyLight",
    ], check=True, timeout=90)
    subprocess.run([binary], check=True, timeout=15)
