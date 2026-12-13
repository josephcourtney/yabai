"""Private, bounded qualification artifacts. Optional evidence cannot authorize UI actions."""
from __future__ import annotations

import gzip
import hashlib
import html
import io
import json
import math
import os
import platform
from pathlib import Path
import stat
import subprocess
import tarfile
import tempfile
import time

from qualification_guidance import unique_fields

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
    def __init__(self, root, helper, policy="off", *, execute=subprocess.run):
        self.root, self.helper, self.policy = Path(root), Path(helper), policy
        self.execute = execute
        self.images = []
        self.bytes = 0
        self.dropped_events = 0
        self.dropped_captures = 0
        self.capture_disabled_reason = None
        self.timeline = self.root / "timeline.jsonl"
        self.capture_dir = self.root / "screenshots"
        self.capture_dir.mkdir(mode=0o700)

    def event(self, row):
        try:
            payload = json.dumps(row, sort_keys=True, allow_nan=False) + "\n"
            if (self.timeline.stat().st_size if self.timeline.exists() else 0) + len(payload.encode()) > MAX_TIMELINE:
                self.dropped_events += 1
                return
            with self.timeline.open("a", encoding="utf-8") as f:
                f.write(payload)
        except (OSError, ValueError, TypeError):
            # Evidence IO must not prevent guarded cleanup or change a verdict.
            self.dropped_events += 1

    def probe(self):
        if self.policy == "off":
            return {"available": False, "reason": "disabled"}
        if self.capture_disabled_reason:
            return {"available": False, "reason": self.capture_disabled_reason}
        if not self.helper.is_file():
            return {"available": False, "reason": "capture helper not built"}
        try:
            p = self.execute([str(self.helper), "probe"], capture_output=True, text=True, timeout=3)
            if p.returncode < 0:
                self.capture_disabled_reason=f"capture probe terminated by signal {-p.returncode}; disabled for this run"
                raise ValueError(self.capture_disabled_reason)
            if p.returncode:
                raise ValueError(f"capture probe exited {p.returncode}")
            result = json.loads(p.stdout, object_pairs_hook=unique_fields)
            if not isinstance(result, dict):
                raise ValueError("invalid probe")
            displays = result.get("displays", [])
            if (not isinstance(displays,list) or len(displays)>32
                    or any(not isinstance(d,dict) or type(d.get("id")) is not int
                           or not 0 < d["id"] < 2**32 or not valid_rect(d.get("bounds")) for d in displays)
                    or len({d["id"] for d in displays}) != len(displays)):
                raise ValueError("invalid display inventory")
            return {**result, "available": result.get("authorized") is True and result.get("supported") is True}
        except (OSError, ValueError, OverflowError, RecursionError, subprocess.SubprocessError) as e:
            return {"available": False, "reason": str(e)[:200]}

    def _record(self, item):
        if len(self.images) >= MAX_CAPTURES:
            self.dropped_captures += 1
            return item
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
            self.dropped_captures += 1
            return []
        probe = self.probe()
        base = {"stage": stage, "context": context or {}, "policy": self.policy}
        if not probe.get("available"):
            return [self._record({**base, "status": "unavailable", "reason": probe.get("reason", "permission or OS unavailable")})]
        targets = []
        if self.policy == "window":
            targets = [("window", str(pid), str(w["id"])) for w in windows
                       if type(pid) is int and 0 < pid < 2**31 and type(w.get("id")) is int and 0 < w["id"] < 2**32]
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
                self.dropped_captures += 1
                break
            path = self.capture_dir / f"{len(self.images)+1:04d}.png"
            item = {**base, "target": target, "start_ns": time.monotonic_ns(), "wall_ns": time.time_ns()}
            try:
                p = self.execute([str(self.helper), *target, str(path)], capture_output=True, text=True, timeout=8)
                item["returncode"]=p.returncode
                if p.returncode < 0:
                    item["signal"]=-p.returncode
                    self.capture_disabled_reason=f"capture helper terminated by signal {-p.returncode}; disabled for this run"
                    raise ValueError(self.capture_disabled_reason)
                if p.returncode:
                    raise ValueError((p.stderr or f"capture failed (exit {p.returncode})")[:200])
                metadata = json.loads(p.stdout, object_pairs_hook=unique_fields)
                if not isinstance(metadata,dict):
                    raise ValueError("invalid capture metadata")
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
                if isinstance(e,subprocess.TimeoutExpired):
                    self.capture_disabled_reason="capture helper exceeded deadline; disabled for this run"
                path.unlink(missing_ok=True)
                item.update(status="unavailable", reason=str(e)[:200])
            item["end_ns"] = time.monotonic_ns()
            item["latency_ms"] = (item["end_ns"]-item["start_ns"])/1e6
            if item.get("status")=="captured":
                try:
                    annotation=annotate_capture(path,item)
                    if annotation:
                        item["annotation"]=str(annotation.relative_to(self.root))
                except (OSError,ValueError,KeyError,TypeError) as e:
                    item["annotation_error"]=str(e)[:200]
            result.append(self._record(item))
            if self.capture_disabled_reason:
                self.dropped_captures+=len(targets)-len(result)
                break
        return result

    def finalize(self, report, *, archive=True):
        try:
            self._reports(report)
            if archive:
                return archive_directory(self.root)
        except (Exception, KeyboardInterrupt) as exc:
            # Publishing the archive can fail after the original manifest was written.
            # Refresh its report hashes without trying to publish a second time.
            report.update(result="failed", packaging_error=str(exc) or type(exc).__name__)
            try:
                self._reports(report)
            except Exception:
                # An unsafe file or a full disk can prevent even a local manifest.
                # Preserve the original failure for the launcher's last checkpoint.
                pass
            raise

    def _reports(self, report):
        report["visual_evidence"] = {"policy": self.policy, "captures": self.images,
                                     "bytes": self.bytes, "timeline_dropped": self.dropped_events, "captures_dropped": self.dropped_captures,
                                     "capture_disabled_reason": self.capture_disabled_reason,
                                     "capture_limit_reached": len(self.images) >= MAX_CAPTURES or self.bytes >= MAX_CAPTURE_BYTES,
                                     "helper_sha256": digest(self.helper) if self.helper.is_file() else None}
        json_write(self.root/"report.json", report)
        json_write(self.root/"environment.json", {"system":platform.system(),
                   "release":platform.release(),"architecture":platform.machine(),
                   "python":platform.python_version()})
        atomic_text(self.root/"report.html", render_report(report))
        files = inventory(self.root, exclude={"manifest.json"})
        json_write(self.root/"manifest.json", {"schema": 1, "result": report.get("result"),
                   "build": report.get("build"), "files": files,
                   "privacy": "local private evidence; inspect pixels before sharing"})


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
    return isinstance(r,(list,tuple)) and len(r)==4 and all(type(v) in (int,float) and math.isfinite(v) for v in r) and r[2]>0 and r[3]>0


