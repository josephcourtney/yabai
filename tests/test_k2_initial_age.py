"""Synthetic owner, monotonic clock and membership reads. No AX or desktop."""
from pathlib import Path
import subprocess


def test_initial_inventory_age(tmp_path):
    src = Path(__file__).resolve().parents[1]/"src"
    code = (src/"event_loop.c").read_text()
    body = code[code.index("static bool application_initial_accept("):code.index("static void r1_application_rejected(")]
    (tmp_path/"initial.inc").write_text(body)
    binary = tmp_path/"initial"
    subprocess.run(["clang","-std=c11","-Wall","-Wextra","-Werror","-I",src,"-I",tmp_path,
                    "-O1","-fsanitize=address,undefined","-fno-sanitize-recover=all",
                    Path(__file__).parent/"portable/k2_initial_age.c","-o",binary],check=True,timeout=30)
    subprocess.run([binary],check=True,timeout=10)
