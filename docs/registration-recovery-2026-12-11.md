# R1 registration recovery

[Tart guest evidence](tart-qualification-2026-12-13.md) at e41a979 and 24c373a. RQ1/2 passed with the inset. Obsidian launches followed ordinary paths 1 and 5, leaving RQ3/4 open.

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

## RQ1 first live trial (2026-12-11)

At c47014c, two non-Zen windows 31557 and 31572 converged to exact independent AX/CG frames and both BSP leaves, with zero structural violations and complete cleanup. The second registered by ordinary prepared creation (path 1, ledger registered with sid 0), not reconciliation (path 3); no missing or AX-found events were present. RQ1 therefore correctly failed. The initial callback-only suppression gate could fail while new-window Space/focus state was unsettled; the precise failing predicate was not captured. Retry the same scoped gate at the final ordinary async commit and the legacy ordinary event path. For the native fixture only, use the exact visible leased Space and independent owner/membership rather than transient focus. Zen retains its focus requirement; arming still requires focused isolated fixture Space. No change to operational reconciliation or eligibility. Ledger qualification_scope_rejected detail is a bitmask: 1 scope, 2 visibility, 4 focus, 8 Mission Control, 16 owner, 32 exact Space membership. Save final qualification lease, path, status and ledger even on witness failure. Repeat RQ1 before RQ2; no native pass claimed.

## Second RQ1 trial (2026-12-11)

Revision fe47a0e, fixture PID 16490, application generation 12, anchor 31619, target 31634. Both suppression attempts (approximately 0.639 s after arming, separated by 2.969 ms) rejected only predicate bit 32 (exact WindowServer Space membership); ordinary prepared registration followed 1.671 ms after the second rejection. No reconciliation jobs were submitted. Cleanup passed. A transient application observer failure (AX status -25204, notification index 1) was recovered by the application admission retry before the anchor registered. Tart 30309 and Obsidian 30453 were also registered during daemon startup; this is not RQ3 live recovery evidence.

The shared window_space_list reader requested the source CFNumber width into uninitialized 64-bit temporary slots. Correct conversion to initialized int64_t, with malformed nonempty membership distinguished from absence; the narrower-width hazard is established by source, but whether it caused this particular rejection is unknown. Native-only suppression may now accept a temporary zero-member result when all other checks pass and the WindowServer frame is positively contained within the active display of the leased visible Space. Conflicting/nonempty malformed membership remains rejected. Registration/recovery still requires exact single-Space membership, not frame inference, and the old Zen lease retains its original constraints. New events record actual first Space and count when available and a pending-membership decision. Native rebuild and RQ1 rerun required.

## Third RQ1 trial (2026-12-11)

Revision e7e8479, PID 21011, generation 11, anchor 31712, target 31727. Ledger rows 14–17 report zero Space IDs at both suppression attempts (1.917 ms apart), with rejection mask 32; ordinary registration followed 0.770 ms later. This confirms absence of published membership at the gate, not a conflicting ID. Frame-based provisional authorization also failed, for an unrecorded subpredicate. Remove that requirement from fault injection only: require exactly one anchor at native arm, revalidate its exact Space/owner/incarnation, confirm the new ID belongs to the authorized fixture and is distinct and unregistered, and allow its notification to be dropped when membership is empty. Actual R1 admission and recovery witness still require positive exact target membership. Nonempty conflicting membership remains prohibited. Zen lease unchanged. Add trace-only inventory rejection/absence events for the leased target: mask 1 layer/ID/already tracked, 2 geometry, 4 unadmitted, 8 hidden, 16 invalid/hidden Space, 32 exact membership, 64 owner, 128 parent, 256 level; suppression mask 64 indicates failed anchor witness. No production registration gates changed. Native rebuild required.

## December 13 · paired recovery in Tart

[Exact e41a979 guest trials](tart-qualification-2026-12-13.md#paired-registration--e41a979de36c4b2b3a3c25ef9d4ddd39f16e1af9) passed RQ1 and RQ2 independently after a fixture-only inset addressed an earlier scope refusal. The preserved earlier failures still describe their original inputs. RQ3 and RQ4 remain open. No promotion.

## Temporary AX failure · December 13

The [two 70e4d156 trials](tart-qualification-2026-12-13.md#adverse-registration-timing) paused only the identified AppKit child after suppression. With standard recording and separately with recording off the daemon reported errors, retried and registered the exact missing ID once. The operational history advanced with recording off. This adds partial RQ4 evidence. A persistent AX failure, real-application missed creation and multiple visible Spaces still need independent qualification.
