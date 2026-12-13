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

## Executable continuity and cancellation follow-up

A native `WindowObserver` now requires `expected_sha256` with exactly the keys `binary`, `observer` and `helper`. Supply lowercase hexadecimal SHA-256 digests from an independently trusted build record. Do not derive trusted values by hashing whatever happens to be at the launch path. Construction verifies the three resolved files before consent can be armed. The synthetic adapter seam permits an injected callable without pins. Treat that callable as trusted test code.

Resolved files must be executable regular files owned by the current effective UID or root, with no group or other write permission or set-ID bits, and between one byte and 128 MiB. Each worker launch brackets the call with checks of all three files' device, inode, ownership, mode, size and modification and change timestamps. The non-image diagnostic capture CLI now pins its user-selected resolved executable paths and verifies file identity across calls, without requiring build hashes. Restart after a rebuild. A post-launch mismatch discards the reply. These checks cannot make path verification and process launch atomic, authenticate code signatures or provenance, or attest the running daemon's in-memory image. The host and executable directories must remain trusted.

A nonblocking guard spans preflight as well as the pending ticket. The base64 text size is checked before decoding. Withdrawal and deadlines are checked after reply decoding and after image validation. If validation has already retained a new still, withdrawal or expiry at that final check deletes the new still and disables the recorder. Counters in this late case record both a completed capture and a drop. Prior reviewed or pinned images retain their existing policy. No trigger starts a background capture loop.

Subprocess requests now require a finite positive timeout up to 60 seconds and a positive integer byte limit if supplied. Timeouts or withdrawal during pipe reads or child waits signal the private process group while its leader is unreaped. The immediate child is reaped. This does not contain detached descendants or impose a hard deadline on process creation, filesystem calls or decoding. Replies must be UTF-8 schema 1 JSON with at most 64 nesting levels, finite floats, integer tokens of at most 20 digits excluding sign and no repeated keys. The existing 8 MiB wire cap applies. Decoded objects can occupy more memory. Private exports enforce the byte budget during incremental encoding.

Synthetic controls cover startup digest mismatch, missing pins, permissions, file substitution, oversized executables, reentrant preflight, inherited stdout, invalid budgets, malformed replies, cancellation during decoding and post-validation withdrawal. They exercise synthetic Python children and fake observer adapters. No native capture, screenshot, UI or daemon was used. Native latency, permission behavior and GQ5 overhead still require separately authorized isolation.

The full diagnostic suite passed 219 tests with the optional dashboard dependencies installed.

```sh
d=$(mktemp -d)
PYTHONPATH=scripts UV_CACHE_DIR=.cache/uv uv run --no-project --isolated --with-requirements requirements-test.txt --with-requirements requirements-dashboard.txt python -m pytest -q --basetemp="$d/pytest" tests/test_diagnostic*.py -x --tb=short
```

## Optional Textual session

The live console accepts `--binary PATH --ui --window-images FILE` with an initial snapshot view. FILE is a user-owned private JSON document with exactly schema 1, mode (manual, incident or buffered), scope (session, epoch, pid, application_generation, wid, generation, display), observer and helper executable paths, and sha256 as defined above. Use numeric identity fields except the session string. A policy file never enables capture. Leave this option out for ordinary use. Native trials require operator isolation, reviewed trusted identities and explicit consent.

The [external owner](../scripts/diagnostic_image_session.py) starts only after the operator presses i and types the displayed allow phrase including the mode and window ID. Manual s requests one still. Incident mode uses marks seen in the incidents view, including m, after arming. Buffered mode adds opportunistic samples at most every three seconds while the UI is responsive. No automatic mark or incident polling. One waiting slot allows an incident to displace a queued sample. A running helper is never duplicated. The recorder rechecks each trigger. Pin and delete by serial through i. The UI shows non-atomic timeline entries, scopes and losses. The session ends on x, pause, loss of attachment, terminal worker failure, exit or a cooperative five-minute limit. The worker cancels and discards all session images, including pins. Ordinary exports exclude pixels.

