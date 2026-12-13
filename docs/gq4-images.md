# GQ4 offline image policy and GQ5 controls

[diagnostic_images.py](../scripts/diagnostic_images.py) is a single-owner Python policy module for an external observer. It has no executable entry point, process launcher, desktop access, permission prompt, daemon connection or upload path. The [visual diagnostics design](runtime-diagnostics-design.md#5a-optional-visual-diagnostics-approved-2026-12-03) remains the live qualification contract. This increment exercises the [GQ2 helper](../scripts/qualification_capture.swift) data contract with synthetic inputs only.

## Observer contract

1. A new `Recorder` is off. Explicit `enable(mode, scope, consent=True)` replaces the prior policy. Scope fixes session, epoch, PID, application generation, window ID and generation, and display. General diagnostics and Screen Recording authorization do not confer consent. Display capture is unavailable.
2. Supply `request(kind, evidence, incident=...)` with a schema 1 snapshot pair bracketing independent CG observation, plus fresh GQ2 probe data and its monotonic timestamp. Require supported, authorized access, complete observation, a unique layer-zero match contained on the scoped display, matching generations and stable topology. Reject gestures, Mission Control, truncation and evidence older than one second. An incident needs a matching O7 mark at most five seconds old, preceding the observation.
3. The immutable returned ticket carries an inert `helper_scope()` window selector. A future worker must isolate capture, bound its output, cancel and reap on failure or withdrawal, and report `fail(ticket)` or `finish(ticket, metadata=..., png=..., end_ns=..., evidence=...)`. Completion requires the same pending ticket, fresh evidence after the interval, unchanged target and display geometry, compatible GQ2 coordinates, scale, dimensions and PNG structure. Structural and CRC checks do not decode or authenticate pixels.
4. The owner must call `tick()` periodically and `disable()` on consent withdrawal or permission loss. Timeout, failed helper and unobservable scope stop collection. Disabling discards pending work, rolling samples and unpinned promoted samples. Stale completions cannot repopulate the buffer. Expiry is cooperative.

## Provisional limits

| Mode | Allowed triggers | Minimum interval |
| --- | --- | --- |
| off | none | — |
| manual | explicit manual | 1 second |
| incident | supplied mark | 5 seconds |
| buffered | supplied sample or mark | 3 seconds per sample, 5 seconds per mark |

Allow four incidents per rolling minute. Suppress repeated or older revisions per nonincident trigger and repeated or older incident IDs within the current session. One ticket can be pending for two seconds. Busy requests drop immediately, including urgent requests. There is no scheduling or preemption. Each PNG is capped at 512 KiB, eight million pixels, 8192 pixels per axis and 512 chunks.

| In-memory tier | Count | PNG bytes | Lifetime |
| --- | ---: | ---: | --- |
| rolling | 3 | 1.5 MiB | 12 seconds |
| retained | 12 | 4 MiB | 300 seconds |
| pinned | 4 | 1.5 MiB | until deletion or recorder disposal |

A completed incident promotes rolling samples ending by the mark. Later pixels cannot establish earlier state. Retention preferentially evicts promoted samples. Pinning fails at quota. Local `timeline()` reports scopes and non-atomic intervals. `status()` exposes counts, losses, storage and latency including percentiles over up to 64 recent successes, without identities or pixels.

Export defaults to an image-free summary. Pixels can contain sensitive information. Every included serial requires `review(serial)` byte access and explicit selection with `reviewed=True`. The caller owns actual visual review. At most four images with original bytes, SHA-256, timing and mapping enter one private JSON file through `diagnostic_capture.private_write` (0700 directory, 0600 file, 4 MiB artifact, 64 files and 64 MiB directory limits). Exclude sensitive images. There is no automatic redaction. Local `delete(serial)` leaves prior exports untouched.

## Offline evidence and next gate

At checkout `49a5824d` with this increment, 39 synthetic image tests passed and the following combined run passed 98 tests.

```sh
d=$(mktemp -d)
UV_CACHE_DIR=.cache/uv uv run --no-project --isolated --with-requirements requirements-test.txt --with-requirements requirements-dashboard.txt python -m pytest --basetemp="$d/pytest" -q tests/test_diagnostic_images.py tests/test_diagnostic_capture.py tests/test_diagnostic_history.py tests/test_diagnostic_console.py
```

Controls cover consent, permission loss, stale and reused identities, future marks, topology changes, worker failure, late completions, bursts, image corruption, retention, export exclusion and reviewed selection. No live helper or daemon ran. Dashboard and CLI integration, worker lifecycle, priority scheduling, overlays and native GQ5 qualification remain open. Before enabling, use an explicitly authorized isolated fixture to compare capture-off and each mode under matched workloads. Measure CPU, RSS, queue, dispatch and IPC tails, capture latency, losses and disk usage. Exercise native denial, revocation, crash, timeout, sleep/wake, interrupted writes and focus preservation. Set measured budgets while preserving Q2/Q5 gates. The limits above are unqualified.

## Window-only helper transport after 82defdc7

The [external worker](../scripts/diagnostic_image_worker.py) connects the recorder to two fresh permission probes, two independent CG-only observations and four bracketing daemon snapshots. The caller owns executable verification and must run one worker outside the daemon and UI loop. Use the recorder's explicit per-window enable contract and call tick while idle. Withdrawal signals cancellation and permanently disarms that worker. Busy, off and too-frequent requests do no observation work. A single preflight second precedes the existing two-second ticket including the post-capture observations. The owner uses Darwin CLOCK_MONOTONIC throughout. The bounded subprocess reader checks cancellation while reading or waiting for exit, rejects duplicate JSON keys and kills and reaps its immediate child on failure.

The GQ2 Swift helper now supports a window-only pipe contract with an explicit containing display in addition to PID and WID. It checks authorization at entry and again after acquisition and encoding. It refuses regular-file stdout for this mode. No directory, PNG file, display capture or automatic fallback is used. Pipe type alone cannot authenticate a recipient. The worker supplies an anonymous pipe. Compressed output is capped at 512 KiB before transfer. The helper can use more working memory during acquisition and encoding. The external client measures the whole call as an uncertain interval. Unknown or changed postconditions discard the response.

The Swift helper compiled with the Apple SDK. It was never invoked. Initial synthetic positive cases failed because the fake CG read inadvertently advanced the model revision. Holding that independent sample fixed restored the required adjacent revisions. The Textual-enabled diagnostic and guidance suites passed 246 checks including denied and revoked authorization, changed identity, wrong display, oversized and malformed output, overload, cancellation with open and closed stdout, timeout, and three capture modes. No image consent, native timing, permission behavior or GQ5 result is inferred. The worker is not enabled by CLI or dashboard startup. Integration with explicit controls, executable verification and separate native budgets remains open.
