"""Exercise the native window helpers with synthetic WindowServer results."""
from pathlib import Path
import subprocess
import sys

import pytest


@pytest.mark.skipif(sys.platform != "darwin", reason="requires macOS frameworks")
def test_window_membership(tmp_path):
    fixture = Path(__file__).parent / "native" / "c1_membership.m"
    binary = tmp_path / "membership"
    subprocess.run([
        "clang", "-DTESTS", "-DPROFILE=1", "-fsanitize=address,undefined",
        "-fno-sanitize-recover=all", str(fixture), "-o", str(binary),
        "-F/System/Library/PrivateFrameworks", "-framework", "Carbon",
        "-framework", "Cocoa", "-framework", "CoreServices", "-framework",
        "CoreVideo", "-framework", "SkyLight",
    ], check=True, timeout=90)
    subprocess.run([binary], check=True, timeout=20)


def test_fallible_number_lists(tmp_path):
    src = Path(__file__).resolve().parents[1] / "src"
    helper = (src/"misc/helpers.h").read_text()
    (tmp_path/"number_array.inc").write_text(
        helper[helper.index("static inline CFArrayRef cfarray_of_cfnumbers("):
               helper.index("static inline char *ts_cfstring_copy(")])
    binary = tmp_path/"numbers"
    subprocess.run(["clang","-std=c11","-Wall","-Wextra","-Werror",
                    "-fsanitize=address,undefined","-fno-sanitize-recover=all",
                    "-I",tmp_path,Path(__file__).parent/"portable/c1_number_array.c",
                    "-o",binary],check=True,timeout=30)
    subprocess.run([binary],check=True,timeout=5)
