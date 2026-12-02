# Diagnostic foundation candidate — 2026-12-01

Source implementation, not native qualification. C2 attribution completed across 8 blocks / 7400 observations after interruption. C2 retains the original failed Q1 comparative gate. C1/C2 functional offline and read-only tests passed; do not install/load SA or promote main. The attribution run spans sessions and older SA acceptance differs. No transport redesign or threshold adjustment.

## Initial increment

- Default off; independent --diagnostic startup, runtime --profile off/minimal/standard/trace. Trace currently aliases standard; no category selection.
- Single owner ring 4096 records with sequence and monotonic time, dispatch wall/thread CPU/wait, queue counters; timestamps carried on queue items. Revision is a dispatch sequence, not a precise mutation counter. Epoch covers display/Space events. No event arguments/pointers/titles.
- Selected AX copy and SLS inventory spans; no call behavior change. 50 ms event wall threshold marks one bounded in-memory incident; no implication of a functional violation. Structural checks every 5 s in standard/trace; manual --check all/structural; no repair.
- Normalized owner-captured windows, views and tree links (local indices); caps 1024 windows/128 views/512 nodes/depth64. Cached frame is not independent observed geometry. Truncation explicit. Structural check covers cycle/shared node, reciprocal parent, child pairing, count and order. No dangling-pointer proof. No semantic membership or geometry verdict yet. Owner JSON formatting bounded but not offloaded.
- --mark, --incident, --clear-incident, --history, --snapshot, --status, --statistics. One retained incident with 512 pre/256 post records and 10 s deadline; overflow explicit. No disk I/O on owner; persistence and asynchronous external observer integration still pending. Mark text intentionally not accepted until annotation storage exists.
- Event type integers currently source enum, API codes in diagnostics.h; schema not stable beyond this candidate. No raw pointers, titles, paths, URLs, command bodies or environment captured.
- Unqualified: native compile, on/off overhead, AX/SLS API timing coverage, observer correlation, independent eligibility, trigger-specific convergence, incident deduplication/retention, runtime profile resource limits, dashboard. Q2 remains open. O1–O4 checkboxes remain unchecked.

Local offline: just test-local; just build; just qualify-preflight. Foreground: just run-diagnostic. No automatic service/Dock/SA changes.


## Second increment

External one-shot public CG visible-window ID/PID/frame and bounded AX application counts, with explicit unavailable SLS, inaccessible/partial scope and hard subprocess deadline. Bracket by adjacent same-session snapshot revisions and monotonic times; reject stale observations, no inferential eligibility or geometry convergence verdict. Candidate discrepancies only. Private atomic 0600 exports in 0700 directory, cap 64 files / 64 MiB / 4 MiB each; refuse full retention, no automatic deletion or upload. No independent observer worker scheduling or full SLS/membership adapter yet. CLI --ipc-profile -m ... emits timings to stderr for successful complete replies (not process launch or dyld; external wall remains required). CG display calls, selected AX/SLS spans. Owner structural recording remains finite but native overhead unmeasured. Off-owner JSON serialization, periodic independent observers, trigger-specific convergence, reliable identity generation, native AX/SLS coverage, async writer/dedup and O4 geometry remain outstanding. 


## Third increment and offline evidence

Recorder fixture compiled and ran on Linux with clang -O2 -Wall -Wextra -Werror, and separately with ASan/UBSan. Exact Git blobs: recorder header 665faca814bd3c433b967fb54c75cc61e21ff4f2; portable fixture d63dad87b0ea1ae607077cf918ebd8dec0e8eed4. Wrap, cursor, bounded pre/post incident and deadline assertions passed. This is not native daemon qualification.

