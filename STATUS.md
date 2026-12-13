# yabai development checkpoint · 2026-12-13

**Development only.** The [signed a1e2efbe build](docs/integration-2026-12-13.md#decision-coverage-at-a1e2efbe) passed local checks on `feature/r1-registration-recovery-20261211`. The separate host daemon remains untouched. The earlier concurrent dashboard timeout remains unexplained.

**Current focus** is [controlled testing](docs/operator-session-2026-12-13.md) in a disposable macOS 27 Tart VM. The [9cb25b22 guest suite](docs/tart-qualification-2026-12-13.md) passed Gate B and diagnostic screening. The 5a062f8 broker and CLI smoke passed. RQ1 and RQ2 passed on e41a979 with the opt-in inset. Check floating recovery and the Zen role read. The candidate includes [preview release checks](docs/r0-resize.md), [optional visibility evidence](docs/o02-visibility.md), [incident continuity](docs/o7-history.md) and [delayed admission guards](docs/k2-disabled.md). [Native tabs](docs/n2-lifecycle.md) and [G2 geometry](docs/g2-geometry.md) remain offline. [G1](docs/g1-probe.md) stopped on unpublished limits in its first guest fixture.

**Open gates** include real K1/K2 behavior, RQ3–4, FQ, managed P0.5 and GQ1–3. Q1 comparative performance failed on the earlier build. Q2–Q6, subsequent architecture stages and optional policies remain open. No promotion, deployment or service changes.
