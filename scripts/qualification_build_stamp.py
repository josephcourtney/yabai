#!/usr/bin/env python3
"""Stamp a signed yabai build and verify exact qualification provenance.

The stamp is written by `just build` after signing. Qualification refuses
unknown/stale binaries, changed tracked sources, or modified binary bytes.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import platform
import stat
import tempfile
from pathlib import Path
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
BINARY = ROOT / "bin" / "yabai"
STAMP = ROOT / "bin" / "qualification-build.json"


def git(*args: str) -> str:
    return subprocess.run(
        ["git", "-C", str(ROOT), *args],
        capture_output=True, text=True, check=True, timeout=15,
    ).stdout.strip()


def fingerprint(binary: Path = BINARY) -> str:
    hasher = hashlib.sha256()
    with binary.open("rb") as stream:
        while block := stream.read(1024 * 1024):
            hasher.update(block)
    return hasher.hexdigest()


def tracked_changes() -> bool:
    return bool(git("status", "--porcelain", "--untracked-files=no"))


def build_record(head: str, sha256: str, dirty: bool) -> dict:
    return {"commit": head, "binary_sha256": sha256, "tracked_dirty": dirty}


def record_issues(record: object, head: str, sha256: str, dirty: bool) -> list[str]:
    if not isinstance(record, dict):
        return ["invalid qualification build record"]
    problems = []
    if record.get("commit") != head:
        problems.append("binary stamp does not match checked-out HEAD")
    if record.get("binary_sha256") != sha256:
        problems.append("signed binary hash does not match build stamp")
    if record.get("tracked_dirty") is not False:
        problems.append("build was stamped with modified tracked files")
    if dirty:
        problems.append("tracked files have changed since checkout")
    return problems


SUITE = "qualification-suite.json"
APP = Path("FloatQualification.app")
FIXTURE = APP / "Contents/MacOS/float-fixture"
HELPERS = ("diagnostic-observer", "qualification-ui-driver", "qualification-capture")


def clean_revision() -> str:
    if git("status", "--porcelain", "--untracked-files=normal"):
        raise ValueError("qualification suite requires a clean checkout including untracked inputs")
    return git("rev-parse", "HEAD")


def checked(path: Path, *, executable=False, directory=False) -> Path:
    info = path.lstat()
    kind = stat.S_ISDIR if directory else stat.S_ISREG
    if (not kind(info.st_mode) or info.st_uid != os.getuid() or info.st_mode & 0o022
            or (not directory and info.st_nlink != 1)
            or (executable and not info.st_mode & stat.S_IXUSR)):
        raise ValueError(f"unsafe suite input {path}")
    return path


def daemon_identity(folder: Path, head: str) -> str:
    stamp = checked(folder / STAMP.name)
    if stamp.stat().st_size > 4096:
        raise ValueError("oversized daemon stamp")
    digest = fingerprint(checked(folder / BINARY.name, executable=True))
    issues = record_issues(json.loads(stamp.read_bytes()), head, digest, False)
    if issues:
        raise ValueError("; ".join(issues))
    return digest


def suite(build: bool) -> None:
    head = clean_revision()
    folder = checked(ROOT / "bin", directory=True)
    manifest = folder / SUITE
    daemon = daemon_identity(folder, head)
    if build:
        for path in (*HELPERS, APP, SUITE):
            if os.path.lexists(folder / path):
                raise ValueError("existing suite outputs, run just build first")
        subprocess.run(["just", "build-diagnostic-observer", "build-qualification-helpers",
                        "build-float-fixture"], cwd=ROOT, timeout=180, check=True)

    for directory in (APP, APP / "Contents", FIXTURE.parent):
        checked(folder / directory, directory=True)
    artifacts = (BINARY.name, *HELPERS, str(FIXTURE))
    hashes = {}
    for name in artifacts:
        path = checked(folder / name, executable=True)
        target = folder / APP if name == str(FIXTURE) else path
        subprocess.run(["/usr/bin/codesign", "--verify", "--strict", str(target)],
                       check=True, timeout=15)
        hashes[name] = fingerprint(path)
    if clean_revision() != head or daemon != hashes[BINARY.name] or daemon_identity(folder, head) != daemon:
        raise ValueError("checkout or daemon changed during verification")
    record = {"commit": head, "machine": platform.machine(), "macOS": platform.mac_ver()[0],
              "kernel": platform.release(), "sha256": hashes}
    data = (json.dumps(record, indent=2, sort_keys=True) + "\n").encode()
    if build:
        with tempfile.NamedTemporaryFile(dir=folder, delete=False) as stream:
            temporary = Path(stream.name)
            stream.write(data)
        try:
            os.replace(temporary, manifest)
        finally:
            temporary.unlink(missing_ok=True)
    elif checked(manifest).stat().st_size != len(data) or manifest.read_bytes() != data:
        raise ValueError("suite identity mismatch")
    print(f"Verified signed suite at {head} in {manifest}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("write", "verify", "suite-build", "suite-verify"))
    args = parser.parse_args()
    try:
        if args.mode.startswith("suite-"):
            suite(args.mode == "suite-build")
            return 0
        if not BINARY.is_file():
            raise ValueError(f"binary missing: {BINARY}")
        head = git("rev-parse", "HEAD")
        sha256 = fingerprint()
        dirty = tracked_changes()
        if args.mode == "write":
            record = build_record(head, sha256, dirty)
            STAMP.write_text(json.dumps(record, indent=2) + "\n")
            print(f"Build stamp: HEAD={head[:12]} SHA256={sha256[:16]} "
                  f"tracked_dirty={dirty}")
            if dirty:
                print("WARNING: dirty build cannot pass qualification", file=sys.stderr)
            return 0

        if not STAMP.is_file():
            raise ValueError("build stamp missing; run just build after checkout")
        try:
            record = json.loads(STAMP.read_text())
        except (ValueError, OSError) as exc:
            raise ValueError("build stamp is unreadable or invalid") from exc
        issues = record_issues(record, head, sha256, dirty)
        if issues:
            raise ValueError("; ".join(issues) + "; run just build from clean checkout")
        print(f"Build provenance: HEAD={head[:12]} SHA256={sha256[:16]} verified")
        return 0
    except (ValueError, OSError, subprocess.SubprocessError, RecursionError) as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
