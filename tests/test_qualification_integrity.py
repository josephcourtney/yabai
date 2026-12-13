import gzip
import json
from pathlib import Path
import sys
import tarfile

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"scripts"))
import qualification_evidence as evidence
import verify_qualification as review


@pytest.fixture
def run(tmp_path):
    root = tmp_path / ("session" * 16)
    root.mkdir(mode=0o700)
    ev = evidence.Evidence(root, tmp_path/"missing")
    ev.event({"phase": "prepare"})
    ev.timeline.chmod(0o600)
    ev.dropped_events = 2
    ev.dropped_captures = 1
    archive = ev.finalize({"result": "passed_partial_coverage", "cleanup": {"result": "failed"},
                           "build": {"commit": "test"}})
    return root, archive


def test_integrity_is_independent_of_outcome(run):
    root, _ = run
    assert review.verify(root) == dict(integrity="verified", recorded_result="passed_partial_coverage",
            cleanup="failed", events=1, timeline_dropped=2, captures_dropped=1, files=5,
            qualification="requires independent review")


@pytest.mark.parametrize("damage", ["crc", "truncate", "trailing", "digest", "duplicate",
                                    "hardlink", "symlink", "extension", "public", "header"])
def test_bad_archive(run, damage, monkeypatch, capsys):
    root, archive = run
    raw = archive.read_bytes()
    content = gzip.decompress(raw)
    if damage == "crc":
        raw = raw[:-8] + bytes([raw[-8] ^ 1]) + raw[-7:]
    elif damage == "truncate":
        raw = raw[:-2]
    elif damage == "trailing":
        raw += gzip.compress(b"hidden")
    elif damage == "digest":
        raw = gzip.compress(content.replace(b"prepare", b"changed"))
    elif damage == "duplicate":
        raw = gzip.compress(content[:2048] + content)
    elif damage == "public":
        archive.chmod(0o644)
    elif damage == "header":
        raw = gzip.compress(b"x" + content[1:])
    else:
        info = tarfile.TarInfo("hidden")
        info.type = {"hardlink":tarfile.LNKTYPE, "symlink":tarfile.SYMTYPE,
                     "extension":tarfile.XHDTYPE}[damage]
        info.size = 1 << 30
        raw = gzip.compress(info.tobuf() + content)
    archive.write_bytes(raw)
    monkeypatch.setattr(sys, "argv", ["verify", str(root)])
    assert review.main() == 1
    output = capsys.readouterr().out
    assert "hidden" not in output and str(root) not in output
    assert json.loads(output)["integrity"] == "failed"


@pytest.mark.parametrize("damage", ["public", "missing", "edited", "report", "build", "link", "extra"])
def test_changed_local_evidence(run, damage):
    root, archive = run
    page = root/"report.html"
    if damage == "public":
        page.chmod(0o644)
    elif damage == "missing":
        page.unlink()
    elif damage == "edited":
        page.write_bytes(b"x" * page.stat().st_size)
    elif damage in ("report", "build"):
        manifest = root/"manifest.json"
        data = json.loads(manifest.read_bytes())
        data["result" if damage == "report" else "build"] = "passed"
        evidence.json_write(manifest, data)
        archive.unlink()
        evidence.archive_directory(root)
    elif damage == "link":
        (root/"extra").symlink_to(page)
    else:
        evidence.atomic_text(root/"extra", "x")
    with pytest.raises(ValueError):
        review.verify(root)


def test_failed_readback_prevents_publication(tmp_path, monkeypatch):
    root = tmp_path/"run"
    root.mkdir(mode=0o700)
    ev = evidence.Evidence(root, tmp_path/"missing")
    def refuse(*args):
        raise ValueError("readback")
    monkeypatch.setattr(evidence, "compare_archive", refuse)
    with pytest.raises(ValueError, match="readback"):
        ev.finalize({"result":"passed"})
    assert json.loads((root/"report.json").read_bytes())["result"] == "failed"
    assert list(tmp_path.iterdir()) == [root]


def test_directory_budget_includes_empty_folders(tmp_path, monkeypatch):
    monkeypatch.setattr(evidence, "MAX_FILES", 1)
    for i in range(3):
        (tmp_path/str(i)).mkdir()
    with pytest.raises(ValueError, match="entry budget"):
        evidence.inventory(tmp_path)


@pytest.mark.parametrize("damage", ["scope", "wid", "dimensions", "timing", "unexpected", "duplicate"])
def test_capture_review(tmp_path, damage):
    folder = tmp_path/"screenshots"
    folder.mkdir()
    image = folder/"0001.png"
    image.write_bytes(b"\x89PNG\r\n\x1a\n\0\0\0\rIHDR\0\0\0\1\0\0\0\2")
    row = dict(status="captured", policy="window", file="screenshots/0001.png",
               metadata=dict(kind="window", pid=1, window_id=2, width=1, height=2),
               target=["window", "1", "2"], start_ns=4, end_ns=5, bytes=24)
    visual = dict(policy="window", captures=[row], bytes=24)
    sizes = {row["file"]:24}
    review.verify_images(tmp_path, sizes, visual)
    if damage == "scope":
        visual["policy"] = "off"
    elif damage == "wid":
        row["target"][2] = "3"
    elif damage == "dimensions":
        row["metadata"]["width"] = 2
    elif damage == "timing":
        row["end_ns"] = 3
    elif damage == "unexpected":
        sizes["screenshots/other.png"] = 24
    else:
        visual["captures"].append(row)
        visual["bytes"] = 48
    with pytest.raises(ValueError):
        review.verify_images(tmp_path, sizes, visual)
