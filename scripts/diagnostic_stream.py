"""Attach-only, same-user, bounded diagnostic stream. No management requests."""
import argparse
import asyncio
import ctypes
import json
import os
import re
import signal
import socket
import stat
import struct
import subprocess
from collections import deque
from contextlib import asynccontextmanager
from pathlib import Path

from diagnostic_capture import daemon_identity, invoke, watchdog_probe

MAX_FRAME = 2 * 1024 * 1024
MAX_REQUEST = 1024
MAX_CLIENTS = 8
MAX_PENDING = 4
MAX_HISTORY = 1024
PAGE = 256
HANDSHAKE_TIMEOUT = 3
WRITE_TIMEOUT = 5
TOKEN = re.compile(r"[A-Za-z0-9._-]{1,64}")


def peer_uid(sock):
    if hasattr(socket, "SO_PEERCRED"):
        raw = sock.getsockopt(socket.SOL_SOCKET, socket.SO_PEERCRED, struct.calcsize("iII"))
        return struct.unpack("iII", raw)[1]
    # macOS Python does not consistently expose getpeereid as a socket method.
    uid, gid = ctypes.c_uint(), ctypes.c_uint()
    if ctypes.CDLL(None, use_errno=True).getpeereid(
            sock.fileno(), ctypes.byref(uid), ctypes.byref(gid)) != 0:
        raise PermissionError("peer identity unavailable")
    return uid.value


def private_path(path):
    path = Path(path).absolute()
    parent = path.parent
    info = parent.lstat()
    if (not stat.S_ISDIR(info.st_mode) or info.st_uid != os.geteuid() or
            stat.S_IMODE(info.st_mode) != 0o700):
        raise PermissionError("stream requires a private 0700 directory")
    # Canonicalize system aliases such as /tmp on Darwin. Refuse ancestry
    # replaceable by another user, except sticky temporary directories.
    parent = parent.resolve(strict=True)
    for ancestor in parent.parents:
        info = ancestor.lstat()
        if info.st_uid not in (0,os.geteuid()) or (
                info.st_mode & 0o022 and not info.st_mode & stat.S_ISVTX):
            raise PermissionError("unsafe stream directory ancestry")
    if path.name in ("", ".", ".."):
        raise ValueError("invalid socket name")
    return parent / path.name


def connect(path, timeout=5):
    """Return an authenticated blocking socket. The caller owns it."""
    path = private_path(path)
    info = path.lstat()
    if (not stat.S_ISSOCK(info.st_mode) or info.st_uid != os.geteuid() or
            stat.S_IMODE(info.st_mode) != 0o600):
        raise PermissionError("unsafe stream socket")
    sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    try:
        sock.settimeout(timeout)
        sock.connect(os.fspath(path))
        if peer_uid(sock) != os.geteuid():
            raise PermissionError("stream broker UID mismatch")
        return sock
    except BaseException:
        sock.close()
        raise


def encode(data):
    wire = (json.dumps(data, separators=(",",":"), allow_nan=False) + "\n").encode()
    if len(wire) > MAX_FRAME:
        raise ValueError("frame too large")
    return wire


def unique_fields(pairs):
    data = dict(pairs)
    if len(data) != len(pairs):
        raise ValueError("duplicate fields")
    return data


def uint(n):
    return type(n) is int and 0 <= n < 2**64


def token(value):
    return isinstance(value,str) and TOKEN.fullmatch(value)


def subscription(raw):
    if len(raw) > MAX_REQUEST or not raw.endswith(b"\n"):
        raise ValueError("invalid framing")
    req = json.loads(raw.decode("utf8"), object_pairs_hook=unique_fields)
    if (not isinstance(req,dict) or set(req) - {"schema","op","request_id","session","after","kinds"}
            or not uint(req.get("schema")) or req["schema"] != 1 or req.get("op") != "subscribe"
            or not token(req.get("request_id"))):
        raise ValueError("invalid subscription")
    if "session" in req or "after" in req:
        if not token(req.get("session")) or not uint(req.get("after")):
            raise ValueError("invalid cursor")
    kinds = req.get("kinds", [])
    if (not isinstance(kinds,list) or len(kinds) > 32 or
            any(not uint(k) or k > 255 for k in kinds) or len(kinds) != len(set(kinds))):
        raise ValueError("invalid filter")
    return req["request_id"], (req.get("session"),req.get("after",0),tuple(kinds))


class Unavailable(Exception):
    pass


class Daemon:
    def __init__(self, binary):
        self.binary = str(Path(binary).resolve(strict=True))

    def query(self, *args):
        return invoke([self.binary,"-m","diagnostics",*args], timeout=1)

    def status(self):
        probe, reply = watchdog_probe(lambda: daemon_identity(self.binary),
                                      lambda: self.query("--status"))
        if reply is None:
            raise Unavailable(probe["state"])
        return reply


