"""Exercise the production display focus path without an attached display."""
from pathlib import Path
import subprocess


def test_display_focus(tmp_path):
    source = (Path(__file__).resolve().parents[1] / "src/display_manager.c").read_text()
    start = source.index("void display_manager_set_active_display_id(")
    end = source.index("enum space_op_error display_manager_focus_space(", start)
    (tmp_path / "display_focus.inc").write_text(source[start:end])
    binary = tmp_path / "focus"
    fixture = Path(__file__).parent / "portable/c3_display_focus.c"
    subprocess.run(["clang", "-std=c11", "-Wall", "-Wextra", "-Werror",
                    "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                    "-I", str(tmp_path), str(fixture), "-o", str(binary)],
                   check=True, timeout=60)
    subprocess.run([binary], check=True, timeout=15)
