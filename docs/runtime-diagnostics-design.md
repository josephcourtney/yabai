# Runtime diagnostics and interactive console

**Status:** Approved design direction; implementation and native qualification pending.
**Date:** 2026-12-01
**Parent:** [DESIGN.md](../DESIGN.md) · [Implementation plan](../PLAN.md)

## 1. Purpose and boundaries

Turn normal desktop usage into continuous, passive runtime qualification. Detect missed notifications, stale model state, incorrect policy decisions, incomplete operations and performance regressions; retain enough evidence to diagnose them without requiring reproduction. The dashboard is a client, not a second window manager. The core daemon owns authoritative state and macOS mutations. Diagnostics do not repair, refresh, retile, focus or change Space membership. Existing reconciliation remains independently configurable and its repairs are observed, not suppressed or invoked by checks. No telemetry or remote service.

Normal, diagnostic and interactive diagnostic are deployment presets, not mutually exclusive execution paths. Text verbosity, structured recording, checking, subscriptions and presentation are independent settings. Normal mode retains minimal counters and optionally a bounded minimal recorder; standard diagnostics enables periodic and triggered checking. Detailed and trace profiles add selected decision/API/operation data with tighter budgets; custom profiles select categories (discovery, lifecycle, membership, BSP, geometry, focus, AX, events, transactions, IPC, resources). Profile changes do not require restarting.

## 2. Integration with current fork

Initial source survey at `6fd2b7c177e37e2508f2c4c3df61421555f478de`:
- `src/message.c` owns the existing window reconciliation configuration, default 750 ms timer and atomic pending flag; it posts WINDOW_RECONCILE rather than running mutations on the timer callback. Preserve its behavior; diagnostics uses separate observation/check work.
- `src/event_loop.h` / `src/event_loop.c` define the event types and posting/dispatch path, including Mission Control reconciliation and membership probes. Observe receipt, enqueue, dispatch, coalescing, settlement and retry generations; snapshot authoritative state at an owner-thread boundary.
- `src/window_manager.c` implements visible-Space and stale-BSP geometry reconciliation. Record its before/after evidence and outcomes, but never call mutating reconciliation as an invariant oracle.
- `src/yabai.c` exposes --verbose and service commands and uses a per-user command socket. Reuse finite IPC requests after auditing parsing, ownership and blocking; add a separate bounded streaming endpoint.
- `justfile`, `scripts/qualify_runtime.py`, build stamps, Zen, Mission Control, layer and WindowServer qualification scripts already provide read-only identity gates and controlled test workflows. Extend these rather than replace them.

This is a targeted survey, not a complete concurrency, service-manager or API-capability audit. Establish exact integration points and current build/runtime behavior in O0.

## 3. Ownership, snapshots and scheduling

The event-loop owner captures immutable, normalized snapshots of internal state at safe boundaries. No other thread traverses mutable trees, dereferences live window pointers, or borrows AX handles without an explicit lifetime contract. Use daemon session UUID, monotonic sequence, model revision, topology epoch, PID/process generation, window ID plus observation generation, and stable session-local Space/display/item identity. Preserve existing distinctions between native tab groups, hidden members and browser tab detach. Never resolve a historical identifier into a live mutation target.

A bounded observer worker obtains independent Core Graphics, AX and supported WindowServer/SkyLight observations; an external watchdog checks command round-trip and daemon process identity independently. Record source, capability, query interval, age, partial results, errors and confidence. APIs differ in visibility and semantics; no single source establishes eligibility. AX timeouts and inactive/hidden Spaces must be bounded or marked unavailable. Do not acquire new elevated privileges. Combine internal and external snapshots only with compatible revision/topology/time intervals; otherwise retry within a budget or classify as unobservable. Evaluate immutable evidence off the event loop where practical; post results with causal sequence/revision and reject stale results. Do not run expensive serialization, disk IO, synchronous observer waits or client writes on the event loop.

Maintain three representations: observed macOS state, internal state, and intended outcome (effective rules, layout constraints and accepted operation semantics). Independent checks must not simply repeat the production function being checked. Later intent-planner integration uses accepted proposals and independent structural/geometry checks; the current layout engine remains usable.

