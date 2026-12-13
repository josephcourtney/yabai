"""One explicitly requested private review page. Never launch a viewer or upload."""
import base64
import html
import os
import secrets
import uuid

import diagnostic_capture as capture
from diagnostic_console import require
from diagnostic_images import WARNING


def comparison(image):
    """Draw in image-local pixels only when the four checkpoints agree on intent."""
    intent = image.after.intent
    if not intent or intent != image.request.witness.intent:
        return "<p>Stable intended frame unavailable. No comparison.</p>"
    serial, _, frame = intent
    x,y,w,h = image.after.bounds
    if (image.content != (0,0,w,h) or max(abs(x),abs(y)) > 2**24):
        return "<p>Uncertain content transform. No comparison.</p>"
    if frame == image.after.bounds:
        return f"<p>Recorded target {serial} matches independent CG bounds exactly.</p>"
    a,b,c,d = frame
    scale = image.scale
    left,top,width,height = (a-x)*scale,(b-y)*scale,c*scale,d*scale
    if min(width,height) <= 0:
        return "<p>Uncertain content transform. No comparison.</p>"
    right,bottom = max(image.width,left+width),max(image.height,top+height)
    vx,vy = min(0,left),min(0,top)
    return f"""<p>Frame mismatch. Blue solid shows independent CG bounds.
Orange dashed shows recorded target {serial} at {html.escape(str(frame))} points.
Diagram in local pixels at {scale} pixels per point, rounded at image edges.</p>
<svg xmlns="http://www.w3.org/2000/svg" width="480" height="240"
viewBox="{vx} {vy} {right-vx} {bottom-vy}" role="img" aria-label="Observed and intended frames">
<rect width="{image.width}" height="{image.height}" fill="#c7e6ff" stroke="#145490"
stroke-width="4" vector-effect="non-scaling-stroke"/>
<rect x="{left}" y="{top}" width="{width}" height="{height}" fill="none" stroke="#c24e00"
stroke-width="3" stroke-dasharray="6 4" vector-effect="non-scaling-stroke"/></svg>"""


class Review:
    def __init__(self, directory):
        self.directory = directory
        self.fd = None
        self.name = None
        self.serial = self.code = None
        self.saved = None

    def clear(self, *, exporting=False):
        if self.fd is None:
            return
        try:
            current = os.stat(self.name, dir_fd=self.fd, follow_symlinks=False)
            require(os.path.samestat(self.identity, current) and current.st_nlink == 1,
                    "review file changed")
            if exporting:
                require(self.identity.st_size == current.st_size and self.identity.st_mtime_ns == current.st_mtime_ns
                        and not current.st_mode & 0o077, "review changed")
            os.unlink(self.name, dir_fd=self.fd)
        except FileNotFoundError:
            if exporting:
                raise
        finally:
            os.close(self.fd)
            self.fd = self.name = self.code = self.serial = None

    def show(self, recorder, serial):
        self.clear()
        require(self.directory is not None, "private directory required")
        image = recorder._selected(serial)
        scope = image.request.scope
        token = secrets.token_hex(4)
        encoded = base64.b64encode(image.png).decode("ascii")
        bounds = html.escape(str(image.after.bounds))
        raw = f"""<!doctype html><html lang="en"><meta charset="utf-8">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; img-src data:">
<title>Private still {serial}</title>
<h1>Private still {serial}</h1><p>{WARNING} No automatic redaction.</p>
<p>PID {scope.pid}, window {scope.wid}, display {scope.display}. Incident {image.incident}.
Non-atomic interval {image.request.start_ns} to {image.end_ns} ns.</p>
<p>Observed CG bounds {bounds}. Image {image.width} by {image.height} pixels.
These observations cannot prove settlement.</p>
{comparison(image)}
<img alt="Original window image" src="data:image/png;base64,{encoded}">
<p>To include these pixels in a separate private JSON file, enter
<code>export {serial} {token}</code> in the image prompt after review.</p></html>""".encode()
        name = f"review-{uuid.uuid4().hex}.html"
        with capture.private_directory(self.directory) as (_, fd, budget):
            require(len(raw) <= budget, "review budget exhausted")
            handle = os.dup(fd)
            try:
                self.identity = capture.publish_private(fd, name, raw)
            except BaseException:
                os.close(handle)
                raise
        self.name, self.fd, self.serial, self.code = name, handle, serial, token

    def export(self, recorder, serial, code):
        require(self.fd is not None and self.serial == serial and type(code) is str
                and code.isascii() and secrets.compare_digest(self.code, code), "review required")
        self.clear(exporting=True)
        recorder.review(serial)
        self.saved = recorder.export(self.directory, selected=[serial], reviewed=True).name
