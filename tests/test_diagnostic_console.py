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


def revision(n, **fields):
    snap = {"revision":n, "epoch":1, "ns":n*10, "structural_violations":0, "sequence":n,
            "truncated":False, "views":[], "nodes":[], "windows":[{
                "id":3, "pid":5, "application_generation":1, "generation":2,
                "managed_space":0, "cached_frame":[n,0,100,200]}]}
    snap.update(fields)
    return {"schema":1, "session":"A", "snapshot":snap}


def save_chain(directory, *records):
    paths = []
    for n, record in enumerate(records):
        path = directory / f"{n}.json"
        path.write_text(json.dumps(record))
        path.chmod(0o600)
        paths.append(str(path))
    return paths


@pytest.fixture
def offline_only(console, monkeypatch):
    def denied(*args, **kwargs):
        pytest.fail("Unexpected live request")
    monkeypatch.setattr(console, "Client", denied)
    monkeypatch.setattr(console, "Feed", denied)
    monkeypatch.setattr(console.capture, "invoke", denied)
    return console


def test_history_cli(offline_only, tmp_path, capsys):
    console = offline_only
    import diagnostic_history as history
    a, b, c = revision(1), revision(2), revision(5)
    files = save_chain(tmp_path, a, history.delta(a,b), c)
    base = ["--history", *files]
    assert console.main(base + ["--compare","2"]) == 0
    text = capsys.readouterr().out
    assert "Compare 2 to 5" in text and "GAP 2 to 5" in text and "revision_gap" in text
    assert '"cached_frame":[[2,0,100,200],[5,0,100,200]]' in text
    assert console.main(base + ["--revision","2","--view","windows"]) == 0
    assert "Cached [2,0,100,200]" in capsys.readouterr().out
    assert console.main(base + ["--revision","4","--view","windows"]) == 1
    text = capsys.readouterr().out
    assert "UNOBSERVABLE" in text and "No exact checkpoint" in text and "Window 3" not in text
    assert console.main(base + ["--compare","3"]) == 1
    assert "missing_endpoint" in capsys.readouterr().out
    for args in (["--mark"], ["--profile","trace"], ["--export","--directory",str(tmp_path)],
                 ["--ui","--socket","unused"], ["--compare","1","--view","bsp"]):
        with pytest.raises(SystemExit):
            console.main(base + args)
    with pytest.raises(SystemExit):
        console.main(["--binary","unused","--revision","1"])


@pytest.mark.parametrize("change,reason", [
    ({"epoch":2},"topology_change"), ({"truncated":True},"partial"),
    ({"views":[{"sid":77,"root":99}]},"invalid_node_reference")])
def test_history_refuses_unobservable_comparison(offline_only, tmp_path, capsys, change, reason):
    files = save_chain(tmp_path, revision(3), revision(4,**change))
    assert offline_only.main(["--history",*files,"--compare","3"]) == 1
    text = capsys.readouterr().out
    assert "Compare 3 to 4   UNOBSERVABLE" in text and reason in text and "row_changed" not in text
    if "truncated" in change:
        assert offline_only.main(["--history",*files]) == 1
        assert "PARTIAL" in capsys.readouterr().out


def test_history_rejects_invalid_chains(offline_only, tmp_path):
    console = offline_only
    for tail in (revision(1), dict(revision(2),session="B"), revision(2,sequence=0)):
        files = save_chain(tmp_path, revision(1), tail)
        with pytest.raises(ValueError):
            console.Retained(files).select(1)
    with pytest.raises(ValueError):
        console.Retained([files[0]] * 33)
    with pytest.raises(ValueError):
        console.Retained(files[:1]).select(1,1)
    Path(files[0]).chmod(0o644)
    with pytest.raises(ValueError):
        console.Retained(files[:1])


def test_history_incident_coverage_local_to_selection(offline_only, tmp_path):
    console = offline_only
    incident = dict(revision(2), id=3, complete=False, pre_lost=2, post_lost=1,
                    pre=[{"seq":3,"ns":21,"revision":2,"kind":4,"name":"mark"}],post=[])
    files = save_chain(tmp_path, {"schema":1, "kind":"incident","incident":incident},revision(4))
    history = console.Retained(files)
    text = console.render(history.select(2),"timeline","not-found")
    assert "PARTIAL event coverage" in text and "pre lost 2" in text
    assert "mark" in console.render(history.select(2),"timeline")
    later = history.select()
    assert later.events == () and later.incident is None
    assert "No event evidence" in console.render(later,"timeline")


