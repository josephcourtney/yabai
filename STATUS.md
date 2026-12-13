# yabai development checkpoint · 2026-12-13

**Development only.** Work continues on `feature/r1-registration-recovery-20261211`. The latest signed K1/K2 candidate is [39f0f2a0](docs/k1-k2-qualification.md). Local tests passed. Read-only preflight stopped at a conflicting daemon from the separate R1 qualification checkout. Leave the daemon and desktop untouched until the operator schedules a controlled session.

**Current focus** is integrating the external diagnostic broker and console after [C1/C2, RQ, O2–O5, C3 and G1 changes](docs/integration-2026-12-13.md). Rebuild and verify the combined revision before any live testing. Follow the [plan](PLAN.md) and [decision ledger](docs/upstream-integration-decisions-2026-12-13.md). Keep the original performance failures and budgets.

**Open gates** include real K1/K2 behavior, RQ1–4, FQ, managed P0.5 and GQ1–3. Q1 comparative performance failed on the earlier build. Q2–Q6, subsequent architecture stages and optional policies remain open. No promotion, deployment or service changes.
