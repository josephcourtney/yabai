"""Private, bounded qualification artifacts. Optional evidence cannot authorize UI actions."""
from __future__ import annotations

import hashlib
import html
import json
import math
import os
from pathlib import Path
import stat
import subprocess
import tarfile
import tempfile
import time

MAX_FILES = 1024
MAX_BUNDLE_BYTES = 256 * 1024 * 1024
MAX_IMAGE_BYTES = 64 * 1024 * 1024
MAX_CAPTURE_BYTES = 128 * 1024 * 1024
MAX_CAPTURES = 48
MAX_TIMELINE = 4 * 1024 * 1024


def atomic_text(path, value):
    fd, name = tempfile.mkstemp(prefix=".evidence-", dir=path.parent)
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as f:
            f.write(value)
            f.flush()
            os.fsync(f.fileno())
        os.replace(name, path)
    finally:
        Path(name).unlink(missing_ok=True)


def json_write(path, value):
    atomic_text(path, json.dumps(value, indent=2, sort_keys=True, allow_nan=False) + "\n")


def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


class Evidence:
    def __init__(self, root, helper, policy="window", *, execute=subprocess.run):
        self.root, self.helper, self.policy = Path(root), Path(helper), policy
        self.execute = execute
        self.images = []
        self.bytes = 0
        self.dropped_events = 0
        self.timeline = self.root / "timeline.jsonl"
        self.capture_dir = self.root / "screenshots"
        self.capture_dir.mkdir(mode=0o700)

    def event(self, row):
        payload = json.dumps(row, sort_keys=True, allow_nan=False) + "\n"
        if (self.timeline.stat().st_size if self.timeline.exists() else 0) + len(payload.encode()) > MAX_TIMELINE:
            self.dropped_events += 1
            return
        with self.timeline.open("a", encoding="utf-8") as f:
            f.write(payload)

    def probe(self):
        if self.policy == "off":
            return {"available": False, "reason": "disabled"}
        if not self.helper.is_file():
            return {"available": False, "reason": "capture helper not built"}
        try:
            p = self.execute([str(self.helper), "probe"], capture_output=True, text=True, timeout=3)
            if p.returncode:
                raise ValueError("capture probe failed")
            result = json.loads(p.stdout)
            return {**result, "available": bool(result.get("authorized") and result.get("supported"))}
        except (OSError, ValueError, subprocess.SubprocessError) as e:
            return {"available": False, "reason": str(e)[:200]}

    def _record(self, item):
        self.images.append(item)
        self.event({"kind": "capture", **item})
        return item

    def capture(self, stage, *, pid=None, windows=(), context=None):
        """Collect only supplied independently verified fixture window identities.

        Display mode selects the unique display intersecting the target window
        most strongly; all mode is explicitly authorized. No broad fallback.
        Caller revalidates fixture scope before subsequent UI input.
        """
        if self.policy == "off":
            return []
        if len(self.images) >= MAX_CAPTURES:
            return []
        probe = self.probe()
        base = {"stage": stage, "context": context or {}, "policy": self.policy}
        if not probe.get("available"):
            return [self._record({**base, "status": "unavailable", "reason": probe.get("reason", "permission or OS unavailable")})]
        targets = []
        if self.policy == "window":
            targets = [("window", str(pid), str(w["id"])) for w in windows
                       if isinstance(pid, int) and pid > 0 and isinstance(w.get("id"), int) and w["id"] > 0]
        elif self.policy == "all":
            targets = [("display", str(d["id"])) for d in probe.get("displays", [])]
        elif self.policy == "display" and windows:
            target = display_for_window(windows[0].get("frame"), probe.get("displays", []))
            if target is not None:
                targets = [("display", str(target))]
        elif self.policy == "display" and len(probe.get("displays", [])) == 1:
            targets = [("display", str(probe["displays"][0]["id"]))]
        if not targets:
            return [self._record({**base, "status": "unavailable", "reason": "no exact authorized target"})]
        result = []
        for target in targets:
            if len(self.images) >= MAX_CAPTURES or self.bytes >= MAX_CAPTURE_BYTES:
                break
            path = self.capture_dir / f"{len(self.images)+1:04d}.png"
            item = {**base, "target": target, "start_ns": time.monotonic_ns(), "wall_ns": time.time_ns()}
            try:
                p = self.execute([str(self.helper), *target, str(path)], capture_output=True, text=True, timeout=8)
                if p.returncode:
                    raise ValueError((p.stderr or "capture failed")[:200])
                metadata = json.loads(p.stdout)
                if metadata.get("kind") != target[0]:
                    raise ValueError("capture scope mismatch")
                if target[0] == "window" and (metadata.get("pid"), metadata.get("window_id")) != (int(target[1]), int(target[2])):
                    raise ValueError("window/PID mismatch")
                if target[0] == "display" and metadata.get("display_id") != int(target[1]):
                    raise ValueError("display mismatch")
                st = path.lstat()
                if not stat.S_ISREG(st.st_mode) or st.st_nlink != 1 or not 0 < st.st_size <= MAX_IMAGE_BYTES or self.bytes + st.st_size > MAX_CAPTURE_BYTES:
                    raise ValueError("image exceeded capture budget or was not a private regular file")
                with path.open("rb") as f:
                    if f.read(8) != b"\x89PNG\r\n\x1a\n":
                        raise ValueError("invalid PNG signature")
                path.chmod(0o600)
                self.bytes += st.st_size
                item.update(status="captured", file=str(path.relative_to(self.root)), bytes=st.st_size,
                            metadata=metadata)
            except (OSError, ValueError, KeyError, subprocess.SubprocessError) as e:
                path.unlink(missing_ok=True)
                item.update(status="unavailable", reason=str(e)[:200])
            item["end_ns"] = time.monotonic_ns()
            item["latency_ms"] = (item["end_ns"]-item["start_ns"])/1e6
            result.append(self._record(item))
        return result

    def finalize(self, report, *, archive=True):
        report["visual_evidence"] = {"policy": self.policy, "captures": self.images,
                                     "bytes": self.bytes, "timeline_dropped": self.dropped_events,
                                     "capture_limit_reached": len(self.images) >= MAX_CAPTURES or self.bytes >= MAX_CAPTURE_BYTES,
                                     "helper_sha256": digest(self.helper) if self.helper.is_file() else None}
        json_write(self.root/"report.json", report)
        atomic_text(self.root/"report.html", render_report(report))
        files = inventory(self.root, exclude={"manifest.json"})
        json_write(self.root/"manifest.json", {"schema": 1, "result": report.get("result"),
                   "build": report.get("build"), "files": files,
                   "privacy": "local private evidence; inspect pixels before sharing"})
        if archive:
            return archive_directory(self.root)
        return None


