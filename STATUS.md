# yabai development checkpoint · 2026-12-13

**Development only.** Work continues on `feature/r1-registration-recovery-20261211`. The latest signed development build is [54455c6f](docs/integration-2026-12-13.md). Local tests passed. The nonprompting Accessibility check passed. [Preflight](docs/operator-session-2026-12-13.md) stopped at a conflicting daemon from the separate R1 qualification checkout. Leave the daemon and desktop untouched until the operator schedules a controlled session.

**Current focus** is [controlled qualification](docs/operator-session-2026-12-13.md). The signed candidate includes [Space rule guards](docs/c3-transfer-audit.md#rule-dependencies-after-50dedde7), [bounded border sends](docs/c1-border-notifications.md), [floating recovery and query checks](docs/c1-query-observation.md) and [optional manual image review](docs/gq4-images.md). [Native-tab switching](docs/n2-lifecycle.md) and [constraint planning](docs/g2-geometry.md) remain offline. The [G1 supervisor](docs/g1-probe.md) has verified symbols only. Repeat the clean gates in an isolated login or test Mac before any UI actions.

**Open gates** include real K1/K2 behavior, RQ1–4, FQ, managed P0.5 and GQ1–3. Q1 comparative performance failed on the earlier build. Q2–Q6, subsequent architecture stages and optional policies remain open. No promotion, deployment or service changes.
