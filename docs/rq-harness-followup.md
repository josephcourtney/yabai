# Registration and floating qualification harness audit

The registration-only route shares `scripts/qualify_float_recovery.py` with FQ. Review used the development branch after `39f0f2a0`, including the new admission cause exposed by diagnostics. No fixture process or desktop daemon ran for this audit. The earlier failed trials in [the registration report](registration-recovery-2026-12-11.md) remain failed.

## Corrections

- A matching path number and three event names could previously pass even if history omitted the actual suppression event. RQ now requires ordinary admission for the anchor and missed admission on the exact recovered ID, path 3, consistent lease and suppression count, contiguous retained sequence, post-suppression AX lookup and one registration. Multiple suppressed callbacks for one ID are permitted only if the lease count agrees. A scan can see the missing ID before the AX notification arrives.
- Each converged registration observation now checks independent PID, both exact nonce titles, standard AX roles, move and resize capabilities, unique internal identities, and the existing geometry, Space and BSP checks. Each acknowledged creation records its ID, title, PID, command and monotonic acknowledgement time.
- RQ2 disables recording before creating either fixture window. The operational registration ledger must still advance. The diagnostic recorder sequence must remain fixed during RQ2 and FQ12 and advance during RQ1. This measures the stimulus interval only. The daemon still starts with standard recording for preflight.
- Recheck the selected display against the exact Space after preparation. Fail cleanup if the daemon has exited. Require an empty verified Space even when the original layout did not need a change. An armed run must also observe retirement of the same application generation after fixture exit. A missing asynchronous retirement witness fails the run, including when an inline fallback may have occurred.
- A refused capture or one failed diagnostic read previously prevented later failure evidence from being saved. Independently collect each session-checked read before optional capture. Limit failure window capture to acknowledged, independently matched fixture windows. Omit foreign owner names from cleanup evidence. Preserve the existing private archive, no-overwrite and explicit screenshot policy.

## Evidence and remaining gates

The focused Python run passed 63 checks across `test_qualify_registration.py`, `test_qualify_float_recovery.py` and `test_qualification_guidance.py`. Controls include ordinary-path rejection, mismatched generation, wrong title/PID, sequence gaps, contradictory recorder behavior, refused capture with a failed read and foreign session, guarded cleanup, observer retirement ordering and display moves. A synthetic failure archive was opened and checked for private permissions and retained ledger content.

Use the [existing operator procedure](registration-recovery-2026-12-11.md#native-rq1rq2-harness) on a clean signed build. Run RQ1 before RQ2 in separate private output directories. Keep FQ, live application recovery, adverse timing and matched performance qualification separate. No native pass or promotion follows from these synthetic tests.