| Trigger | Check scope |
| --- | --- |
| Event dispatch/mutation | Cheap local structural checks; record changed entities |
| Create/destroy, rule/management change | Discovery, eligibility, lifecycle, membership |
| Move/resize/gesture completion | Geometry, constraints, affected neighbors, preview/commit postconditions |
| Space/display change, Mission Control exit | Membership, topology, layout invalidation and convergence |
| Command completion | Command-specific postconditions, including failure/partial outcomes |
| Wake/resume | Full audit after observation availability settles |
| Periodic lightweight (proposed 5 s) | Independent inventory and queue/liveness summaries |
| Periodic full (proposed 60 s) | All applicable bounded checks |
| Manual | Selected check, entity or full system |

Coalesce overlapping work by scope/generation; limit concurrency and rate, defer during event bursts, invalidate obsolete jobs, and account for skipped/deferred work. Use monotonic deadlines, not wall-clock timestamps. Transitions are explicit: opening/closing, animations, gesture, Mission Control, Space transfer, fullscreen, app hiding/minimize, topology change, wake and in-flight transaction. A grace interval is check-specific, bounded, and does not reset indefinitely on unrelated events. Check cheap structural safety immediately. Evaluate geometry in global logical points with display transforms and tolerances; compare raw target, feasible/constrained target and observed frame separately. Exempt permitted overflow, floating, zoom, stacks, application-imposed constraints and unsupported capabilities only with an explicit reason.

## 4. Invariant registry and incident lifecycle

Each check has a stable ID, version, description, applicability predicate, required sources, scope, cost, trigger set, settling policy, tolerances, severity and structured evidence schema. Example initial registry (IDs reserved as proposed):
 
| ID | Condition / independent witness |
| --- | --- |
| WIN-001 | Eligible independently observed window registered within deadline; Zen detach |
| WIN-002 | Destroyed window does not persist in live model, subject to identity generation |
| WIN-003 | Effective rules and eligibility explain management/exemption |
| MEM-001 | Comparable macOS and internal Space membership agree |
| MEM-002 | Managed logical item occupies exactly one appropriate placement; selected native tab represents group |
| BSP-001 | Acyclic tree, reciprocal links, valid node/leaf/stack structure, capacities and ratios |
| BSP-002 | Affected layout reflects membership and invalidation after transfer; Mission Control |
| GEO-001 | Computed geometry respects work area, padding, gaps, orientation and feasible constraints |
| GEO-002 | Preview/accepted proposal remains non-mutating until commit in preview mode |
| GEO-003 | Observed frame converges to feasible requested frame, including edge anchoring |
| FOC-001 | Comparable OS focus and internal focus agree |
| EVT-001 | Event/operation produces required bounded transition or explicit failure |
| RES-001 | Queue, allocations, retained data and observer latency remain within budgets |

Outcomes: pass, pending, transient (resolved before deadline), persistent violation, structural violation, unobservable, exempt. Severity is independent of outcome. Evidence includes expected/observed/internal values, applicable rule, source provenance, revisions, deadline, error and causal event references. Confirm persistent discrepancies over comparable observations; never classify inaccessible or stale observations as passes. Keep first/last seen and occurrence counts. Deduplicate by check, session-local entity and failure class; open/update/resolve incidents without discarding original evidence, link related incidents, and rate-limit repetitive exports without concealing counts. Manual reports are independent of invariant results and can record subjective symptoms.

## 5. Flight recorder, persistence and metrics

Record structured notification receipt, queue insertion/dispatch, coalescing/drop decisions, discovery and eligibility, rules, layout/tree/membership changes, intended effects, AX/SLS calls and outcomes (not unrestricted arguments), geometry, focus, invalidation/reconciliation, commands/results, check outcomes and resource measurements. A common envelope carries schema version, session, sequence, monotonic time, optional wall time, event/category, correlation/causal IDs, revision/epoch and entity references. Periodic immutable checkpoints plus deltas permit historical state reconstruction; explicitly mark gaps and unknown values.

Use bounded preallocated or budgeted ring storage (proposed 60 s history, subject to byte/event caps) with explicit lost-event counters. On automatic violation or quick mark, pin/copy prehistory and snapshot, then collect a bounded posthistory (proposed 10 s). Return incident ID immediately; finalize asynchronously on a bounded writer, including partial/incomplete status if daemon exits or capacity is exceeded. Concurrent incidents share evidence where practical; reserve budget for critical/quick marks and account for losses. Persist atomic manifests, schema/build identity, source coverage, snapshots, events, check results, configuration subset and annotations. Keep bounded retention by total bytes, age and count; protect explicitly pinned reports within a separate cap. Crash survival is best effort; the independent watchdog may persist its last received data and detect hang/exit without claiming missing daemon data was captured.

