"""A failed native inventory cannot authorize destructive reconciliation."""
from pathlib import Path
import subprocess


def test_inventory_failure_and_lifetime(tmp_path):
    source = Path(__file__).parent / "portable" / "space_inventory.c"
    binary = tmp_path / "space_inventory"
    process = (source.parents[2]/"src/process_manager.c").read_text()
    start = process.index("uint64_t process_manager_active_space_for_psn(")
    (tmp_path/"process_space.inc").write_text(process[start:process.index("\n}",start)+2])
    subprocess.run(["clang", "-I", tmp_path, "-std=c11", "-O1", "-g", "-fsanitize=address,undefined",
                    str(source), "-o", str(binary)], check=True, timeout=60)
    subprocess.run([binary], check=True, timeout=15)
