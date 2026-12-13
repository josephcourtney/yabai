"""Run the rule effects path with synthetic transfer results and no real windows."""
from pathlib import Path
import subprocess
import sys

import pytest


@pytest.mark.skipif(sys.platform != "darwin", reason="requires macOS frameworks")
def test_rule_move_dependencies(tmp_path):
    src = Path(__file__).resolve().parents[1] / "src"
    manager = (src/"window_manager.c").read_text()
    start = manager.index("static bool rule_destination_current(")
    (tmp_path/"effects.inc").write_text(manager[start:manager.index("enum window_op_error window_manager_apply_grid(",start)])
    binary = tmp_path/"rule-effects"
    subprocess.run(["clang","-DTESTS","-DPROFILE=1","-I",tmp_path,"-I",src,
                    "-fsanitize=address,undefined","-fno-sanitize-recover=all",
                    Path(__file__).parent/"native/c3_rule_move.m","-o",binary,
                    "-F/System/Library/PrivateFrameworks","-framework","Carbon","-framework","Cocoa",
                    "-framework","CoreServices","-framework","CoreVideo","-framework","SkyLight"],
                   check=True,timeout=90)
    subprocess.run([binary],check=True,timeout=10)
