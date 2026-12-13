"""Run the owner handlers on counted local objects. No GUI APIs or daemon."""
from pathlib import Path
import subprocess

def test_creation_identity(tmp_path):
    src = Path(__file__).resolve().parents[1]/"src"
    loop = (src/"event_loop.c").read_text()
    app = (src/"application.c").read_text()
    body = app[app.index("bool application_read_window_id("):app.index("struct application *application_create(")]
    body += loop[loop.index("struct window_creation_job {"):loop.index("static dispatch_queue_t window_creation_worker;")]
    body += loop[loop.index("static struct window_creation_job *window_creation_pending;"):loop.index("static bool window_creation_claims(")]
    body += loop[loop.index("static EVENT_HANDLER(WINDOW_CREATION_RESULT)"):loop.index("// Explicit --refresh is the sole producer")]
    (tmp_path/"handlers.inc").write_text(body)
    binary = tmp_path/"identity"
    subprocess.run(["clang","-std=c11","-Wall","-Wextra","-Werror","-Wno-unused-variable",
                    "-I",src,"-I",tmp_path,"-O1","-g","-fsanitize=address,undefined","-fno-sanitize-recover=all",
                    Path(__file__).parent/"portable/k2_creation_identity.c","-o",binary],check=True,timeout=30)
    subprocess.run([binary],check=True,timeout=10)
