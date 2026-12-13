"""Standalone Foundation tests. Fake launchd, home, clock, account and IPC."""
from pathlib import Path
import subprocess
import sys

import pytest


@pytest.mark.skipif(sys.platform != "darwin", reason="Darwin LaunchAgent property-list contract")
def test_service_guards(tmp_path):
    root = Path(__file__).resolve().parents[1]
    fixture = root/"tests"/"service_guards.m"
    binary = tmp_path/"service & fixture"
    subprocess.run(["xcrun","clang","-O1","-Wall","-Wextra","-Werror","-Wno-unused-function",
                    "-fno-objc-arc","-framework","Foundation",str(fixture),"-o",str(binary)],
                   check=True,timeout=60)
    home = tmp_path/"fake-home"
    home.mkdir(mode=0o700)
    subprocess.run([str(binary),str(home)],check=True,timeout=15)
    assert not list(home.rglob(".yabai-*.tmp"))