def display_for_window(frame, displays):
    if not valid_rect(frame):
        return None
    x, y, w, h = frame
    scores = []
    for d in displays:
        if not valid_rect(d.get("bounds")):
            continue
        a,b,c,e = d["bounds"]
        area = max(0, min(x+w,a+c)-max(x,a))*max(0,min(y+h,b+e)-max(y,b))
        if area > 0:
            scores.append((area,d["id"]))
    scores.sort(reverse=True)
    return scores[0][1] if scores and (len(scores)==1 or scores[0][0]>scores[1][0]) else None


def valid_rect(r):
    return isinstance(r,(list,tuple)) and len(r)==4 and all(isinstance(v,(int,float)) and math.isfinite(v) for v in r) and r[2]>0 and r[3]>0


def inventory(root, *, exclude=()):
    """Never include symlinks, hardlinks, devices or unbounded evidence."""
    result, total = [], 0
    for path in sorted(root.rglob("*")):
        rel = path.relative_to(root).as_posix()
        if rel in exclude:
            continue
        st = path.lstat()
        if stat.S_ISDIR(st.st_mode):
            continue
        if not stat.S_ISREG(st.st_mode) or st.st_nlink != 1:
            raise ValueError(f"unsafe evidence path: {rel}")
        total += st.st_size
        if len(result)>=MAX_FILES or total>MAX_BUNDLE_BYTES:
            raise ValueError("evidence archive budget exceeded")
        result.append({"path": rel, "bytes": st.st_size, "sha256": digest(path)})
    return result


def archive_directory(root):
    files = inventory(root)
    destination = root.with_name(root.name + ".tar.gz")
    if destination.exists() or destination.is_symlink():
        raise FileExistsError(destination)
    fd, name = tempfile.mkstemp(prefix=".qualification-", dir=root.parent)
    os.close(fd)
    tmp = Path(name)
    try:
        with tarfile.open(tmp, "w:gz") as tar:
            for item in files:
                path = root/item["path"]
                # Never let tar recursively traverse directories or dereference links.
                tar.add(path, arcname=f"{root.name}/{item['path']}", recursive=False)
        # Atomic no-overwrite publication in the same directory.
        os.link(tmp, destination)
        return destination
    finally:
        tmp.unlink(missing_ok=True)


def render_report(report):
    esc = lambda v: html.escape(str(v), quote=True)
    phases = "".join(f"<tr><td>{esc(k)}</td><td>{esc(v.get('result','unknown'))}</td></tr>"
                     for k,v in report.get("phases", {}).items())
    images = "".join(f"<li>{esc(i['stage'])}: {esc(i['status'])} " +
                     (f"<a href='{esc(i['file'])}'>PNG</a>" if i.get("file") else esc(i.get("reason",""))) +
                     "</li>" for i in report.get("visual_evidence",{}).get("captures",[]))
    return ("<!doctype html><html lang='en'><meta charset='utf-8'><title>Qualification report</title>"
            "<style>body{font:16px system-ui;max-width:900px;margin:3em auto;padding:0 1em}"
            "td,th{padding:.5em 1em;border-bottom:1px solid #aaa;text-align:left}pre{white-space:pre-wrap}</style>"
            f"<h1>Qualification: {esc(report.get('result'))}</h1>"
            f"<p>{esc(report.get('failure_class',''))} {esc(report.get('error',''))}</p>"
            "<h2>Phases</h2><table><tr><th>Phase</th><th>Result</th></tr>"+phases+
            "</table><h2>Visual evidence</h2><p>Private pixels; inspect before sharing.</p><ul>"+images+
            "</ul><h2>Structured evidence</h2><p><a href='report.json'>Report</a> · "
            "<a href='manifest.json'>Manifest</a> · <a href='timeline.jsonl'>Timeline</a></p></html>")
