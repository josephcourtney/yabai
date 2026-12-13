# Automatic floating recovery (Claude incident, 2026-12-10)

[Tart guest evidence](tart-qualification-2026-12-13.md) at e41a979 and 24c373a. FQ1–6, 9 and 12 passed with the inset. FQ7 remains partial.

## Evidence

Production revision b76188e9, window 23638/PID 49964: the launch log registered an AXWindow/AXStandardWindow root; the later query showed normal level, movable/resizable, nonsticky, visible, floating, no split in BSP Space 5. Explicit float toggle restored BSP membership with the same ID and Space. The specific original predicate is unknown; this is a regression hypothesis, not a proven initial AX fault.

## Contract

* Effective WINDOW_FLOAT remains compatible with the existing query ABI. Origin and reason mask are independent metadata. User, rule, scratchpad, structural, global and automatic exclusions are distinguishable; only automatic/global exclusions may be recovered. No Claude-specific exception.
* Initial reasons: global disabled=1, sticky=2, immovable=4, nonstandard=8, nonstandard level=16, small fixed=32, nonroot=64, ineligible=128, empty=256, failed insertion=512. The snapshot stores initial and current classification reasons (not a promise of live property state).
* One AX read job at a time; minimum 250 ms pump interval, five-second per-window retry, existing AX observation deadline; no unbounded work queue. Lifecycle/focus/geometry/Space/order events prompt checks; existing reconciliation and five-second maintenance ticks provide fallback, even with diagnostics off.
* Owner revalidates token, AX/application identity, intent revision, frame, epoch, Mission Control generation, owner PID, exactly one visible user Space, tiled view and no pressed mouse button/gesture. Only an eligible root with fresh standard, positive-area, movable, nonsticky, nonfullscreen, nonminimized properties is admitted. Never migrate to the currently focused Space. Failed BSP insertion restores the exclusion.
* A rule or scratchpad that has explicitly excluded a window takes precedence; globally toggling management does not erase explicit exclusion. Non-real or child windows are conservatively structural, not automatic recovery candidates.
* Diagnostics snapshot adds origin, masks, revision and transition time. With recording enabled, a separate bounded management history retains transitions independent of title churn. The ordinary history and incident ring also include transitions. Minimal/standard aggregate fast title events/worker records; trace retains raw events. The diagnostic structural check remains passive.

## Qualification gates (not claimed completed)

1. Run `just test-float-policy`, `just test-local`, and native build on macOS.
2. On disposable BSP Space, open a controlled window with a temporary automatic exclusion, release it, and verify automatic insertion on the same Space; verify initial reasons and recovery transition. Repeat with diagnostics off.
3. Float manually, apply manage=off and create scratchpad; verify none is automatically admitted, including global management off/on. Exercise a stale observation by destroying/recreating or changing intent, hidden/float Space, Mission Control, drag and insertion failure. Check no unrelated window changes.
4. Replay Claude relaunch and capture `diagnostics --snapshot`, `--management-history`, and `--check all`; a non-reproduction is not proof of the historical predicate.
5. Finish the pre-existing C1/P05 interactive qualification before promoting the diagnostic/recovery stack to production. No GitHub Actions; no automatic deployment or main merge.

Known scope: structural/AXUnknown registration failures remain handled by the existing discovery path, not promoted by this recovery. Exact live AX timing and performance require macOS qualification. A single slow external AX RPC can outlast its deadline; a late result is discarded.

## Capture and safety refinements

Startup classification is recorded when diagnostics were enabled on launch, before event-owner activation. A successful AX probe that still fails policy updates the current reason mask only when the reasons change. A mouse gesture between probe submission and completion invalidates the observation. A node already present in the target tree without a managed-map entry is not recovered by this path; that inconsistency is reserved for structural diagnostics. Read-only daemon requests do not trigger operational recovery.

For a running qualification daemon, `just diagnostic-management-export /path/to/private/evidence` produces one bounded, private capture containing the cached snapshot and management-only history from the same daemon session. These are sequential observations, not an atomic snapshot. For an ordinary running daemon, `./bin/yabai -m diagnostics --management-history` provides the read-only history directly.

## FQ live harness

Build the signed native fixture and the existing capture/AX helpers:

    just build
    just build-qualification-helpers
    just build-float-fixture