Instrument both display-space inventory calls, AX setters and notification subscription result. Capture raw tree area/zoom indices/padding/gaps, cached frame, learned minimum and last live submitted frame separately; do not assert feasible geometry or settlement. Structural checks triggered at relevant owner boundaries (250 ms throttle) in standard/trace; periodic check remains 5 s. External foreground watcher serializes CG-only lightweight probes and 60 s full AX/CG probes; stale revision/transition rejects, preserves candidates with rate limits and explicitly exports completed incident without clearing it. Writer lock serializes quota enforcement and accounts for abandoned temporary files. Observer cannot establish independent SLS membership, AX ID matching or raw-to-feasible geometry. Incident slot remains single bounded slot; automatic incidents may be suppressed while occupied. No automatic repair, no promotion, no service/SA mutation.


## Local checkpoint

Python observation/export tests: seven passed on Linux, exact blobs script 3c16eae74477ba67bc6a61c74856aefb7615d83e and tests 51d0515ed61e37ed2918d97c08e48f5bf1c7d4ae. Native daemon and observer build and runtime are pending. Read-only smoke now checks default off, invalid commands, profiles, bounded history/sequence, structural result, manual mark and private export, independent observer, client phase output, and unchanged production config/counts using a disposable candidate daemon. It preserves naturally triggered incidents before clearing the test slot. Short profile samples are screening only, not Q2 acceptance. It never installs or loads SA, or changes launchd. Use a quiet desktop; if topology changes the comparison is incomplete. Native qualification should be run before extending further into private API adapters or modifying query behavior.

    just test-local
    just build
    just build-diagnostic-observer
    just diagnostic-native-qual /tmp/yabai-diagnostics-native.json

Status after this increment: O1–O4 implementation partial; no planned batch or Q2 checkbox closed. Event/API records now include stable human-readable source names. 

## Native smoke and P0 responsiveness candidate

Native smoke at 9b43fee676dc486cb52f3dbbd7e50e5c6cac8081: 124 Python tests, 51 native fixtures, portable stress and sanitizer tests, signed daemon and observer, preflight and smoke completed. Binary SHA-256 f4c9e2f795657b4cf38f0c248680254f6c3b8684235f80796c5f5c197e2b3f58. The private report shows repeated long WINDOW_RECONCILE wall times with negligible thread CPU and subsequent IPC queue waits. Structural passes were on empty layout roots; external correlation was unobservable. Q1/Q2 remain open.

P0 source increment: move the periodic Zen AX inventory to a serial single-flight worker with a fresh application element, 150 ms messaging timeout, 500 ms observation admission deadline, 1 s result expiry, 128-entry page, retained owner application identity, PID/config/topology validation and explicit transition rejection. Worker owns its CF observations until an owner completion. Only the owner registers a missing window using the existing handler, at most one per completion; no observer thread mutates a table, tree, rule or focus. A stuck OS call cannot force a hard thread deadline; the owner stays responsive and no additional work accumulates. Explicit --refresh remains synchronous to preserve its existing response contract. Page and application fairness, late results, actual registration and native deadline behavior require further tests. No SA or service mutation. The existing owner-side registration and title/focus/geometry observations can still block; they have not been migrated and P0 is not yet accepted.

Additional AX call-level instrumentation covers direct attribute copies/sets, ID/PID, settable checks and observer registration/removal; periodic worker list, ID and total spans plus owner registration spans are correlated with completion revision. Worker total wait field represents age at completion, not event queue wait. Nested spans must not be summed as independent wall time. The portable fixture exercises expiry/config/epoch/visibility/identity/transition acceptance; it does not prove asynchronous lifetime safety on macOS. Native qualification pending; retain original performance thresholds.

Follow-up source review: per-application incarnation token and page cursor, Mission Control generation validation, rotate after any attempted registration (including failed registration) to avoid a single invalid element starving later items. Portable cursor boundary assertions added. The worker deadline remains cooperative and a private OS call may exceed it; no new jobs are scheduled while it is outstanding.

