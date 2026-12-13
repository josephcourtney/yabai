# yabai development checkpoint · 2026-12-13

**Development only.** On `feature/r1-registration-recovery-20261211`, [Tart qualification](docs/tart-qualification-2026-12-13.md) covers ad hoc signed macOS 27.2 guest builds. The [signed host build](docs/integration-2026-12-13.md#decision-coverage-at-a1e2efbe) is historical. The running host service remains untouched.

**Current focus** is the [controlled guest session](docs/operator-session-2026-12-13.md) at 7d4878c with matched click and drag delivery and a failed visible G1 control. Both RQ profiles recovered the suppressed ID without replaying one-shot rules or creation signals on 7d4878c. Startup and genuine creation had distinct causes. The live broker handled a stalled reader, a child timeout and recovery. At 24c373a FQ1–6, 9 and 12 passed. At 1bb3ce1 both managed Zen tests recovered the suppressed window with split-view drops disabled. Only the larger layout fit. Default-profile tear-off failed. K1 tap masks matched CG on 9152123. Two Obsidian launches followed ordinary admission paths.

**Open gates** include K1/K2 lifecycle, RQ3–4, FQ, managed P0.5 and GQ. [G1](docs/g1-probe.md) stopped on unpublished limits. N and G2 remain offline. The earlier seven Q1 latency failures, concurrent dashboard timeout, Q2–Q6, architecture stages and optional policies remain open. No promotion or deployment.
