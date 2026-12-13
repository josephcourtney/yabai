"""No daemon. Every case runs in a fresh helper, including intentional overload."""
from pathlib import Path
import subprocess
import sys

import pytest


@pytest.fixture(scope="module",params=["address,undefined","thread"])
def dispatch(tmp_path_factory,request):
    if sys.platform != "darwin":
        pytest.skip("native Foundation and dispatch semaphores")
    root = Path(__file__).resolve().parents[1]
    src = root / "src"
    out = tmp_path_factory.mktemp("dispatcher")
    loop = (src / "event_loop.c").read_text()
    ipc = (src / "message.c").read_text()
    process = (src / "process_manager.c").read_text()
    # Include the source ranges verbatim. Keep unrelated model/OS handlers out.
    (out / "ownership.inc").write_text(
        loop[loop.index("struct window_refresh_event {"):loop.index("static EVENT_HANDLER(WINDOW_CREATED)")]
        + process[process.index("void process_retain("):]
        + ipc[ipc.index("static unsigned message_outstanding;"):ipc.index("static int message_reply_write(")]
        + ipc[ipc.index("static struct message_request *message_request_create("):ipc.index("static void message_format_reply(")]
        + ipc[ipc.index("void message_request_reject("):ipc.index("void message_request_execute(")])
    (out / "dispatch.inc").write_text(loop[loop.index("static inline bool event_loop_can_coalesce("):])
    binary = out / "dispatch"
    subprocess.run([
        "clang", "-Wall", "-Wextra", "-Werror", "-O1", "-I", src, "-I", out,
        f"-fsanitize={request.param}", "-fno-sanitize-recover=all",
        root / "tests/native/c1_dispatch.m", "-o", binary, "-framework", "Foundation",
    ], check=True, timeout=45)
    return binary


@pytest.mark.parametrize("mode", ["reserve", "hole", "motion", "wake", "continuous", "overflow", "owner-overflow"])
def test_owner_dispatch(dispatch, mode):
    result = subprocess.run([dispatch, mode], capture_output=True, timeout=15)
    overload = mode in {"overflow", "owner-overflow"}
    assert result.returncode == (75 if overload else 0), result.stderr
    assert result.stdout == (b"critical queue full\n" if overload else b"")
    assert b"Sanitizer" not in result.stderr


def test_prior_overload(dispatch,tmp_path):
    def run(mode, code=0):
        result = subprocess.run([dispatch,mode,tmp_path],capture_output=True,timeout=15)
        assert result.returncode == code, result.stderr
        assert b"Sanitizer" not in result.stderr
        return result.stdout
    def read():
        return tuple(map(int,run("record").split()))
    assert read() == (0,0,0)
    path = tmp_path/"critical-overflow.v1"
    assert path.stat().st_size == 8 and path.stat().st_mode & 0o777 == 0o600
    assert run("overflow",75)==b"critical queue full\n"
    count, ordinal, owner = read()
    assert count == 1 and ordinal > 0 and owner == 0
    run("reserve")
    assert read() == (1,ordinal,0)
    run("owner-overflow",75)
    assert read() == (2,ordinal,1)
    run("contend")
    count, ordinal, owner = read()
    assert count == 3 and ordinal < 64 and owner == ordinal%2
    path.write_bytes((0x5941FFFFFFFF0000).to_bytes(8,sys.byteorder))
    run("overflow",75)
    assert read()[0] == (1<<32)-1


@pytest.mark.parametrize("fault", ["empty","unknown","symlink","hardlink","public","parent","pipe"])
def test_overload_without_record(dispatch,tmp_path,fault):
    folder = tmp_path/"run"
    folder.mkdir(mode=0o700)
    path = folder/"critical-overflow.v1"
    other = tmp_path/"keep"
    other.write_bytes((0x5941000000000000).to_bytes(8,sys.byteorder))
    other.chmod(0o600)
    before = other.read_bytes()
    if fault == "symlink":
        path.symlink_to(other)
    elif fault == "hardlink":
        path.hardlink_to(other)
    elif fault == "pipe":
        import os
        os.mkfifo(path,mode=0o600)
    else:
        path.write_bytes({"empty":b"", "unknown":b"not ours"}.get(fault,before))
        path.chmod(0o644 if fault=="public" else 0o600)
        if fault=="parent":
            folder.chmod(0o755)
    original = path.read_bytes() if fault!="pipe" else None
    result = subprocess.run([dispatch,"overflow",folder],capture_output=True,timeout=15)
    assert result.returncode==75 and result.stdout==b"critical queue full\n"
    assert other.read_bytes()==before
    if fault!="pipe":
        assert path.read_bytes()==original
