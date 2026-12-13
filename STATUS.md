# yabai development checkpoint · 2026-12-13

**Development only.** On `feature/r1-registration-recovery-20261211`, [Tart qualification](docs/tart-qualification-2026-12-13.md) covers ad hoc signed macOS 27.2 guest builds. The [signed host build](docs/integration-2026-12-13.md#decision-coverage-at-a1e2efbe) is historical. The running host service remains untouched.

**Current focus** is isolating temporary drag feedback from explicit insertion commands. At fc684fba the [combined Tart run](docs/tart-qualification-2026-12-13.md#combined-guest-at-fc684fbad7dc9fc52178a0c697bb879f6ed81fca) passed the pinned empty-guest Q1 comparison, live stack cancellation on both members, RQ1/2 and FQ1–5, 9 and 12. Earlier Q1 violations remain relevant.

**Other guest milestones** include fresh result rejection after retirement on a separate instrumented build and FQ6 at 24c373a. Both controlled Zen runs at 1bb3ce1 recovered the suppressed window. Only the larger layout fit. Default tear-off failed. Obsidian launches followed ordinary paths.

**Open gates** include K1/K2 lifecycle, RQ3–4, FQ, managed P0.5 and GQ. [G1](docs/g1-probe.md) stopped on unpublished limits. N and G2 remain offline. The earlier seven Q1 latency failures, concurrent dashboard timeout, Q2–Q6, architecture stages and optional policies remain open. No promotion or deployment.
