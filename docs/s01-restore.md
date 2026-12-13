# S01 session restore verification

The [C3 transfer audit](c3-transfer-audit.md) found that a later dispatch could invalidate a previously confirmed window while [session restore](../src/layout_store.m) still rebuilt the requested trees. This change keeps the public session schema, exact app/title matching and existing BSP, stack and float reconstruction. It adds an owner-side verification step before the first destructive effect.

## Restore sequence

1. Read the active display and user Space inventories. Preserve the existing selection of registered, eligible, non-floating windows. Require a complete Space query, unique source for every selected WID, full-width singleton membership and live ownership. Retain the original traversal order, PID, application generation, WID and registration token. The window cap stays at 512 with 256 descriptors per Space and the existing stack capacity.
2. Validate all target indexes, distinct SIDs and existing views without creating a view as a side effect of a failed plan. Check planned matches, saved tree structure and source placement. Every existing leaf on the observed user Spaces must have a corresponding assignment and reciprocal managed link. Unplanned tree occupants and orphaned links cannot be silently removed by destroying an old root.
3. Revalidate each source before dispatch. Existing `managed_move_confirmed` uses the shared typed list executor with a single WID, rejects refusal or partial cleanup, and requires destination membership even on accepted dispatch. A no-op assignment skips dispatch. An uncertain result stops the session without retry or rollback.
4. Before untile, root destruction, padding, gap, insertion point, layout or layer changes, reread the full participating user Space inventory. Match the Space-to-display map, eligible WID set, every intended destination and the original tree-to-map ownership. Independently check each live incarnation, WindowServer PID and singleton association again, including no-op assignments. Verify **all** target indexes and views before changing the first Space. Keep the per-Space checks during reconstruction.

Earlier OS moves can have applied when verification fails. The owner reports a potentially partial physical result and leaves reconstruction untouched on these failures. Observations are sequential. Native changes following verification and failures during reconstruction remain nontransactional. This pass does not discover unregistered windows, take an atomic WindowServer snapshot or introduce a pending-operation scheduler. It relies on the existing cached title and registration evidence.

## Offline evidence

`python3 -m pytest -q tests/test_s01_restore.py tests/test_layout_match.py tests/test_k1_tree.py` passed on macOS. The [session harness](../tests/test_s01_restore.py) compiles a temporary unity manifest under Clang ASan and UBSan. The [fixture](../tests/native/s01_restore.m) reads a version 1 JSON session, executes production strict matching, move decisions, readback, reconstruction, leaf and managed-table code, and substitutes OS inventories, dispatch, identity observations, eligibility and physical effects.

The fixture exercises 21 scenarios. They include a successful two-way assignment and a no-move restore across three 64-bit Spaces with identical low words. Refusal controls include an unavailable list, duplicate target, missing source, unplanned leaf, partial cleanup, pending second move, an earlier window drifting despite a plausible final list, multi-Space readback, token or application generation change, destruction, owner mismatch, a changed second index, display loss or remapping, a failed inventory on an empty Space and extra, duplicate or missing final occupants. Checks cover move and probe counts, original root pointers, leaf and map ownership, insertion points, gaps, layer calls and flushes.

No live restore ran. The isolated-desktop Q3 and combined acceptance checks remain open.
