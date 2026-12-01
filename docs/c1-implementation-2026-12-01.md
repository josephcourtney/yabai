# C1 implementation candidate — 2026-12-01

Reference: `b76188e9ee97843146244275ff08d9dc2c04aa69` (C0/O0 functional reference accepted).
Branch: `feature/c1-core-safety-20261201`. Main remains unchanged. This is a candidate, not native qualification or a release. Upstream provenance and exact source decisions are in [the decision ledger](upstream-integration-decisions-2026-12-01.md) and [C0/O0 provenance](c0-o0/provenance/).

| Batch | Ledger | Implementation commit | Scope |
| --- | --- | --- | --- |
| Queue | Q01–Q03 | `d317b6a41f8f90ab6e620165ff59bc6c35a99889` | Fixed bounded MPSC FIFO, ticket publication/reclamation, reserved capacity, private semaphore, coalescing, initialization barrier, SLS lengths |
| Layout/lifetime | Q06, B01–B03 | `5fb1262ab037711ade7436b40ed79c40c1823fbd` | Stack preflight, overflow fallback, traversal sizing, feedback identity/rekey, tap cleanup, AX/scratchpad releases |
| Parser | B04–B05 | `ce18fa6179a56e9c1fc589109a2f77ff5b4be5db` | Numeric/grid admission, regex cost adaptation from LCS 956dc81d0, stable rule removal, repeated rule/signal allocations |
| Persistence | B04–B05 | `8cefeb45dfd5e65af18e7dd0657c494d2b6a8af2` | JSON type/range/depth checks, reject over-capacity restore, escaped labels |
| Runtime | Q06, B06–B08 | `3391f292bcd633f64c7487f9c2bbbf9b6712cc7d` | Fullscreen polling deadlines, explicit unconfirmed result, per-app menu counts, Mach rights/batch size, OSAX prerequisites |
| Contexts | Q02, B03 | `c34d915dc76f882c3462cdca6b3a5836d4a739d3` | AX window generation tokens, process event references and PSN-based KVO lookup |
| Tests/registry | Q04, B09–B10 | `07becdecec7a0d7bba8384ef789a68a77c423a65` | Startup SLS registration guard, 6 new native pure fixtures, portable queue recipe, iterative leaf traversal |

## Explicit design decisions

- 16,384 slots with 1,024 reserved for non-expendable events. Reject hover motion and incoming IPC at the reserve threshold; account for rejected motion/IPC and coalesced motion. Producers do not wait for the consumer. A reservation hole blocks ordered consumption until publication. Counters are internal, not yet diagnostic IPC. Critical capacity exhaustion exits the daemon with status 75 rather than silently losing an event or overwriting live ownership. This is an emergency fail-stop, not recovery. Counter persistence, graceful overload cancellation/recovery and native wake/overload proof remain open. Queue is not a recorder.
- Stack capacity 32; explicit full-target rejection precedes untile/float changes. A full stack-layout Space leaves an excess window untracked by the managed table; BSP insertion into a full requested stack uses ordinary split behavior. Native stack behavior and feedback ownership must be checked before promotion.
- Compile-cost policy and 16 KiB regex string cap; persistence validates before mutation, keeps strict app/title matching and rejects ambiguous or excessive inputs. Numeric and duration parsing reject nonfinite inputs; existing regex compatibility, all resource/error paths and parser fuzz still require testing.
- Fullscreen polling phase deadline 3 s per phase, not a hard deadline on individual AX/private OS calls. Failure means request rejected or unconfirmed and may already have applied. Exit settlement can be deferred; async settlement belongs to D3, IPC deadlines C2. Verify fullscreen failure/retry behavior natively.
- AX min/demin/destroy uses generation-tagged refcon; other legacy ID-only notifications and SLS destroyed identities still require lifecycle reconciliation checks. PSN lookup on the main queue avoids borrowing a process pointer from KVO refcon; posted process events retain context. No claim of complete race proof.
- Native tests execute only isolated pure fixtures; no service install, Dock restart, scripting-addition load, SIP changes, or ordinary desktop mutation.

