# yabai development checkpoint · 2026-12-13

**Development only.** On `feature/r1-registration-recovery-20261211`, [Tart qualification](docs/tart-qualification-2026-12-13.md) covers ad hoc signed macOS 27.2 guest builds. The [signed host build](docs/integration-2026-12-13.md#decision-coverage-at-a1e2efbe) is historical. The running host service remains untouched.

**Current focus** is the [controlled guest session](docs/operator-session-2026-12-13.md) at 9152123 with verified live K1 tap masks and failed delayed G1 and Zen drag controls. RQ1 and RQ2 passed with the two-point inset at e41a979. The live broker handled a stalled reader, a child timeout and recovery. At 24c373a FQ1–6, 9 and 12 passed. Zen navigation passed but tear-off failed. Two Obsidian launches followed ordinary admission paths.

**Open gates** include K1/K2 lifecycle, RQ3–4, FQ, managed P0.5 and GQ. [G1](docs/g1-probe.md) stopped on unpublished limits. N and G2 remain offline. The earlier seven Q1 latency failures, concurrent dashboard timeout, Q2–Q6, architecture stages and optional policies remain open. No promotion or deployment.
