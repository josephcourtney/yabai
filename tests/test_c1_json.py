"""Real C1 command parsing and JSON formatting with in-memory mutation adapters."""
import json
from pathlib import Path
import subprocess
import sys

import pytest


@pytest.mark.skipif(sys.platform != "darwin", reason="requires macOS frameworks")
def test_command_json(tmp_path):
    src = Path(__file__).resolve().parents[1] / "src"
    manifest = (src / "manifest.m").read_text()
    assert manifest.count('#include "message.c"') == 1
    (tmp_path / "manifest.m").write_text(manifest.replace('#include "message.c"', """
static struct window synthetic_window;
#define window_manager_focused_window(wm) (&synthetic_window)
#define window_manager_move_window_relative(wm,win,type,x,y) synthetic_float(1,type,x,y)
#define window_manager_resize_window_relative(wm,win,type,x,y,a) synthetic_float(2,type,x,y)
#define window_manager_adjust_window_ratio(wm,win,type,r) synthetic_float(3,type,r,0)
#define space_manager_active_space() 77
#define window_display_id(wid) 0
#define space_display_id(sid) 0
#define display_serialize(...) abort()
#define space_manager_mark_spaces_invalid(sm) (++updates)
#define space_manager_set_padding_for_space(sm,sid,type,t,b,l,r) synthetic_padding(sid,type,t,b,l,r)
#define space_manager_set_gap_for_space(sm,sid,type,gap) synthetic_gap(sid,type,gap)
#include "message.c"
#undef window_manager_focused_window
#undef window_manager_move_window_relative
#undef window_manager_resize_window_relative
#undef window_manager_adjust_window_ratio
#undef space_manager_active_space
#undef window_display_id
#undef space_display_id
#undef display_serialize
#undef space_manager_mark_spaces_invalid
#undef space_manager_set_padding_for_space
#undef space_manager_set_gap_for_space
"""))
    fixture = Path(__file__).parent / "native" / "c1_json.m"
    binary = tmp_path / "c1_json"
    subprocess.run([
        "clang", "-DTESTS", "-DPROFILE=1", "-I", str(tmp_path), "-I", str(src),
        "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
        str(fixture), "-o", str(binary), "-F/System/Library/PrivateFrameworks",
        "-framework", "Carbon", "-framework", "Cocoa", "-framework", "CoreServices",
        "-framework", "CoreVideo", "-framework", "SkyLight",
    ], check=True, timeout=90)
    result = subprocess.run([binary], check=True, stdout=subprocess.PIPE, timeout=25)
    display, space, window, rule, signal = json.loads(result.stdout.decode("utf-8"))
    text = "".join(map(chr, range(1, 32))) + '"\\/é雪😀'
    assert display == space == {"label": text}
    assert window == dict(role=text, subrole=text, scratchpad=text)
    for key in ("label", "app", "title", "role", "subrole", "scratchpad"):
        assert rule[key] == text
    for key in ("label", "app", "title", "action"):
        assert signal[key] == text