def test_history_textual_pilot(offline_only, tmp_path):
    pytest.importorskip("textual")
    from diagnostic_ui import Dashboard
    from textual.widgets import Static

    async def session():
        files = save_chain(tmp_path, revision(1),revision(3),revision(4,truncated=True))
        history = offline_only.Retained(files)
        app = Dashboard(None, history.select(), retained=history)
        async with app.run_test(size=(118,34)) as pilot:
            def rows():
                return str(app.query_one("#rows", Static).content)

            async def press(*keys):
                await pilot.press(*keys)
                await app.workers.wait_for_complete()

            assert "PARTIAL" in rows()
            await press("b")
            assert app.current.selection["revision"] == 3 and "GAP 1 to 3" in rows()
            await press("c","1","enter")
            assert "Compare 1 to 3" in rows() and "row_changed" in rows()
            await press("c","enter")
            assert not app.current.comparison
            await press("3","g","2","enter")
            assert "UNOBSERVABLE" in rows() and "Window 3" not in rows()
            await press("n")
            assert "Window 3" in rows() and app.current.selection["revision"] == 3
            await press("c","3","enter")
            assert app.current.selection["revision"] == 3 and not app.current.comparison
            await press("g","1","enter","m","p","e","r")
            assert app.current.selection["revision"] == 1 and not app.prompt_mode
    asyncio.run(session())


def test_history_entrypoint_without_site_packages(tmp_path):
    import subprocess

    files = save_chain(tmp_path, revision(1),revision(2))
    cmd = [sys.executable,"-S",str(SCRIPTS/"diagnostic_console.py"),"--history",*files]
    good = subprocess.run(cmd, capture_output=True, text=True, timeout=10)
    assert good.returncode == 0 and "Revision 2   RETAINED" in good.stdout
    bad = subprocess.run(cmd+[files[-1]], capture_output=True, text=True, timeout=10)
    assert bad.returncode == 2 and "History refused" in bad.stderr


def test_subscription_request_does_not_establish_delivery(console):
    fake = Fake()
    client = fake.client(console)
    assert "window_subscription" not in console.render(client.fetch("overview"), "overview")
    fake.status["window_subscription"] = dict(scope="tracked",requested=1025,request_error=0,
                                               accepted_identity_count=None,delivered=None)
    text = console.render(client.fetch("overview"), "overview", "window_subscription")
    assert '"requested":1025' in text and '"delivered":null' in text
    assert '"accepted_identity_count":null' in text


def test_capture_off_ui_measurements(console, tmp_path, monkeypatch):
    pytest.importorskip("textual")
    import diagnostic_ui
    import diagnostic_image_session

    binary = tmp_path / "fixture"
    binary.write_bytes(b"not executed")
    binary.chmod(0o700)
    output = tmp_path / "measurements"
    fake = Fake()
    client = fake.client(console)
    monkeypatch.setattr(console, "Client", lambda _:client)
    monkeypatch.setattr(diagnostic_image_session, "configured",
                        lambda *args:pytest.fail("capture-off path created an image owner"))

    async def pilot_run(app):
        assert app.images is None and app.refresh_metrics is not None
        async with app.run_test(size=(120,35)) as pilot:
            await pilot.press("r")
            await app.workers.wait_for_complete()
            fake.id = ("absent",None)
            await pilot.press("r")
            await app.workers.wait_for_complete()

    monkeypatch.setattr(diagnostic_ui.Dashboard,"run",lambda self:asyncio.run(pilot_run(self)))
    assert console.main(["--binary",str(binary),"--ui","--image-metrics",str(output)])==0
    path, = output.glob("capture-*.json")
    record = json.loads(path.read_text())
    assert record["mode"]=="off" and record["stale"] and "jobs" not in record
    assert record["refreshes"]["counts"]=={"attempts":2,"incomplete":1,"unobservable":1}
    assert record["refreshes"]["recent_refresh_ns"][0][0]=="overview"
    assert fake.log==[("--status",),("--snapshot",)]*2


def test_elapsed_posthistory_can_have_recording_gaps(offline_only):
    report = dict(id=1, complete=True, pre_lost=0, post_lost=0)
    sample = offline_only.Sample({"session":"A"}, incident=report)
    def text():
        return offline_only.render(sample, "incidents")
    assert "profile changes unobservable" in text()
    report.update(post_profile_changed=False, post_recording_interrupted=False)
    assert "PARTIAL" not in text() and "profile changes unobservable" not in text()
    report.update(post_profile_changed=True)
    assert "profile changed during posthistory" in text()
    report.update(post_recording_interrupted=True)
    assert "PARTIAL   Recording was disabled" in text()
