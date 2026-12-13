"""Optional Textual presentation for the attach-only diagnostic console."""
import asyncio
import time

from textual import work
from textual.app import App, ComposeResult
from textual.containers import VerticalScroll
from textual.widgets import Input, Static

from diagnostic_console import ERRORS, MAX_FILTER, PROFILES, VIEWS, render


class Dashboard(App):
    TITLE = "yabai diagnostics"
    ENABLE_COMMAND_PALETTE = False
    CSS = """
    Screen { background: #101722; color: #e0e8f2; }
    #nav { background: #24364c; color: #cceaff; padding: 0 1; }
    #health { color: #7ee5cb; padding: 0 1; }
    #health.stale { color: #ffb982; }
    #content { height: 1fr; padding: 0 1; }
    #prompt { display: none; }
    #notice { color: #ffd38b; padding: 0 1; }
    #help { background: #1a293a; padding: 0 1; color: #b6cce3; }
    """
    BINDINGS = [(str(i), f"view('{name}')", name) for i, name in enumerate(VIEWS, 1)] + [
        ("space", "pause", "Pause"), ("r", "poll", "Refresh"), ("/", "prompt('filter')", "Search"),
        ("p", "prompt('profile')", "Profile"), ("e", "control('export')", "Export"),
        ("m", "control('mark')", "Mark"), ("escape", "dismiss_prompt", "Cancel"),
        ("q", "quit", "Quit"),
    ]

    def __init__(self, client, current, view="overview", interval=5, search="", directory=None, feed=None, retained=None, images=None):
        super().__init__()
        self.client, self.current, self.view_name = client, current, view
        self.images = images
        self.refresh_metrics = None
        self.retained = retained
        self.interval, self.search, self.directory, self.feed = interval, search, directory, feed
        self.paused = self.busy = False
        self.stale = ""
        self.prompt_mode = ""

    def compose(self) -> ComposeResult:
        yield Static("   ".join(f"{i} {name.title()}" for i,name in enumerate(VIEWS, 1)), id="nav")
        yield Static(id="health", markup=False)
        if self.images:
            yield Static(id="images", markup=False)
        with VerticalScroll(id="content"):
            yield Static(id="rows", markup=False)
        yield Input(id="prompt", max_length=MAX_FILTER)
        yield Static(id="notice", markup=False)
        help_text = "/ Search   Esc Cancel   q Quit"
        if self.client:
            help_text += "   Space Pause   r Refresh   p Profile   m Mark   e Export"
        if self.retained:
            help_text += "   b Back   n Next   g Revision   c Compare"
        yield Static(help_text, id="help")

    def on_mount(self):
        if self.images:
            self.bind("i", "prompt('images')")
            self.bind("x", "stop_images")
            self.bind("s", "still")
            self.image_status()
            self.set_interval(1, self.image_status)
        if self.retained:
            self.bind("b", "step(-1)")
            self.bind("n", "step(1)")
            self.bind("g", "prompt('revision')")
            self.bind("c", "prompt('compare')")
        if self.feed:
            self.feed.start()
        self.draw_sample()
        self.set_interval(1, self.draw_health)
        if self.client:
            self.set_interval(self.interval, self.poll)

    async def on_unmount(self):
        if self.images:
            self.images.close()
            if self.images.started:
                await asyncio.to_thread(self.images.worker.join, 3)
        if self.feed:
            self.feed.close()
            await asyncio.to_thread(self.feed.worker.join, 2)

    def action_stop_images(self):
        if self.images:
            self.images.close()
            self.image_status()

    def action_still(self):
        if self.images and not self.paused and not self.busy and not self.stale:
            self.notice("Still queued" if self.images.submit("manual") else "Still request refused")

    def image_status(self):
        images = self.images
        state = images.status()
        mode = "stopped" if state["closed"] else state["mode"]
        scope = images.scope
        prompt = f"i Configure {images.mode}   x Stop" if not state["closed"] else "Restart UI to rearm"
        if mode == "manual":
            prompt += "   s Still"
        if (not state["closed"] and images.started and
                time.monotonic()-self.current.received > max(15, self.interval*2)):
            images.close()
            mode = "stopped"
        if mode == "buffered" and not self.paused and not self.busy and not self.stale:
            images.submit("sample")
        kept = " ".join(f"{row['serial']} {row['tier']} {row['phase']} #{row['incident']}" for row in state["timeline"])
        if state.get("review"):
            prompt += f"   Private review {state['review']}"
        if state.get("saved"):
            prompt += f"   Saved {state['saved']}"
        self.query_one("#images", Static).update(
            f"Images {mode} {state['seconds_left']}s   PID {scope.pid}   Window {scope.wid}   Display {scope.display}   {prompt}\n"
            f"Non-atomic   {kept or 'No retained stills'}   {state['metrics']}   {state['drops']}")

    def notice(self, text):
        self.query_one("#notice", Static).update(text)

    def draw_health(self):
        health = self.query_one("#health", Static)
        if not self.client:
            health.update("OFFLINE    Reading history" if self.busy else "OFFLINE    Retained evidence only")
            return
        age = max(0, time.monotonic() - self.current.received)
        stale = self.stale or ("overdue" if age > max(15, self.interval * 2) else "")
        label = "PAUSED" if self.paused else "READING" if self.busy else "ATTACHED"
        if stale:
            label += "   STALE " + stale
        health.set_class(bool(stale), "stale")
        health.update(f"{label}    Last received {age:.0f}s ago    Refresh {self.interval}s")

    def draw_sample(self):
        try:
            text = render(self.current, self.view_name, self.search)
        except ERRORS:
            self.stale = "invalid reply"
            text = "Evidence unavailable"
        self.query_one("#rows", Static).update(text)
        self.draw_health()

    def poll(self):
        if self.client and not self.paused and not self.busy:
            self.begin(self.view_name)

    def begin(self, view, control=None):
        self.busy = True
        self.draw_health()
        self.collect(view, control)

    @work
    async def collect(self, view, control):
        metrics = self.refresh_metrics
        if metrics:
            start = time.monotonic_ns()
            received = None
        try:
            if control:
                message = await asyncio.to_thread(self.client.control, control,
                                                  self.current.status["session"], self.directory)
                self.notice(message)
            if self.feed and view in ("timeline", "performance"):
                current = self.feed.read()
            else:
                current = await asyncio.to_thread(self.client.fetch, view)
            if self.paused:
                return
            if metrics:
                received = current
                elapsed = time.monotonic_ns()-start
            if current.status["session"] != self.current.status["session"]:
                self.action_stop_images()
                self.notice("Session changed. Previous evidence is no longer live.")
            elif self.stale:
                self.notice("Reconnected. No previous control was retried.")
            self.current, self.view_name, self.stale = current, view, ""
            if self.images and self.images.started and current.incident and self.images.mode != "manual":
                try:
                    await asyncio.to_thread(self.images.submit, "incident", current.incident)
                except ERRORS:
                    self.action_stop_images()
                    self.notice("Still unavailable. Structured evidence retained.")
        except ERRORS as exc:
            self.action_stop_images()
            self.stale = type(exc).__name__
            if control:
                self.notice("Control or refresh unconfirmed. Inspect current state before retrying.")
            else:
                self.notice("Disconnected or incompatible. Last sample retained. Retrying on refresh.")
        finally:
            if metrics:
                metrics.finish(view, control, elapsed if received else None, received)
            self.busy = False
            if self.is_running:
                self.draw_sample()

    def action_step(self, direction):
        result = self.current.selection
        revision = result["revision"]
        ordered = result["retained"]
        for target in ordered if direction > 0 else reversed(ordered):
            if (target - revision) * direction > 0:
                self.navigate(target)
                return
        self.notice("No further retained revision in that direction.")

    def navigate(self, revision, compare=None):
        if self.busy:
            self.notice("Wait for the current revision request.")
            return
        self.busy = True
        self.draw_health()
        self.select_revision(revision, compare)

    @work
    async def select_revision(self, revision, compare):
        try:
            self.current = await asyncio.to_thread(self.retained.select, revision, compare)
            if compare is not None:
                self.view_name = "overview"
            self.notice("")
            self.query_one("#content").scroll_home(animate=False)
        except ERRORS:
            self.notice("Selection refused. Check revision range and order. Previous view retained.")
        finally:
            self.busy = False
            if self.is_running:
                self.draw_sample()

    def action_view(self, view):
        if not self.client:
            self.view_name = view
            self.draw_sample()
        elif self.busy or self.paused:
            self.notice("Resume or wait for the current request before changing views.")
        else:
            self.begin(view)

    def action_poll(self):
        self.poll()

    def action_pause(self):
        if self.client:
            self.paused = not self.paused
            if self.paused and self.images and self.images.started:
                self.action_stop_images()
            self.draw_health()
            self.poll()

    def action_control(self, name):
        if not self.client or self.paused or self.busy or self.stale:
            self.notice("Controls require a live, unpaused attachment.")
        elif name == "export" and not self.directory:
            self.notice("Start with --directory to enable explicit private export.")
        else:
            self.begin("incidents" if name in ("mark", "export") else "overview", name)

    def action_prompt(self, mode):
        if mode == "profile" and not self.client:
            return
        self.prompt_mode = mode
        prompt = self.query_one(Input)
        prompt.placeholder = ("Profile: off, minimal, standard or trace. Enter applies."
                              if mode == "profile" else "Literal terms. Enter applies, empty clears.")
        if mode == "images" and self.images:
            options = "pin ID or delete ID"
            if self.directory:
                options += " or review ID (writes private HTML with sensitive pixels)"
            prompt.placeholder = (options if self.images.started else
                f"Sensitive pixels. Type allow {self.images.mode} {self.images.scope.wid} for this window")
        elif mode == "revision":
            prompt.placeholder = "Exact revision number. Enter selects and clears comparison."
        elif mode == "compare":
            prompt.placeholder = "Earlier revision number. Enter compares, empty clears."
        prompt.value = self.search if mode == "filter" else ""
        prompt.display = True
        prompt.focus()

    def action_dismiss_prompt(self):
        self.prompt_mode = ""
        self.query_one(Input).display = False
        self.query_one("#content").focus()

    def on_input_submitted(self, event):
        mode = self.prompt_mode
        self.action_dismiss_prompt()
        value = event.value.strip()
        if mode == "images" and self.images:
            images = self.images
            try:
                if self.busy or self.paused or self.stale or images.closed:
                    raise ValueError
                if not images.started and value == f"allow {images.mode} {images.scope.wid}":
                    images.start(self.current, consent=True)
                    self.notice("Window permission will be checked on each attempt. x stops and discards stills.")
                else:
                    action, serial, *args = value.split()
                    if (action not in ("pin","delete","review","export") or len(args) != int(action=="export")
                            or not images.submit(action,int(serial),*args)):
                        raise ValueError
                    self.notice("Image operation queued. Check the timeline for confirmation.")
            except ERRORS:
                self.notice("Image command refused. Use a live snapshot and the exact prompt.")
        elif mode == "filter":
            self.search = value
            self.draw_sample()
        elif mode in ("revision", "compare") and self.retained:
            current = self.current.selection["revision"]
            if mode == "compare" and not value:
                self.navigate(current)
            elif not value.isascii() or not value.isdecimal() or len(value) > 20:
                self.notice("Expected an unsigned revision number.")
            elif mode == "compare":
                self.navigate(current, int(value))
            else:
                self.navigate(int(value))
        elif mode == "profile":
            if value in PROFILES:
                self.action_control(value)
            else:
                self.notice("Unknown profile. No change sent.")
