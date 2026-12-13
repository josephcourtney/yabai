"""Read-only verification of a retained private session and its sibling archive."""
import argparse
import json
from pathlib import Path
import struct
import tarfile
import zlib

from qualification_evidence import (MAX_TIMELINE, MAX_IMAGE_BYTES, MAX_CAPTURE_BYTES,
                                    MAX_CAPTURES, compare_archive, inventory)


def unique(pairs):
    result = dict(pairs)
    if len(result) != len(pairs):
        raise ValueError("duplicate field")
    return result


def invalid(value):
    raise ValueError("non-finite value")


def parse(data):
    obj = json.loads(data, object_pairs_hook=unique, parse_constant=invalid)
    if not isinstance(obj, dict):
        raise ValueError("expected object")
    return obj


def verify_images(root, sizes, visual):
    policy = visual["policy"]
    captures = visual["captures"]
    if (policy not in ("off", "window", "display", "all")
            or not isinstance(captures, list) or len(captures) > MAX_CAPTURES):
        raise ValueError("invalid capture policy or count")
    total = 0
    paths = set()
    for row in captures:
        if row["status"] == "unavailable" and "file" not in row:
            continue
        name = row["file"]
        metadata = row["metadata"]
        kind = metadata["kind"]
        ids = ([metadata["pid"], metadata["window_id"]] if kind == "window"
               else [metadata["display_id"]])
        if (row["status"] != "captured" or row["policy"] != policy or policy == "off"
                or kind != ("display" if policy == "all" else policy)
                or any(type(i) is not int or i <= 0 for i in ids)
                or row["target"] != [kind, *map(str, ids)]
                or not 0 < row["start_ns"] <= row["end_ns"]
                or name in paths or name not in sizes or not name.startswith("screenshots/")
                or not name.endswith(".png") or sizes[name] != row["bytes"]
                or not 0 < sizes[name] <= MAX_IMAGE_BYTES):
            raise ValueError("capture scope mismatch")
        paths.add(name)
        total += sizes[name]
        with (root/name).open("rb") as image:
            header = image.read(24)
        if (len(header) != 24 or header[:16] != b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR"
                or struct.unpack(">II", header[16:]) != (metadata["width"], metadata["height"])
                or not min(metadata["width"], metadata["height"]) > 0):
            raise ValueError("image dimensions mismatch")
        if "annotation" in row:
            annotation = row["annotation"]
            if annotation != name[:-4] + ".svg" or annotation not in sizes:
                raise ValueError("annotation mismatch")
            paths.add(annotation)
    if (total != visual["bytes"] or total > MAX_CAPTURE_BYTES
            or paths != {p for p in sizes if p.startswith("screenshots/")}):
        raise ValueError("capture inventory mismatch")


def verify(root):
    files = inventory(root, private=True)
    sizes = {item["path"]: item["bytes"] for item in files}
    for name, limit in (("manifest.json", 4 << 20), ("report.json", 32 << 20),
                        ("environment.json", 1 << 20), ("timeline.jsonl", MAX_TIMELINE)):
        if not 0 < sizes.get(name, 0) <= limit:
            raise ValueError("missing or oversized evidence")
    if not sizes.get("report.html"):
        raise ValueError("missing review page")
    manifest = parse((root/"manifest.json").read_bytes())
    report = parse((root/"report.json").read_bytes())
    parse((root/"environment.json").read_bytes())
    expected = [f for f in files if f["path"] != "manifest.json"]
    if (type(manifest.get("schema")) is not int or manifest["schema"] != 1
            or manifest.get("files") != expected or not report.get("result")
            or manifest["result"] != report["result"] or manifest["build"] != report.get("build")):
        raise ValueError("manifest mismatch")
    events = 0
    with (root/"timeline.jsonl").open("rb") as timeline:
        for line in timeline:
            if not line.endswith(b"\n"):
                raise ValueError("truncated timeline")
            parse(line)
            events += 1
    visual = report["visual_evidence"]
    verify_images(root, sizes, visual)
    losses = [visual[key] for key in ("timeline_dropped", "captures_dropped")]
    if any(type(n) is not int or n < 0 for n in losses):
        raise ValueError("invalid loss counters")
    compare_archive(root, root.with_name(root.name + ".tar.gz"), files, private=True)
    cleanup = report.get("cleanup", {}).get("result", "unreported")
    for value in (cleanup, report["result"]):
        if value not in ("passed", "failed", "passed_partial_coverage", "unreported", "skipped"):
            raise ValueError("unrecognized outcome")
    return dict(integrity="verified", recorded_result=report["result"],
                cleanup=cleanup,
                events=events, timeline_dropped=losses[0], captures_dropped=losses[1],
                files=len(files), qualification="requires independent review")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    args = parser.parse_args()
    try:
        summary = verify(args.directory)
    except (OSError, ValueError, KeyError, AttributeError, TypeError, EOFError,
            tarfile.TarError, zlib.error, RecursionError, OverflowError) as exc:
        # Keep private filenames, report contents and image metadata off stdout.
        summary = dict(integrity="failed", error=type(exc).__name__)
    print(json.dumps(summary, sort_keys=True))
    return int(summary["integrity"] != "verified")


if __name__ == "__main__":
    raise SystemExit(main())
