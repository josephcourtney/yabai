# PLAN — Approved development sequence

**Updated:** 2026-12-03. **Status:** implementation plan, not a claim of completion. Baseline: [ad5f190](https://github.com/josephcourtney/yabai/commit/ad5f1901225940c2766310d273187c018281430d). Design authority: [DESIGN.md](DESIGN.md), [runtime diagnostics](docs/runtime-diagnostics-design.md). Source traceability and all considered/deferred/rejected changes: [decision ledger](docs/upstream-integration-decisions-2026-12-01.md). Previous plan and historical progress ledger are preserved [at the baseline](https://github.com/josephcourtney/yabai/blob/ad5f1901225940c2766310d273187c018281430d/PLAN.md).

Only approved implementation, adaptation, retained-feature qualification and explicit reference-based test work appear here. A conditional port is approved only when its stated applicability and acceptance criteria are met; otherwise record no-op/blocked. No speculative feature expansion. C0–C3 denote foundational integration, O0–O8 diagnostics, N native tabs, R BSP/resize, I combined acceptance, D0–D5 interaction redesign. O9 is not scheduled. All new source work remains pending unless an existing source implementation is identified; do not mistake historical branch status for current main.

## 0. Ordered execution and gates

| Order | Work | Dependency / checkpoint |
| --- | --- | --- |
| 1 | C0 + O0: pin baseline, source map, tests, overhead budgets | Establish baseline before changes |
| 2 | C1: urgent queue, ownership, tree, parser, waits and lifetime fixes | Offline source gates per batch; recorder foundations may proceed separately |
| 3 | C2: IPC/SA hardening and capability-safe build | Q1 signed baseline; no forced payload install |
| 4 | O1–O4: recorder, snapshots, independent observers/checks | Q2 diagnostic native checkpoint; O1/O2 may overlap C1/C2 on isolated branch |
| 5 | C3: macOS lifecycle, focus, verified transfers, topology and subscription | Q3 grouped native desktop qualification |
| 6 | N + R: complete native tabs, visibility and resize compatibility | Q4 individual N/R gates, then combined native checks |
| 7 | O5–O6: bounded stream and TUI | Q5; can overlap C3/N/R once C2 and O1–O4 stable |
| 8 | I: final combined baseline | Q6 on exact final signed build; required before D |
| 9 | D0–D5: semantic intent planner and execution | Separate staged gates; O7–O8 can proceed independently after O6 |
| 10 | Post-D5: optional focus-dependent floating layering | Separate policy gate after shared layer resolver and native-tab baseline |

Urgent narrow safety fixes are not blocked by diagnostics; avoid bundling observability with behavioral changes. Finish N/R/I before D. Diagnostic O1–O6 is the independent priority; O7–O8 are approved follow-on work, not blockers for ordinary usage. Keep reversible branches and identifiable commits; consolidate native checkpoints only when prerequisites and offline tests pass. If native evidence cannot be collected, leave feature unqualified.

## 0a. GQ1–GQ5 — guided qualification and visual evidence (approved 2026-12-03)

GQ identifiers deliberately do not reuse the existing Q1–Q6 acceptance gates. This is test/diagnostic infrastructure, not a replacement for those gates. Prioritize GQ1–GQ3 on the P0.5 fixture branch; combine source work and offline tests before the next grouped native session. Finish the outstanding fixture-only Zen witness, then rerun exact P0.5 admission/recovery/geometry acceptance. Urgent safety fixes and offline work may continue independently. GQ4–GQ5 may overlap O5–O6; runtime capture is optional and must not block ordinary use.

| Batch | Implementation | Acceptance / dependency |
| --- | --- | --- |
| GQ1 | Shared typed requirements, read-only observations, stable readiness, conditional countdown, phase progress, explicit deadlines and failure classes; TTY and plain/JSON output | Fake clock/adapters: wrong Space, foreign windows, changing focus, unknown prerequisites, countdown resets, interruption, no mutation before final guard; no duplicated UI predicates |
| GQ2 | Signed independent ScreenCaptureKit helper; scoped window/display/all-display stills, nonprompting permission probe, bounded async capture, monotonic correlation, raw PNG + optional annotated derivative | Native capture authorization/denial/revocation, scope/identity/transform checks, Retina and multi-display geometry, missing/redacted capture, bounded latency and storage; no focus changes or owner-thread blocking |
| GQ3 | Migrate interactive qualify recipes and manual staged flows to shared controller; isolate fixture-only Zen tests from candidate assertions; private evidence manifest/timeline, HTML report and automatic archive, including failures and interruptions | Offline recipe inventory/contract, report integrity and safe packaging tests; one grouped signed native checkpoint for GQ1–3, fixture-only qualification, then P0.5 native acceptance. Structured witnesses remain mandatory |
| GQ4 | Integrate helper with external diagnostic observer/dashboard; explicit off/manual/incident/buffered policies, scope, incident correlations and bounded pre/post image retention | Requires GQ2 helper and O1/O2/O5 interfaces; fake stream, stale/reused identities, backpressure, incident bursts, disable/revoke and redacted export tests |
| GQ5 | Matched native resource, privacy, timing and reliability qualification for runtime capture | Capture-off baseline vs enabled profiles; existing Q2/Q5 budgets unchanged; report CPU/RSS, queue/IPC/dispatch tails, dropped images, storage, false associations and capture latency. Disable/degrade capture rather than delay owner or weaken guards |

**Implementation status (2026-12-03):** GQ1–GQ3 source candidate now implements the shared Guide/Requirement controller, conditional readiness and countdown, ScreenCaptureKit helper, scoped PNG and approximate SVG derivatives, bounded private manifest/timeline/HTML/archive, independent daemon-free Zen fixture gate, and migration of automatic/staged Zen, layer cycle and manual MC. Eleven focused portable tests passed on the exact guidance/evidence/test Git blobs in Linux; full local suite and signed native qualification are pending. Read-only preflight/running retain concise existing evidence output. Native capture, interruption, fixture-only and full P0.5 acceptance are not yet established. See [current procedure](docs/interactive-qualification.md#gq1gq3-candidate-usage-2026-12-03-native-acceptance-pending). No runtime capture or daemon mutation-policy change; GQ4–GQ5 remain planned.

**Native attempt and corrective status (2026-12-03):** ba5cae4 compiled/signed daemon and both helpers and passed preflight and permission probes, but Python suite 187 passed/12 failed (legacy layer-cycle mocks), and fixture failed immediately after readiness because the original global empty-desktop guard refused a foreign window or display change; cleanup incomplete, no native actions or PNGs. Automatic archive and readiness/countdown passed. Corrective candidate scopes independent fixture to an explicit display, allows a terminal on other displays, speaks actionable preparation/countdown/phase/error and final result with --audible, records foreign window identity without titles, and updates regression mocks; these corrections remain unqualified. No single-display constraint unless a particular test needs it; a single-display operator must have a nonvisual status channel. Future optional nonactivating menu-bar status remains unimplemented. Full local tests must pass before any additional GUI qualification; preserve the exact isolation and cleanup guards.

Execution contract: print exact operator instructions and expected/observed requirement status before countdown, throughout countdown and during convergence. Default 15-second preparation countdown starts only after a stable readiness interval; reset on mandatory requirement change and recheck immediately before action. Default duration and preparation timeout are configurable; noninteractive mode preserves the same guards and never prompts or waits indefinitely. Status states are SATISFIED, UNSATISFIED, PENDING, UNOBSERVABLE, NOT_APPLICABLE; optional evidence absence is distinct from required witness failure. No external sleep required. See [interactive qualification](docs/interactive-qualification.md) and [runtime diagnostics](docs/runtime-diagnostics-design.md) for contracts.

P0.5-specific exit: independently prove native new-tab/selection/URL/drag behavior, then exact initial/ordinary/detached identity, BSP membership, intended-vs-observed geometry, second-detachment one-shot suppression/recovery and observer retirement; report unsupported Space round trip separately. Retain histories and investigate observer latency, AX failures and reconciliation anomalies independently. A screenshot or fixture-only pass does not establish a daemon pass. Do not promote candidate to main until applicable existing functional and performance gates pass.

## 1. Shared qualification policy (all batches)

- Gate A: clean candidate checkout; `just test-local`, `just build`, `just qualify-preflight`. Record exact SHA, signed binary digest, macOS build, architecture, warnings and test counts. Use local sanitizers/fuzz/property/fake-adapter tests where appropriate; no GitHub Actions.
- Gate B: inert config, foreground test daemon, `just qualify-running`, `just smoke`; `just smoke-sa` only if deliberately available and matching. Verify actual running executable and build stamp, not just client success. No automatic Dock restart/reload, SIP change, installed service replacement or personal startup hooks.
- Gate C: explicitly identified disposable windows/Spaces, current IDs and scope guard; read-only before/after snapshots; keep Scroot closed during controlled qualification. Global manage/session restore only in isolated desktop. Stop on first failed gate; fix or revert narrow patch. Use same final candidate for combined tests.
- No unexpected ordinary-desktop changes, crash, hang, dangling tree, lost keyboard focus, stale gesture, duplicate tile, hidden loss, or unaccounted event drop. Preserve strict session matching, Zen reconciliation, layer restoration, ordinary native drag/click and existing CLI compatibility. Record unsupported capabilities rather than forcing test conditions.
- For interactive qualification, GQ1–GQ3 add explicit instructions, live requirement states, guarded countdown and automatic private evidence packaging; visual evidence is supplementary, and unavailable capture is never a pass for a required visual assertion. Default capture is fixture-scoped only; broader capture requires explicit authorization. Performance measurements use capture off unless comparing capture overhead.
- For every ledger ID: full source SHA, current overlap and touched functions, dependency chain, specific tests/negative controls, resulting commit, exact native evidence, limitations. Update the ledger with implementation status without rewriting historical decisions.

## 2. C0 + O0 — baseline and observability contract

**Status (2026-12-01): source and native functional reference accepted; C1 may proceed.** See [native reference results](docs/c0-o0/native-reference-2026-12-01.md). Performance thresholds are provisional for the measured operational workload; quiet matched performance acceptance remains at Q2. See [C0/O0 baseline report](docs/c0-o0-baseline.md), [provenance index](docs/c0-o0/provenance/) and [check registry](docs/c0-o0/check-registry.json).

- [x] Pin local and reviewed source heads; resolve 215 scheduled ledger references to full SHAs and available upstream hunk headers; map current overlap including R01–R05. Missing patch text explicitly marked; implementation batches must verify exact applicable hunks before porting. Keep historical artifacts.
- [x] Document event-loop ownership, AX/SLS callbacks, tap/message/animation threads, queue and resource ownership, current repairs and MC probe generations, service identity, SA capability/version and native qualification scripts.
- [x] Define independent capability/coverage matrix, initial invariant registry, predeclared comparison formulas and provisional internal resource caps; identify baseline-unmeasurable metrics.
- [x] Adapt live benchmark and isolated native fixture harness (B09/B10/O04); add portable tests (13 pass in Linux). Implementation-dependent fake OS/clock, sanitizer and fuzz fixtures are staged in C1/C2/O1–O4.
- [x] Native: clean local `just test-local`, isolated case run, signed build, preflight and exact daemon identity; capture reference CPU/RSS and read-only IPC distributions and public AX/CG coverage, review artifacts, calculate measured numeric thresholds and explicitly record unsupported capabilities.
- [x] Record actual native functional reference results, measured provisional thresholds and unavailable capabilities. C0/O0 accepted for development, not strict performance acceptance; preserve raw artifacts privately. Event queue depth/drops, receipt-to-dispatch, snapshot costs, observer and convergence evidence require later instrumentation and must remain unobservable until measured.

Exit: reproducible source map, baseline artifact, resource budgets, tests and documented supported OS/SIP modes. Do not label source preparation as native acceptance.

## 3. C1 — core safety (Q01–Q04, Q06, B01–B10)

**Status (2026-12-01): implementation candidate on `feature/c1-core-safety-20261201`; portable queue and native source/build gates passed at ead3304; outstanding failure-path coverage and live Q1 pending.** See [C1 implementation and qualification](docs/c1-implementation-2026-12-01.md). Do not merge or mark accepted until native build/tests and remaining blockers have been addressed. Critical overload fail-stops rather than silently losing lifecycle events; controlled recovery is not yet implemented.

- [ ] Replace unsafe wrapping event allocation with bounded ownership/reclamation. Explicit admission, coalesce only within gesture/order boundaries, preserve or explicitly cancel termination, reject IPC and dispose contexts on admission failure, reserve/control lifecycle/completion loss, account for all drops. Separate recorder ring. Test wrap, multiple producers, publication order, saturation, shutdown, join/reentrant posting and context lifetime.
- [ ] Private wake-up and correct accounting; no unnecessary wake-ups, owner-thread-only mutable table access, SLS length/target validation and idempotent registration. Preserve event-tap teardown, drag/click, local MC events and motion barriers.
- [ ] Stack preflight before source untile or float change; capacity-safe fallback, traversal sizing, feedback node lifetime, 31/32/33 boundaries. Reject invalid operations without changes. Test leaf/stack and feedback freeing.
- [ ] Consolidate CF/AX/CGEvent/scratchpad and rule/signal allocation fixes, Mach rights/tap failure lifetime. Validate finite ratios/geometry/durations, layouts/session types, regex budget, JSON escapes and rule order. Retain strict app+title fail-closed matching.
- [ ] Bound native-fullscreen wait with explicit failure; per-app menu count/reset; OSAX build prerequisite checks. Later move fullscreen settlement off owner into coordinator. No unbounded wait or false success.
- [ ] Extend fixture/harness coverage; source gates per coherent patch; Q1 after C2.

## 4. C2 — IPC, SA and capability-safe execution (I01–I04, I07, S02, R05)

**Status (2026-12-01): bounded IPC/SA implementation candidate and portable qualification prepared; Linux portable/sanitizer checks passed. Q1 native offline and 12 live IPC checks passed at 68b5d90; comparative performance failed (seven latency violations). [Performance attribution benchmark](docs/c2-performance-attribution-2026-12-01.md) prepared; native execution pending; preserve original thresholds.** See [C2 implementation and qualification](docs/c2-implementation-2026-12-01.md). Remaining scope: immutable-snapshot serialization, private runtime directory/code identity, safe remote completion and native SA behavior; do not promote to main. C1 critical-overload recovery remains open.

- [ ] Bound legacy daemon request sizes, deadlines, parsing, pending connections and reply sizes; move client I/O/serialization off owner with typed/bounded commands and explicit refusal; preserve legacy message framing and CLI.
- [ ] Consolidate Christian/LCS SA fixed/list message validation, handshake length and termination, absolute deadlines, disconnect/SIGPIPE, payload/loader input validation, cleanup and explicit errors (including shadow-operation failure). Secure runtime paths/peer identity; distinguish SA authentication from same-user diagnostic client access.
- [ ] Bound pattern search to executable section, validate unique match and architecture, safe partial writes where applicable. Resolve Ahsan/LCS/Christian compatibility dependencies; retain local 27.0 behavior, exact build/architecture-specific capability selection and version-matched payload. One coherent local protocol version bump if changed. Never infer support from a version string alone.
- [ ] Verify local service manager and missing-parent-directory fix; preserve canonical path, status/replace, atomic install, readiness and competing-service protection.
- [ ] Test malformed/trickled/oversized/truncated messages, slow peer, disconnect, version mismatch, unsupported capabilities, stale install artifacts, no-SA mode and signed native baseline. Q1: local gates A/B, SA-only scenarios explicitly blocked if not available. Behavioral Space backend acceptance occurs C3.

## 5. O1–O4 — diagnostic foundation (O01–O05)

Implement the [runtime diagnostic specification](docs/runtime-diagnostics-design.md), without changing production policy.

Native smoke at 9b43fee passed; full Q2 remains open. P0 responsiveness source increment moves periodic Zen enumeration off-owner with bounded single-flight observation and stale-result rejection; owner registration, other synchronous AX paths and native validation remain outstanding.

Initial candidate increment: [implementation and limits](docs/o1-o4-implementation-2026-12-01.md). Source only; O1–O4 and Q2 remain open.

| Batch | Deliverable and offline exit |
| --- | --- |
| O1 | Monotonic envelope/sequence, bounded flight recorder, configurable profiles, quick mark, bounded posthistory, atomic private incident storage/redaction; wrap/drops/dedup/failure/cap tests |
| O2 | Owner-captured immutable normalized snapshots/revisions, structural checks, finite JSON diagnostic commands; stale identity, malformed tree/group, parser tests |
| O3 | Independent AX/CG/SLS adapters; bounded observation scheduling/coalescing, capability and transition deadlines, subscription coverage; test missed/delayed events, inaccessible APIs, exemptions, stale revisions |
| O4 | Event-specific postconditions, independent raw/feasible/observed geometry, untracked AX inventory and hidden-Space visibility witnesses, manual/automatic incidents, resource and coverage metrics; Zen/MC/min-size fixtures |

- [ ] Record production reconciliation inputs/outcomes but never call repairs from a checker. Treat unobservable as unknown; preserve scope, confidence, revisions, epochs, generations, deadline, redaction and drop counters.
- [ ] Repeat quiet reference on pinned unmodified source and matched candidate before strict performance acceptance; record logging mode, configuration, SA availability and activity, and use adequate sample counts for tail latency. Initial C0/O0 operational measurements included desktop activity. Measure normal/minimal/standard/trace matched workload. Q2: signed native checkpoint, controlled positive/negative cases, known missed events and legitimate delays, no diagnostic-induced mutation, recorded overhead and unavailable sources.

## 6. C3 — OS lifecycle and operation outcomes (M01–M03, M05–M07, S01–S02, S04, O05, R02/R04)

- [ ] Reconcile upstream Golden Gate type-3 Space enter/exit detection and remaining 27 compatibility with existing Dock AX/poll paths; one lifecycle, duplicate suppression, no ordinary view destruction for MC Space. Preserve existing MC delayed generation probes and stale BSP geometry repair; record independent evidence.
- [ ] Focus restoration: newer explicit Space switch supersedes older implicit operation; guard app/Space eligibility and menu-bar/key focus; validate synthesized focus event fix and applicable PiP/empty-Space/debugger/prev-next corrections. No competing restoration loop.
- [ ] Window moves: capability-aware SA-first where necessary; distinguish accepted/confirmed/pending/failed/partial; verify actual membership before dependent retile/focus; no second backend after ambiguous first result. Validate source/destination, hidden/visible Spaces and cross-display behavior. Qualify exact supported OS/Dock builds and selected Space move handler; unsupported clearly reported.
- [ ] SIP-on synthetic gesture serialization, bounded deadline and physical direction/progress on supported target; preserve native gestures. No modification of SIP for test success.
- [ ] Preserve views by stable display/Space correspondence on reconnect; retire obsolete IDs, re-track relevant desktop windows, invalidate topology/revisions; preserve visible/hidden dirty state. Verify startup manage-off/no transient tiles and inactive-Space restored-window discovery; port only missing behavior.
- [ ] Verify subscription ceiling with controlled evidence (1023/1024+ as feasible). Record requested/accepted coverage and failed delivery; test whether subscriptions replace or extend. Never silently truncate; conditional explicit production fallback only if behavior is established and coverage/reconciliation validated.
- [ ] Q3: test MC cancel, immediate explicit switch, long transfer, visible/hidden destination, source stale geometry, duplicate events, lost completion, app focus, rapid switching, reconnect and topology epochs. No-SA/SA differences explicit; real user Space changes guarded.

## 7. N — native macOS tabs (N01–N04, B01/B02, O05)

- [ ] N0: compare Christian current complete tab lifecycle series against current sources; use jpatrolla reference fixtures for creation/selection/close/merge/detach and app-scoped discovery. Map AX/SLS registration and eligibility, focus, hybrid manage, session matching and Zen interactions.
- [ ] N1: opt-in `window_native_tabs` default off; seed real groups, one selected representative per placement, stable group identity contract, hidden members not independent tiles; safe enable/disable, floating/zoom/insertion/stack/Space/focus/opacity state. Integrate ordered-in/out changes as a complete group-aware series including invisible-Space guard; unknown/transition is not removal. Bound AX work, no all-app scan on every event.
- [ ] N2: tests for one group/one slot, switch without rebalance, close active/hidden/final tab, rapid new tabs, detach/merge/lone tab, focus and opacity, full stack, floating/zoom/fullscreen/minimize, swap/warp/stack, move display/Space, disable/re-enable, lost/duplicated/reordered events, strict persisted matching. Terminal/Finder/Ghostty where available; ordinary app and Zen negative controls; repeat six-stage Zen detach.
- [ ] Gate A/B/C on isolated branch. Exit N: qualified optional native grouping with no duplicate tiles or regression when off; explicit capability limits.

## 8. R — qualify live/classic/preview resize and drag (R01–R02, O03)

- [ ] R0: current main contains source-ported live/classic, 33 ms cadence, motion coalescing, direct no-animation flush, origin/wrong-axis corrections, cross-display rehome guards and local preview/anchor fixes. Verify exact current presence and historical provenance, port only missing corrections.
- [ ] R1: keep separate live/classic and preview semantics; preserve origin/click vs drag tracking, final release reconciliation, min-size and edge anchors, no premature cross-display retiling, vacated source flush; ensure queue/visibility/MC changes do not regress them. Investigate applicable AppKit seam constraints using readback, not custom animation.
- [ ] R2: nested edges/corners/root, no split axis, constrained/nonresizable apps, hold/release, return to origin, stationary click, repeated fast drags, cancel, minimum-size/anchor and no preview mutation; native tabs, floating, stack, zoom, padding; native and modifier cross-display drags; tap teardown/restart, sleep/wake and ordinary clicks. Compare latency, CPU, queue and coverage.
- [ ] Gate A/B/C on isolated branch, Q4 group N/R scenarios when safe. Exit R: qualified current behavior; unresolved organization drag deficiency documented for D0, not claimed fixed.

## 9. O5–O6 — live console

- [ ] O5: versioned bounded stream over separate owner-restricted socket; same-user peer identity, cursor/gap/resnapshot, per-client queues, stale disconnect/reconnect, external watchdog, retention/export and statistical health. No owner-thread socket waits; test slow subscriber, malformed requests, schema mismatch and daemon hang/exit (isolated test only).
- [ ] O6: separate Python/Textual TUI and CLI parity, attach/launch presets without second manager, overview, topology/window/BSP inspector, timeline, checks, profiles, incident annotation/export/quick mark, performance and stale/offline status; no new privacy permissions by default or automatic focus changes; optional GQ4 screen capture uses separately authorized external helper. Fake server tests.
- [ ] Q5: signed checkpoint, verified identity, attach/detach/reconnect, profile toggles, mark/export, watchdog, slow subscribers and overhead. Exit O6: normal-use passive qualification with bounded overhead and no restart required; no repairs or automatic service/SIP/Dock changes.

## 10. I — combined integration acceptance (Q6)

- [ ] Combine qualified C/O/N/R branches semantically; resolve shared event, mouse, view, layer, identity and IPC changes. Repeat A/B/C on exact final signed candidate, diagnostics on/off and existing repair settings independently exercised.
- [ ] Regress hybrid/manage startup and toggle, explicit tiling through rebuilds, automatic/explicit layers and local BSP→float→BSP, strict app/title layout restore and isolated nontransactional session failure, tap lifecycle, Zen six stages, rapid native tabs and BSP, cross-display/MC transfers, stale geometry, focus/PiP, reconnect and high subscription count.
- [ ] Record exact build digest, fixture corpus, check coverage, unsupported sources, residual limitations and native transcripts. Source presence alone is not acceptance. Preserve named known-good baseline. Only then start D.

## 11. D0–D5 — intent-driven organization

- [ ] D0: capture bounded multi-display reproduction, record pointer/frames/Space membership and input forwarding with diagnostics; do not assume causal explanation. Freeze CLI, native drag/click, resize and swap/warp/stack behavior.
- [ ] D1: stable logical item/group IDs and revisions/topology epochs; immutable LayoutSnapshot, LayoutIntent, LayoutProposal and typed failures. Extract pure BSP/stack planner, compare fixtures with qualified C path and Rust core as independent reference (not new runtime). Test determinism, purity, capacities, feasibility, invalid intents/no mutation, stable identity.
- [ ] D2: opt-in overlay-only modifier gesture, complete claimed-stream ownership, preserve click/double-click/right-click/unmodified drag, cursor-based display/Space targeting, functional noninteractive preview derived from planner; cancel on escape/tap failure/topology conflicts. No real window mutations until accepted; no commit until D3 qualified.
- [ ] D3: shared coordinator prepare/apply/settle, conflict serialization, explicit deadline, journal, generation/precedence, requested/observed effects, typed committed/rejected/failed/partial outcomes; same-Space insert/swap/stack first. Reference simulated-clock/navigation tests and use bounded asynchronous fullscreen settlement. No fake atomic rollback.
- [ ] D4: cross-display/Space effects with capability-selected executor, confirm membership before dependent layout/focus, settle or report partial; handle topology and native group changes and newer intents. Native multi-display qualification, cancel/timeout/ambiguous backend cases.
- [ ] D5: preview-only resize through same planner/feasible constraints; test anchor/min-size, cancellation, parity with live/classic baseline and feature disabled. Preserve semantic frontend boundary; physical extraction only if needed within existing design. Test no mutations during preview/cancel; exactly intended logical operation on accept.
- [ ] After D5/I, optional focus-dependent float layer policy F01: one resolver respecting explicit assignments, automatic layer settings, selected native-tab member and SA capability; unchanged default. Test focus changes, group selection, float→tile→float, hidden/minimized, rule precedence and SA absent. Separate promotion gate.

## 12. O7–O8 — approved follow-on diagnostics

- [ ] O7 checkpoint/delta reconstruction, comparison, gaps and offline incidents; preserve historical identity without mutation targets.
- [ ] O8 fake-adapter event replay, fault injection, fixture extraction and explicit uncertainty. No replay against ordinary desktop. Qualify jointly using representative captures and offline evidence.

## 13. Tracking and stopping

Record completed milestones only with reproducible evidence; source presence, build success, native scenario pass and promotion are distinct. Stop/revise on management changes caused by diagnostics, hidden evidence loss, unbounded latency/memory, false pass from missing observations, corrupted layout or unauthorized desktop changes. Use bounded retries, explicit failures and guarded rollback of source changes. Update ledger status, plan checkboxes and qualification records with exact commits. No unsupported changes enter the plan without an explicit new decision.

### Local interactive qualification automation (candidate)

- [x] Add isolated Zen fixture runner, scoped native UI adapter, bounded convergence, optional explicitly selected empty-Space provisioning, private evidence and guarded cleanup (source implemented; native execution pending).
- [x] Qualify signed UI driver, isolated Zen launch, exact AX/CG/diagnostic identities, both true tab tear-offs, title worker and fixture cleanup: a4b4cc548723a00fbf783a6c633cd30875ba2ac8, 2026-12-02, passed_partial_coverage. Space round trip and cross-display focus remain separate.
- [ ] P0 batch 3: live asynchronous application observer preparation/retirement and ordinary metadata preparation source implemented; qualify exact fixture observer incarnation, ordinary path provenance, and second-detachment suppression/recovery and retirement using --exercise-recovery. Inspect owner and worker latency separately, no promotion on functional pass alone.
- [ ] Separate test-only missed-notification injection, worker lifecycle faults, automated Mission Control transfers, repeated/stress and resize fixtures. See docs/interactive-qualification.md.

- [ ] P0.4: qualify bounded initial inventory preparation, off-owner ordinary AX identity resolution and scoped title invalidation; preserve exact missed-notification recovery witness. Individual window observer subscriptions, AX layout effects, focus convergence and repeated lifecycle race qualification remain separately gated.

- [ ] P0.4 focus cache correction and explicit focus-authority diagnostics source implemented; native cross-display and same-display qualification pending. No forced windowless focus or synthetic desktop click.

- [x] P0.4 functional baseline 0472a81 (six fixture phases, exact recovery and initial prepared metadata; ordinary prepared path and performance not accepted).
- [ ] P0.5a typed frame-write results and bounded read-only settlement worker: source implemented, native verification pending. Async write arbitration remains pending.

- [ ] P0.5b independent geometry fit and overlap/known-minimum qualification; exact bounded arbitration of ordinary creation versus reconciliation: source implemented, native tests pending. Subsequent coordinator work must arbitrate all geometry writes and handle infeasible layouts explicitly; no production async writer enabled.

- [ ] GQ1–GQ3: source candidate implemented; 11 focused portable tests passed; full local suite, signed helpers, native capture/permission/countdown and independent Zen fixture qualification pending before full P0.5 acceptance. GQ4–GQ5: optional runtime integration and matched native overhead/privacy gates; see §0a.

### F1 — Automatic floating classification and recovery (2026-12-10)

Implementation candidate: provenance, bounded asynchronous observation, owner revalidation, separate diagnostic history and portable policy tests. Native and interactive qualification, including intentional-float negatives and the prior C1/P05 gates, are required before production promotion. See [F1 qualification](docs/window-management-recovery-2026-12-10.md).

#### FQ live harness (2026-12-10)

Added an owned AppKit fixture and scoped evidence-producing runner for FQ1–5, FQ9, FQ12 and partial FQ7. FQ6, FQ8, FQ10, FQ11 and deterministic in-flight FQ7 remain separate gates. Build and execute on macOS; implementation alone does not qualify production.

### R1 — Registration reliability (2026-12-11)

Tart 30309 and Obsidian 30453 were independently confirmed to be movable/resizable AXStandardWindow identities with exact CG/AX geometry, but missing in the registry. Existing reconciliation was restricted to Zen. R1 replaces this with candidate-driven visible-window recovery, bounded per-window retry, exact owner/Space/generation validation, failure history, and profile-independent cached inventory checks. Native and interactive qualification remain gates. See docs/registration-recovery-2026-12-11.md.
