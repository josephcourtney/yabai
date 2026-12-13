"""Exercise production session parsing, move decisions and BSP reconstruction offline."""
import json
import re
import subprocess
import sys
from pathlib import Path

import pytest


@pytest.mark.skipif(sys.platform != "darwin", reason="requires macOS frameworks")
def test_session_final_membership(tmp_path):
    src = Path(__file__).resolve().parents[1] / "src"
    adapters = {
        "display_manager.c": {
            "display_manager_active_display_list": """
                ++snapshots;
                *count = 1;
                display = scenario == DISPLAY_CHANGE && snapshots > 1 ? 42 : 21;
                return &display;
            """,
        },
        "display.c": {
            "display_space_list": """
                *count = 3;
                return scenario == UNAVAILABLE || (scenario == LOST_DISPLAY && snapshots > 1) ? NULL : spaces;
            """,
        },
        "space.c": {
            "space_is_user": "return true;",
            "space_is_visible": "return false;",
            "space_window_inventory": "return inventory(sid, windows, count);",
        },
        "window.c": {
            "window_read_spaces": """
                if (first) *first = locations[wid];
                if (all) *all = &locations[wid];
                return scenario == STICKY && moves == 2 && wid == 1 ? 2 : 1;
            """,
        },
        "event_loop.c": {
            "space_membership_probe_schedule": "++probes;",
            "creation_server_owner": "return expected == 13 && !(scenario == OWNER && moves == 2 && id == 1);",
        },
        "space_manager.c": {
            "space_manager_mission_control_space": """
                if (scenario == INDEX && moves == 2 && desktop_id == 2) return spaces[0];
                if (scenario == DUPLICATE_TARGET && desktop_id == 2) return spaces[0];
                return desktop_id >= 1 && desktop_id <= 3 ? spaces[desktop_id - 1] : 0;
            """,
            "space_transfer_destination_valid": "return sid == spaces[0] || sid == spaces[1] || sid == spaces[2];",
            "space_manager_move_window_list_to_space": """
                assert(window_count == 1 && ++moves <= 2);
                uint32_t wid = window_list[0];
                assert(wid == moves && sid == spaces[2-wid]);
                if (scenario == PENDING && moves == 2) return SPACE_TRANSFER_UNCONFIRMED;
                locations[wid] = sid;
                if (scenario == PARTIAL) return SPACE_TRANSFER_PARTIAL;
                if (moves == 2) {
                    if (scenario == DRIFT) locations[1] = spaces[0];
                    struct window *first = window_manager_find_window(&g_window_manager, 1);
                    if (scenario == TOKEN) ++first->event_token;
                    if (scenario == GENERATION) ++first->application->reconcile_generation;
                    if (scenario == DESTROYED) first->id_ptr = NULL;
                }
                return SPACE_TRANSFER_UNCONFIRMED;
            """,
        },
        "view.c": {"view_update": "++updates;", "view_flush": "++flushes;"},
        "window_manager.c": {
            "window_manager_is_window_eligible": "return true;",
            "window_manager_purify_window": "return;",
            "window_manager_adjust_layer": "++layers;",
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
        (tmp_path / name).write_text(content)
    (tmp_path / "manifest.m").write_text(manifest)
    session = tmp_path / "session.json"
    spaces = [
        {"index": index, "layout": "bsp", "window_gap": 17,
         "windows": [{"app": "test", "title": title}],
         "tree": {"type": "leaf", "apps": ["test"], "titles": [title]}}
        for index, title in enumerate(["second", "first"], start=1)
    ]
    spaces.append({"index": 3, "layout": "bsp", "windows": []})
    session.write_text(json.dumps({"version": 1, "type": "session", "spaces": spaces}))
    binary = tmp_path / "restore"
    fixture = Path(__file__).parent / "native" / "s01_restore.m"
    subprocess.run([
        "clang", "-DTESTS", "-DPROFILE=1", "-I", str(tmp_path), "-I", str(src),
        "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
        str(fixture), "-o", str(binary),
        "-F/System/Library/PrivateFrameworks", "-framework", "Carbon",
        "-framework", "Cocoa", "-framework", "CoreServices", "-framework",
        "CoreVideo", "-framework", "SkyLight",
    ], check=True, timeout=90)
    subprocess.run([binary, session], check=True, timeout=20)
