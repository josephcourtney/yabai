"""Q06 private Mach loopback. Never contact a bootstrap service or a real receiver."""
from pathlib import Path
import subprocess
import sys

import pytest


@pytest.mark.skipif(sys.platform != "darwin", reason="requires Darwin Mach ports")
def test_border_backpressure(tmp_path):
    src = Path(__file__).resolve().parents[1] / "src"
    helpers = (src / "misc/helpers.h").read_text()
    manager = (src / "window_manager.c").read_text()
    start = helpers.index("static unsigned long long border_send_failures;")
    send = helpers[start:helpers.index("static inline char *json_optional_bool",start)]
    start = manager.index("static inline void window_manager_notify_jankyborders(")
    notify = manager[start:manager.index("#pragma clang diagnostic pop", start)]
    (tmp_path/"sender.inc").write_text(send + notify)
    binary = tmp_path/"borders"
    subprocess.run(["clang","-Wall","-Wextra","-Werror","-Wno-missing-field-initializers",
                    "-fsanitize=address,undefined","-fno-sanitize-recover=all","-I",tmp_path,
                    Path(__file__).parent/"native/c1_borders.c","-o",binary],check=True,timeout=45)
    subprocess.run([binary],check=True,timeout=5)