Stop the ordinary yabai daemon explicitly (the runner refuses any existing daemon or Borders/Scroot); keep the terminal on a different display if available. Select an empty, unlabeled, visible user Space on the intended display. Record the Space index, stable Space ID and actual CG display ID using the ordinary daemon's query before stopping it, or use the same identifiers from a temporary read-only candidate session. The runner owns its inert-config diagnostic daemon and refuses a changed identity, topology, foreign window, or nonempty/incorrect target. Default layout is float, so explicitly authorize temporary BSP provisioning:

    just qualify-float SPACE_INDEX SPACE_ID DISPLAY_ID /tmp/yabai-fq-unique --provision-empty --audible

Click the empty desktop on the test display during preparation; the control terminal may remain visible on another display. No requirement for a single display. Do not use keyboard/mouse during the automated phases. The runner only terminates its own children and restores the selected layout if independently verified empty; a cleanup refusal is reported. Screenshot scope defaults to exact fixture windows; broader display captures require explicit selection. The archive is private; review before sharing.

The native fixture creates a small standard NSWindow without NSWindowStyleMaskResizable; the independent AX observer must actually confirm size is not settable, and the daemon must independently record the small-fixed reason. The harness then enables resizability on that same window and requires same WindowServer ID, registration generation, exact tree membership, matching AX/CG/cache frames and ordered recovery history. If AppKit changes the window identity or reports unexpected AX capabilities, the harness refuses instead of claiming recovery. No daemon test injection or forced unfloat is used for FQ1/FQ12.

Coverage: FQ1, FQ2, FQ3, FQ4, FQ5, FQ9 and FQ12 automated; FQ7 destroy/recreate only (in-flight race unproven). FQ6 global management intentionally not mutated on an occupied desktop. FQ8 human gesture/Mission Control, FQ10 controlled performance comparison, FQ11 Claude/Zen and deterministic in-flight FQ7 remain pending. The report cannot mark the entire FQ suite passed. Native build and live test results are not yet known.

### First FQ run: 2026-12-10

The run reached FQ2: daemon management history records window 26649/token 64424536089 with automatic origin, initial reason 32 (small fixed), and no structural violations. The independent witness rejected movability; the original raw AX sample was not retained. Treat numeric CF Boolean boxing vs JSON boolean as the leading hypothesis, not a proven raw value. The driver now emits explicit JSON booleans and the runner accepts only boolean or integer 0/1 with AX success. Rejected samples retain raw AX status/value and exact fixture witness. Cleanup now requests graceful fixture quit, records target Space and CG obstruction identities/geometry, and retries only verified retiring fixture identity, never foreign membership. Native qualification remains required.

### December 13 · FQ hold coverage

At 9cb25b22 a 12.1-second first observation could certify a 12-second exclusion. A delayed wakeup could also leave the interval unobserved. Three clock controls failed in a Tart guest copy. The hold now measures from the first completed sample through the last, refusing observation gaps above three 600 ms poll intervals including the initial read. This conservative sampling limit still cannot exclude transitions between reads. Reports retain span, sample durations and maximum gap including the partial FQ7 control. All 27 float runner tests passed in the same guest copy. Live FQ requires the updated runner and a newly qualified checkout.

### December 13 · FQ timing refusal in Tart

At e41a979 the inset trial passed FQ2, FQ1, FQ9, FQ3 and FQ5. The validated FQ4 rule reads included a 2.213-second gap. The 1.8-second guard stopped the run. No contradictory sample was seen, but continuous exclusion remains unproven. The prior loop always added 600 ms after the read. The last two observation timestamps alone cannot attribute all elapsed time to a specific command. A simulated 400 ms first read and 1.4 s second read reproduced a two-second gap. The revised loop budgets the same 600 ms between starts, without catch-up bursts. It reports wait and probe separately on failure and keeps the maximum gap and full hold duration unchanged. The new control and all other focused runner tests passed in the VM. Confirm in a new combined run.

## Later Tart controls · December 13

A separate [instrumented FQ7 pair](tart-qualification-2026-12-13.md#in-flight-fq7-control-in-an-isolated-build) demonstrated retirement during a fresh read handoff. The [sticky controls](f1-evidence.md#explicit-sticky-intent-and-stale-observations) exercise revision changes and same-ID reuse synthetically. The [pressed-button trial](tart-qualification-2026-12-13.md#pressed-button-fq8-control) at 70e4d156 observed exclusion while held and recovery after release. Mission Control, physical gestures and real sticky transitions remain unqualified.
