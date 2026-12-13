"""No running service, configuration or desktop is used."""
import subprocess
import sys
from pathlib import Path

import pytest


@pytest.mark.skipif(sys.platform != "darwin", reason="requires macOS frameworks")
@pytest.mark.parametrize("adapter", [False, True])
def test_worker_timeout_and_snapshot(tmp_path, adapter):
    fixture = Path(__file__).parent / "native" / "ipc_lifetime.m"
    includes = []
    if adapter:
        native = fixture.parent.resolve()
        src = native.parents[1] / "src"
        manifest = (src / "manifest.m").read_text()
        assert manifest.count('#include "message.c"') == 1
        (tmp_path / "manifest.m").write_text(manifest.replace(
            '#include "message.c"', '#include "ipc_query_ids.h"'))
        text = fixture.read_text().replace('../../src/manifest.m', 'manifest.m').replace(
            '../../src/misc/socket_io.h', 'misc/socket_io.h')
        insertion = '    static const char check[]'
        assert text.count(insertion) == 1
        fixture = tmp_path / "ipc_ids.m"
        fixture.write_text(text.replace(insertion, '#include "ipc_query_cases.inc"\n' + insertion))
        includes = ["-I", str(src), "-I", str(native)]
    binary = tmp_path / "ipc"
    subprocess.run([
        "clang", "-DTESTS", "-DPROFILE=1", "-fsanitize=address,undefined",
        "-fno-sanitize-recover=all", *includes, str(fixture), "-o", str(binary),
        "-F/System/Library/PrivateFrameworks", "-framework", "Carbon",
        "-framework", "Cocoa", "-framework", "CoreServices", "-framework",
        "CoreVideo", "-framework", "SkyLight",
    ], check=True, timeout=90)
    subprocess.run([binary], check=True, timeout=15)
