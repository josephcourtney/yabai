"""Drive launch, delayed startup and explicit refresh with mixed AX inventories."""
from pathlib import Path
import subprocess
import sys

import pytest


@pytest.fixture(scope="module")
def rows(tmp_path_factory):
    if sys.platform != "darwin":
        pytest.skip("requires macOS CoreFoundation")
    out = tmp_path_factory.mktemp("registration-rows")
    src = Path(__file__).resolve().parents[1] / "src"
    app = (src / "application.c").read_text()
    wm = (src / "window_manager.c").read_text()
    msg = (src / "message.c").read_text()
    owner = (src / "event_loop.c").read_text()
    body = app[app.index("CFArrayRef application_window_list("):app.index("struct application *application_create(")]
    body += wm[wm.index("struct window **window_manager_add_application_windows("):
               wm.index("static uint32_t *window_manager_existing_application_inventory(")]
    body += owner[owner.index("struct window_refresh_event {"):owner.index("static void window_created_finish(struct window *window)\n{")]
    body += msg[msg.index("static bool queue_missing_application_windows("):msg.index("// One owner-issued job")]
    (out / "rows.inc").write_text(body)
    binary = out / "rows"
    subprocess.run([
        "clang", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter", "-Wno-unused-function",
        "-I", src, "-I", out, "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
        Path(__file__).parent / "native/registration_rows.m", "-o", binary, "-framework", "CoreFoundation",
    ], check=True, timeout=45)
    return binary


@pytest.mark.parametrize("path", ["launch", "delayed", "refresh"])
@pytest.mark.parametrize("issue", ["valid", "malformed", "desktop", "id-error", "pid-error", "foreign"])
def test_rows(rows, path, issue):
    subprocess.run([rows, path, issue], check=True, timeout=5)


@pytest.mark.parametrize("issue", ["generation", "duplicate", "desktop", "id-error", "pid-error", "foreign", "server"])
def test_refresh_dispatch(rows, issue):
    subprocess.run([rows, "dispatch", issue], check=True, timeout=5)


@pytest.mark.parametrize("path", ["delayed", "launch"])
@pytest.mark.parametrize("issue", ["reject", "unavailable"])
def test_rejected_initial_registration(rows, path, issue):
    subprocess.run([rows, path, issue], check=True, timeout=5)
