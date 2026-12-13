"""Dispatch actual command and notification handlers against synthetic system effects."""
from pathlib import Path
import subprocess
import sys

import pytest


@pytest.mark.skipif(sys.platform != "darwin", reason="requires macOS frameworks")
def test_explicit_focus_precedence(tmp_path):
    src = Path(__file__).resolve().parents[1] / "src"
    native = Path(__file__).parent / "native"
    manifest = (src / "manifest.m").read_text()
    for module in ("event_loop", "message", "space_manager"):
        include = f'#include "{module}.c"'
        assert manifest.count(include) == 1
        manifest = manifest.replace(include, f'#include "c3_focus_{module}.h"')
    manifest = manifest.replace('#include "application.c"', """
#define ax_window_id(element) ((uint32_t)71)
#include "application.c"
#undef ax_window_id
""")
    (tmp_path / "manifest.m").write_text(manifest)
    binary = tmp_path / "focus"
    subprocess.run([
        "clang", "-DTESTS", "-DPROFILE=1", "-I", str(tmp_path), "-I", str(src),
        "-I", str(native), "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
        str(native / "c3_focus.m"), "-o", str(binary),
        "-F/System/Library/PrivateFrameworks", "-framework", "Carbon",
        "-framework", "Cocoa", "-framework", "CoreServices", "-framework",
        "CoreVideo", "-framework", "SkyLight",
    ], check=True, timeout=90)
    subprocess.run([binary], check=True, timeout=20)
