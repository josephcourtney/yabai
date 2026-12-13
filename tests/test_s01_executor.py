"""Run the real SA client pack/send and Space executor against isolated adapters."""
from pathlib import Path
import subprocess
import sys

import pytest


@pytest.mark.skipif(sys.platform != "darwin", reason="requires Foundation")
def test_transfer_executor(tmp_path):
    src = Path(__file__).resolve().parents[1] / "src"
    manager = (src / "space_manager.c").read_text()
    sa = (src / "sa.m").read_text()
    # Keep all dispatch decisions, including wire validation and ACK handling.
    body = sa[sa.index("#define sa_payload_init()"):sa.index("bool scripting_addition_focus_space(")]
    body += sa[sa.index("bool scripting_addition_move_window_list_to_space("):]
    body += manager[manager.index("static bool space_transfer_bridge_rejected("):
                    manager.index("static inline uint64_t space_manager_find_first_user_space_for_display(")]
    (tmp_path / "executor.inc").write_text(body)
    binary = tmp_path / "executor"
    fixture = Path(__file__).parent / "native/s01_executor.m"
    subprocess.run([
        "clang", "-Wall", "-Wextra", "-Werror", "-I", str(src), "-I", str(tmp_path),
        "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-framework", "Foundation",
        str(fixture), "-o", str(binary),
    ], check=True, timeout=60)
    subprocess.run([binary], check=True, timeout=15)
