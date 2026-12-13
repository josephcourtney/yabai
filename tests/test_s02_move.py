"""Compile only the Space move path. No payload constructor or private symbols."""
from pathlib import Path
import subprocess
import sys

import pytest


@pytest.mark.skipif(sys.platform != "darwin", reason="requires Foundation and dispatch")
def test_move_owner_and_observations(tmp_path):
    src = Path(__file__).resolve().parents[1] / "src/osax"
    source = (src / "payload.m").read_text()
    chunks = []
    for start, stop in [
        ("static bool space_move_available;", "static void init_instances()"),
        ("static inline id get_ivar_value(", "static inline id space_for_display_with_id("),
        ("struct space_move_request {", "typedef void (*remove_space_call)"),
        ("static uint32_t payload_attributes(void)", "static void do_handshake("),
    ]:
        chunks.append(source[source.index(start):source.index(stop)])
    case = source[source.index("case SA_OPCODE_SPACE_MOVE:"):source.index("case SA_OPCODE_WINDOW_MOVE:")]
    assert "space_move_available = space_move_capable();" in source
    chunks.append("static unsigned char perform(char *message, uint64_t deadline) {"
                  "switch (*message++) {" + case + "default: abort(); }}")
    body = "\n".join(chunks)
    assert "constructor" not in body and "load_payload" not in body
    (tmp_path / "move.inc").write_text(body)
    binary = tmp_path / "owner"
    fixture = Path(__file__).parent / "native/s02_move.m"
    subprocess.run([
        "clang", "-Wall", "-Wextra", "-Werror", "-I", str(src), "-I", str(tmp_path),
        "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-framework", "Foundation",
        str(fixture), "-o", str(binary),
    ], check=True, timeout=60)
    subprocess.run([binary], check=True, timeout=15)
