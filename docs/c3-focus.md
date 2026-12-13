# C3 focus and Space precedence

Development evidence only. The isolated adapters below exercised no desktop,
Dock, Accessibility client, user Space or live daemon. Q3 remains open.

## Pinned audit and implementation

The [decision ledger](upstream-integration-decisions-2026-12-01.md) and
[C0 source inventory](c0-o0/provenance/) retain the full upstream sets.
The following changes adapt those patches to the existing owner.

* **M05, e1c79b6d.** Ported the four coordinate words from asmvik/yabai
  `933237bfaed5197dc94f1f3fe698cb4daee537e7` in
  `window_manager_make_key_window`. The event pair, process, key ID and
  calling convention are unchanged. Christian-SC26/yabai
  `7956bd995302ce74688a00629a1a62f53605995d` adds debugger-specific
  following. No reproduction supports that conditional change here.
* **M07, a431a688 and owner marker guard.** Adapted Christian-SC26/yabai
  `f65d1dcd94be83e5ecc0851983227b50f715e352`. Previously both directions
  could return the last Space for a missing source. Global order, numeric
  selectors, first/last and gesture endpoints now share a typed inventory
  traversal. It prefers ManagedSpaceID, falls back to id64 when absent and
  rejects malformed IDs and duplicate requested endpoints. The owner skips
  known temporary Mission Control markers. Off-owner reads never consult
  owner-only history. Cross-display swap uses the lazy view lookup and
  propagates an early swap error before requesting focus. This does not
  establish cross-display transfer correctness.
* **M02.** Christian-SC26/yabai `2cdd9e4b3e1fe4a7c62eae68b99b78c163ab5ec4`,
  `ca57b75e6ff05cfeecb439e90a77edc3efe9d719` (also pomortl),
  `5b8ae8dee5b3e426cb303bc84efbfef4080093a2`,
  `e6b916bb50d35c553c631be3653cb0a22463edda` and tests
  `5d96c593cd9effc77d2392632b675f2774141f77`,
  `47d4e780e5b066d5cf090c6a688174b68c7a0240` guard an upstream
  restoration loop. Local Mission Control exit probes repair membership
  and geometry without such a loop. They retain their independent generation.
  The local implicit Space requests are queued activation and window-focus
  notifications when skip_window_focus_animation is enabled (default off).
  The producer stamps those events before publication. Successful explicit
  space --focus, space --switch, display --focus and display --space commands
  advance an atomic generation on the owner. Failed commands and internal
  requests do not. Delayed registration and deminimize replays have a
  reserved stamp. Older and replayed events still update normal focus
  bookkeeping but cannot request another Space through this path.
* **M03 and M07.** Adapted focused-window and sticky guards from
  Christian-SC26/yabai `ca2c582cce5e4477f092c52a6ebff9906fb1593e`,
  `cc2658ca3b1d6b7e79fe0cbd364c2af9ac23a947`,
  `4b0948d473b7393f664103c94f30039e4c24def5`,
  `d83501077123d43fb34fc423c0719f18a52926ff`,
  `33a40bf979029846c3c270ec45b74e3e1506042a` and reviewed
  performave/yabai-plus `0910c6097f50f26cb605eeb3c18ee857a707a30a`.
  The owner requires a tracked eligible normal-level focused window of the
  current foreground application with exactly one observed hidden user or
  fullscreen Space. Missing membership, multiple Spaces, sticky flags and
  stale window references suppress implicit follow. The previous first-window
  heuristic could select another Space of the same process. Both gesture
  endpoints must exist on one display. A failed allocation or changed source
  aborts before PSN assignment and cursor movement. No additional restore
  timer, private keyboard transfer, empty-desktop click or policy was added.

## Local evidence and outstanding work

On the development tree following a431a688 the targeted pytest run passed
52 tests across test_c3_focus*.py, test_c3_mission_control.py,
test_p0_observer_lifecycle.py, test_sa_crash_regression.py and
test_qualify_interactive.py. The three focus fixtures compile with ASan and
UBSan. The byte test captures both complete outbound records for consecutive
IDs. The CoreFoundation selector test uses synthetic narrow/wide numbers,
missing keys, malformed and empty inventories, unknown IDs, edges, markers
and multiple displays. The manifest fixture dispatches the command parser,
event queue and both focus handlers, including stale and fresh events,
pending AX focus, replays, rejected and unconfirmed commands, internal
requests, unavailable membership, wrong AX focus, Mission Control, animation,
allocation and PSN failure. It simulates destination visibility on completion.
Display effects, SA responses, AX observations and gesture posts are fakes.
The first fixture build encountered a test macro name collision. Renaming
the synthetic application resolved it. An additional per-handler assertion
passed in a separate rerun.

Q3 needs an exact candidate and controlled disposable windows and Spaces.
Check key input, AX focus, menu-bar display and actual membership after
Mission Control cancel, immediate explicit switches, app activation,
sticky/PiP and empty-Space cases. The generation orders enqueued notifications,
not OS callbacks first delivered after command completion. Command success
uses existing backend semantics and can mean submission. Native settlement,
lost completion, duplicate gestures arriving before visible changes,
direction and rapid-switch serialization remain S04 work. The lazy swap
path, unobserved markers, debugger scenario and live keyboard behavior have
no native qualification here. There is no promotion claim.
