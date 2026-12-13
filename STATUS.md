# yabai development checkpoint · 2026-12-13

**Development only.** On `feature/r1-registration-recovery-20261211`, [Tart qualification](docs/tart-qualification-2026-12-13.md) covers ad hoc signed macOS 27.2 guest builds. The [signed host build](docs/integration-2026-12-13.md#decision-coverage-at-a1e2efbe) is historical. The running host service remains untouched.

**Current focus** is Q1 latency and the FQ7 in-flight control. At f9eecced the [private socket client](docs/c2-runtime-endpoint.md) passed functional IPC and exceeded two p99 limits against the pinned Tart baseline.

**Guest milestones** include same-Space stack insertion and refusal at daf2edf, ordinary input and paired recovery without rule or creation replay at 7d4878c, and FQ1–6, 9 and 12 at 24c373a. Both controlled Zen runs at 1bb3ce1 recovered the suppressed window. Only the larger layout fit. Default tear-off failed. Obsidian launches followed ordinary paths.

**Open gates** include K1/K2 lifecycle, RQ3–4, FQ, managed P0.5 and GQ. [G1](docs/g1-probe.md) stopped on unpublished limits. N and G2 remain offline. The earlier seven Q1 latency failures, concurrent dashboard timeout, Q2–Q6, architecture stages and optional policies remain open. No promotion or deployment.
