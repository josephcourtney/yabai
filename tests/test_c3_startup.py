"""Read synthetic configs as data. Never execute a config or launch a daemon."""
from pathlib import Path
import re
import subprocess
import sys

import pytest

SRC = Path(__file__).resolve().parents[1] / "src"


def test_management_bootstraps_before_import():
    main = (SRC / "yabai.c").read_text().split("int main(", 1)[1]
    order = ["window_manager_init(&g_window_manager)", "read_config_manage_setting(",
             "g_window_manager.manage = manage", "space_manager_begin(&g_space_manager)",
             "window_manager_begin(&g_space_manager,", "event_loop_activate(", "exec_config_file("]
    offsets = [main.index(item) for item in order]
    assert offsets == sorted(offsets)


@pytest.fixture(scope="module")
def startup(tmp_path_factory):
    if sys.platform != "darwin":
        pytest.skip("requires macOS frameworks")
    out = tmp_path_factory.mktemp("c3_startup")
    adapters = {
        "window.c": {
            "window_observe": "return true;",
            "window_is_sticky": "return false;",
            "window_level_is_standard": "return true;",
            "window_single_space": "return 42;",
        },
        "space.c": {
            "space_is_user": "return true;",
            "space_is_visible": "return true;",
            "space_window_inventory": """
                static uint32_t ids[] = {17};
                assert(sid == 42);
                *count = 1;
                *windows = ids;
                return true;
            """,
        },
        "view.c": {
            "view_update": """
                view->root->area.w = 1200;
                view->root->area.h = 900;
                view_set_flag(view, VIEW_IS_VALID | VIEW_IS_DIRTY);
            """,
        },
        "window_manager.c": {
            "window_manager_purify_window": "return;",
            "window_manager_adjust_layer": "++layers;",
            "window_manager_set_window_frame": """
                assert(window->id == 17 && width == 1200 && height == 900);
                ++writes;
            """,
        },
    }
    manifest = (SRC / "manifest.m").read_text()
    counters = {
        "view.c": ("view_add_window_node", "insertions"),
        "window_manager.c": ("window_manager_add_managed_window", "mappings"),
    }
    for file, replacements in adapters.items():
        assert manifest.count(f'#include "{file}"') == 1
        source = (SRC / file).read_text()
        for name, body in replacements.items():
            pattern = rf"(^[\w *]+\b{name}\([^\n]*\)\n\{{).*?^\}}"
            source, count = re.subn(pattern, rf"\1 {body} }}", source, flags=re.M | re.S)
            assert count == 1, name
        if file in counters:
            name, counter = counters[file]
            pattern = rf"(^[\w *]+\b{name}\([^\n]*\)\n\{{)"
            source, count = re.subn(pattern, rf"\1 ++{counter};", source, flags=re.M)
            assert count == 1, name
        (out / file).write_text(source)
    (out / "manifest.m").write_text(manifest)
    binary = out / "startup"
    fixture = Path(__file__).parent / "native/c3_startup.m"
    subprocess.run([
        "clang", "-DTESTS", "-DPROFILE=1", "-I", out, "-I", SRC,
        "-fsanitize=address,undefined", "-fno-sanitize-recover=all", fixture,
        "-o", binary, "-F/System/Library/PrivateFrameworks", "-framework", "Carbon",
        "-framework", "Cocoa", "-framework", "CoreServices", "-framework",
        "CoreVideo", "-framework", "SkyLight",
    ], check=True, timeout=90)
    return binary


@pytest.mark.parametrize(("content", "expected"), [
    (None, "none"),
    (b"", "none"),
    (b"yabai -m config manage off", "off"),
    (b"\t/opt/homebrew/bin/yabai\t-m config manage on ; # note\r\n", "on"),
    (b"./bin/yabai -m config manage off", "off"),
    (b"/opt/bin/yabai -m config manage off;\n", "off"),
    (b"yabai -m config manage on\nyabai -m config manage off # last\n", "off"),
    (b"yabai -m config manage off\nyabai -m config manage on\n", "on"),
    (b"echo config manage off\n", "none"),
    (b"echo 'yabai -m config manage off'\n", "none"),
    (b'"yabai -m config manage off"\n', "none"),
    (b"'yabai' -m config manage off\n", "none"),
    (b"yabai -m config manage 'off'\n", "none"),
    (b"yabai -m config manage off#comment\n", "none"),
    (b"yabai -m config manage off; true\n", "none"),
    (b"yabai -m config manage off | cat\n", "none"),
    (b"# yabai -m config manage off\n", "none"),
    (b"/$HOME/yabai -m config manage off\n", "none"),
    (b"yabai -m config manage off # ignored\nyabai -m config manage on && exit\n", "off"),
    (b"yabai -m config manage off\nprintf '%s' 'yabai -m config manage on'\n", "off"),
    (b"if yabai -m config manage off\n", "none"),
    (b"yabai -m config manage off\0unexpected\n", "none"),
    (b"yabai -m config manage off " + b" " * 4096 + b"extra\n", "none"),
    (b"#" * 4095 + b"yabai -m config manage on\n", "none"),
    (b"x" * 8000 + b"\nyabai -m config manage off\n", "off"),
])
def test_literal_scan(startup, tmp_path, content, expected):
    config = tmp_path / "input"
    if content is not None:
        config.write_bytes(content)
    subprocess.run([startup, config, expected], check=True, timeout=10)


@pytest.mark.parametrize("layout", ["bsp", "stack"])
@pytest.mark.parametrize("mode", ["layout_first", "off_first", "on", "override", "wrong_bootstrap", "delayed"])
def test_intermediate_effects(startup, tmp_path, layout, mode):
    config = tmp_path / "input"
    setting = "on" if mode == "on" else "off"
    commands = [f"yabai -m config layout {layout}", f"yabai -m config manage {setting}"]
    if mode == "off_first":
        commands.reverse()
    commands.append("echo config manage on")
    config.write_text("\n".join(commands) + "\n")
    subprocess.run([startup, config, setting, layout, mode], check=True, timeout=10)
