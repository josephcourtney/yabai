"""Dispatch the production cross-display swap against synthetic system effects."""
from pathlib import Path
import subprocess
import sys

import pytest


@pytest.mark.skipif(sys.platform != "darwin", reason="requires macOS frameworks")
def test_cross_display_swap(tmp_path):
    src = Path(__file__).resolve().parents[1] / "src"
    native = Path(__file__).parent / "native"
    manifest = (src / "manifest.m").read_text()
    source = (src / "space_manager.c").read_text()
    assert source.count('#include "space_swap.c"') == 1
    (tmp_path / "space_manager.c").write_text(
        source.replace('#include "space_swap.c"', '#include "space_swap_adapters.h"'))
    (tmp_path / "manifest.m").write_text(manifest)
    binary = tmp_path / "focus"
    subprocess.run([
        "clang", "-DTESTS", "-DPROFILE=1", "-I", str(tmp_path), "-I", str(src),
        "-I", str(native), "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
        str(native / "space_swap.m"), "-o", str(binary),
        "-F/System/Library/PrivateFrameworks", "-framework", "Carbon",
        "-framework", "Cocoa", "-framework", "CoreServices", "-framework",
        "CoreVideo", "-framework", "SkyLight",
    ], check=True, timeout=90)
    subprocess.run([binary], check=True, timeout=20)
