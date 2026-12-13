"""All stream tests use synthetic evidence and isolated private sockets."""
import asyncio
import json
import os
from pathlib import Path
import stat
import sys
import tempfile
import time

import pytest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
import diagnostic_stream as stream


class Source:
    def __init__(self):
        self.session = "one"
        self.sequence = 4
        self.first = 1
        self.calls = []
        self.problem = None

    def status(self):
        self.calls.append(("status",time.monotonic()))
        if self.problem:
            raise stream.Unavailable(self.problem)
        return dict(schema=1,session=self.session,sequence=self.sequence,daemon_pid=71)

    def query(self, *args):
        self.calls.append(args)
        reply = dict(schema=1,session=self.session)
        if args == ("--snapshot",):
            return dict(reply,snapshot=dict(sequence=self.sequence,windows=[]))
        assert args[0] == "--history"
        after = int(args[1])
        gap = after < self.first - 1 or after > self.sequence
        return dict(reply,first=self.first,sequence=self.sequence,overwritten=self.first-1,
                    gap=gap,events=[] if gap else [
                        dict(seq=n,kind=n%2) for n in range(after+1,min(after+256,self.sequence)+1)])


REQUEST = {"schema":1,"op":"subscribe","request_id":"t"}


@pytest.mark.parametrize("extra", [
    {"schema":True},{"schema":2},{"op":"execute"},{"command":"--mark"},
    {"after":2},{"session":"one"},{"session":"one","after":-1},
    {"session":"one","after":2**64},{"session":"one","after":True},
    {"request_id":"a\nb"},{"request_id":""},{"kinds":[-1]},{"kinds":[1,1]},
    {"kinds":[False]},{"kinds":[256]},{"kinds":list(range(33))},
])
def test_reject_invalid_subscription(extra):
    with pytest.raises(ValueError):
        stream.subscription(stream.encode(dict(REQUEST,**extra)))


def test_framing_and_duplicate_fields():
    for bad in (b'{"schema":1,"schema":1,"op":"subscribe","request_id":"r"}\n',
                b'\xff\n',b'[]\n',stream.encode(REQUEST)[:-1],b' '*stream.MAX_REQUEST+b'\n'):
        with pytest.raises(ValueError):
            stream.subscription(bad)
    with pytest.raises(ValueError):
        stream.encode({"extra":"x"*stream.MAX_FRAME})


def test_resume_paging_filter_watermarks_session_and_gap():
    source = Source()
    source.sequence = 600
    feed = stream.Feed(source)
    first,second = feed.sample([("one",0,(1,)),("one",201,(0,))])
    assert first[:3] == ("events","one",256)
    assert [e["seq"] for e in first[3]["events"]] == list(range(1,257,2))
    assert [e["seq"] for e in second[3]["events"]] == list(range(202,257,2))
    assert source.calls[1:] == [("--history","0")]
    page, = feed.sample([("one",256,(3,))])
    assert page[2] == 512 and page[3]["events"] == []
    replay, = feed.sample([("one",300,())])
    assert replay[2] == 556 and replay[3]["events"][0]["seq"] == 301
    source.sequence = 6000
    source.first = 1905
    expired, = feed.sample([("one",556,())])
    assert expired[:3] == ("snapshot","one",6000) and expired[-1] == "history_gap"
    source.session = "two"
    source.sequence, source.first = 1,1
    restart, = feed.sample([("one",6000,())])
    assert restart[:3] == ("snapshot","two",1) and restart[-1] == "session_changed"
    ahead, = feed.sample([("two",20,())])
    assert ahead[-1] == "cursor_ahead"


@pytest.mark.parametrize("problem",["session","schema","first","seq","kind","rows"])
def test_reject_invalid_page_without_advancing_cursor(problem):
    source = Source()
    data = source.query("--history","0")
    if problem == "rows":
        data["events"].pop()
    elif problem in ("kind","seq"):
        data["events"][0][problem] = False
    else:
        data[problem] = 0
    with pytest.raises(ValueError):
        stream.page(data,"one",0)


def run_scenario(function):
    with tempfile.TemporaryDirectory(dir="/tmp") as directory:
        asyncio.run(asyncio.wait_for(function(Path(directory)/"s"),timeout=12))


async def request(path, raw):
    sock = stream.connect(path)
    sock.setblocking(False)
    reader, writer = await asyncio.open_unix_connection(sock=sock,limit=stream.MAX_FRAME)
    writer.write(raw)
    await writer.drain()
    return reader,writer


async def frame(reader):
    return json.loads(await asyncio.wait_for(reader.readline(),timeout=3))


def test_authenticated_round_trip_and_failure_recovery():
    async def scenario(path):
        source = Source()
        broker = stream.Broker(source)
        async with broker.listen(path):
            assert stat.S_IMODE(path.stat().st_mode) == 0o600
            assert source.calls == []
            reader,writer = await request(path,stream.encode(REQUEST))
            assert (await frame(reader))["type"] == "hello"
            snap = await frame(reader)
            assert snap["type"] == "snapshot" and snap["snapshot"]["sequence"] == 4
            source.problem = "timeout"
            lost = await frame(reader)
            assert lost["type"] == "unavailable" and lost["sequence"] == 4
            source.problem = None
            source.sequence = 6
            fresh = await frame(reader)
            assert [e["seq"] for e in fresh["events"]] == [5,6]
            assert fresh["request_id"] == "t" and fresh["counters"]["source_errors"] == 1
            source.session = "other"
            assert (await frame(reader))["reason"] == "session_changed"
            replacement = await frame(reader)
            assert replacement["session"] == "other" and replacement["type"] == "snapshot"
            times = [row[1] for row in source.calls if row[0] == "status"]
            assert all(b-a >= 1 for a,b in zip(times,times[1:]))
            writer.close()
            await writer.wait_closed()
            await asyncio.sleep(1.1)
            assert len(source.calls) == 7
        assert not path.exists()
    run_scenario(scenario)


