"""No daemon. Every case runs in a fresh helper, including intentional overload."""
from pathlib import Path
import subprocess
import sys

import pytest


@pytest.fixture(scope="module")
def dispatch(tmp_path_factory):
    if sys.platform != "darwin":
        pytest.skip("native Foundation and dispatch semaphores")
    root = Path(__file__).resolve().parents[1]
    src = root / "src"
    out = tmp_path_factory.mktemp("dispatcher")
    loop = (src / "event_loop.c").read_text()
    ipc = (src / "message.c").read_text()
    process = (src / "process_manager.c").read_text()
    # Include the source ranges verbatim. Keep unrelated model/OS handlers out.
    (out / "ownership.inc").write_text(
        loop[loop.index("struct window_refresh_event {"):loop.index("static EVENT_HANDLER(WINDOW_CREATED)")]
        + process[process.index("void process_retain("):]
        + ipc[ipc.index("static unsigned message_outstanding;"):ipc.index("static int message_reply_write(")]
        + ipc[ipc.index("static struct message_request *message_request_create("):ipc.index("static void message_format_reply(")]
        + ipc[ipc.index("void message_request_reject("):ipc.index("void message_request_execute(")])
    (out / "dispatch.inc").write_text(loop[loop.index("static inline bool event_loop_can_coalesce("):])
    binary = out / "dispatch"
    subprocess.run([
        "clang", "-Wall", "-Wextra", "-Werror", "-O1", "-I", src, "-I", out,
        "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
        root / "tests/native/c1_dispatch.m", "-o", binary, "-framework", "Foundation",
    ], check=True, timeout=45)
    return binary


@pytest.mark.parametrize("mode", ["reserve", "hole", "motion", "wake", "continuous", "overflow", "owner-overflow"])
def test_owner_dispatch(dispatch, mode):
    result = subprocess.run([dispatch, mode], capture_output=True, timeout=15)
    overload = mode in {"overflow", "owner-overflow"}
    assert result.returncode == (75 if overload else 0), result.stderr
    assert result.stdout == (b"critical queue full\n" if overload else b"")
    assert b"Sanitizer" not in result.stderr