254 diagnostic tests passed with Textual, including a headless consent pilot, priority, frozen incident identity, in-flight withdrawal, expiry, private settings and refusal of offline or non-UI capture. No live observer, permission request or pixels were acquired. Attachment identity, timing, display and consent interactions remain native gates. Finite CLI parity and native resource limits remain open.

### Private review and explicit inclusion

With a dedicated private local `--directory`, i then `review ID` writes one temporary HTML file containing the original PNG, observed bounds, interval and a one-use confirmation code. This explicitly places sensitive pixels on disk. The [reviewer](../scripts/diagnostic_image_review.py) uses the existing private writer, shared file and byte quotas, restrictive content policy and no external resources. The console displays the basename only. Inspect the page locally. No viewer starts automatically. Choose a viewer that will not cache or sync sensitive material. No automatic redaction. Use `export ID CODE` only after reviewing the full image. This saves a separate private JSON file including that still. Ordinary e exports always exclude pixels.

The owner removes its page on replacement, image removal, export and clean stop. A crash, interrupted publication, filesystem error or file substitution can leave sensitive material. Check the private directory after every run. Deleting an in-memory still cannot remove a saved JSON export or browser copy. A confirmation code establishes access to the page, never human comprehension. Directory trust and local file protection remain necessary. No protection against another same-user writer is claimed.

A deleted review page initially still permitted inclusion. The owner now checks for the original file and private mode at confirmation, with no unlink of a substituted inode. The 260-case Textual-enabled diagnostic suite passed including missing, substituted and unsafe review paths, exhausted budget, incorrect and repeated confirmation, separate export, encoded image equality, metadata exclusion and worker shutdown. The fixtures used synthetic bytes only.

### Consent expiry during capture

The UI checked its five-minute deadline between jobs. With 100 ms left a new probe still received a full second. The worker now limits each subprocess to remaining consent measured on the evidence clock, refuses subsequent stages at expiry and discards images whose validation finishes at or past the limit. The UI separately stops queue admission. Counts for validated images include any later discarded after validation. Queued cancellation is reported separately. These deadlines cannot preempt kernel or filesystem stalls or reverse OS work already issued.

Four synthetic probe, capture, validation and in-budget controls reproduced the missing timeout cap. After correction 87 image tests and the encompassing 266 Textual-enabled diagnostic tests passed. No real screenshots or permission changes. Native privacy, association, resource and timing qualification remain open.

## Single manual request from a terminal

Use the same private policy described above with mode `manual`. On a consenting disposable fixture only, attach to the intended existing session from an interactive terminal.

```sh
python3 scripts/diagnostic_console.py --binary ./bin/yabai --still \
  --window-images "$policy" --directory "$private_review"
```

Check PID, window and display before typing the displayed phrase. Enter cancels. The command checks the selected identity again, requests one capture and writes the temporary review page described above. Inspect the local page in the chosen directory. Enter discards the review, or type its export command for a separate private JSON copy. Each prompt waits up to 90 seconds for line input. Input from a pipe or raw terminal is refused. A terminal can be automated and does not authenticate a person. Check for leftover files on interruption, especially after requesting export. The same worker, trust and privacy limits apply. No incident or buffered capture in this command.

318 Textual-enabled diagnostic tests passed, including synthetic single requests, attachment changes before capture and export, cancellation, review cleanup, invalid confirmation and pseudo-terminal line handling. No live pixels or permission changes. GQ5 remains open.

## Review diagram

The private review page keeps the PNG intact and draws a separate local-pixel diagram for mismatches. The blue rectangle covers the independent CG window at the captured pixel dimensions. The dashed orange rectangle uses the recorded layout target relative to that window's global point origin, scaled by the helper's pixel scale. The diagram can extend beyond the image. Exact matches display text instead. These are exact comparisons of serialized frames, independent of daemon settlement tolerance.

All four model checkpoints must identify the same attempted effect, start time, target and epoch. Invalidation keeps the old serial in the daemon, so superseded effects are explicitly excluded. Missing intent, ambiguous mapping, shifted content origin or incompatible dimensions suppress the diagram. Cached frames never substitute for a target. The diagram cannot establish write success, current intent between checkpoints, settlement or the contents of any pixel.

