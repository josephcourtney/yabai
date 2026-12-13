"""Fake daemon only. Textual tests use its headless pilot."""
import asyncio
import json
from pathlib import Path
import sys
import time

import pytest

SCRIPTS = Path(__file__).resolve().parents[1] / "scripts"


@pytest.fixture
def console(monkeypatch):
    monkeypatch.syspath_prepend(str(SCRIPTS))
    import diagnostic_console
    return diagnostic_console


def event(n):
    return {"seq":n, "kind":1, "name":"WINDOW_CREATED" if n % 2 else "MOUSE_UP",
            "wall_ns":n, "wait_ns":n + 1, "cpu_ns":n // 2}


class Fake:
    def __init__(self):
        self.id = ("present", 12)
        self.log = []
        self.status = {"schema":1, "session":"A", "daemon_pid":12, "incident":0, "sequence":3,
                       "incident_complete":False, "profile":0, "overwritten":1}
        self.snap = {"sequence":3, "revision":4, "truncated":False, "windows":[{"id":11}],
                     "views":[{"sid":20}], "nodes":[{"sid":20, "windows":[11]}]}

    def query(self, *args):
        self.log.append(args)
        envelope = {"schema":1, "session":self.status["session"]}
        if args == ("--snapshot",):
            return dict(envelope, snapshot=self.snap)
        if args == ("--history",):
            return dict(envelope, events=[event(2), event(3)], first=2, sequence=3, gap=False)
        if args == ("--incident",):
            return dict(envelope, id=3, complete=self.status["incident_complete"],
                        snapshot=self.snap, pre=[event(2),event(3)], post=[event(4)])
        if args == ("--mark",):
            self.status.update(incident=3)
        elif args == ("--profile", "standard"):
            self.status.update(profile=2)
        elif args != ("--status",):
            pytest.fail(f"unapproved request {args}")
        return self.status.copy()

    def client(self, module):
        return module.Client("unused", lambda: self.id, self.query)


def test_read_only_views_filter_and_bounds(console):
    fake = Fake()
    client = fake.client(console)
    for view in console.VIEWS:
        text = console.render(client.fetch(view), view)
        assert view.upper() in text and "unobservable" in text
    assert set(fake.log) == {("--status",), ("--snapshot",), ("--history",)}
    data = client.fetch("timeline")
    text = console.render(data, "timeline", 'window "seq":3')
    assert "WINDOW_CREATED" in text and "MOUSE_UP" not in text
    assert console.stats(data.events)["wall_ns"] == {"n":2, "p50":2, "p95":3, "p99":3}
    with pytest.raises(ValueError):
        console.render(data, "timeline", "z" * 81)
    fake.snap["truncated"] = True
    fake.snap["windows"] = [{"id":n, "v":"\033]52;attack\007"} for n in range(1024)]
    text = console.render(client.fetch("windows"), "windows")
    assert "PARTIAL" in text and "256 of 1024" in text and "\033" not in text
    fake.snap["windows"].append({})
    with pytest.raises(ValueError):
        client.fetch("overview")


def test_controls_identity_and_private_offline(console, tmp_path):
    fake = Fake()
    client = fake.client(console)
    for action in ["mark", "--clear-incident", "--refresh", "trace --focus"]:
        with pytest.raises(ValueError):
            client.control(action, "A")
    assert set(fake.log) == {("--status",)}
    assert client.control("standard", "A") == "Profile standard"
    assert client.control("mark", "A") == "Marked incident 3"
    with pytest.raises(ValueError):
        client.control("export", "A", tmp_path)
    fake.status["incident_complete"] = True
    directory = tmp_path / "evidence"
    client.control("export", "A", directory)
    path, = directory.glob("*.json")
    data = console.offline(path)
    assert data.source == "offline" and data.incident["id"] == 3
    assert [row["seq"] for row in data.events] == [2,3,4]
    assert console.main(["--offline", str(path), "--view", "windows"]) == 0
    with pytest.raises(SystemExit):
        console.main(["--offline", str(path), "--mark"])
    path.chmod(0o644)
    with pytest.raises(ValueError):
        console.offline(path)
    fake.status["session"] = "B"
    with pytest.raises(ValueError):
        client.control("standard", "A")
    assert fake.log.count(("--profile", "standard")) == 1
    fake.id = ("ambiguous", None)
    fake.log.clear()
    with pytest.raises(ValueError):
        client.fetch("windows")
    assert not fake.log


def test_cursor_gap_stale_and_restart(console):
    fake = Fake()
    feed = console.Feed(fake.client(console), None)
    state = fake.status.copy()
    frame = {"schema":1, "request_id":"console", "session":"A", "status":state, "sequence":3}
    assert "after" not in json.loads(feed.subscribe(state))
    feed.apply(dict(frame, type="snapshot", snapshot=fake.snap), state)
    feed.apply(dict(frame, type="events", sequence=4, events=[event(4)]), state)
    old = feed.read()
    assert json.loads(feed.subscribe(state))["after"] == 4
    with pytest.raises(ValueError):
        feed.apply(dict(frame, type="events", sequence=4, events=[event(4)]), state)
    with pytest.raises(ValueError):
        feed.apply(dict(frame, type="events", sequence=5, events=[event(6)]), state)
    with pytest.raises(ValueError):
        feed.apply(dict(frame, type="events", sequence=5, session="B", events=[]), state)
    feed.apply(dict(frame, type="gap"), state)
    with pytest.raises(ValueError):
        feed.read()
    feed.apply(dict(frame, type="snapshot", snapshot=fake.snap), state)
    assert feed.read().gaps == 1 and not feed.read().events and old.events
    feed.latest = console.replace(feed.latest, received=time.monotonic()-20)
    with pytest.raises(ValueError):
        feed.read()
    assert "after" not in json.loads(feed.subscribe(dict(state, session="other")))


def test_textual_pilot(console, tmp_path):
    pytest.importorskip("textual")
    from diagnostic_ui import Dashboard

    async def session():
        fake = Fake()
        client = fake.client(console)
        app = Dashboard(client, client.fetch("overview"), interval=60, directory=tmp_path)
        async with app.run_test(size=(110,30)) as pilot:
            await pilot.press("5")
            await app.workers.wait_for_complete()
            assert app.view_name == "timeline"
            await pilot.press("space")
            before = list(fake.log)
            await pilot.press("r", "m")
            assert app.paused and before == fake.log
            await pilot.press("/", "m", "o", "u", "s", "e", "enter")
            assert app.search == "mouse" and before == fake.log
            await pilot.press("space")
            await app.workers.wait_for_complete()
            await pilot.press("p", *"standard", "enter")
            await app.workers.wait_for_complete()
            assert fake.status["profile"] == 2
            await pilot.press("m")
            await app.workers.wait_for_complete()
            assert fake.status["incident"] == 3 and app.view_name == "incidents"
            fake.status["incident_complete"] = True
            await pilot.press("e")
            await app.workers.wait_for_complete()
            assert len(list(tmp_path.glob("*.json"))) == 1
            fake.id = ("absent", None)
            await pilot.press("r")
            await app.workers.wait_for_complete()
            assert app.stale and app.current.status["session"] == "A"
            fake.id = ("present", 12)
            fake.status["session"] = "B"
            await pilot.press("r")
            await app.workers.wait_for_complete()
            assert not app.stale and app.current.status["session"] == "B"
        assert fake.log.count(("--mark",)) == fake.log.count(("--profile", "standard")) == 1
    asyncio.run(session())


def test_live_broker_uses_only_synthetic_source(console):
    import diagnostic_stream as stream
    import tempfile

    class Source:
        def __init__(self, fake):
            self.fake = fake

        def status(self):
            return self.fake.status.copy()

        def query(self, *args):
            if args == ("--snapshot",):
                return self.fake.query(*args)
            assert args[0] == "--history"
            cursor = int(args[1])
            return dict(schema=1, session="A", first=1, overwritten=0, gap=False,
                        sequence=4, events=[event(n) for n in range(cursor + 1, 5)])

    async def session(path):
        fake = Fake()
        feed = console.Feed(fake.client(console), path)
        async with stream.Broker(Source(fake)).listen(path):
            feed.start()
            try:
                assert await asyncio.to_thread(feed.ready.wait, 5)
                assert feed.read().status["session"] == "A"
                fake.status.update(sequence=4)
                while not feed.read().events:
                    await asyncio.sleep(.05)
                assert feed.read().events == (event(4),)
            finally:
                feed.close()
                await asyncio.to_thread(feed.worker.join, 2)
                assert not feed.worker.is_alive()

    with tempfile.TemporaryDirectory(dir="/tmp") as directory:
        asyncio.run(asyncio.wait_for(session(Path(directory) / "s"), timeout=10))


def test_stream_pages_are_contiguous_and_bounded(console, monkeypatch):
    monkeypatch.setattr(console, "EVENT_CAP", 3)
    fake = Fake()
    feed = console.Feed(fake.client(console), None)
    state = fake.status
    frame = {"schema":1, "type":"snapshot", "request_id":"console", "session":"A",
             "status":state, "sequence":3, "snapshot":fake.snap}
    for bad in [dict(schema=True), dict(sequence=4), dict(request_id="unknown")]:
        with pytest.raises(ValueError):
            feed.apply(dict(frame, **bad), state)
    feed.apply(frame, state)
    with pytest.raises(ValueError):
        feed.apply(dict(frame, type="events", sequence=5, events=[event(5)]), state)
    for i in range(4, 10):
        feed.apply(dict(frame, type="events", sequence=i, events=[event(i)]), state)
    assert [entry["seq"] for entry in feed.read().events] == [7,8,9]
    assert feed.read().evicted == 3
