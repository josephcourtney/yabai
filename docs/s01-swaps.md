# S01 cross-display Space and managed stack transfers

The [transfer audit](c3-transfer-audit.md) records upstream comparisons and [the executor](s01-executor.md) describes dispatch. All production callers now use the typed list function, including single-window moves. The old void wrapper has been removed. Backend acceptance alone cannot authorize placement. Failed compatibility cleanup blocks commitment even after a destination observation.

## Cross-display Space swap and switch

Both commands now share one implementation. It requires distinct user Spaces and displays, no competing gesture, checked complete inventories including minimized windows, unique disjoint IDs and matching registered live owners. An unregistered or sticky occupant, invalid receipt, missing tree or map member, and unresolved destination block movement. The operation samples a monotonic three-second budget between stages and membership checks. This cannot interrupt a stalled system call. Each list uses the executor's wire cap.

A first dispatch must be followed by exact membership for every member before attempting the second leg. Both final inventories must match the permutation, with unchanged incarnation tokens, live PID ownership and current Space/display pairs. Only then can the two existing view entries exchange pointers, Space IDs and UUIDs. Labels follow those entries. Geometry is updated on both views, with flushes limited to visible Spaces. The original animation setting is restored. No pending operation claims success, sends a compensating move or changes the local layout. Uncertain and partial moves schedule the existing membership probes. Exact settlement after return and hidden-Space repair remain open. A second command after an unresolved operation needs independent current evidence.

## Single-window and managed stack operations

One list request per stack replaces per-window mutation. Verify the first stack at destination and the second still at source before requesting the second leg. Recheck both stacks before updating the map, tree, insertion point or focus. Single requests and [scratchpad operations](s01-scratchpad.md) also consume the typed result. This does not establish atomicity across separate WindowServer reads, lossless race recovery, or ownership across future async callbacks.

## Evidence

The macOS ASan/UBSan fixture executes the production swap with fake inventories, dispatches and membership. It exercises equal low 32-bit IDs, both directions and empty lists, minimized members, hidden views, duplicate or incomplete inventories, missing leaf, first and second refusal, delayed receipt, changed identity, racing moves, compatibility cleanup, deadline, extra occupants and subset confirmation. The K1 fixture also verifies no second request after a delayed first stack, and no placement after a cleanup failure even when membership changed.

An intermediate deadline assertion expected partial after a synthetic move had occurred. The per-member deadline check actually precluded any confirmation. A diagnostic rerun recorded result 13 versus expected 14. The test now checks pending with no observations and separately requires partial when only a subset is positively observed. The five integrated swap, K1, focus, executor and scratchpad tests subsequently passed. No desktop, real moves, physical focus, native performance or recovery qualification. Q3 remains open.
