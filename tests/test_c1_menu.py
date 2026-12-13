"""Run the production observer/owner paths with synthetic AX and local CF objects."""
from pathlib import Path
import subprocess
import sys

import pytest


@pytest.fixture(scope="module")
def menu(tmp_path_factory):
    if sys.platform != "darwin":
        pytest.skip("requires macOS CoreFoundation")
    tmp_path = tmp_path_factory.mktemp("menu")
    src = Path(__file__).resolve().parents[1] / "src"
    app = (src / "application.c").read_text()
    owner = (src / "event_loop.c").read_text()
    # Keep callback, preparation, disposal and full menu handlers. End process
    # retirement after detachment, before unrelated window/tree/Space cleanup.
    body = app[:app.index("void application_attach_observer(")]
    body += app[app.index("void application_dispose_observer("):app.index("bool application_observe(")]
    start = owner.index("static uint64_t open_menu_count;")
    detach = "application_detach_observer(application);"
    body += owner[start:owner.index(detach, start) + len(detach)]
    body += "\nout: return;\n}\n"
    body += owner[owner.index("static void event_loop_menu_update("):owner.index("static EVENT_HANDLER(MENU_BAR_HIDDEN_CHANGED)")]
    (tmp_path / "menu.inc").write_text(body)
    fixture = Path(__file__).parent / "native" / "c1_menu.m"
    binary = tmp_path / "menu"
    subprocess.run([
        "clang", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter", "-Wno-unused-function",
        "-Wno-unused-variable", "-I", src, "-I", tmp_path, "-fsanitize=address,undefined",
        "-fno-sanitize-recover=all", fixture, "-o", binary, "-framework", "Carbon",
        "-framework", "ApplicationServices",
    ], check=True, timeout=45)
    return binary


@pytest.mark.parametrize("mode", ["unpaired", "invalid", "lifetime", "detached", "already"])
def test_menu(menu, mode):
    subprocess.run([menu, mode], check=True, timeout=10)