Default local-only owner-readable directory/files (0700/0600), no screenshots, window titles, document paths, URLs, command secrets or unrestricted environment. Redact at collection and again at export; allow explicit opt-in for sensitive fields/screenshot for a specific incident, with permissions and warnings. Exports are user initiated, inspectable and shareable after redaction; never upload automatically. Optional screenshot is not a prerequisite for diagnosis.

Report denominators, sample sizes, observation coverage, dropped data and distributions for discovery/registration, layout and operation convergence, event processing latency, incident rate per eligible operation/operating hour, resolution time, queue depth, CPU/RSS and recording overhead. Compare across builds, app identity (when allowed), event type, display and Space; avoid attributing unobservable intervals to successful operation.

## 5a. Optional visual diagnostics (approved 2026-12-03)

GQ2 supplies a shared ScreenCaptureKit still-image helper; GQ4 integrates it into the independent observer/dashboard, and GQ5 qualifies overhead/privacy. Runtime capture is off by default, independent of normal/minimal/standard/trace profiles and of check/repair settings. Modes are off, manual (explicit request), incident (selected check/incident triggers), buffered (bounded rolling sampled stills retained on incident, not continuous video). No silent mode escalation; permission and scope consent are separate from general diagnostic enablement. Require explicit broader display/all-display opt-in; allow window-scoped capture only when authorized and independently identified. Grant Screen Recording through system controls in explicit setup; never prompt on a runtime incident. No automatic upload.

The capture client uses a separate bounded worker/helper process, never blocks or obtains live mutable pointers on the owner event loop, never raises a window, and never calls reconciliation. Use immutable request envelopes and correlate session/sequence/revision/epoch, incident ID, window/PID/generation and display identity; resolve only a current matching authorized identity. Reject stale/reused IDs; observe capture interval, latency, scope, pixel dimensions and logical-to-pixel mapping. Before/after screenshots of a reconciliation are opportunistic observations, not synchronously inserted delays. Buffered mode retains pre-event samples where available; a postincident image is not proof of prior state. Mark uncertainty, dropped or unobservable evidence explicitly.

Provide explicit per-mode frequency, max concurrent requests, request timeout, bytes/age/count retention, incident rate limits and separate pinned quota. Derive numeric defaults from GQ2/GQ5 measurements; require finite hard caps before enabling. Coalesce duplicate triggers and prioritize manual/critical incidents within caps. On overload, disable/degrade image collection first and count losses; preserve structured diagnostics and owner latency budgets. Stop collection on authorization withdrawal/disable, purge unpinned buffered images on disable, expose local deletion controls and distinguish retained/pinned files. Protect private images/manifests with owner-only access; no screen content in ordinary logs or streamed status by default. Export images only with explicit review/selection, optional redaction or exclusion, and warn that captured pixels may contain sensitive information; no promise of automatic complete redaction.

Dashboard/CLI parity (syntax to be finalized in O5/O6): display capture policy, authorization/scope, budget and recent errors; explicit capture/mark; incident image timeline with temporal uncertainty and annotated derivatives; image inclusion/exclusion and deletion controls. Raw images immutable; derive overlays from recorded compatible geometry, label intended vs independently observed frames, account for negative origins/Retina transforms, and clearly mark mismatches. Do not depend on pixels as an invariant oracle. Qualification use is defined in [interactive qualification](interactive-qualification.md); ordinary operation is not a qualification fixture.

Native qualification: permission denial/revocation, helper failure, timeout, stale identities, rapid incident burst, topology change, sleep/wake, retention caps, interrupted writes, export exclusion and no focus changes; matched capture-off/on CPU/RSS, queue/dispatch/IPC tail latencies, capture latency/drop rate and disk use. Preserve existing Q2/Q5 thresholds and record capture-specific budgets before accepting enabled modes. A failed optional screenshot does not invalidate otherwise complete structured diagnostics; it does block any explicitly image-dependent assertion.

## 6. IPC and launch contract