def validate(data, session):
    if (not isinstance(data,dict) or not uint(data.get("schema")) or data["schema"] != 1 or
            not token(session) or data.get("session") != session):
        raise ValueError("changed session or schema")


def page(data, session, after):
    validate(data,session)
    rows = data["events"]
    if (type(data["gap"]) is not bool or not uint(data["first"]) or data["first"] < 1
            or not uint(data["sequence"]) or not uint(data["overwritten"])
            or data["first"] != data["overwritten"] + 1
            or data["first"] > data["sequence"] + 1 or not isinstance(rows,list)
            or len(rows) > PAGE):
        raise ValueError("invalid history metadata")
    if data["gap"]:
        if rows:
            raise ValueError("events across gap")
        return None
    if after + 1 < data["first"] or len(rows) != min(PAGE,data["sequence"] - after):
        raise ValueError("inconsistent history span")
    for seq, row in enumerate(rows,after+1):
        if (not isinstance(row,dict) or not uint(row["seq"]) or row["seq"] != seq or
                not uint(row["kind"]) or len(encode(row)) > 2048):
            raise ValueError("invalid history row")
    return rows


class Feed:
    """Single serial sampler. Never call the source from a subscriber task."""
    def __init__(self, source):
        self.source = source
        self.session = None
        self.sequence = 0
        self.rows = deque(maxlen=MAX_HISTORY)

    def sample(self, cursors):
        status = self.source.status()
        session = status["session"]
        validate(status,session)
        latest = status["sequence"]
        if not uint(latest) or len(encode(status)) > 32768:
            raise ValueError("invalid status")
        if self.session != session:
            self.rows.clear()
            self.session = session
            self.sequence = min((seq for sid,seq,_ in cursors if sid == session and seq <= latest),
                                default=latest)
        if latest < self.sequence:
            raise ValueError("regressing session")
        gap = False
        if any(sid == session for sid,_,_ in cursors):
            data = self.source.query("--history", str(self.sequence))
            rows = page(data,session,self.sequence)
            if rows is None:
                gap = True
            else:
                self.rows.extend(rows)
                self.sequence += len(rows)
        floor = self.sequence - len(self.rows)
        snapshot = None
        messages = []
        for sid, seq, kinds in cursors:
            reason = ("session_changed" if sid != session else "cursor_ahead" if seq > latest
                      else "history_gap" if gap else "replay_expired" if seq < floor else None)
            if reason:
                if snapshot is None:
                    data = self.source.query("--snapshot")
                    validate(data,session)
                    snapshot = data["snapshot"]
                    if (not isinstance(snapshot,dict) or not uint(snapshot["sequence"]) or
                            snapshot["sequence"] < max(latest,self.sequence) or
                            len(encode(snapshot)) > MAX_FRAME-65536):
                        raise ValueError("invalid snapshot")
                messages.append(("snapshot",session,snapshot["sequence"],
                                 {"snapshot":snapshot,"status":status},reason if sid else None))
            else:
                # Advance over excluded rows too. The last delivered sequence
                # never jumps over a matching event or an unfetched page.
                through = max(seq,min(self.sequence,seq+PAGE))
                events = [r for r in self.rows if seq < r["seq"] <= through
                          and (not kinds or r["kind"] in kinds)]
                messages.append(("events",session,through,{"events":events,"status":status},None))
        if snapshot is not None and all(m[0] == "snapshot" for m in messages):
            self.rows.clear()
            self.sequence = snapshot["sequence"]
        return messages


