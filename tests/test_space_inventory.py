"""A failed native inventory cannot authorize destructive reconciliation."""
from pathlib import Path
import subprocess


def test_inventory_failure_and_lifetime(tmp_path):
    source = Path(__file__).parent / "portable" / "space_inventory.c"
    binary = tmp_path / "space_inventory"
    subprocess.run(["clang", "-std=c11", "-O1", "-g", "-fsanitize=address,undefined",
                    str(source), "-o", str(binary)], check=True, timeout=60)
    subprocess.run([binary], check=True, timeout=15)
