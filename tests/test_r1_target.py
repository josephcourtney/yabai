"""R1 candidate filtering with synthetic CG inventory and SLS iterators."""
from pathlib import Path
import subprocess
import sys

import pytest


@pytest.fixture(scope="module")
def target(tmp_path_factory):
    if sys.platform != "darwin":
        pytest.skip("requires macOS CoreFoundation and CoreGraphics types")
    out = tmp_path_factory.mktemp("r1-target")
    src = Path(__file__).resolve().parents[1] / "src"
    message = (src / "message.c").read_text()
    helper = (src / "misc/helpers.h").read_text()
    body = helper[helper.index("static inline CFArrayRef cfarray_of_cfnumbers("):
                  helper.index("static inline char *ts_cfstring_copy(")]
    window = (src / "window.c").read_text()
    body += window[window.index("static bool window_read_row("):window.index("uint32_t window_parent(")]
    body += message[message.index("static bool r1_number("):message.index("void window_reconciliation_tick(void)")]
    (out / "target.inc").write_text(body)
    binary = out / "target"
    subprocess.run([
        "clang", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter", "-Wno-unused-function",
        "-I", src, "-I", out, "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
        Path(__file__).parent / "native/r1_target.m", "-o", binary,
        "-framework", "CoreFoundation", "-framework", "CoreGraphics",
    ], check=True, timeout=45)
    return binary


@pytest.mark.parametrize("issue", [
    "valid", "child", "level", "both", "hidden", "membership", "owner",
    "query", "iterator", "empty", "multiple", "advance", "wrong-id", "extra",
])
def test_target(target, issue):
    subprocess.run([target, issue], check=True, timeout=5)
