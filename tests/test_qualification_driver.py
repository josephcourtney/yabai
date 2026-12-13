"""Compile the native driver with synthetic CG input and no UI invocation."""
from pathlib import Path
import subprocess
import sys
import pytest


@pytest.mark.skipif(sys.platform!="darwin", reason="requires Apple frameworks")
def test_driver_inventory(tmp_path):
    binary = tmp_path/"driver"
    subprocess.run(["xcrun","clang","-Wall","-Wextra","-fobjc-arc","-fsanitize=address,undefined",
                    "-fno-sanitize-recover=all",Path(__file__).parent/"native/qualification_driver.m",
                    "-framework","Cocoa","-framework","ApplicationServices","-framework","CoreGraphics",
                    "-o",binary],check=True,timeout=45)
    subprocess.run([binary],check=True,timeout=10)
