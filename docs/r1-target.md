# R1 normal root verification

[Registration recovery](registration-recovery-2026-12-11.md) scopes candidates to visible normal-level root windows. The former check combined two independent [window reads](../src/window.c). Each returned zero when the query or iterator failed. Zero also describes a successful root parent and a normal window level, so a failed check could authorize work.

[The scoped R1 check](../src/message.c) now reads parent and level together. It requires a query, an iterator reporting one row, a successful advance, the requested window ID and no additional row. It releases the query and iterator on all acquired paths. The same condition gates discovery, worker submission and result acceptance. The change leaves the generic window accessors and ordinary admission unchanged.

An unresolved row prevents a candidate refresh and makes the cached scan incomplete. [Diagnostics](../src/diagnostics.c) already treats an incomplete scan as unobservable. The armed fixture can see detail bit 512 on a scan rejection. Existing bits 128 and 256 now describe observed parent and level exclusions only. Unarmed scans stop after failed Space or owner checks. The armed target can request the combined rejection mask without repeating the parent and level reads.

## Offline verification

[The synthetic fixture](../tests/native/r1_target.m) compiles the production target and scan paths with a local CF inventory, simulated time, server and Space checks, and an interposed iterator. Seven negative controls incorrectly passed the prior target gate. They covered a missing query or iterator, an empty or oversized count, failed advance, wrong window ID and an extra row. Controls also cover a normal root, non-root, non-normal level, combined exclusions, hidden Space, mismatched membership and foreign owner. They check traced and untraced decisions, release balance, one query at most per target check, and scheduling after a previously positive scan.

On macOS, `PYTHONPATH=scripts python3 -m pytest -q tests/test_r1_target.py tests/test_qualify_zen_reconciliation.py tests/test_c3_mission_control.py tests/test_qualify_registration.py tests/test_p0_layout_effect.py` passed 60 tests, including 14 new ASan/UBSan cases. No WindowServer, desktop or daemon operation ran. The scalar parent and level getters expose no independent failure status. Live iterator behavior, latency, and successful end-to-end registration remain outside this evidence.
