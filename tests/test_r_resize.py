"""Drive actual owner resize handlers with an in-memory clock and frame store."""
from pathlib import Path
import re
import subprocess
import sys

import pytest


@pytest.mark.skipif(sys.platform != "darwin", reason="requires macOS frameworks")
def test_resize_gestures(tmp_path):
    src = Path(__file__).resolve().parents[1] / "src"
    adapters = {
        "space.c": {"space_display_id": "return 1;", "space_is_visible": "return visible;", "space_is_user": "return true;"},
        "display_manager.c": {"display_manager_active_display_list": "*count = 1; return &display;"},
        "display.c": {
            "display_bounds_constrained": "return CGRectMake(0,0,1020,820);",
            "display_space_list": "*count = 1; return &source_sid;",
        },
        "window.c": {
            "window_ax_frame": "++reads; return unreadable ? CGRectZero : actual[window->id];",
            "window_space": "return locations[wid];",
            "window_read_spaces": """
                if (first) *first = locations[wid];
                if (all) *all = &locations[wid];
                return 1;
            """,
            "window_is_fullscreen": "return false;",
        },
        "window_manager.c": {
            "window_manager_find_window_at_point": "return window_manager_find_window(wm, grabbed);",
            "window_manager_move_window": """
                actual[window->id].origin = CGPointMake(x,y);
                ++writes;
            """,
            "window_manager_resize_window": """
                actual[window->id].size = CGSizeMake(width,height);
                ++writes;
            """,
            "window_manager_set_window_frame": """
                ++writes;
                if (!reject_position) actual[window->id].origin = CGPointMake(x,y);
                actual[window->id].size = CGSizeMake(width,height);
            """,
            "window_manager_animate_window_list": "++animations;",
            "window_manager_should_manage_window": "return true;",
            "window_manager_purify_window": "return;",
            "window_manager_adjust_layer": "return;",
        },
        "bsp_resize_preview.c": {
            "bsp_preview_create_overlay": "return overlay_available;",
            "bsp_preview_render": "++renders;",
        },
    }
    manifest = (src / "manifest.m").read_text()
    for name, replacements in adapters.items():
        assert manifest.count(f'#include "{name}"') == 1
        content = (src / name).read_text()
        for function, body in replacements.items():
            pattern = rf"(^[\w *]+\b{function}\([^\n]*\)\n\{{).*?^\}}"
            content, count = re.subn(pattern, rf"\1 {body} }}", content, flags=re.M | re.S)
            assert count == 1, function
        if name == "bsp_resize_preview.c":
            content = content.replace("usleep(50000);", "++waits;")
        (tmp_path / name).write_text(content)
    owner = '#include "event_loop.c"'
    manager = '#include "window_manager.c"'
    assert manifest.count(owner) == manifest.count(manager) == 1
    manifest = manifest.replace(owner, """
static CGRect actual[4];
static CGPoint sample;
#define CGEventGetLocation(event) sample
#define CGEventGetIntegerValueField(event, field) kCGMouseButtonRight
#define event_signal_push(type, context) ((void)0)
#define read_os_timer() clock_ns
#include "event_loop.c"
#undef event_signal_push
#undef CGEventGetIntegerValueField
#undef CGEventGetLocation
""").replace(manager, """
#define ax_enhanced_userinterface(ref) false
#include "window_manager.c"
#undef ax_enhanced_userinterface
#undef read_os_timer
""")
    (tmp_path / "manifest.m").write_text(manifest)
    binary = tmp_path / "resize"
    fixture = Path(__file__).parent / "native" / "r_resize.m"
    subprocess.run([
        "clang", "-DTESTS", "-DPROFILE=1", "-I", str(tmp_path), "-I", str(src),
        "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
        str(fixture), "-o", str(binary),
        "-F/System/Library/PrivateFrameworks", "-framework", "Carbon",
        "-framework", "Cocoa", "-framework", "CoreServices", "-framework",
        "CoreVideo", "-framework", "SkyLight",
    ], check=True, timeout=90)
    for mode in ["spacing", "cadence", "restart", "mission", "resize", "preview", "transfer",
                 "release-live", "release-preview", "release-classic", "release-floating", "release-guards",
                 "release-classic-guards"]:
        subprocess.run([binary, mode], check=True, timeout=20)