Proposed syntax; not current commands. Audit conflicts with existing CLI/config/service parsing and preserve backward compatibility. Support foreground and existing launchd service without launching another daemon, changing the installed service, or silently altering user configuration. An attach-only command fails clearly if no daemon is reachable; launch-with-dashboard creates at most one daemon and starts an independent client after readiness. Closing the client does not stop the daemon. Explicit user choice is required to turn diagnostics on when attaching to a normal daemon. Use the existing local command IPC for bounded finite operations if appropriate; stream separately over an owner-restricted Unix socket in a secure per-user runtime directory, authenticate same UID/peer identity and refuse unsafe paths, incompatible schemas and unbounded requests.

~~~sh
yabai --verbose
yabai --diagnostic
yabai --diagnostic --dashboard
yabai --dashboard
yabai -m diagnostics --enable
yabai -m diagnostics --disable
yabai -m diagnostics --status
yabai -m diagnostics --check all
yabai -m diagnostics --check geometry
yabai -m diagnostics --inspect window 9433
yabai -m diagnostics --inspect space 5
yabai -m diagnostics --inspect tree 5
yabai -m diagnostics --incidents
yabai -m diagnostics --mark "Window failed to tile"
yabai -m diagnostics --report
yabai -m diagnostics --snapshot
yabai -m diagnostics --statistics
yabai -m diagnostics --export
~~~

Proposed config: diagnostics on|off, diagnostics_interval, diagnostics_full_interval, diagnostics_history, profile, category filters and resource budgets; use documented units/ranges. Runtime profile/verbosity changes are independent of repair configuration. No automatic repair option in initial implementation. The earlier example auto-repair off is an architectural requirement, not a flag to implement now.

Four protocol operations: query (snapshot/history/status), subscribe (filterable streams with sequence/cursor), execute (check, mark, annotate, snapshot or diagnostic settings only), export (bounded incident retrieval). JSON responses include protocol/schema version, request ID, daemon session, completion status and structured error. Long-running checks return request ID and publish completion; finite requests have size/time bounds and pagination. Stream subscriptions negotiate version/capabilities, snapshot watermark and resume cursor; report gaps and resnapshot explicitly. Bound per-client queues, disconnect or drop slow consumers with visible gap signals; event-loop producer never waits. Validate all input, restrict commands to diagnostic operations and test malformed/oversized requests.

~~~json
{"schema_version":1,"session_id":"example-session","sequence":18421,"monotonic_ns":518427100000,"event":"invariant.violation","invariant":"GEO-003","severity":"warning","window_id":9433,"space_id":366,"cause_sequence":18412,"state_revision":8291,"incident_id":"incident-0042"}
~~~

Example identifiers are not live targets.

## 7. Dashboard client

Initial implementation: separate Python/Textual terminal UI; keep dependency out of C daemon and ordinary build/runtime. Use the same versioned query/stream contract as CLI, watchdog and qualification tools. UI rendering, filtering and export occur client-side. Support reconnect, read-only historical/offline incident viewing, explicit disconnected/stale/partial status and last received timestamp. No implicit restart, privilege escalation, focus or layout changes. Dashboard itself can be run inside an existing terminal, or explicitly floated by ordinary user rules; never auto-exempt arbitrary terminals from management. Rich local web or native SwiftUI frontend is optional after TUI qualification, not a requirement or separate source of diagnostic truth.

| View | Required behavior |
| --- | --- |
| Overview | Daemon identity/build, uptime, capability/coverage, health, checks, pending/active incidents, overhead |
| Displays and Spaces | Topology, actual/internal/intended layouts and membership; visible/hidden/unknown states |
| Window inspector | Identity/lifecycle, observed and target frames, constraints, effective rule and eligibility reasons, associated events |
| BSP inspector | Tree and spatial representation, node properties, split/stack/zoom state, validity and mutation history |
| Event timeline | Live pause/resume, search/filter by category/entity/severity/sequence, causal links, dropped-event indicators |
| Invariants | Registry definitions, scope, tolerances, evidence, outcome history, trigger selected/all checks |
| Incidents | Open/resolved/marked records, annotation, comparison and redacted export |
| Performance | Latency distributions, queue, CPU/RSS, convergence, coverage and retention |
| Configuration | Effective settings/rules, diagnostic profiles, filters and budgets |
| Controls | Check, quick mark, detailed report, snapshot, export and explicit diagnostics enable/disable |

