"""Exercise the unmodified fullscreen section with isolated fake clocks and OS calls."""
from pathlib import Path
import subprocess
import sys

import pytest


@pytest.fixture(scope="module")
def fullscreen(tmp_path_factory):
    if sys.platform != "darwin":
        pytest.skip("requires CoreFoundation")
    output = tmp_path_factory.mktemp("fullscreen")
    src = Path(__file__).resolve().parents[1] / "src"
    manager = (src / "window_manager.c").read_text()
    section = manager[manager.index("#define FULLSCREEN_WAIT_NS"):
                      manager.index("void window_manager_toggle_window_zoom_parent(")]
    (output / "fullscreen.inc").write_text(section)
    binary = output / "fullscreen"
    subprocess.run([
        "clang", "-Wall", "-Wextra", "-Werror", "-I", output,
        "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
        Path(__file__).parent / "native" / "c1_fullscreen.m", "-o", binary,
        "-framework", "CoreFoundation",
    ], check=True, timeout=45)
    return binary


@pytest.mark.parametrize("case", [
    "activate_boundary", "slow_activation", "slow_ax", "slow_exit", "clip_sleep",
    "unknown_active", "legacy_late_display", "legacy_animating", "never_active",
    "no_space", "bad_type", "initial_error", "no_value", "reject", "no_ack",
    "enter", "late_exit", "exit_timeout", "transient_error", "wrap",
    "slow_space_type", "wrong_ack_type", "legacy_missing", "legacy_slow",
])
def test_fullscreen(fullscreen, case):
    subprocess.run([fullscreen, case], check=True, timeout=5)