def test_private_path_lifetime_and_permissions():
    async def scenario(path):
        broker = stream.Broker(Source())
        path.parent.chmod(0o750)
        with pytest.raises(PermissionError):
            async with broker.listen(path):
                pytest.fail("unsafe socket directory")
        path.parent.chmod(0o700)
        path.write_text("keep")
        with pytest.raises(OSError):
            async with broker.listen(path):
                pytest.fail("replaced an existing file")
        assert path.read_text() == "keep"
        path.unlink()
        async with broker.listen(path):
            path.unlink()
            path.write_text("replacement")
            with pytest.raises(PermissionError):
                stream.connect(path)
        assert path.read_text() == "replacement"
    run_scenario(scenario)


def test_wire_rejection_and_peer_refusal(monkeypatch):
    async def scenario(path):
        broker = stream.Broker(Source())
        async with broker.listen(path):
            for raw in (b'bad\n', b'!'*2048+b'\n'):
                reader,writer = await request(path,raw)
                assert (await frame(reader))["type"] == "error"
                writer.close()
                await writer.wait_closed()
            monkeypatch.setattr(stream,"peer_uid",lambda _:os.geteuid()+1)
            with pytest.raises(PermissionError):
                stream.connect(path)
            await asyncio.sleep(.05)
            assert broker.counters["rejected"] >= 3
            assert broker.feed.source.calls == []
    run_scenario(scenario)


def test_stalled_writer_disconnected_and_other_clients_continue(monkeypatch):
    async def scenario(path):
        source = Source()
        broker = stream.Broker(source)
        original = broker.write
        async def delayed(writer,raw):
            data = json.loads(raw)
            if data["request_id"] == "slow" and data["type"] != "hello":
                await asyncio.Event().wait()
            else:
                await original(writer,raw)
        monkeypatch.setattr(broker,"write",delayed)
        monkeypatch.setattr(stream,"MAX_PENDING",1)
        async with broker.listen(path):
            slow,blocked = await request(path,stream.encode(dict(REQUEST,request_id="slow")))
            assert (await frame(slow))["type"] == "hello"
            fast,healthy = await request(path,stream.encode(REQUEST))
            assert (await frame(fast))["type"] == "hello"
            for _ in range(5):
                msg = await frame(fast)
                if msg["counters"]["slow_disconnects"]:
                    break
            assert msg["counters"]["slow_disconnects"] == 1
            assert await slow.read() == b""
            # Leave one active reader through broker shutdown.
        assert not path.exists()
        blocked.close()
        healthy.close()
    run_scenario(scenario)


def test_handshake_deadline_is_absolute(monkeypatch):
    async def scenario(path):
        broker = stream.Broker(Source())
        monkeypatch.setattr(stream,"HANDSHAKE_TIMEOUT",.15)
        async with broker.listen(path):
            reader,writer = await request(path,b'{')
            await asyncio.sleep(.04)
            writer.write(b'"')
            await writer.drain()
            assert (await frame(reader))["type"] == "error"
            writer.close()
            await writer.wait_closed()
            assert broker.feed.source.calls == []
    run_scenario(scenario)


def test_daemon_adapter_uses_only_bounded_read_requests(monkeypatch):
    source = Source()
    binary = Path(__file__).resolve()  # exists but is never launched
    seen = []
    def fake(argv, timeout):
        assert argv[:3] == [str(binary),"-m","diagnostics"] and timeout == 1
        seen.append(argv[3:])
        if argv[3:] == ["--status"]:
            return dict(source.status(),incident=0,incident_complete=False)
        return source.query(*argv[3:])
    monkeypatch.setattr(stream,"invoke",fake)
    monkeypatch.setattr(stream,"daemon_identity",lambda _:("present",71))
    feed = stream.Feed(stream.Daemon(binary))
    feed.sample([(None,0,())])
    feed.sample([("one",4,())])
    assert seen == [["--status"],["--snapshot"],["--status"],["--history","4"]]
    monkeypatch.setattr(stream,"daemon_identity",lambda _:("absent",None))
    with pytest.raises(stream.Unavailable,match="absent"):
        feed.sample([("one",4,())])
    assert len(seen) == 4


def test_shutdown_races_initial_read_and_eof():
    async def scenario(path):
        for i in range(40):
            broker = stream.Broker(Source())
            async with broker.listen(path):
                reader,writer = await request(path,stream.encode(REQUEST))
                if i % 2:
                    assert (await frame(reader))["type"] == "hello"
                writer.close()
                await writer.wait_closed()
                for _ in range(i % 7):
                    await asyncio.sleep(0)
            assert not path.exists() and not broker.tasks
    run_scenario(scenario)
