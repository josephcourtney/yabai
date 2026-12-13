# K2 admission provenance and placement

Development evidence for the December 12 R1 lineage. Source and offline fixtures only. Combined revision, build and promotion decisions belong to the integration report.

## Source comparison

Inspected the four Christian-SC26/yabai patches in U04.

- [c18a36cdadb3ad2348ac67d09c094568d248139f](https://github.com/Christian-SC26/yabai/commit/c18a36cdadb3ad2348ac67d09c094568d248139f) distinguishes startup retry from launch. Its shell regression stops processes and uses a personal configuration by default. It was inspected only. Preserve the local generation-aware R1 retry and F1 float policy. Deduplicate unresolved application references and retire all matches on termination.
- [841788ac00a4721ce3c0f8cc610a2880661664a2](https://github.com/Christian-SC26/yabai/commit/841788ac00a4721ce3c0f8cc610a2880661664a2) directly admits previously missed AX windows. [96d8184533463a5efbcf4a7fa1c8adfb338c6c1c](https://github.com/Christian-SC26/yabai/commit/96d8184533463a5efbcf4a7fa1c8adfb338c6c1c) adds monotonic throttling and validates other displays. Retain the local bounded worker. Admission uses the affected window's own Space. Activation scheduling is tracked separately.
- [c84de0ebc1dda56efbb56aba8442b8e2a50b4d5f](https://github.com/Christian-SC26/yabai/commit/c84de0ebc1dda56efbb56aba8442b8e2a50b4d5f) removes an unreachable retry-exhaustion branch absent here.

## Behavior

Process enumeration sets immutable startup provenance before publication. A missing NSRunningApplication at startup or launch uses the retained-process retry path. Observer completion checks termination, PID and PSN. Recovery does not turn into a launch when retries reset. The existing asynchronous metadata path allows startup recapture even with a configured focus or cursor origin. Rules still require the existing live fallback.

Snapshots expose admission_cause independently of the numeric creation_path. Only launch and ax_created are positive creation evidence. Both preserve one-shot rules, eligible creation signals and configured origins. Only launch emits an application launch signal. Initial discovery, delayed_startup, missed and refresh admit persistent rules without replaying creation effects. This also prevents unobserved startup windows first found by R1 or explicit refresh from consuming one-shot rules. A genuine creation first discovered without a callback has no independent creation witness and therefore also receives this conservative policy.

During recapture, manage-on and sticky-off defer their implicit active-Space placement. Explicit destination rules retain their checked move. Shared admission placement requires one positively observed Space for recovered windows, updates an invalid visible view before insertion, registers the leaf before changing layer, and flushes dirty roots once. Hidden views remain dirty. Unknown membership leaves the window tracked for subsequent normal validation. Startup enumeration still relies on the existing Space validation pass.

Explicit refresh events retain the element, ID, PID and application generation. A rejected queue admission disposes the payload and reports a partial refresh. The owner rejects replaced applications, duplicate windows and changed AX or server identity. Manual refresh still enumerates applications synchronously. Its latency and the existing fallback cost remain qualification obligations.

## Offline evidence

On arm64 macOS build 26A434, 31 focused Python checks passed across test_k2_admission, test_p0_observer_lifecycle and test_qualify_zen_reconciliation with PYTHONPATH=scripts. Standalone Zen test collection initially lacked the scripts import path. The existing duplicate-release assertion was updated to check the owned refresh envelope. The isolated ASan/UBSan test executable (SHA-256 786e9c87202bedf2b54c654f957e7d1e7e60d0c3c49a3c723206b5862624b355, concurrent working tree) passed k2_admission_rules, k2_admission_origin and k2_refresh_lifetime. Those cases exercise real rule matching and cleanup, origin selection, and reference balance on stale, duplicate and saturated refreshes. Source checks cover signal wiring and insertion ordering.

No live observer failure, signal execution, AX creation ordering, topology switch, or comparative timing was exercised. In an isolated signed session use an already-running disposable fixture with delayed observation, a second genuine launch and an ordinary new window. Compare initial and delayed identities, one-shot persistence, signal counts, explicit rule precedence and exact Space membership with nondefault origins across displays. Include unknown membership, reuse, stale worker, disabled diagnostics, RQ/FQ and cleanup controls. No promotion based on these offline results.

## Guest evidence

[Startup, ordinary and missed controls](tart-qualification-2026-12-13.md#k2-creation-effects-on-7d4878c) verified distinct causes and bounded signal and one-shot behavior in Tart. Delayed startup, untracked refresh, origin and cross-display controls remain open.
