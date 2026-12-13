# K1 mouse tap and Accessibility loss

[December 13 Tart results](tart-qualification-2026-12-13.md#k1-unmodified-mouse-delivery) cover controlled guest trials. Host qualification remains open.

2026-12-12 · U02 and U03 · development candidate based on
`c3dad9d20a686178ceda5713670d3a5b692c576d`. The implementation commit belongs
in the integration ledger. The native fixture evidence below came from a
shared working tree under development. It does not qualify a signed daemon.

## Provenance and adaptation

Inspected Christian-SC26/yabai [c002b9e3d5d24d4ec0d11c5ff4d0e56f015811bd](https://github.com/Christian-SC26/yabai/commit/c002b9e3d5d24d4ec0d11c5ff4d0e56f015811bd)
and [6d40af882e03dec412c9b354b2f661bba7b6bfe2](https://github.com/Christian-SC26/yabai/commit/6d40af882e03dec412c9b354b2f661bba7b6bfe2)
including the trusted-timeout regression and mock AX adapter. The latter
is the last mouse_handler.c change through the U01 reviewed head. Upstream
retries every five seconds indefinitely and exits with failure on revoked
trust. The local tap already cleared failed handles, retained its runloop,
joined its worker and kept mutable window tables off the callback thread.

- Startup continues tiling after tap creation fails. The process-lifetime
  watchdog checks trust every five seconds even when the tap is absent.
  It can enqueue one retry on the owner after the monotonic deadline.
  A full normal queue releases the pending flag and retains the deadline.
  Eight retry delays are 5, 10, 20, 40, 60, 60, 60 and 60 seconds, rounded
  up to the next watchdog tick plus queue latency. After exhaustion,
  explicitly setting `focus_follows_mouse` starts a fresh attempt. During
  backoff the setting updates only the requested mask.
- The tap callback on a disabled event checks trust, drops provisional
  input and puts cancellation before subsequent input. The owner checks
  trust again before re-enabling, abandons provisional drag, preview and
  feedback state, and schedules recreation if re-enable fails. Replacement
  invalidates queued samples from the retired generation. A one-second
  readiness timeout requests stop. Both stop paths join before release.
  Join still depends on the OS returning from in-flight framework calls.
- Revocation ends the entire process, discarding pending gestures and
  effects without an AX rollback, click injection or restart request.
  The callback disables its handle, and periodic detection uses process
  exit to release all input without reading the owner's tap reference.
  The reason goes to the system log. Exit success follows the local
  service's `SuccessfulExit=false` policy. Startup denial retains its own
  check. No PATH reminder, rapid restart or service modifications.
- `diagnostics --status` and `--statistics` expose `mouse_tap` with
  stopped, unavailable, disabled or enabled state, requested mask, failure
  count, monotonic retry deadline (zero if none), refused retries and stale
  samples. These reads do not initiate recovery.

## Offline evidence and limits

On arm64 macOS build 26A434, `python -m pytest -q tests/test_mouse_tap.py`
passed. The fixture substitutes CG tap and AX calls and runs real pthread,
CFRunLoop, queue and owner-handler code. It exercises missing, disabled and
sourceless taps, forced ready timeout, reserve refusal and retry, changed
mask, exhaustion, cancellation, late disabled event, fifty mask changes,
ordinary click forwarding, modifier click repost, interrupted click,
trusted timeout and failed re-enable. Two subprocesses require exit success
on untrusted timeout and on periodic detection with no tap. The former
requires the explicit disable witness.

The lifecycle path in `tests/native/mouse_tap.m` also passed separate
`-g -O1` sanitizer builds using the fixture's frameworks and defines.

| Sanitizer | Fixture executable SHA-256 |
| --- | --- |
| address,undefined | `8b5484ac04113c317d93b130dd1fa23674bf684dea4eb395c19d853236b1c72a` |
| thread | `4eb306b266608b4dcc5ce1ca72d2665f1f462274a30c202a7a17d5090a3dccf2` |

The builds emitted five existing CVDisplayLink deprecations. No actual
tap, WindowServer input, permission change, service or personal config
was involved. Signed native qualification remains open. In an explicitly
isolated operator session, verify actual tap refusal with working tiling,
mask recovery, normal click and drag delivery, disabled tap behavior,
revocation during a drag and while idle, process exit without relaunch,
and matched responsiveness. Do not change ordinary desktop permissions.
