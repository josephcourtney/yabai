"""Exact valid window row bytes from the pre-capture ABI at abc5af27."""
from pathlib import Path
import re
import subprocess
import sys

import pytest


# Literal JSON tokens, in wire order. Keep these independent of window.h,
# numeric formatting helpers, the serialization code and Python JSON defaults.
FIELDS = (
    ("id", "-8", "-2147483648"),
    ("pid", "101", "202"),
    ("app", r'"A \"雪\""', r'"Helper \\ 雪"'),
    ("title", r'"T\nα\u0001"', r'"Aux \t\"β\""'),
    ("scratchpad", r'"pad\r1"', '""'),
    ("frame",
     '{\n\t\t"x":-12.8750,\n\t\t"y":0.2500,\n\t\t"w":1234.5000,\n\t\t"h":600.0000\n\t}',
     '{\n\t\t"x":-0.0000,\n\t\t"y":21.2500,\n\t\t"w":0.0000,\n\t\t"h":768.8750\n\t}'),
    ("role", r'"AX\"Window"', '""'),
    ("subrole", r'"AX\\Main"', '""'),
    ("root-window", "true", "false"),
    ("display", "1", "2"),
    ("space", "5", "9"),
    ("level", "-2", "0"),
    ("sub-level", "3", "-27"),
    ("layer", '"below"', '"normal"'),
    ("sub-layer", '"above"', '"unknown"'),
    ("opacity", "0.7812", "0.1250"),
    ("split-type", '"vertical"', '"none"'),
    ("split-child", '"second_child"', '"none"'),
    ("stack-index", "2", "0"),
    ("can-move", "true", "false"),
    ("can-resize", "true", "false"),
    ("has-focus", "true", "false"),
    ("has-shadow", "true", "false"),
    ("has-parent-zoom", "true", "false"),
    ("has-fullscreen-zoom", "false", "false"),
    ("has-ax-reference", "true", "false"),
    ("is-native-fullscreen", "false", "true"),
    ("is-visible", "true", "false"),
    ("is-minimized", "false", "false"),
    ("is-hidden", "false", "false"),
    ("is-floating", "false", "false"),
    ("is-sticky", "false", "true"),
    ("is-grabbed", "true", "false"),
)


def golden(column, names=None, changes=None):
    rows = []
    for field in FIELDS:
        key = field[0]
        if names is None or key in names:
            token = (changes or {}).get(key, field[column])
            rows.append(f'\t"{key}":{token}')
    return ("{\n" + ",\n".join(rows) + "\n}").encode()


def adapted_window(source):
    start = source.index("static bool window_query_frame_valid(")
    end = source.index("char *window_title_ts(", start)
    for function in ("void window_serialize(", "void window_nonax_serialize("):
        assert source[start:end].count(function) == 1
    symbols = (
        "SLSGetWindowOwner", "SLSConnectionGetPID", "proc_name", "SLSGetWindowBounds",
        "SLSCopyWindowProperty", "SLSWindowIsOrderedIn", "window_read_properties",
        "window_space", "space_display_id", "display_manager_display_id_arrangement",
        "space_manager_mission_control_index", "space_is_fullscreen", "space_is_visible",
        "window_sub_level", "window_opacity", "window_shadow", "window_is_sticky",
    )
    before = "".join(f'#pragma push_macro("{s}")\n#undef {s}\n#define {s} golden_{s}\n' for s in symbols)
    after = "".join(f'#pragma pop_macro("{s}")\n' for s in reversed(symbols))
    return source[:start] + before + source[start:end] + after + source[end:]


@pytest.mark.skipif(sys.platform != "darwin", reason="requires macOS frameworks")
def test_window_golden(tmp_path):
    src = Path(__file__).resolve().parents[1] / "src"
    (tmp_path / "manifest.m").write_text((src / "manifest.m").read_text())
    (tmp_path / "window.c").write_text(adapted_window((src / "window.c").read_text()))
    binary = tmp_path / "golden"
    subprocess.run([
        "clang", "-DTESTS", "-DPROFILE=1", "-I", tmp_path, "-I", src, "-O1",
        "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
        Path(__file__).parent / "native/c2_window_golden.m", "-o", binary,
        "-Wl,-dead_strip", "-framework", "Carbon", "-framework", "Cocoa",
        "-framework", "CoreServices", "-framework", "CoreVideo",
    ], check=True, timeout=90)
    imports = subprocess.check_output(["nm", "-u", binary], text=True, timeout=15)
    forbidden = re.compile(r"^_+(?:SLS|SLPS|AX|CGEvent|CGWindow|CGDisplay|proc_name$|socket$|connect$|send$|recv$)")
    assert not [line for line in imports.splitlines() if line.strip() and forbidden.match(line.split()[-1])]
    rows = subprocess.check_output([binary], timeout=15).split(b"\0")
    assert len(FIELDS) == 33
    for col in (1, 2):
        assert rows.pop(0) == golden(col)  # default
        assert rows.pop(0) == golden(col)  # all explicitly requested
        for key, _, _ in FIELDS:
            assert rows.pop(0) == golden(col, (key,)), (col, key)
        assert rows.pop(0) == golden(col, ("id", "frame", "is-grabbed"))
        assert rows.pop(0) == golden(col, ("title", "layer", "is-visible"))
    assert rows.pop(0) == golden(1, changes={
        "can-move": "false", "can-resize": "false", "has-focus": "false",
        "has-parent-zoom": "false", "has-fullscreen-zoom": "true",
        "is-native-fullscreen": "true", "is-visible": "false", "is-minimized": "true",
        "is-hidden": "true", "is-floating": "true", "is-sticky": "true", "is-grabbed": "false",
    })
    assert rows == [b""]
