# N2 offline lifecycle checks

[The C fixture](../tests/portable/n2_lifecycle.c) exercises [membership decisions](../src/misc/native_tabs.h) with value snapshots. On macOS it also submits the same complete proposals to [the owner decision](../src/misc/native_tab_observation.h) with reversed registration order. It invokes no AX or WindowServer functions. The separate [synthetic observation test](../tests/native/n_tab_observation.m) covers the worker's reads.

Run `python3 -m pytest -q tests/test_n2_lifecycle.py tests/test_n_tab_observation.py`. All three tests passed on macOS, including strict C11 policy compilation and ASan/UBSan observation checks. This is partial evidence for [N2](../PLAN.md) and the [N0 scenarios](n0-native-tabs.md).

| Supplied evidence | Result |
| --- | --- |
| Two groups in one process, adding one member at a time from two to 32 | Keeping the prior selection yields update. Selecting the new member yields switch. All other members look up as hidden. The other group retains its selection. Both competing proposals at the previous revision become stale. |
| A hidden or selected member leaves a three-member group | Complete positive evidence yields update or switch respectively. A partial proposal is unknown. Only a complete subsequent inventory yields absence for the departed member. |
| Two groups proposed as one, selecting from either group | Both conflict while the other group owns any proposed member. |
| One known survivor, lone initial bar, empty group | A survivor can be selected and observed again unchanged. A lone bar cannot seed. Only explicit final proof yields end. A repeated end against the empty inventory is stale. |
| Hide before discovery, selection during delay, disappearance during delay | Newly confirmed hidden membership protects a predecessor. Prior group revision change or disappearance is stale. A fresh positive standalone ordered-out sample against an empty complete inventory can classify ordinary hiding. |
| Superseded observations | Changed intent or configuration rejects an otherwise fresh seed. Disabled returns off. A switch expires exactly one second from collection start. Missing, reused or duplicated registration identities are stale. |

## Remaining boundaries

The inputs presuppose [independent bindings](n1-observation.md) and [owner generation management](n1-policy.md). An empty inventory with unchanged scope and registrations presents identical inputs before initial seeding and after retirement. The owner must advance intent on retirement and invalidate pending work on configuration changes. These tests supply changed generations explicitly.

The headers cannot distinguish a close from a tear-off solely from the remaining strip. Absence establishes no independent placement authority. No joint merge, detach promotion, rollback or lone-tab node retention is exercised. One selected identity per group does not establish one tile, stable topology, stack capacity, focus, opacity, floating provenance, zoom, fullscreen or minimize behavior. Swap, warp, stack, display and Space movement, persistence, actual notification order and loss, toggle cleanup, and Terminal, Finder, Ghostty and Zen controls remain open. No desktop or daemon qualification follows from the offline checks.

## Managed selection after 7506a7e5

The [owner transition](../src/native_tab_switch.c) is compiled only by the [K1 fixture](../tests/native/n_tab_switch.h). This adapts the selection and insertion behavior from [N01](n0-native-tabs.md) to local K1, F1 and R1 state. Given complete membership, a fresh ordered-in observation with the same members, current registrations and a visible user Space, it replaces one representative in both stack arrays. The existing map bucket is unlinked and rekeyed before publication. No allocation, balance, registration, AX call, geometry write or focus effect occurs in the commit. The dirty bit records the need for later settlement. Group revision and intent advance together.

The initial control with an unmapped incoming ID in a different Space's tree unexpectedly switched. A bounded owner scan of all retained views now rejects that stale leaf. It refuses more than 4096 view buckets, 2048 visited nodes or 128 pending nodes. These unprofiled limits and per-stack validation costs need measurement before use. The caller must supply a complete current inventory, maintain generations and serialize the transition. Reads cannot exclude later asynchronous destruction.

Four focused pytest cases passed with the K1 unity build, N2 and AX observation fixtures, including ASan/UBSan. The 32-window stack uses different stack and order indexes and colliding map hashes. Two selections and 100 additional switches preserved zoom, insertion, other members, independent admission causes and float revisions. Controls reject stale, incomplete, disabled, zero-area, conflicting, floating, pending-effect, active feedback and invalidated members. Fixture inputs assume real bindings. Activation, membership changes, final close, handover timers, detach and merge, floating groups, feedback rekeying, physical geometry and focus still need integration and qualification. The daemon has no switch call site.

### Managed arrivals and single close succession

The same [offline owner transition](../src/native_tab_switch.c) accepts additive arrivals or one positively identified close with remaining members. It checks every retained incarnation. A hidden join or removal can update only membership and intent. A newly selected arrival or surviving tab uses the existing rekey path. A retiring view initially allowed selection and now refuses it. Missing members, a fresh numeric ID, group shrinkage or a timer alone cannot authorize removal.

The destruction model requires matching the original event token, invalidating the window and retaining the original registration and slot through a subsequent fresh observation. The current production destruction path frees that registration immediately. There is no live reservation, timer, teardown or focus integration. A true final close still requires separate handling. A selected survivor with a vanished AX tab bar may be unobservable. No floating state is inferred.

Four focused tests passed including the sanitized full-stack fixture, K1, observation and lifecycle checks. Negative cases exercise retiring views, an already mapped newcomer, a conflicting insertion point, stale generations, missing close proof, out-of-order observation, pending settlement and replay. The fixture verifies hidden updates leave the node unchanged, the active close preserves the stack and zoom, and the representative's map and insertion point move together. This extends the N01 and N04 scenarios documented in [N0](n0-native-tabs.md). All inputs are synthetic.

### Managed final close with a surviving stack

The offline owner fixture follows the selected close through the last
registered member of a group. A separate destruction witness binds the
captured scope, group serial, expected revision, member identity and time.
Only a complete current inventory containing that sole selected member can
supply final-close evidence. The owner must already have invalidated the
matching registration and reserved its original table entry. A disappeared
tab strip, an empty AX result or elapsed time supplies no such evidence.

The transition uses the existing scope and membership policy, registration
checks and bounded K1 leaf scan. It requires another window in the same
stack and no active feedback. The existing removal helper compacts both
arrays and preserves the other windows' order and zoom. The owner removes
one managed link, marks the view dirty, retires one group and advances
intent once. Registration teardown remains with the destruction owner.
The fixture verifies both sides of the K1 mapping before and after, checks
that the unrelated group survives compaction, and rejects a repeated close
even with refreshed scope.

Four focused synthetic tests passed using the K1, N2 lifecycle and AX
observation fixtures, including ASan and UBSan. Refusal checks preserve
the leaf, view, inventory, scope, mapping and reserved registration. Cases
cover absent, reused or live identities, additional members, missing proof,
unknown visibility, stale generations, deadline equality, intent overflow,
pending effects, floating or excluded windows, feedback, malformed order,
a duplicate leaf, a missing map entry and a last window without a stack peer.
The positive case runs one nanosecond before the witness expires.

This is offline evidence only. No daemon call site, live reservation,
focus or geometry settlement, tree collapse, or notification integration
is included. Production still needs an authoritative complete membership
inventory and an owner reservation across destruction and cleanup.
