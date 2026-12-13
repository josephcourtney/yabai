# yabai development checkpoint · 2026-12-13

**Development only.** Work continues on `feature/r1-registration-recovery-20261211`. The latest signed development build is [55cc213](docs/integration-2026-12-13.md). Local tests passed. Read-only preflight stopped at a conflicting daemon from the separate R1 qualification checkout. Leave the daemon and desktop untouched until the operator schedules a controlled session.

**Current focus** is offline constraint feasibility, native-tab identity and C3 focus ordering. The broker and attach-only console passed synthetic integration. Rebuild and verify the combined revision before any live testing. Follow the [plan](PLAN.md) and [decision ledger](docs/upstream-integration-decisions-2026-12-13.md). Keep the original performance failures and budgets.

**Open gates** include real K1/K2 behavior, RQ1–4, FQ, managed P0.5 and GQ1–3. Q1 comparative performance failed on the earlier build. Q2–Q6, subsequent architecture stages and optional policies remain open. No promotion, deployment or service changes.
