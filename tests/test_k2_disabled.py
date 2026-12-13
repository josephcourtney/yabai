"""No AX connection or daemon. Exercise existing-app admission and activation."""
from pathlib import Path
import subprocess
import sys

import pytest


@pytest.fixture(scope="module")
def disabled(tmp_path_factory):
    if sys.platform != "darwin":
        pytest.skip("requires macOS CoreFoundation")
    out = tmp_path_factory.mktemp("disabled")
    src = Path(__file__).resolve().parents[1] / "src"
    app = (src / "application.c").read_text()
    owner = (src / "event_loop.c").read_text()
    wm = (src / "window_manager.c").read_text()
    msg = (src / "message.c").read_text()
    space = (src / "space_manager.c").read_text()
    queries = app.index("\n}", app.index("void application_unobserve(")) + 2
    body = app[queries:app.index("bool application_is_frontmost(")]
    body += app[app.index("CFArrayRef application_window_list("):app.index("struct application *application_create(")]
    body += owner[owner.index("static struct view *admission_insert("):owner.index(
        "static void application_admit(", owner.index("static struct view *admission_insert("))]
    body += wm[wm.index("static uint32_t *window_manager_existing_application_inventory("):
               wm.index("enum window_op_error window_manager_set_window_insertion(")]
    body += space[space.index("bool space_manager_refresh_application_windows("):
                  space.index('#include "misc/topology_identity.h"')]
    body += msg[msg.index("static bool window_reconciliation_activate("):
                msg.index("static void window_reconciliation_update_timer(")]
    # Stop before the unrelated application key-window query.
    body += owner[owner.index("static EVENT_HANDLER(APPLICATION_FRONT_SWITCHED)"):
                  owner.index("    uint32_t application_focused_window_id =")] + "}\n"
    (out / "disabled.inc").write_text(body)
    binary = out / "disabled"
    subprocess.run([
        "clang", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter", "-Wno-unused-function",
        "-I", src, "-I", out, "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
        Path(__file__).parent / "native/k2_disabled.m", "-o", binary, "-framework", "CoreFoundation",
    ], check=True, timeout=45)
    return binary


@pytest.mark.parametrize("mode", [
    "ax_error_value", "ax_wrong_type", "key_window", "key_error_value", "key_wrong_type", "key_id_error",
    "initial_empty", "initial_failure", "first_retry_empty", "retry_disabled",
    "startup", "activation", "enabled", "stale", "partial", "wrong_owner", "claimed",
    "space", "foreign", "no_inventory", "wrong_pid", "mission", "unknown_space",
    "partial_server", "partial_display", "invalid_item", "oversize", "known", "reused", "missing_known_ax", "retiring", "lost_ref", "hidden", "detached", "preview",
])
def test_recovery(disabled, mode):
    subprocess.run([disabled, mode], check=True, timeout=5)
