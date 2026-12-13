"""Exercise the actual make graph without compiling, installing or loading an addition."""
import os
from pathlib import Path
import shutil
import subprocess

import pytest


ROOT = Path(__file__).resolve().parents[1]
OUTPUTS = ("src/osax/payload_bin.c", "src/osax/loader_bin.c")


@pytest.fixture
def build(tmp_path):
    shutil.copyfile(ROOT / "makefile", tmp_path / "makefile")
    paths = ["src/manifest.m", "assets/Info.plist", "src/misc/socket_io.h", "src/misc/hashtable.h"]
    for extension in ("m", "h"):
        paths.extend(str(p.relative_to(ROOT)) for p in (ROOT / "src/osax").glob("*." + extension))
    for name in paths:
        p = tmp_path / name
        p.parent.mkdir(parents=True, exist_ok=True)
        p.touch()
    for name, body in {
        "xcrun": """test "$1" = clang
echo "$2" >> invocations
while test "$1" != -o; do shift; done
printf 'fake image' > "$2"
""",
        "xxd": """test "$1" = -i
test "$2" = -a
test -s "$3"
printf 'incomplete' > "$4"
if test "${FAIL_XXD:-}" = "$3"; then exit 1; fi
printf 'encoded %s' "$3" > "$4"
"""
    }.items():
        tool = tmp_path / name
        tool.write_text("#!/bin/sh\nset -eu\n" + body)
        tool.chmod(0o700)

    def make(*targets, fail=""):
        log = tmp_path / "invocations"
        log.write_text("")
        result = subprocess.run(["make", "-j4", *targets], cwd=tmp_path, timeout=15,
            env={"PATH":str(tmp_path)+os.pathsep+os.defpath, "FAIL_XXD":fail},
            capture_output=True, text=True)
        assert (result.returncode != 0) == bool(fail), result.stderr
        return sorted(Path(line).name for line in log.read_text().splitlines())
    return make


def test_parallel_clean_and_incremental(build, tmp_path):
    assert build("clean") == []
    assert build("bin/yabai") == ["loader.m", "manifest.m", "payload.m"]
    assert build("bin/yabai") == []
    for file in OUTPUTS:
        target = tmp_path / file
        assert target.read_text() == "encoded ./" + file.removesuffix("_bin.c")
        target.unlink()
        assert build(*OUTPUTS) == [target.name.replace("_bin.c", ".m")]
    assert build("clean") == []
    assert not any((tmp_path / p).exists() for p in (*OUTPUTS, "bin/yabai"))


@pytest.mark.parametrize("source", ["arm64_payload.m", "x64_payload.m", "common.h", "platform.h",
                                     "protocol.h", "pattern_scan.h", "../misc/socket_io.h",
                                     "../misc/hashtable.h"])
def test_included_dependency_rebuilds_payload(build, tmp_path, source):
    build(*OUTPUTS)
    for file in OUTPUTS:
        os.utime(tmp_path / file, (10,10))
    for path in [tmp_path / "makefile", *(tmp_path / "src").rglob("*.h"),
                 *(tmp_path / "src").rglob("*.m")]:
        os.utime(path, (5,5))
    os.utime(tmp_path / "src/osax" / source, (15,15))
    calls = build(*OUTPUTS)
    assert calls.count("payload.m") == 1
    if source == "platform.h":
        assert calls.count("loader.m") == 1
    assert build(*OUTPUTS) == []


@pytest.mark.parametrize("file", OUTPUTS)
def test_failed_encoding_never_publishes_partial_source(build, tmp_path, file):
    build(*OUTPUTS)
    path = tmp_path / file
    previous = path.read_bytes()
    os.utime(path, (1,1))
    build(file, fail="./" + file.removesuffix("_bin.c"))
    assert not path.exists() or path.read_bytes() == previous
    assert build(file) == [path.name.replace("_bin.c", ".m")]
    assert path.read_bytes() == previous
