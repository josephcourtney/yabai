#!/usr/bin/env python3
"""Read-only C2 transport qualification against an already verified test daemon."""
import argparse
import concurrent.futures
import json
import os
from pathlib import Path
import pwd
import socket
import struct
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
SOCKET = f"/tmp/yabai_{pwd.getpwuid(os.geteuid()).pw_name}.socket"
TOKEN = b"__yabai_ipc2\0"
MAGIC = 0x32425959
LIMIT = 8 * 1024 * 1024


def exchange(body, *, declared=None, framed=False, half_close=True):
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as sock:
        sock.settimeout(12)
        sock.connect(SOCKET)
        sock.sendall(struct.pack("=i", len(body) if declared is None else declared) + body)
        if half_close:
            sock.shutdown(socket.SHUT_WR)
        reply = bytearray()
        while True:
            chunk = sock.recv(65536)
            if not chunk:
                break
            reply += chunk
            if len(reply) > LIMIT + 8:
                raise AssertionError("oversized reply")
    if framed:
        assert len(reply) >= 8, "missing framed completion"
        magic, size = struct.unpack("=II", reply[:8])
        assert magic == MAGIC and len(reply) == size + 8
        return bytes(reply[8:])
    return bytes(reply)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    subprocess.run(["python3", str(ROOT / "scripts/qualify_runtime.py"), "running"], check=True)
    report = {"head": subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip(),
              "status": "incomplete", "cases": []}

    def check(name, fn):
        start = time.monotonic()
        try:
            fn()
        except Exception as exc:
            report["cases"].append({"name": name, "pass": False, "error": str(exc)})
            raise
        report["cases"].append({"name": name, "pass": True, "seconds": time.monotonic()-start})

    def query():
        out = exchange(TOKEN + b"query\0--displays\0id\0\0", framed=True)
        assert isinstance(json.loads(out), list)

    def legacy():
        assert isinstance(json.loads(exchange(b"query\0--spaces\0id\0\0")), list)

    def malformed(body, declared=None, framed=False):
        out = exchange(body, declared=declared, framed=framed)
        assert out.startswith(b"\x07")

    def slow_peer():
        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as sock:
            sock.settimeout(3)
            sock.connect(SOCKET)
            sock.sendall(struct.pack("=i", 50))
            start = time.monotonic()
            # One slow peer must not hold the state owner or all I/O workers.
            query()
            sock.sendall(b"q")
            time.sleep(1.15)
            out = sock.recv(1024)
            assert out.startswith(b"\x07")
            assert time.monotonic() - start < 3
        query()

    def concurrent_queries():
        with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:
            list(pool.map(lambda _: query(), range(12)))

    try:
        check("framed_read_only_query", query)
        check("candidate_cli_query", lambda: json.loads(subprocess.check_output([str(ROOT / "bin/yabai"), "-m", "query", "--windows", "id"], timeout=15)))
        check("legacy_read_only_query", legacy)
        check("negative_length", lambda: malformed(b"", -1))
        check("oversize_length", lambda: malformed(b"", 1024*1024+1))
        check("truncated_body", lambda: malformed(b"q", 10))
        check("missing_terminator", lambda: malformed(b"query\0x"))
        check("early_terminator", lambda: malformed(b"query\0\0extra\0\0"))
        check("unknown_domain", lambda: malformed(TOKEN + b"not_a_domain\0\0", framed=True))
        check("slow_peer_and_independent_query", slow_peer)
        check("concurrent_queries", concurrent_queries)
        check("recovery_query", query)
        sa = subprocess.run([str(ROOT / "bin/yabai"), "--check-sa"], capture_output=True, text=True, timeout=5)
        report["sa_status"] = {"exit": sa.returncode, "message": sa.stdout.strip()}
        report["sa_mutations_exercised"] = False
        report["status"] = "passed"
    finally:
        # User-chosen path, private mode, atomic replace.
        with tempfile.NamedTemporaryFile("w", dir=args.output.parent, delete=False) as f:
            os.fchmod(f.fileno(), 0o600)
            json.dump(report, f, indent=2)
            temp = f.name
        os.replace(temp, args.output)
    print(f"C2 transport: {len(report['cases'])} checks passed: {args.output}")


if __name__ == "__main__":
    main()