Quick mark via CLI/hotkey immediately preserves the focused window, active Space, topology and preceding activity without a focus-changing dialog; return an ID for later annotation. Detailed report accepts observed/expected behavior, category, optional entity/scope and optional screenshot with explicit consent. Capture initial context before a UI steals focus; never substitute the dashboard window for the originally affected target. Show control completion/errors and allow a report even when all checks pass.

Historical inspector reconstructs retained revisions from checkpoints/deltas, compares before/after and shows first confirmed discrepancy and causal context. Historical data never mutates live desktop. Deterministic replay is separate: feed recorded normalized events and observations into fake adapters, generate minimal regression fixtures with explicit assumptions; do not promise replay of undocumented macOS behavior.

## 8. Validation and operational safety

Offline tests: invariant positive/negative/exempt/unobservable fixtures; event sequences with missing, delayed, reordered and duplicate notifications; stale generation/revision; reused IDs; inconsistent trees, native tabs and capacity; coordinate transforms and constraints; clock/deadline boundaries; coalescing and overload; ring wrap/gaps and incident deduplication; bounded retention, interrupted writes, redaction; protocol version/invalid request, disconnect/slow consumers and watcher timeouts; dashboard state transitions and offline reconstruction. Run fake integrations without real desktop mutations. Test diagnostic on/off equivalence with identical inputs and existing repairs separately enabled/disabled.

Native qualification follows existing offline, signed-build, preflight and exact running-daemon gates with inert configuration and disposable windows/Spaces for mutating scenarios. Reproduce Zen detach, Mission Control transfer, minimum-width and anchor geometry, cross-display gestures, focus, fullscreen, sleep/wake and topology changes. Confirm a genuinely missed event is detectable without repair and a delayed legitimate event is not misclassified; include negative controls (floating windows, native hidden tabs, inaccessible apps). Verify manual quick mark, historical evidence, reconnect and external watchdog against controlled daemon exit/hang (test daemon only). Compare normal vs minimal vs standard vs trace with repeated matched workloads: event p50/p95/p99, CPU, RSS, queue growth, drops and convergence; O0 sets numeric acceptance budgets from baseline before implementation. No unbounded growth, loss without accounting, event-loop blocking, new normal-mode behavioral regressions or automatic desktop changes. Real-world observation is supplemental, not a replacement for controlled acceptance. No GitHub Actions, automatic Dock/SIP/service changes, or silent promotion of unqualified binaries.

Exit criterion: D1–D6 equivalent observability core (O1–O6 in PLAN) usable in ordinary operation with bounded overhead and credible evidence; remaining historical/replay and richer UI are separately qualified. Report explicit unsupported sources and unresolved false positives rather than hiding failures.

### Interactive test automation

Use the local fixture-scoped runner described in `docs/interactive-qualification.md` for repeatable native stimuli; do not treat synthesized actions as evidence until independent AX/CG and owner model observations converge. Fault controls must not ship enabled in release binaries. Record explicit unexercised cases and retain the manual staged harness for unsupported UI capabilities.

### P0 batch 3: application observer lifecycle

The a4b4cc5 Zen functional baseline passed both detachments; maximum launch owner wall 2837.852 ms, predominantly AXObserverAddNotification (2750.665 ms) and AXObserverRemoveNotification (86.329 ms). Live launch submits detached observer preparation to a serial worker with 64 pending slots, duplicate-process suppression, retained process incarnation, atomic termination check and owner-only admission. Required subscriptions must succeed before main-run-loop attachment and registration. Failed preparations dispose off-owner; transient failure retries with retained process. Termination detaches source before destroying windows, retires on a separate bounded serial worker. Dead-process per-window subscriptions are released with observer; no explicit owner removal. Saturated retirement has counted synchronous fallback. Startup discovery and live individual-window subscription are unchanged. Worker spans and counters distinguish results. AX calls are not forcibly interruptible; stalled worker can delay admission, which still performs synchronous initial window enumeration/registration. Native races, callbacks and latency require qualification.