332 Textual-enabled diagnostic tests passed, including 14 synthetic diagram cases covering negative origins, 2× scale, target replacement on either side of capture, withdrawal, mismatches, invalid metadata and exact equality. Native visual alignment and overhead remain unverified.

## GQ5 console measurements

The optional `--image-metrics DIR` flag brackets one live UI run, including shutdown. It neither arms capture nor submits work. Use only with an independently authorized disposable fixture and a fresh private output directory. First collect a capture-off trial with no policy. Use the same build, profile, workload, session, polling interval, view, duration and scripted operator timing for the second run. Supply the reviewed policy and confirm its scope in the dashboard for that run. Test one enabled mode at a time. No screenshot consent is inferred from requesting measurements.

```sh
python3 scripts/diagnostic_console.py --binary ./bin/yabai --ui --image-metrics "$off_dir"
python3 scripts/diagnostic_console.py --binary ./bin/yabai --ui --image-metrics "$on_dir" --window-images "$policy"
```

The private JSON has kind `image_metrics`. It includes the CLI file digest, session digest and sampled profile, refresh timing, process resource counters and elapsed monotonic time. A complete overview, topology, windows or BSP snapshot contributes a hash of session, topology epoch, sorted window incarnations and Space IDs. Stale, incomplete, unobservable, changed or missing samples and profile changes must be investigated. Hash agreement does not prove continuous identity or equal event load. The last endpoint is the last dashboard sample. Neither a new final query nor additional polling is performed.

- Refresh samples cover the UI worker's read through reply arrival, excluding rendering and successful controls. A broker read can return cached data. The latest 512 successful reads carry their view names. Missing reads remain in the counts. Measure daemon IPC, dispatcher and queue tails separately with the established Q2/Q5 instruments.
- Difference the two CPU readings for the console and reaped children separately. The latter includes other CLI children. Max RSS uses native getrusage units, bytes on macOS. Values are process lifetime high-water marks. They cannot be subtracted to obtain allocation deltas or summed to obtain simultaneous memory. Measure the daemon and external broker separately.
- A configured control can remain unarmed. Require the intended mode and trigger, a terminated worker, matching endpoints and observed delivery. For each trigger, admitted work ends as delivered, failed, replaced, expired or cancelled. Busy refusals precede admission. Suppressed polling and invalid triggers are outside that denominator. Delivery means the worker returned a serial. It cannot certify focus preservation or correct visual association. The last 512 completed jobs include failed work in queue and total times. The recorder's separate capture latency ends at the image response before post-validation. Peak sampled storage counts resident encoded images at worker boundaries. Measure disk usage separately.
- No title, path, window ID, pixel, review command or raw session token is required in this record. The directory has the same quota and file protections as other private exports. Interruption or a changed executable can leave a partial record. A crash or storage failure can leave none. Preserve failures and check cleanup.

This is measurement infrastructure only. No automated pass verdict, capture-specific budget, independent visual validation, matched native trial, denial or sleep/wake test has been established. Existing Q2 and Q5 thresholds still apply.

341 Textual-enabled diagnostic cases passed, including capture-off UI polling with a simulated disconnect, retained worker metrics after cleanup, interruption, changed executable, withdrawal, bounded timing history and same-ID generation changes. No live permission probes, capture, window input or daemon evaluation ran in these controls.

Use `python3 scripts/diagnostic_image_metrics.py "$off_file" "$on_file"` to screen two private records. The reader requires a matching CLI digest, platform, session, profile, complete sampled identity sets, polling interval and ordered sequence of snapshot views. It refuses controls, missed reads, changed or incomplete inventories, truncated timing histories, missing deliveries and inconsistent job totals. Keep both original records even on refusal. Incident pages are historical and cannot prove a matching current workload. This comparison is for stable snapshot-view trials. Compare durations, CPU, RSS, sample counts and nearest-rank tails explicitly. Small-sample p99 can equal the maximum. A printed comparison cannot attest to equal stimulus, actual daemon identity, absence of faults between samples or any acceptance threshold. The synthetic paired trial and 19 adverse mutations passed.