## Executed portable evidence

The queue header and C stress fixture were transcribed into Linux scratch files and verified byte-for-byte by Git blob hashes: header `2bb6b05be4777f428542404ae95fae55adde29f7`, test `c7109312637742c39edf2447bc74039ab6ea28ee`. Clang C11 `-Wall -Wextra -Werror -O2 -pthread`: ten consecutive successful runs. Each run checks invalid capacity, reserve threshold, full queue, publication hole and order, repeated wrap, 80,000 events from four concurrent producers, per-producer FIFO and final accounting. Additional ASan/UBSan run passed. These tests cover the portable ring, not the macOS dispatcher, IPC, AX, SLS or Objective-C paths. No native SDK or compiler available in this environment.

## Next gate (Mac, clean isolated worktree)

```sh
git fetch origin
git worktree add --detach ../yabai-c1-qual origin/feature/c1-core-safety-20261201
cd ../yabai-c1-qual
just test-local
just c0-native-cases /tmp/yabai-c1-native-cases.json
just build
just qualify-preflight
```

The native fixture count should be 50 if all seven new fixtures compile. Return the transcript and isolated-case JSON. Do not start the candidate as the ordinary daemon or install the scripting addition. The signed-build preflight may require explicitly stopping the ordinary daemon and closing Scroot; do not automate that. Q1 remains the combined signed native runtime gate after C2. No native source gate is claimed passed.

## Open work / acceptance limits

- Complete critical-overload recovery/termination accounting, event disposal, shutdown/reentrant wake tests with real dispatcher or deterministic fake, and establish behavior under native saturation. Do not advance diagnostic traffic on an unqualified queue.
- Add deterministic fake-clock and fake-OS fullscreen timeout/transition tests, stale/reused-ID and process-observer lifetime tests, feedback removal/rekey tests, native menu termination/order tests, parser/persistence fuzz and negative cases, generated-payload rebuild witness. Review source for remaining callback races, numeric/geometry overflow and cleanup paths. The existing Linux stress/ASan/UBSan result cannot prove these.
- Run native offline test/build gate first. Then C2 and combined Q1 on the same immutable candidate, with safe test daemon and read-only smoke. Re-run C0/O0 matched performance reference later as planned.
- No production behavior or performance acceptance, no claim that all C1 requirements are closed; maintain the qualified reference on main.

## Native source-gate attempt 1 — 2026-12-01

At `e42213aa03157f2cd43686fb21aaf0684bb0d673`, the operator reported 106 Python tests passed (four temporary-directory cleanup warnings). Native test and release compilation failed: the stable feedback key was mistakenly declared on `struct window_proxy` rather than `struct feedback_window`. The follow-up moves the member to the intended struct, restores the animation proxy declaration and adds a pure feedback-table swap/rekey/forget regression fixture. No native pass is claimed. Preflight failed because the executable was missing; no Scroot or yabai process was found. Its 720 invalid-window messages over 30 seconds are background context, not evidence of a regression caused by the unbuilt candidate.

## Native source-gate attempt 2 — accepted 2026-12-01

Clean detached `ead3304cc6cb52a169d9b2897ea141fb18aa9ad9`: transcript reports 106 Python tests, 50 native fixtures twice, 150 shuffled isolated runs, ten ordinary portable stress runs and one ASan/UBSan run (880,000 concurrent queue events total), optimized arm64 build, Apple Development signature and preflight passed. Build stamp SHA-256 prefix `874014ccddff05c0`. No Scroot or running daemon; 711 background WindowServer invalid-window messages. Full raw JSON and full binary digest not supplied in this turn. This accepts the native source/build gate only; live Q1 and remaining C1 recovery/failure-path coverage remain open. Continue C2 on this branch, not main.