P0 batch 3 ordinary creation: actual AX creation notifications carry retained observer and element identities in a distinct event; explicit refresh remains separate. Owner checks observer identity and absence, issues at most one immutable metadata observation on a serial worker when no rules, default origin and no Mission Control. Commit checks app generation, retained identity, SLS PID, metadata revision, epoch, mission generation and age. Failed/stale metadata falls back to live owner reads only for a still-missing, verified ID/PID; bursts and rule/origin paths remain synchronous. This is opportunistic, not a guarantee of off-owner registration or stable notification ordering: window-level AX subscription, rule/effect application and layout remain owner work. Diagnostic status records prepared uses, fallback, inline and discarded counts. Qualification-only one-shot suppression requires explicit daemon environment, standard diagnostics, registered Zen incarnation, labeled focused fixture Space and exact PID/SLS membership; expires at 20 s, suppresses only the first missing actual AX-created ID and duplicates of that same ID. Exact ID recovery is recorded only by periodic reconciliation admission; other registration pathways cannot produce a recovery witness. No ordinary production suppression by default. Native execution pending.

Exact provenance: per-window snapshot includes application generation, observer_async and creation_path (legacy/prepared/fallback/reconciled/inline). Recovery state guards are portable and separately tested with lease, PID, generation, Space, exact ID and retirement cases. Qualification arm checks actual Space membership and tracked fixture identity; suppression and registration read back single Space membership and current active/visible Space. Retirement completion carries copied PID/generation, not a model pointer, and only exact matching armed-generation retirement qualifies. Ordinary single-flight burst ordering can differ from legacy (inline work may overtake pending preparation); measure and keep the guarded synchronous path where rules or nondefault origins apply. No strict performance gate changed.

### P0 batch 4 creation attribution and identity

455cfff preselected recovery fixture: exact ID 92554 recovered in 99.793 ms, fixture generation 7 admitted and retired, six phases passed, 0 pt discrepancy, 84 structural passes. Histories contain 4191 continuous records through closure (cleanup tail not archived). Launch max 8.715 ms, admission max 452.947 ms (incident 566), WINDOW_AX_CREATED max 168.295 ms including a 168.267 ms AX ID query, creation result max 130.408 ms. Both worker results used fallback; intervening title bursts are a plausible invalidator, not proven by old ambiguous codes. Keep full revision for periodic reconciliation; ordinary creation excludes only witnessed unrelated title IDs in a bounded 128-entry owner journal. Target titles, unknown IDs, ring loss and any non-title change invalidate. Resolve normal creation ID/PID off-owner using retained observer identity matched locally; explicit armed recovery, busy worker and unsupported config retain inline identity path. Preserve guarded legacy read if worker identity fails. Distinguish collection, gone/identity, revision and context/age outcomes and count identity fallbacks. No window-level subscription/effect changes. Native verification pending.

Initial application inventory: after successful detached observer subscription, owner schedules one additional bounded worker phase (16 windows, 500 ms cooperative collection, 1 s result age, fresh AX application timeout 150 ms). All-or-nothing typed list and metadata, unique IDs and PID checks. No worker model access, no source attachment until owner completion. Accept only default origin, no rules, visible application, unchanged epoch and global metadata revision except own result dispatch, exact live SLS inventory and each ID's owner, no preexisting tracked ID. On incomplete/empty/oversized/stale or mismatched inventory retain the complete legacy enumeration path, not a partial commit. Per-window path 5 denotes prepared initial metadata. Initial registration, per-window subscriptions, batched layout flush and synchronous fallback remain owner work. Worker may delay admission; callback buffering semantics and SLS completeness require native qualification. Distinct initial discovery counters and worker span.

Focus-state correction: display-change validates the live display/Space pair before publishing either cache field; equal display alone no longer discards a changed Space. Space-change validates the visible pair and updates both cached identities. Confirmed eligible front-window focus schedules at most one ordinary reconciliation notification when cache differs and actual AX focused ID, front PSN, menu display and window membership agree. No synthetic mouse input or guessed selection on disagreement. Deferred front-switch replay validates PSN and current front status. New explicit read-only diagnostics --focus-state reports cached, menu and tracked AX focused authorities (zero means unavailable; separate calls are not atomic). Failure archives record it, and owned-daemon cleanup saves the final ring to retain retirement timing. Cross-display empty-window activation remains unqualified and can refuse safely. No change to SA payload or unrelated focus policy.

