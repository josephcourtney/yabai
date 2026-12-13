"""Byte-exact display and Space rows for every property mask at d01ddbc5."""
from pathlib import Path
import re
import subprocess
import sys

import pytest


# Independent expected tokens in wire order, one column per synthetic row.
DISPLAYS = (
    ("id", "-7", "73"),
    ("uuid", '"10000000-1111-2222-3333-444444444444"', '"20000000-1111-2222-3333-444444444444"'),
    ("index", "3", "4"),
    ("label", r'"雪\n\"Main\"\\\u0001"', '""'),
    ("frame",
     '{\n\t\t"x":-1440.2500,\n\t\t"y":-0.0000,\n\t\t"w":1440.0000,\n\t\t"h":900.5000\n\t}',
     '{\n\t\t"x":0.0000,\n\t\t"y":16.1250,\n\t\t"w":1920.0000,\n\t\t"h":1080.0000\n\t}'),
    ("spaces", "[5, 6]", "[7]"),
    ("has-focus", "true", "false"),
)
SPACES = (
    ("id", "4294967299", "8589934595", "12884901891"),
    ("uuid", '"A0000000-1111-2222-3333-444444444444"', '"B0000000-1111-2222-3333-444444444444"',
     '"C0000000-1111-2222-3333-444444444444"'),
    ("index", "5", "6", "7"),
    ("label", r'"Desk\tβ\\\"\u001f"', '""', '""'),
    ("type", '"bsp"', '"stack"', '"float"'),
    ("display", "3", "3", "4"),
    ("windows", "[44, -2147483648, 9, -1, 10]", "[87, 5]", "[]"),
    ("first-window", "9", "5", "0"),
    ("last-window", "-1", "5", "0"),
    ("has-focus", "true", "false", "false"),
    ("is-visible", "true", "false", "true"),
    ("is-native-fullscreen", "false", "false", "true"),
)


def golden(fields, column, mask):
    lines = [
        f'\t"{field[0]}":{field[column]}'
        for bit, field in enumerate(fields)
        if not mask or mask & (1 << bit)
    ]
    return ("{\n" + ",\n".join(lines) + "\n}").encode()


def adapted(source, symbols):
    before = "".join(f'#pragma push_macro("{s}")\n#undef {s}\n#define {s} golden_{s}\n' for s in symbols)
    after = "".join(f'#pragma pop_macro("{s}")\n' for s in reversed(symbols))
    return before + source + "\n" + after


@pytest.mark.skipif(sys.platform != "darwin", reason="requires macOS frameworks")
def test_topology_golden(tmp_path):
    src = Path(__file__).resolve().parents[1] / "src"
    (tmp_path / "manifest.m").write_text((src / "manifest.m").read_text())
    symbols = (
        "display_manager_display_id_arrangement", "space_manager_mission_control_index",
        "display_uuid", "CGDisplayBounds", "display_space_list", "space_display_id",
        "space_read_windows", "space_is_visible", "space_is_fullscreen",
    )
    name = "query_topology.c"
    guards = ("#define window_space_list(...) (abort(), (uint64_t *)0)\n"
              "#define query_ids_capture(...) (abort(), (struct query_ids *)0)\n"
              "#define space_manager_query_view(...) (abort(), (struct view *)0)\n")
    (tmp_path / name).write_text(guards + adapted((src / name).read_text(), symbols) +
                                "#undef window_space_list\n#undef query_ids_capture\n#undef space_manager_query_view\n")
    binary = tmp_path / "golden"
    subprocess.run([
        "clang", "-DTESTS", "-DPROFILE=1", "-I", tmp_path, "-I", src, "-O1",
        "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
        Path(__file__).parent / "native/c2_topology_golden.m", "-o", binary,
        "-Wl,-dead_strip", "-framework", "Carbon", "-framework", "Cocoa",
        "-framework", "CoreServices", "-framework", "CoreVideo",
    ], check=True, timeout=90)
    imports = subprocess.check_output(["nm", "-u", binary], text=True, timeout=15)
    forbidden = re.compile(r"^_+(?:SLS|SLPS|AX|CGEvent|CGWindow|CGDisplay|proc_name$|socket$|connect$|send$|recv$)")
    assert not [line for line in imports.splitlines() if line.strip() and forbidden.match(line.split()[-1])]
    rows = subprocess.check_output([binary], timeout=20).split(b"\0")
    assert len(rows) == 2 * 128 + 3 * 4096 + 1 and rows[-1] == b""
    emitted = iter(rows)
    for fields, columns in ((DISPLAYS, 2), (SPACES, 3)):
        for column in range(1, columns + 1):
            for mask in range(1 << len(fields)):
                assert next(emitted) == golden(fields, column, mask), (len(fields), column, hex(mask))
