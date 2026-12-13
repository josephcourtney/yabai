"""Run the scratchpad command, ownership and membership paths with offline effects."""
import re
import subprocess
import sys
from pathlib import Path

import pytest


@pytest.mark.skipif(sys.platform != "darwin", reason="requires macOS frameworks")
def test_scratchpad_transfer(tmp_path):
    src = Path(__file__).resolve().parents[1] / "src"
    adapters = {
        "event_loop.c": {"creation_server_owner": "return server_owner && expected == 11 && id == 9;"},
        "space_manager.c": {
            "space_manager_active_space": "return active;",
            "space_transfer_destination_valid": "return user_space && sid == active;",
            "space_manager_move_window_list_to_space": """
                assert(window_count == 1 && window_list[0] == 9);
                struct window *window = window_manager_find_window(&g_window_manager, window_list[0]);
                ++moves;
                if (settle) locations[0] = sid;
                if (change_token) ++window->event_token;
                if (change_active) ++active;
                if (change_owner) server_owner = 0;
                if (change_generation) ++window->application->reconcile_generation;
                if (withdraw) user_space = 0;
                return disposition;
            """,
        },
        "window.c": {
            "window_read_spaces": """
                if (bad_inventory || !memberships) return bad_inventory ? -1 : 0;
                if (first) *first = locations[0];
                if (all) *all = &locations[0];
                return memberships;
            """,
            "window_is_standard": "return true;",
            "window_level_is_standard": "return true;",
            "window_can_move": "return true;",
        },
        "space.c": {"space_is_user": "return user_space;"},
        "sa.m": {
            "scripting_addition_order_window": """
                ++orders;
                last_order = order;
                if (drift_after_order) ++locations[0];
                return order_ok;
            """,
        },
        "window_manager.c": {
            "window_manager_is_window_eligible": "return true;",
            "window_manager_should_manage_window": "return false;",
            "window_manager_focused_window": "return window_manager_find_window(wm, 9);",
            "window_manager_focus_window_with_raise": "++focuses; if (drift_after_focus) ++locations[0];",
            "window_manager_find_window_on_space_by_rank_filtering_window": "return NULL;",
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
        if name == "window_manager.c":
            assert content.count("SLSWindowIsOrderedIn(") == 1
            content = content.replace("SLSWindowIsOrderedIn(", "fake_ordered_in(")
            assert "_SLPSSetFrontProcessWithOptions(" in content
            content = content.replace("_SLPSSetFrontProcessWithOptions(", "fake_front(")
        (tmp_path / name).write_text(content)
    (tmp_path / "manifest.m").write_text(manifest)
    binary = tmp_path / "scratchpad"
    fixture = Path(__file__).parent / "native" / "s01_scratchpad.m"
    subprocess.run([
        "clang", "-DTESTS", "-DPROFILE=1", "-I", str(tmp_path), "-I", str(src),
        "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
        str(fixture), "-o", str(binary),
        "-F/System/Library/PrivateFrameworks", "-framework", "Carbon",
        "-framework", "Cocoa", "-framework", "CoreServices", "-framework",
        "CoreVideo", "-framework", "SkyLight",
    ], check=True, timeout=90)
    subprocess.run([binary], check=True, timeout=20)