def annotate_capture(path, item):
    """Derived SVG; raw PNG remains unchanged. Never imply atomic synchronization.

    Context must explicitly carry a compatible layout witness. A frame/crop
    mismatch suppresses window annotations rather than guessing transforms.
    """
    metadata=item["metadata"]
    geometry=item.get("context",{}).get("layout_geometry")
    if not isinstance(geometry,dict) or not geometry.get("windows"):
        return None
    bounds=metadata.get("bounds_points")
    width,height=metadata.get("width"),metadata.get("height")
    if not valid_rect(bounds) or not isinstance(width,int) or not isinstance(height,int) or min(width,height)<1:
        return None
    x,y,w,h=bounds
    sx,sy=width/w,height/h
    if abs(sx-sy)>max(sx,sy)*.03:
        return None
    shapes=[]
    for wid,row in geometry["windows"].items():
        if metadata["kind"]=="window" and str(metadata.get("window_id"))!=str(wid):
            continue
        actual=row.get("actual")
        if not valid_rect(actual):
            continue
        if metadata["kind"]=="window" and max(abs(a-b) for a,b in zip(bounds,actual))>2:
            continue
        for field,color,dash in (("actual","#ef4444",""),("target","#22c55e",'stroke-dasharray="8 5"')):
            rect=row.get(field)
            if not valid_rect(rect):
                continue
            a,b,c,d=rect
            if min(a+c,x+w)<=max(a,x) or min(b+d,y+h)<=max(b,y):
                continue
            px,py,pw,ph=(a-x)*sx,(b-y)*sy,c*sx,d*sy
            shapes.append(f'<rect x="{px:.2f}" y="{py:.2f}" width="{pw:.2f}" height="{ph:.2f}" fill="none" stroke="{color}" stroke-width="3" {dash}/>')
        shapes.append(f'<text x="{max(4,(actual[0]-x)*sx+5):.2f}" y="{max(24,(actual[1]-y)*sy+24):.2f}" fill="#ffffff" stroke="#000000" stroke-width=".5" font-size="16">Window {html.escape(str(wid))}</text>')
    if not shapes:
        return None
    out=path.with_suffix(".svg")
    filename=html.escape(path.name,quote=True)
    caption="Approximate observation overlay; red=observed, green=intended. Not atomic with capture."
    svg=(f'<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" width="{width}" height="{height}" viewBox="0 0 {width} {height}">'
         f'<image href="{filename}" xlink:href="{filename}" width="{width}" height="{height}"/>'
         + "".join(shapes)+f'<rect x="0" y="{max(0,height-26)}" width="{width}" height="26" fill="#000" opacity=".8"/>'
         f'<text x="5" y="{max(18,height-7)}" fill="white" font-size="14">{caption}</text></svg>')
    atomic_text(out,svg)
    return out


