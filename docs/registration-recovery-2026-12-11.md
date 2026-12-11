# R1 registration recovery

## Evidence

Tart PID 85176/window 30309 and Obsidian PID 90260/window 30453 were independently confirmed at 14:07 EST on December 11 as AXStandardWindow, movable/resizable with AX success and exact CG/AX geometry. The daemon lacked both registered objects. Verbose output shows application admission but no entry into window registration for either main ID. The existing periodic worker is explicitly restricted to Zen. Historical initial notification/enumeration timing remains unknown.

## Contract

* The configured periodic tick compares on-screen public CG inventory with the internal registry. No AX enumeration job when there is no gap. Scope: positive-area normal-layer root windows of admitted nonhidden applications on exactly one visible user Space; confirm owner with WindowServer. Nonadmitted ordinary CG count is reported separately and is not automatically an AX defect.
* One existing serial worker, at most 256 candidate identities and 4096 history rows. AX pages at most 128 entries, 500 ms worker budget and 1 s result acceptance age. Per-window exponential retry 1,2,4,8,16,32,60 seconds for persistent failures; paging/stale/claimed retries retain fairness. Capacity and scan failures explicit.
* Exact window reference/ID/PID and fresh metadata required. Revalidate application generation/ref, epoch, config, Mission Control, gesture, actual owner and Space before registration. Reuse title revision witness to ignore only unrelated title churn, never unknown/overwritten history or other lifecycle changes.
* Ordinary creation wins; all existing rules and observer gates remain. Delayed windows use their actual Space rather than cursor/focus origin; explicit rules retain precedence. AXUnknown and observer rejection recorded at central boundary; raw notification status/index retained. Reattempt transient application observer failures with capped exponential delay, including startup.
* Existing startup private token workaround retained, not extended. Refresh completion checks actual tracked membership, not solely counts. No change to F1 floating recovery.

## Diagnostics

    yabai -m diagnostics --registration-history | jq .
    yabai -m diagnostics --check all | jq '.registration'

The cached audit distinguishes unobservable, candidate_gap, ax_inventory_gap, no_candidate_gap. These are scoped to visible normal-root admitted candidates, not comprehensive all-Space or AX completeness. An AX-confirmed gap is a registration discrepancy, not necessarily a manageable standard window. A separate bounded in-memory history exists at diagnostic profile off; not persistent across daemon restart. Each event carries PID, application generation, ID, monotonic time, reason, Space when known and status/detail. For notification failures AX status is raw and detail is notification index; rejection summary detail is the successfully subscribed mask. Status zero on non-AX events is not an independent AX success witness.

## Qualification

- just test-registration-recovery (also test-local): identity/Space reset, fairness, paging, backoff, capacity, bounded history.
- Native clean build; existing Zen suppressed-creation qualification, non-Zen AppKit qualification, FQ and live Tart/Obsidian launches.
- Validate idle AX polling reduction, persistent AXUnknown, retryable failures, stale/reused IDs, Space and gesture transitions, diagnostic recording off, nondefault origin.
- Degraded notification coverage deliberately deferred; no removal of the destruction/minimization observer gates without separate lifecycle evidence. Hidden and non-normal windows outside R1 scope. No main merge or deployment before native and live qualification.

## Native RQ1/RQ2 harness

Build `just build`, `just build-qualification-helpers`, `just build-float-fixture`. Stop the production daemon explicitly; keep the terminal on a separate display, choose an empty unlabeled visible user Space. Run:

    just qualify-registration INDEX SID CG_DISPLAY_ID /tmp/yabai-rq-on-unique --provision-empty --audible

Repeat separately with a fresh directory and `--recording-off`. The owned inert-config daemon has a distinct environment opt-in; the native bundle identifier, exact admitted process incarnation, scoped temporary label, fixture-only occupancy and finite single-ID lease are required. The old Zen-only lease still requires its own opt-in and standard recording. The native fixture creates a second real AppKit window while preserving the managed anchor. Passing requires an observed suppressed notification, exact recovered ID/path, complete independent AX/CG identity and geometry, both BSP leaves, unchanged anchor generation, and ordered profile-independent missing/ax_found/registered ledger events. An ordinary creation cannot qualify the recovery. No production injection enabled by default. Cleanup restores only verified empty owned Space layout and temporary label; failure is explicit.

This is a live qualification procedure, not a claim that the native test already passed. RQ3 real applications and RQ4 adversarial failures/performance remain separate gates.

## First R1 local test run (2026-12-11)

Revision 48f1c08: 233 Python tests passed, 3 failed. The three failures were source-contract assertions retaining the old Zen-only scheduler, array-indexed ordinary creation claim, and literal environment lookup. The replacement assertions require independent CG scheduling, exact target and both ordinary-claim gates, separate fixture opt-ins, bundle/Space/lease safety, and read-only bounded workers. Native build was not reached because test-local stopped at test-python. Repeat the full suite; a source assertion repair is not native qualification.
