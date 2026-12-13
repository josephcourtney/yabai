# yabai development checkpoint · 2026-12-13

**Development only.** On `feature/r1-registration-recovery-20261211`, [Tart qualification](docs/tart-qualification-2026-12-13.md) covers ad hoc signed macOS 27.2 guest builds. The [signed host build](docs/integration-2026-12-13.md#decision-coverage-at-a1e2efbe) is historical. The running host service remains untouched.

**Current focus** is native lifecycle and notification coverage. [1ac836e4](docs/tart-qualification-2026-12-13.md#split-resize--1ac836e4057ee9c1a2536818a6e171b22558f277) fixed the observed resize displacement and height errors. Live, classic and preview passed the recovered pair trial. Q1 failed windows p99 at 46.855 ms against 35.502 ms. A paired client comparison left the cause unresolved. At 70e4d156 both AX stall trials recovered, button release allowed delayed tiling and a managed drag preserved independent insertion commands.

**Earlier controls** cover live stack cancellation, RQ1/2 and FQ1–5, 9 and 12 at fc684fba, FQ6 at 24c373a and in-flight retirement in a separate test build. Controlled Zen recovered both times, with only the larger layout fitting. Default tear-off failed. Obsidian followed ordinary admission.

**Open gates** include K1/K2 lifecycle, RQ3–4, FQ, managed P0.5 and GQ. [G1](docs/g1-probe.md) stopped on unpublished limits. The [4f47977f reader](docs/n1-observation.md) recognized an AppKit pair after both selections. Native grouping and G2 remain disconnected. The earlier seven Q1 latency failures, concurrent dashboard timeout, Q2–Q6, architecture stages and optional policies remain open. No promotion or deployment.