def inventory(root, *, exclude=(), private=False):
    """Never include symlinks, hardlinks, devices or unbounded evidence."""
    result, total, count = [], 0, 0
    pending = [root]
    while pending:
        path = pending.pop()
        st = path.lstat()
        if private and (st.st_uid != os.getuid() or st.st_mode & 0o077):
            raise ValueError("nonprivate evidence")
        if stat.S_ISDIR(st.st_mode):
            with os.scandir(path) as entries:
                for entry in entries:
                    count += 1
                    if count > MAX_FILES * 2:
                        raise ValueError("evidence entry budget exceeded")
                    pending.append(Path(entry.path))
            continue
        if path == root or not stat.S_ISREG(st.st_mode) or st.st_nlink != 1:
            raise ValueError("unsafe evidence path")
        rel = path.relative_to(root).as_posix()
        if rel in exclude:
            continue
        total += st.st_size
        if len(result) >= MAX_FILES or total > MAX_BUNDLE_BYTES:
            raise ValueError("evidence archive budget exceeded")
        result.append({"path": rel, "bytes": st.st_size, "sha256": digest(path)})
    return sorted(result, key=lambda item: item["path"])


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
        if any(item["path"] == "manifest.json" for item in files):
            manifest = root/"manifest.json"
            if manifest.stat().st_size > 4 << 20 or json.loads(manifest.read_bytes())["files"] != [
                    item for item in files if item["path"] != "manifest.json"]:
                raise ValueError("evidence changed after manifest creation")
        compare_archive(root, tmp, files)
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
                     (f" · <a href='{esc(i['annotation'])}'>annotated SVG</a>" if i.get("annotation") else "") +
                     "</li>" for i in report.get("visual_evidence",{}).get("captures",[]))
    return ("<!doctype html><html lang='en'><meta charset='utf-8'><title>Qualification report</title>"
            "<style>body{font:16px system-ui;max-width:900px;margin:3em auto;padding:0 1em}"
            "td,th{padding:.5em 1em;border-bottom:1px solid #aaa;text-align:left}pre{white-space:pre-wrap}</style>"
            f"<h1>Qualification: {esc(report.get('result'))}</h1>"
            f"<p>{esc(report.get('failure_class',''))} {esc(report.get('error',''))}</p>"
            "<h2>Phases</h2><table><tr><th>Phase</th><th>Result</th></tr>"+phases+
            "</table><h2>Visual evidence</h2><p>Private pixels; inspect before sharing.</p><ul>"+images+
            "</ul><h2>Structured evidence</h2><p><a href='report.json'>Report</a> · "
            "<a href='manifest.json'>Manifest</a> · <a href='environment.json'>Environment</a> · <a href='timeline.jsonl'>Timeline</a></p></html>")


def _read_member(stream):
    """Parse only a regular header, optionally preceded by one short PAX header."""
    raw = stream.read(512)
    info = tarfile.TarInfo.frombuf(raw, "utf-8", "strict")
    if info.type == tarfile.XHDTYPE:
        if not 0 < info.size <= 8192:
            raise ValueError("excessive archive metadata")
        raw += stream.read(((info.size + 511) // 512) * 512 + 512)
        info = tarfile.TarInfo.frombuf(raw[-512:], "utf-8", "strict")
    if info.type != tarfile.REGTYPE:
        raise ValueError("unexpected archive member type")
    # Isolate header processing from the payload, including sparse extensions.
    with tarfile.open(fileobj=io.BytesIO(raw), mode="r:") as headers:
        return headers.next()


def compare_archive(root, archive, files, *, private=False):
    """Verify the exact ordered writer format in place, without extraction."""
    st = archive.lstat()
    if (not stat.S_ISREG(st.st_mode) or st.st_nlink != 1 or st.st_uid != os.getuid()
            or st.st_mode & 0o077 or st.st_size > MAX_BUNDLE_BYTES + (16 << 20)):
        raise ValueError("unsafe archive")
    with gzip.open(archive, "rb") as stream:
        for item in files:
            member = _read_member(stream)
            if (member is None or member.name != f"{root.name}/{item['path']}"
                    or member.size != item["bytes"] or member.sparse is not None
                    or set(member.pax_headers) - {"mtime", "path", "uname", "gname"}
                    or (private and (member.mode & 0o077 or member.uid != os.getuid()))):
                raise ValueError("archive member mismatch")
            remaining = member.size
            checksum = hashlib.sha256()
            while remaining:
                chunk = stream.read(min(remaining, 65536))
                if not chunk:
                    raise ValueError("truncated archive")
                checksum.update(chunk)
                remaining -= len(chunk)
            pad = -member.size % 512
            if stream.read(pad) != bytes(pad) or checksum.hexdigest() != item["sha256"]:
                raise ValueError("archive digest or padding mismatch")
        # Require both zero blocks and record padding, forcing the gzip CRC check.
        padding = 1024 + (-(stream.tell() + 1024) % tarfile.RECORDSIZE)
        if stream.read(padding + 1) != bytes(padding):
            raise ValueError("invalid archive terminator")
