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