Portable policy/pagination fixture passed optimized Clang C11 with -Wall -Wextra -Werror and ASan/UBSan on Linux, exact Git blobs aa19ee40fa221445aaf7414049d8149a1ebaaafd and 3ee388be2b8159f58cd03b779082a1896c51c65f. Selected synchronous SLS bounds/membership/associated/owner/property/display calls also timed. Owner-only cumulative reconciliation counters are exposed even in off mode; native smoke reports single-flight accounting, worker spans and owner spans or explicitly marks no completed observation unobservable. Do not treat the screening test as native responsiveness or Zen recovery acceptance.

## P0 native qualification attempt 1

At cd17ba156885f00f4d65a1c46f164ceb1cb02548 (binary SHA-256 5d3d80bc9e859c409ae835d54651ceef2f494bacd46f0f49a80cbc209f24938a), 123 Python tests passed and one obsolete synchronous source-wiring assertion failed; native/portable fixtures were not reached. Signed native daemon and observer builds and preflight passed. Runtime readiness failed with no cases or profiles collected. Accessibility denial is not established. The previous harness discarded stderr and readiness probe causes. Follow-up updates the source-wiring test for worker/owner separation and captures bounded allowlisted startup stage/failure codes, probe phase/type/errno, and child status without exporting raw stderr. The 15-second readiness limit remains unchanged. Native rerun needed before further P0 changes; existing synchronous startup discovery (including inactive-Space search) is a possible but unproven blocker.

## P0 native qualification attempt 2

At c7f1665cbecc74fe6d76c81f065bc7302e4e0e81 (binary SHA-256 096303ffaabf5a04367ebeafe509657f4aa3a74ac1febf65c3320489285e927f), 128 Python and 51 native fixtures, all portable stress/sanitizer checks, signed release and observer builds, and preflight passed. Runtime readiness completed in 2843.171 ms with all 18 startup stages recorded; default-off and invalid command checks passed. Profile comparison stopped on count drift before any completed profile. Initial counts: one display, three Spaces, six windows. The cause and magnitude of drift are unknown. No runtime latency or reconciliation acceptance inferred.

Harness follow-up separates functional smoke from matched-count screening, bounded stabilization (three consecutive counts within ten samples at 750 ms intervals), preserves mismatching rows and first mismatch status, suppresses summary for unmatched blocks, and reports functional_measured_unmatched with nonzero exit if functional smoke completes but counts are unmatched. Does not relax Q1/Q2, change daemon behavior, assume equal counts imply equal identity, or silently rebaseline. Functional checks still fail on their own errors. Four portable Python tests added; native rerun pending.

## P0 native smoke acceptance and title observation batch

At 1fca9bdd592bd0ff167e361bef2f79e2676941eb (binary SHA-256 99206cf6fc75d0310b4583897cc738d53d67219f6d907b3d0d4f8f7cd3dd99ef), 132 Python and 51 native fixtures plus portable checks passed. Native diagnostic smoke matched all 480 query counts (one display, three Spaces, five queried windows), 85 submitted/completed reconciliation jobs, zero stale/deadline/errors/partial/registration attempts, zero structural violations. History contains 62 observed submissions and completions, no dispatch over 50 ms; native recovery registration remains unobserved. This is not strict matched-baseline or P0/Q1/Q2 acceptance.

Title notifications now carry a retained AX element plus ID and owner checks its identity before scheduling. One serial title worker, one outstanding job, per-window dirty bit and request sequence, fair rotation by incarnation token. The owner rejects superseded, expired (1 s), invalid/destroyed and failed results; only it replaces the cached title and emits a signal. Signals are now eventual and coalesced: not one signal per notification or an ordering guarantee relative to unrelated events. A transient AX failure leaves the last title, retried on the next notification; no shared AX timeout change. An indefinitely blocked call occupies the single worker but not the owner. Owner-only cumulative outcome counters and worker spans support native attribution; portable policy tests do not establish native CF lifetime or actual AX delivery.
