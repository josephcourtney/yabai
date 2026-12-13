"""Portable model checks for the actual Space move and swap functions."""
from pathlib import Path
import subprocess


def test_space_reorder(tmp_path):
    root = Path(__file__).resolve().parents[1]
    header = (root / "src/space_manager.h").read_text()
    start = header.index("enum space_op_error\n{")
    end = header.index("};", start) + 2
    (tmp_path / "space_errors.inc").write_text(header[start:end] + "\n")
    binary = tmp_path / "reorder"
    subprocess.run(["clang", "-std=c11", "-Wall", "-Wextra", "-Werror",
                    "-I", str(tmp_path), "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                    str(root / "tests/portable/space_reorder.c"), "-o", str(binary)],
                   check=True, timeout=60)
    subprocess.run([binary], check=True, timeout=15)
