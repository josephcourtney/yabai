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
