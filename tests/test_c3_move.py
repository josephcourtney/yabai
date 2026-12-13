"""Drive production send, swap, warp and stack through the wire and membership readers."""
from pathlib import Path
import re
import subprocess
import sys

import pytest


@pytest.fixture(scope="module")
def move(tmp_path_factory):
    if sys.platform != "darwin":
        pytest.skip("requires macOS frameworks")
    src = Path(__file__).resolve().parents[1] / "src"
    out = tmp_path_factory.mktemp("c3_move")
    manifest = (src / "manifest.m").read_text()
    adapters = {
        "window.c": {"window_display_space": "return source_sid;"},
        "space.c": {
            "space_display_id": "return test_display(sid);",
            "space_is_user": "return test_display(sid) != 0;",
            "space_is_fullscreen": "return false;",
            "space_is_visible": "return sid == source_sid;",
        },
        "view.c": {
            "view_update": "abort();",
            "view_create": "return test_new_view(sid);",
            "insert_feedback_show": "abort();",
            "insert_feedback_destroy": "assert(!node->feedback_window.id);",
            "insert_feedback_rekey": "assert(!node->feedback_window.id);",
        },
        "event_loop.c": {"space_membership_probe_schedule": "++probes;"},
        "space_manager.c": {"space_manager_active_space": "abort();"},
        "window_manager.c": {
            "window_manager_is_window_eligible": "return true;",
            "window_manager_animate_window": "++animations;",
            "window_manager_should_manage_window": "return true;",
            "window_manager_purify_window": "return;",
            "window_manager_adjust_layer": "++layers;",
            "window_manager_animate_window_list": "++animations;",
            "window_manager_focus_window_with_raise": "test_focus();",
            "window_manager_find_window_on_space_by_rank_filtering_window": "return test_focus_candidate();",
        },
    }
    for name, replacements in adapters.items():
        assert manifest.count(f'#include "{name}"') == 1
        content = (src / name).read_text()
        for function, body in replacements.items():
            pattern = rf"(^[\w *]+\b{function}\([^\n]*\)\n\{{).*?^\}}"
            content, count = re.subn(pattern, rf"\1 {body} }}", content, flags=re.M | re.S)
            assert count == 1, function
        (out / name).write_text(content)

    def wrap(name, substitutions):
        nonlocal manifest
        line = f'#include "{name}"'
        assert manifest.count(line) == 1
        before = after = ""
        for symbol, target in substitutions.items():
            before += f'#pragma push_macro("{symbol}")\n#undef {symbol}\n#define {symbol} {target}\n'
            after += f'\n#pragma pop_macro("{symbol}")'
        manifest = manifest.replace(line, before + line + after)

    wrap("window.c", {"SLSCopySpacesForWindows": "test_membership"})
    wrap("space_manager.c", {
        "workspace_use_macos_space_workaround": "test_workaround",
        "SLSMoveWindowsToManagedSpace": "test_direct",
        "SLSSpaceSetCompatID": "test_compat",
        "SLSSetWindowListWorkspace": "test_move",
    })
    wrap("window_manager.c", {
        "creation_server_owner": "test_owner",
        "scripting_addition_set_sticky": "test_unstick",
        "scripting_addition_order_window": "test_order",
        "diag_now": "test_now",
        "SLSSpaceSetFrontPSN": "test_front",
        "_SLPSSetFrontProcessWithOptions": "test_finder",
    })
    # Limit substitutions to SA command packing and sending. Never open a socket.
    sa = (src / "sa.m").read_text()
    start = sa.index("static bool scripting_addition_send_bytes(")
    end = sa.index("bool scripting_addition_focus_space(", start)
    body = sa[start:end]
    for name in ("scripting_addition_request_handshake_until", "scripting_addition_connect",
                 "ipc_write_exact", "ipc_read_exact", "ipc_recv", "socket_close", "shutdown"):
        assert body.count(name + "(") == 1
        body = body.replace(name + "(", "test_" + name + "(")
    (out / "sa.m").write_text(sa[:start] + body + sa[end:])
    (out / "manifest.m").write_text(manifest)
    binary = out / "move"
    subprocess.run([
        "clang", "-DTESTS", "-DPROFILE=1", "-I", out, "-I", src, "-O1",
        "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
        Path(__file__).parent / "native/c3_move.m", "-o", binary,
        "-Wl,-dead_strip", "-framework", "Carbon", "-framework", "Cocoa",
        "-framework", "CoreServices", "-framework", "CoreVideo",
    ], check=True, timeout=90)
    # Fail before execution if a future change bypasses an external adapter.
    imports = subprocess.check_output(["nm", "-u", binary], text=True, timeout=15)
    forbidden = re.compile(r"^_+(?:SLS|SLPS|AX|CGEvent|CGWindow|socket$|connect$|send$|recv$)")
    assert not [line for line in imports.splitlines() if line.strip() and forbidden.match(line.split()[-1])]
    return binary


@pytest.mark.parametrize("mode", [
    "warp-focus-expired", "warp-focus-anchor", "warp-focus-dead",
    "warp", "warp-unfocused", "warp-before-owner", "warp-rank-expired", "warp-rank-focus",
    "warp-rank-dead", "warp-rank-token", "warp-rank-space", "warp-rank-owner", "warp-rank-anchor",
    "warp-rank-moving", "warp-epoch", "warp-no-candidate", "warp-before-token",
    "stack", "stack-before-retired", "stack-anchor", "stack-anchor-owner", "stack-display",
    "stack-expired", "stack-anchor-token", "stack-moving", "float", "float-local", "float-empty",
    "unstick", "unstick-local", "unstick-before-owner", "unstick-before-anchor", "unstick-before-invalid",
    "unstick-failed", "unstick-expired", "unstick-multi", "unstick-dead", "unstick-anchor", "unstick-budget",
    "single", "same", "sticky", "empty", "lost-ack", "delayed", "cleanup", "full", "direct",
    "swap", "swap-first", "swap-second", "swap-regress", "swap-cleanup", "swap-missing",
    "duplicate", "fractional", "bad-readback", "lost-delayed", "swap-lost", "swap-withdrawn-first",
    "withdrawn", "swap-withdrawn",
    "swap-end-late-token", "swap-one-drift",
    "swap-pre-token", "swap-pre-owner", "swap-pre-expired", "swap-one-owner", "swap-one-app",
    "swap-one-dead", "swap-one-epoch", "swap-one-expired", "swap-one-regressed", "swap-one-retired",
    "swap-one-display", "swap-end-token", "swap-end-registration", "swap-end-mission",
    "swap-end-expired", "swap-end-display", "swap-end-replaced", "swap-end-owner", "swap-inside",
    "before-registration", "before-owner", "before-deadline", "before-source", "before-target",
    "before-reused", "before-same", "before-membership", "retired", "generation", "owner",
    "destroyed", "reused", "source-display", "target-display", "source-retired", "target-retired",
    "source-replaced", "target-replaced", "epoch", "mission", "expired", "inside", "regressed",
    "late-membership", "late-rank", "destroyed-rank", "rule",
    "unmapped-rule", "lazy", "lazy-expired", "withdrawn-readback", "dead-candidate", "reused-candidate",
])
def test_move(move, mode):
    subprocess.run([move, mode], check=True, timeout=10)
