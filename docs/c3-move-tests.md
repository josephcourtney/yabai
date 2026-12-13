# C3 owner transfer evidence

The [transfer audit](c3-transfer-audit.md) called for testing actual dispatch together with confirmation. The [S01 executor checks](s01-executor.md) cover backend selection and wire errors. K1 tests exercise the tree with a substituted move. This fixture connects production single-window sends and two-way stack swaps to production backend selection, SA message packing, response decoding, Space membership decoding and the owner commit.

## Failure and correction

At the initial run, 15 cases passed and two failed. The synthetic backend accepted a move and continued to report the requested Space after its display disappeared. Both a single send and a completed second swap leg still committed. The owner now checks destination validity after a single confirmation, before the second leg and for both final destinations. A third withdrawal control verifies that first-leg withdrawal prevents a second request. No compensating move is issued.

## Reproduction

Run `python -m pytest -q tests/test_c3_move.py tests/test_s01_executor.py tests/test_k1_tree.py` on macOS. All 25 checks passed together, including 23 new ASan/UBSan cases. Each new case runs in a separate process. The temporary unity build uses in-memory wire responses, synthetic display and membership records, and counted substitutes for external effects. Unused graphical paths are guarded. The C3 helper links without SkyLight and checks undefined imports before running.

- Distinct Spaces with matching low 32 bits and high-bit window IDs exercise both the wire and CF number conversions. Successful sends and swaps include accepted and lost acknowledgements with exact positive readback. The direct backend also passes.
- Same-Space, sticky, missing, malformed, duplicate and fractional memberships and a full destination stack exercise refusal and no-op paths. A display fallback cannot satisfy exact membership.
- Delayed membership, lost acknowledgement without movement, first- and second-leg subset moves, regression of a previous member, compatibility cleanup failure and destination withdrawal prevent dependent effects. The tests check dispatch and probe counts, focus, front process, layer and animation requests, tree contents, map ownership, label IDs, insertion points and dirty views.

No real windows, daemon, payload, desktop or network endpoints were used. The probe is counted only. Eventual reconciliation, external identity reuse, timing, backend availability and live Q3 acceptance remain outside this fixture.
