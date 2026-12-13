"""Exercise actual tree, table, placement, validation and diagnostic code on macOS."""
import re
import subprocess
import sys
from pathlib import Path

import pytest


@pytest.mark.skipif(sys.platform != "darwin", reason="requires macOS frameworks")
def test_managed_placement(tmp_path):
    src = Path(__file__).resolve().parents[1] / "src"
    # In this temporary unity build, replace only the external boundaries.
    # Fail before running if any adapter failed to match its definition.
    adapters = {
        "window.c": {
            "window_read_spaces": """
                if (first) *first = locations[wid];
                if (all) *all = &locations[wid];
                return membership_count;
            """,
            "window_space": "return locations[wid];",
        },
        "space.c": {"space_display_id": "return (uint32_t)(sid >> 32);", "space_is_user": "return false;", "space_is_visible": "return false;"},
        "view.c": {"view_update": "return;"},
        "event_loop.c": {"creation_server_owner": "return id && expected == 901;", "space_membership_probe_schedule": "++probes;"},
        "space_manager.c": {
            "space_transfer_destination_valid": "return sid == UINT64_C(0x100000001) || sid == UINT64_C(0x200000001);",
            "space_manager_move_window_list_to_space": """
                ++batches;
                for (int i=0; i<window_count; ++i) {
                    ++moves;
                    if (window_list[i] != delayed) locations[window_list[i]] = sid;
                }
                return partial ? SPACE_TRANSFER_PARTIAL : SPACE_TRANSFER_UNCONFIRMED;
            """,
        },
        "window_manager.c": {
            "window_manager_should_manage_window": "return true;",
            "window_manager_purify_window": "return;",
            "window_manager_adjust_layer": "return;",
            "window_manager_animate_window_list": "return;",
        },
    }
    manifest = (src / "manifest.m").read_text()
    for name, replacements in adapters.items():
        assert manifest.count(f'#include "{name}"') == 1
        content = (src / name).read_text()
        if name == "view.c":
            start = content.index("void insert_feedback_show(")
            end = content.index("static void insert_feedback_forget(", start)
            render = content[start:end]
            for function, fake in {
                "CGSNewRegionWithRect(&frame, &frame_region)": "fixture_region(&frame_region)",
                "CGRegionCreateEmptyRegion()": "fixture_empty()",
                "SLSNewWindowWithOpaqueShapeAndContext": "fixture_window",
                "SLWindowContextCreate(g_connection, id, 0)": "fixture_context(id)",
                "SLSReleaseWindow(g_connection, id)": "fixture_release(id)",
                "CFRelease(": "fixture_region_release(",
            }.items():
                assert function in render
                render = render.replace(function, fake)
            content = content[:start] + render + content[end:]
        for function, body in replacements.items():
            pattern = rf"(^[\w *]+\b{function}\([^\n]*\)\n\{{).*?^\}}"
            content, count = re.subn(pattern, rf"\1 {body} }}", content, flags=re.M | re.S)
            assert count == 1, function
        (tmp_path / name).write_text(content)
    (tmp_path / "manifest.m").write_text(manifest)
    binary = tmp_path / "placement"
    fixture = Path(__file__).parent / "native" / "k1_tree.m"
    subprocess.run([
        "clang", "-DTESTS", "-DPROFILE=1", "-I", str(tmp_path), "-I", str(src),
        "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
        str(fixture), "-o", str(binary),
        "-F/System/Library/PrivateFrameworks", "-framework", "Carbon",
        "-framework", "Cocoa", "-framework", "CoreServices", "-framework",
        "CoreVideo", "-framework", "SkyLight",
    ], check=True, timeout=90)
    subprocess.run([binary], check=True, timeout=20)
