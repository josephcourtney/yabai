"""Simulate AX and unregistered rows through the production formatter."""
import json
from pathlib import Path
import subprocess
import sys

import pytest


@pytest.mark.skipif(sys.platform != "darwin", reason="requires macOS frameworks")
def test_query_observations(tmp_path):
    src = Path(__file__).resolve().parents[1] / "src"
    manifest = (src / "manifest.m").read_text()
    for unit, macro, value in (
        ("message.c", "space_manager_active_space", "fixture_active_space"),
        ("window_manager.c", "space_window_list_for_connection", "fixture_list"),
        ("window.c", "proc_name", "fixture_name"),
    ):
        line = f'#include "{unit}"'
        assert manifest.count(line) == 1
        manifest = manifest.replace(line, f"#define {macro} {value}\n{line}\n#undef {macro}")
    manifest = manifest.replace('#include "window.c"',
        '#define workspace_is_macos_ventura() true\n#include "window.c"\n#undef workspace_is_macos_ventura')
    (tmp_path / "manifest.m").write_text(manifest)
    fixture = Path(__file__).parent / "native" / "c1_query_observation.m"
    binary = tmp_path / "query_observation"
    subprocess.run([
        "clang", "-DTESTS", "-DPROFILE=1", "-I", str(tmp_path), "-I", str(src),
        "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
        str(fixture), "-o", str(binary), "-F/System/Library/PrivateFrameworks",
        "-framework", "Carbon", "-framework", "Cocoa", "-framework", "CoreServices",
        "-framework", "CoreVideo", "-framework", "SkyLight",
    ], check=True, timeout=90)
    result = subprocess.run([binary], check=True, stdout=subprocess.PIPE, timeout=15)
    assert json.loads(result.stdout) == [
        {"id": 41, "pid": 311, "app": "Tracked", "opacity": 0.75, "root-window": False, "level": -2,
         "frame": {"x": -100.5, "y": 0, "w": 320, "h": 0}},
        {"id": 42, "pid": 312, "app": 'Other "雪"', "opacity": 0, "root-window": True, "level": 0,
         "frame": {"x": 0, "y": 0, "w": 0, "h": 0}},
    ]
    assert b'"x":-100.5000' in result.stdout and b'"h":0.0000' in result.stdout
