# yabai development checkpoint · 2026-12-13

**Development only.** On `feature/r1-registration-recovery-20261211`, [Tart qualification](docs/tart-qualification-2026-12-13.md) covers ad hoc signed macOS 27.2 guest builds. The [signed host build](docs/integration-2026-12-13.md#decision-coverage-at-a1e2efbe) is historical. The running host service remains untouched.

**Current focus** is isolating live resize displacement loss and unexpected height changes in Tart. At [70e4d156](docs/tart-qualification-2026-12-13.md#drag-feedback--70e4d156cb318847db8e79197c808d8032120f0e) both transient AX stall trials recovered their exact IDs, button release allowed delayed tiling, and a live drag preserved independent insertion command behavior. The empty-guest Q1 comparison passed. Earlier latency violations stand.

**Earlier controls** cover live stack cancellation, RQ1/2 and FQ1–5, 9 and 12 at fc684fba, FQ6 at 24c373a and in-flight retirement in a separate test build. Controlled Zen recovered both times, with only the larger layout fitting. Default tear-off failed. Obsidian followed ordinary admission.

**Open gates** include K1/K2 lifecycle, RQ3–4, FQ, managed P0.5 and GQ. [G1](docs/g1-probe.md) stopped on unpublished limits. N and G2 remain offline. The earlier seven Q1 latency failures, concurrent dashboard timeout, Q2–Q6, architecture stages and optional policies remain open. No promotion or deployment.
