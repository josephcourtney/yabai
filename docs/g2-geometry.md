# G2 offline geometry

The [December ledger](upstream-integration-decisions-2026-12-12.md) links the complete upstream changes and disposition. The development kernel in src/misc/layout_geometry.h is test-only. It introduces no daemon option or effect.

- U08 6b59a780a3 aggregates limits through the BSP tree. The late-limit and removal correction 02a5c68279 and fixed-size correction b7913b3377 require recomputation from an updated immutable snapshot. A fixed extent has equal limits. Empty or unpublished observations do not admit an unconstrained tile.
- U09 0cbee57e63, ee324dba18, 667df76c15 and dfa8918372 connect minimum learning, displayed split adjustment, live release and animated readback. The kernel consumes validated input only. There is no delayed raw-ID timer or new writer. The current area_make_pair in src/view.c defines width for SPLIT_Y and height for SPLIT_X. Its rounded integer split on available extent after gap provides the nominal reference.
- U10 57526ae27a remembers a requested and settled pair and avoids arbitration when both children round. A confirmed lattice in this kernel represents a stronger input. One observed pair cannot establish its period. Feasible sets retain holes for both children and every ancestor.
- U11 5b00a301fc adds an overflow policy. Only infeasibility reporting is approved. The upstream tests for proportional shortfall and unused space above both maxima are negative controls for exact coverage here. No overlap or automatic floating is proposed.

## Contract

An owner would supply a validated placement tree in postorder and a partition of co-placed constraints. The caller determines which selected representatives and stack members must fit, preserves identity and verifies revisions. Each leaf intersects all supplied members on both axes. An unlimited maximum is explicit. An unknown limit rejects the plan. Every range uses an independent integer axis and a positive step with residue (step 1 for a continuous integer range). Pixel scaling, fractional points, coupled aspects and application-specific frame insets require independent normalization or refusal before use.

The kernel intersects the perpendicular extents and sums child extent sets plus gap on the split axis. A top-down pass chooses the closest feasible split at each parent with upward ties and preserves the nominal input. The computed child size divided by available extent gives the displayed ratio. Input padding applies once. No caller output changes on invalid, unknown, infeasible or budget failure. Scratch is caller-owned and must be separate from inputs and outputs. Keep it off the event stack. Limits are 511 nodes, 1,024 member rows, 8,192 points per axis and eight million shifted word operations. A budget refusal conveys no feasibility conclusion.

## Evidence

just test-geometry passed optimized and ASan/UBSan C11 builds. Each matched 12,000 seeded exhaustive integer partitions including 7,534 feasible and 4,466 infeasible cases. Separate controls cover nested axes, negative origins, gaps, padding, minima, restored ratio, fixed stack member, contradictory members, unknown and malformed values, aliasing child and member indices, whole-word shifts, maximum extent, budget refusal and no mutation on failure. This is deterministic offline evidence. Real reported and inferred limits, N/R handover, disabled parity, affected-ancestor scheduling, physical settlement, overhead and integration with D1 remain open.

## U09/U10 settled evidence

The test-only layout_learning.h reducer consumes P0.5 results once per serial. It requires an exact incarnation, Space, topology, policy context and current revision, successful size-position-size writes with any paired UI changes, a stable independent match or divergence, and no concurrent interference. Only integer observations with unchanged origin and orthogonal size qualify. Caller-supplied context must advance on manual intent, policy, membership, state, font or tab changes. An explicit maximum rounding allowance is a hypothesis parameter. It needs calibration for each applicable context.

Four distinct requests below one stable plateau by more than that allowance plus a larger attained size support a tentative minimum. Four equally spaced output levels with at least three rounded requests inside the allowance support a tentative period. Sparse sampling may miss intermediate sizes. Each axis retains at most eight distinct pairs. Contradictions clear the estimate and block reuse until context change. A ninth distinct sample exhausts the hypothesis budget. Neither pathway can supply missing reported limits or initiate retries. Existing live and preview minimum heuristics remain unmodified pending R qualification. They do not provide the required write and settlement proof.

Optimized and ASan/UBSan tests use layout_effect_classify, reject stale, failed, pending, interfering and malformed inputs, exercise both hypotheses, and feed an inferred period into lg_plan. No app observation, relayout, or proof of fundamental step size. This policy awaits controlled evidence before integration.