Final P0.4 guards: inline identity fallback must agree with any already-known ID; front-application lookup returns unavailable on invalid PID or PSN mismatch. Qualification explicitly reports initial, ordinary and first-detach metadata fast-path coverage independently of functional recovery. Portable creation-revision test passed optimized and ASan/UBSan on Linux; tested files match the repository blob hashes fd2ab6a6a2f048d8bd696a33579e6ff66ebb8bd7 and 94d47ca8f8c25def43f7e31f9440ba6a4607c917. Full native suite/build not executed in this environment.

P0.4 partial native evidence (b93ce2f, 18:17 run): initial discovery fast path 5 accepted for window 92938; initial worker 39.085 ms. Complete cleanup history 1046 sequential records, 30 structural passes, zero structural failures. Application observer subscription worker first failed after 5005.667 ms, then succeeded in 17.188 ms. Owner admission max 555.158 ms (incident 545), queue wait max 555.147 ms. Five AX attribute writes accounted for 519.031 ms; two returned -25208. Per-window notification adds total 2.814 ms. Thus layout writes dominate this observed admission despite successful metadata preparation. Do not infer a latency improvement from the successful fast path or claim prepared ordinary metadata qualified. Next prioritize typed, generation-checked layout effects with verified convergence, not blind concurrent AX writes. First new-tab UI adapter refusal blocked later phases; no runtime source change in response to this adapter-only failure.

### P0.5a effect attribution and independent settlement (first slice)

Baseline 0472a81: six Zen phases passed, initial path 5, ordinary path 2 revision fallback, both detachments path 3, deliberate second recovery 724.916 ms, 77 reconciliation completions/2 registrations, 10 title applies, 0 queue overflow. The report shows actual 80-point overlap with two 500-point windows in nominal 420-point tiles. Full timing archive for incident 459 is not yet available. Previous 18:17 admission was dominated by AX writes. Do not move the shared frame writer blindly off-owner: animation, live resize, direct commands, rule and topology mutations compete with it. This slice preserves exact size-position-size/EUI sequence, records each attempted AX status and captures a per-window requested target/serial/epoch. Standard diagnostics only: one retained-reference read-only worker at a time, independently typed AX and public CG frames, owner validates token, reference, serial, epoch, managed Space, actual intended leaf target and absence of gesture/animation/zoom/stack; two agreeing observations spaced at least 100 ms, 2 s observation window. Outcomes none/pending/match/diverged/unobservable/superseded are observation states, not causal proof of effect success. Direct move/resize invalidates earlier requests. No automatic repair, minimum learning or asynchronous writes in this slice. Expiry is cooperative; AX read may exceed it, and contention/old samples can cause unobservable. Native qualification pending.

Geometry qualification now distinguishes independently observed fit from mere AX/CG/cache agreement, reports overlap and known minimum conflict without automatically learning or altering ratios. Strict mode checks all executed geometry phases after functional stimuli. Reconciliation yields only for exact same AX reference and application generation during the 500 ms ordinary preparation lease; expiry permits normal recovery even if the ordinary worker is stuck. Conservative global non-title invalidation remains. Readback pump makes at most one remote scope check per iteration, classifies using actual worker sample timestamp and owner deadline. No automatic minimum correction or asynchronous AX mutation yet.

97a810d native 19:04 archive: 2234 contiguous records, 328 owner dispatches, 1841 API spans, 64 structural passes. Admission incident 514 at revision 73: owner 912.475 ms / 2.273 ms CPU, max queue wait 908.168 ms. Initial worker 223.048 ms failed, fallback. Frame writer's enhanced-UI attribute read 360.613 ms, restore 242.719 ms (-25208), disable 0.103 ms (-25208), geometry writes 5.870 ms total successful, per-window subscriptions 2.714 ms. Readback worker 1.882/1.858 ms, result handler max 0.573 ms, effect matched after 567.608 ms. EUI workaround dominates this stall; before migrating mutations, consider typed EUI capability and failure policy, avoid restoring if disable definitely not applied, and measure across apps. Do not infer unsupported attribute or safe removal from one error code. No geometry-write change in UI adapter refinement. Multi-window fit and exact reconciliation arbitration not reached.

### Management decisions

The additive per-window snapshot fields and `diagnostics --management-history` expose exclusion origin and reason masks. This bounded decision-only ring does not compete with fast title events. Trace preserves raw events; normal recording aggregates fast title notifications/worker records. Automatic recovery is an operational owner action, not a mutation performed by the diagnostic structural check. See [recovery contract](window-management-recovery-2026-12-10.md).