class Broker:
    def __init__(self, source):
        self.feed = Feed(source)
        self.clients = {}
        self.tasks = set()
        self.closing = False
        self.ready = asyncio.Event()
        self.counters = dict(polls=0,rejected=0,gaps=0,slow_disconnects=0,source_errors=0)

    def frame(self, request_id, kind, session=None, sequence=0, **fields):
        return encode({"schema":1,"type":kind,"request_id":request_id,
                       "session":session,"sequence":sequence,
                       "counters":dict(self.counters,subscribers=len(self.clients)),**fields})

    def accept(self, reader, writer):
        try:
            allowed = (not self.closing and len(self.tasks) < MAX_CLIENTS and
                       peer_uid(writer.get_extra_info("socket")) == os.geteuid())
        except (OSError,AttributeError):
            allowed = False
        if not allowed:
            self.counters["rejected"] += 1
            writer.close()
            return
        task = asyncio.create_task(self.handle(reader,writer))
        self.tasks.add(task)

        def release(done):
            # Cancellation can precede the first coroutine step, or interrupt
            # cleanup at an await. The callback owns final socket disposal.
            writer.transport.abort()
            self.tasks.discard(done)

        task.add_done_callback(release)

    async def write(self, writer, frame):
        writer.write(frame)
        await asyncio.wait_for(writer.drain(), WRITE_TIMEOUT)

    async def handle(self, reader, writer):
        task = asyncio.current_task()
        sender = None
        try:
            try:
                request_id, cursor = subscription(await asyncio.wait_for(reader.readline(), HANDSHAKE_TIMEOUT))
            except (ValueError,RecursionError,asyncio.TimeoutError):
                self.counters["rejected"] += 1
                await self.write(writer,self.frame("", "error",reason="invalid_subscription"))
                return
            await self.write(writer,self.frame(request_id,"hello",capabilities=[
                "snapshot","events","resume","kinds","gap"],max_frame=MAX_FRAME))
            queue = asyncio.Queue(MAX_PENDING)
            self.clients[task] = (request_id,cursor,queue)
            self.ready.set()

            async def send():
                while True:
                    await self.write(writer,await queue.get())

            sender = asyncio.create_task(send())
            # A second request is a protocol error. Monitor EOF even while
            # waiting for a slow or unavailable source.
            receive = asyncio.create_task(reader.read(1))
            try:
                done,_ = await asyncio.wait((sender,receive),return_when=asyncio.FIRST_COMPLETED)
                if sender in done:
                    sender.result()
                elif receive.result():
                    self.counters["rejected"] += 1
            finally:
                receive.cancel()
                await asyncio.gather(receive,return_exceptions=True)
        except asyncio.TimeoutError:
            self.counters["slow_disconnects"] += 1
        except OSError:
            pass
        finally:
            self.clients.pop(task,None)
            if sender:
                sender.cancel()
                await asyncio.gather(sender,return_exceptions=True)

    async def produce(self):
        loop = asyncio.get_running_loop()
        next_poll = 0
        while True:
            await self.ready.wait()
            await asyncio.sleep(max(0,next_poll-loop.time()))
            active = list(self.clients.items())
            if not active:
                self.ready.clear()
                continue
            self.counters["polls"] += 1
            try:
                batch = await asyncio.to_thread(self.feed.sample,[value[1] for _,value in active])
            except (Unavailable,OSError,ValueError,KeyError,TypeError,RuntimeError,RecursionError,
                    OverflowError,subprocess.SubprocessError) as exc:
                self.counters["source_errors"] += 1
                reason = str(exc) if isinstance(exc,Unavailable) else type(exc).__name__
                batch = [("unavailable",sid,seq,{"reason":reason},None) for _,(_, (sid,seq,_),_) in active]
            # Measure from completion. Scheduling a producer thread can itself
            # be delayed, especially on cold start or when the host is busy.
            next_poll = loop.time()+1
            for (task,(request_id,(_,_,kinds),queue)),(kind,sid,seq,payload,gap) in zip(active,batch):
                if task not in self.clients:
                    continue
                try:
                    if gap:
                        self.counters["gaps"] += 1
                        queue.put_nowait(self.frame(request_id,"gap",sid,seq,reason=gap))
                    queue.put_nowait(self.frame(request_id,kind,sid,seq,**payload))
                    self.clients[task] = (request_id,(sid,seq,kinds),queue)
                except asyncio.QueueFull:
                    self.counters["slow_disconnects"] += 1
                    task.cancel()

    @asynccontextmanager
    async def listen(self, path):
        path = private_path(path)
        listener = socket.socket(socket.AF_UNIX,socket.SOCK_STREAM)
        bound = server = producer = None
        try:
            # Bind explicitly. Never unlink a pre-existing endpoint.
            listener.bind(os.fspath(path))
            bound = path.lstat()
            path.chmod(0o600)
            server = await asyncio.start_unix_server(self.accept,sock=listener,
                                                      backlog=MAX_CLIENTS,limit=MAX_REQUEST)
            producer = asyncio.create_task(self.produce())
            yield
        finally:
            self.closing = True
            if server:
                server.close()
            else:
                listener.close()
            tasks = list(self.tasks) + ([producer] if producer else [])
            for task in tasks:
                task.cancel()
            await asyncio.gather(*tasks,return_exceptions=True)
            if server:
                await server.wait_closed()
            if bound:
                try:
                    if os.path.samestat(bound,path.lstat()):
                        path.unlink()
                except FileNotFoundError:
                    pass


async def serve(args):
    loop = asyncio.get_running_loop()
    stop = asyncio.Event()
    for sig in (signal.SIGTERM,signal.SIGINT):
        loop.add_signal_handler(sig,stop.set)
    async with Broker(Daemon(args.binary)).listen(args.socket):
        await stop.wait()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary",required=True,type=Path)
    parser.add_argument("--socket",required=True,type=Path)
    asyncio.run(serve(parser.parse_args()))
