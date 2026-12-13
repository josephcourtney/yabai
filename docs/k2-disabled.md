# K2 delayed startup recovery when periodic reconciliation is disabled

## Reproduction

An application could have one WindowServer window and one AX element, yet no registered window after an observer rejection. Startup tested the counts before looking for missing registered IDs. Equal counts skipped both the startup workaround and the unresolved-application queue. Separately, an application already queued could acquire a registered window on activation without placement or subscription renewal. The owner then removed its retry hint.

Ten of the original thirteen synthetic cases failed before the fix. The enabled activation path, a stale process serial number and a missing AX list with an outstanding server identity passed.

## Changes

In [window_manager.c](../src/window_manager.c), the initial and refresh paths compare each observed server ID with its registered application. An unresolved startup application gets one deduplicated queue entry, including when counts agree. Only the existing startup count mismatch can reach the legacy remote-token workaround. The fix adds no extra inventory pass, timer or activation-wide search for other applications.

The existing activation handler still prioritizes the bounded R1 worker when enabled. The fallback and the existing Space/display refresh callers now apply the same guards. A queued refresh requires the current, observing application, an unchanged queue entry and no Mission Control or active mouse gesture. New AX identities must have matching PID and server owner and no current ordinary creation claim. Already registered windows bypass admission. The shared registration boundary receives `ADMISSION_DELAYED_STARTUP`, so persistent rules run without consuming one-shot rules or replaying creation signals.

Each new registration passes through the existing exact-Space placement helper. It respects prior rule placement and floating exclusions. Dirty visible views flush once per batch and hidden views stay dirty. Modern macOS subscription renewal runs once when registrations were added. A registered window without a unique confirmed Space remains tracked for normal validation. No cursor or focused Space is substituted.

Partial display enumeration, incomplete window iteration, missing or malformed AX data, conflicting ownership and rejected registration keep a pending refresh eligible for another existing trigger. The prepared application inventory check also refuses partial server results. A complete retry that finds already admitted windows clears the hint without reinsertion. Startup still depends on the existing discovery path when no initial server list is available.

## Offline qualification

Run `python -m pytest -q tests/test_k2_disabled.py tests/test_k2_admission.py tests/test_p0_observer_lifecycle.py tests/test_c3_focus.py` on macOS. The focused run passed 30 checks, including 20 new native ASan/UBSan cases and the existing full-manifest focus fixture.

The new fixture executes the activation handler through its fallback decision, the R1 priority hint, initial and refresh enumeration, Space-manager refresh loop and admission placement. It substitutes CF-backed identities, display and AX inventory, the registration boundary, view operations and notification submission. A private token probe aborts the fixture. Cases cover equal counts after rejection, retries, stale and foreign ownership, ordinary claims, unknown and hidden Spaces, invalid and partial inventories, nondefault origin, two windows on another display, batch flush, inactive observers, Mission Control, preview and enabled activation. The fixture checks admission cause and emitted activation signal types. Actual AX registration, server subscriptions, rule side effects, desktop geometry and timing remain native qualification obligations.

## R1 application AX read follow-up

The activation fixture now runs the [application getters](../src/application.c) and substitutes the AX copy and window-ID calls beneath them. Before the correction a synthetic failed copy with a non-null array caused a registration and consumed a refresh hint. The key-window getter also accepted an ID alongside a failed copy or failed ID lookup, and passed an unexpected CF type to the ID reader. These four failures reproduced offline. The old activation caller already rejected an unexpected top-level list type itself.

The getters now require successful copies of the expected CF type. Window lists must fit an integer count. Main and focused windows require a successful ID read. All returned CF values are released on rejection. An incomplete list read leaves an existing delayed refresh pending. The next successful activation registers and inserts once. Per-row checks remain with the callers, so a successful array containing a malformed entry can still supply its valid peers during delayed refresh. The change adds no extra AX calls, retry loop or fallback scan.

The focused macOS run of `tests/test_k2_disabled.py`, `tests/test_c1_menu.py`, `tests/test_p0_observer_lifecycle.py`, `tests/test_k2_admission.py` and `tests/test_c3_focus.py` passed 41 checks. The disabled fixture includes synthetic retained error outputs, wrong CF types, ID errors, valid reads, subsequent recovery and ownership checks under ASan and UBSan. This does not establish how often real providers return non-null error values or detect silent truncation of otherwise successful arrays.

## R1 mixed inventory rows

The launch fallback, delayed observer admission and explicit `--refresh` now use [application_read_window_id](../src/application.c). A row must be an AX element with a successful nonzero ID read and matching AX process ID to enter registration. As in disabled refresh, a zero ID accompanied by success or no value can represent Finder's desktop. Such a row contributes no window. A malformed row, failed ID or PID read, or foreign owner cannot suppress valid peers later in the list. Explicit refresh reports incomplete enumeration for these errors through its existing partial response. Launch has no completeness response and keeps its original admission cause.

[The owner](../src/event_loop.c) checks the queued reference again after generation and duplicate checks. A fresh matching ID and PID must still pass the existing server-owner and qualification conditions. This replaces direct PID extraction in this handler and adds one checked AX PID call per positive ID at enumeration. A queued count still measures submissions. It cannot predict subsequent retirement or failure during dispatch.

[The synthetic fixture](../tests/native/registration_rows.m) exposed 14 failures before the change. It puts a problematic element between two valid peers, runs the production list and dispatch loops, and checks counts, admission causes, ownership and cleanup. The registration boundary, AX identity reads, queue and server checks are synthetic. Cases also cover an intervening registration, generation change, disappearing ID and server disagreement. This leaves ordinary creation callbacks, startup token scans and live behavior outside the scope of the test.

On macOS, `PYTHONPATH=scripts python3 -m pytest -q tests/test_registration_rows.py tests/test_k2_disabled.py tests/test_qualify_zen_reconciliation.py tests/test_k2_admission.py tests/test_p0_observer_lifecycle.py tests/test_c3_focus.py` passed 84 checks, including 25 new ASan/UBSan row cases. No desktop or daemon operation ran.

## Creation identity after f5256463

A rule-forced inline callback registered despite a simulated foreign WindowServer owner. The owner handlers also used a raw AX ID helper that ignored failure status and read a private PID offset. Inline and fallback now share application_read_window_id with inventory and explicit refresh. Both require successful ID and PID reads, a nonzero ID and a matching WindowServer owner before registration. Live fallback rechecks ownership following the AX read. The prepared path still uses the worker's checked identity without repeating AX on the owner.

The [isolated owner test](../tests/test_k2_creation_identity.py) compiles the actual handlers, job and read helper with synthetic references and registration adapters under ASan/UBSan. K2 and P0 passed 39 tests. The eight identity and observer tests passed again with withdrawal during fallback, in addition to failed reads with nonzero outputs, changed or missing IDs, mismatched PIDs, known windows, successful inline, failed preparation, stale metadata and prepared success. Reference balances and job disposal are checked. The fixture substitutes the submission decision. It does not exercise AX transport, queue scheduling or rule execution.

A real callback before server publication can now be refused inline. Eventual registered coverage, one-shot policy, no duplicate placement and owner latency during bursts need operator evidence. No new retry policy.

## Reused IDs during delayed activation after fae521a

In the disabled-periodic path, an activation could consume the existing recovery hint before destruction of an old registration. A replacement with the same application and numeric WID was treated as already admitted. Three new cases failed on the original code for a different AX element, retiring token and missing AX reference. Tightening that check alone still lost the hint when a server ID was present but absent from the AX list. The first version of that fourth test hit the fixture's unrelated AX getter branch. Renaming it demonstrated the same incorrect retirement in the activation handler.

During a delayed refresh, the owner now confirms each server registration against a matching live AX element or a successful admission in this pass. The per-pass set compares non-owning registration pointers and is freed before retiring a hint. The owner checks live tokens again after settlement. Refresh refuses more than 65,536 AX rows, matching the server inventory ceiling. No new timer, early removal or competing placement. The original startup token scan and R1 scheduling are unchanged.

69 K2, registration and P0 controls passed, including the ASan/UBSan activation harness. The replacement cases all retain the old registration, simulate its retirement, then run two activations and require exactly one delayed insertion, visible update, flush and notification refresh. An oversize AX list is refused. The harness uses synthetic CF references. Neither true callback ordering nor AX identity stability is proven. Persistent disagreement can keep the hint active and increase owner work on later activation. Measure this with the disabled-periodic operator cases.

## Startup discovery and age after 92f9eed3

The unavailability limitation in the earlier activation report now has a targeted fallback. The application records an unresolved initial inventory when startup could not read the server list. Failed delayed observer list reads, invalid AX rows or rejected delayed registrations also set that bit. A subsequent activation without periodic reconciliation queues only that application through the existing deduplicating refresh path. A failed global display read therefore does not put every application into the synchronous Space-change loop. R1 still receives enabled activation priority. Genuine launches retain their existing signal and rule behavior. A successful empty server result alone is insufficient to clear an outstanding hint. Both inventories must return empty on that path. A positive empty initial census still schedules nothing.

Eight new synthetic controls failed on 92f9eed3 and passed after the targeted changes. The prepared observer path also checked freshness only before potentially slow owner reads. A simulated clock crossed the deadline during inventory and at each of two ownership checks. The first test compile omitted a counter assertion, then all three stale cases reached the old acceptance path. Freshness is now checked after each successful read. The unchanged fallback handles stale results.

79 focused K2, registration, P0 and C3 focus cases passed including unavailable AX arrays with returned values, no activation-wide scan, disabled fallback after an enabled priority hint, confirmed empty, replacement, terminal ownership delay and ordinary launch controls. The prepared rejection branch is source reviewed. Real observer scheduling, delayed hints on applications that never activate, actual one-shot and signal behavior, read timing and fresh combined acceptance remain open.
