# C2 implementation and Q1 qualification — 2026-12-01

**Disposition:** candidate on `feature/c1-core-safety-20261201`. Native C1 source/build gate passed at `ead3304cc6cb52a169d9b2897ea141fb18aa9ad9`. C2 portable tests pass; native build and live Q1 not yet run. No deployment, installed service changes, SA loading, Dock restart, or SIP changes performed. Main remains the C0/O0 reference.

## Changes and provenance

Approved decision ledger: [upstream integration decisions](upstream-integration-decisions-2026-12-01.md), [exact source provenance](c0-o0/provenance/). Adaptations are local, not wholesale upstream cherry-picks.

| Decision | Candidate commits | Implemented scope |
| --- | --- | --- |
| I01 | `fbd93ec5`, `ee61e208` | Four worker slots, bounded pending admission, absolute read/operation/client deadlines, legacy frame validation and complete framed response, owner memory sink |
| I02/I07 | `54f01a19`, `ee61e208`, `2844cce8` | SA 2.1.32 envelope, fixed/variable length validation, bounded partial I/O, handshake, per-operation attributes, ACK, explicit shadow failure, loader and fade lifetime fixes |
| I03/S02 | `9c25c8d6`, `2844cce8` | Exact build candidate, bounded unique nibble-wildcard scanning in executable section, ARM64 instruction/address checks, readable image slots, disable unqualified animation code patch |
| I04 | `fbd93ec5`, `54f01a19` | Same-UID peer checks, OS-derived account names, root-only status exception for SA handshake, path type/ownership/mode, safe stale-listener and lock checks |
| R05/B08 | `ee61e208`, `2844cce8` | Missing parent directory creation, preserve existing install/readiness identity safeguards; payload/header and daemon build prerequisites |
| B10/Q1 | `766c5454` | Portable transport/parser/fuzz/scan/OS-build test, native parent-creation fixture, read-only live IPC witness |

### Transport contract

- Legacy request: native-endian signed 32-bit body length and NUL-delimited arguments with terminal double NUL, 3 bytes to 1 MiB. Legacy raw clients continue to receive raw replies. New CLI prefixes a reserved `__yabai_ipc2` token and receives an explicit 8-byte magic/length header and bounded reply, including zero-byte success. Old daemons reject the reserved domain; no automatic retry. Use the matching binary for a candidate daemon. Legacy EOF without response remains inherently ambiguous for old clients.
- Four connection workers, listen backlog 16, one-second absolute header/body deadline, ten-second operation/reply deadline, twelve-second total CLI deadline, maximum 8 MiB per response. A worker holds its request slot until owner completion, including after client timeout. Expired queued requests do not execute. A timeout after dispatch is unconfirmed, not cancellation. Owner performs existing command execution and formats results in a bounded in-memory stream, never waits on client socket read/write. Snapshot-based serialization remains O2/O5 work. OS calls, filesystem operations and synchronous SA calls can still stall owner.
- Socket path remains legacy /tmp naming to preserve service/readiness and old-client compatibility. UID, restrictive mode, non-symlink lock and stale socket checks are not cryptographic code identity. The SA executes inside the user's Dock, not a root daemon; same-user processes are within current trust boundary. A separate private directory and SA audit/code-identity policy need independent implementation/qualification.
- SA mutation envelope uses version 2.1.32; old payload ignores new opcode and new payload refuses bare old mutation. Client requires a matching version and operation capability before sending. An old daemon can falsely treat the new payload's refusal as success; do not mix them. ACK accepted means handler accepted/dispatched, not readback convergence. Refused before dispatch is distinct from unconfirmed after attempted send; no compatibility backend retry after ambiguous SA Space transfer. Native membership settlement remains C3.
- SA one-second absolute operation transport (including handshake), two-second standalone handshake, five-second loader process deadline. A Dock call already started may still execute after timeout; no false cancellation or success. Loader early failures release local Mach rights and never-started allocations; started remote allocations remain until a proven remote completion protocol. Explicit install remains opt-in and is not atomic across existing/new SA versions.
- Exact admitted **candidate** is arm64, OS build 26A434 (the recorded C0/O0 Mac build); this is not evidence of SA behavioral support. Historical and later 27.2/27.3 signatures are not enabled. The existing animation instruction modification is deliberately disabled because it was not independently qualified; full `--check-sa` cannot pass while that capability is disabled. The remaining operations are separately gated by discovered attributes. No SA injection is requested for Q1.

## Executed validation

Linux portable test compiled with Clang C11 `-Wall -Wextra -Werror -O2 -pthread`, then with ASan/UBSan. Both passed. The exact repository header blobs and fixture were transcribed into scratch files and checked with git hash-object before accepting evidence:

| Path | Git blob |
| --- | --- |
| src/misc/socket_io.h | `fde6bc50590d153361eb275811b79c3894431755` |
| src/osax/common.h | `fcd4782b93cb669f0a5cfdf9e241d5c00a6baafd` |
| src/osax/protocol.h | `3eb5ca7e8398749cc441889bf3c415b3e59db51f` |
| src/osax/pattern_scan.h | `58fa33a739c19bedcfb9932a6c6265f2a636606e` |
| src/osax/platform.h | `a91d0f53866239af1d64779dae56bfd02cf9282d` |
| tests/portable/c2_transport.c | `cb9ded44c9e32df6c1aa6db3029557bd90a4540e` |

Coverage: fragmented reads, trickle deadline, complete and empty framed responses, truncated and excessive reply, disconnect without SIGPIPE, blocked writer deadline, fixed/list SA length and finite-value negative controls, handshake truncation, 100,000 deterministic malformed buffers to each parser, unique/multiple/nibble-wildcard pattern results, exact build/architecture check. No macOS SDK or Dock access; portable evidence does not qualify Darwin socket behavior or actual private symbols. Native test suite now has 51 fixtures; none of the new C2 native fixture, generated payload build or live script was run here.

## Q1 local gates

Use existing isolated worktree; leave ordinary daemon stopped and Scroot closed for runtime. No service install or SA load.

```sh
cd ~/code/yabai-c1-qual
git fetch origin &&
git switch --detach origin/feature/c1-core-safety-20261201 &&
just test-local &&
just c0-native-cases /tmp/yabai-c2-native-cases.json &&
make clean &&
just build &&
just qualify-preflight
```

A full clean ensures both arm64e embedded payload/loader are actually regenerated. Expected 51 native fixtures, 153 isolated runs. If build/preflight succeeds, use foreground test daemon:

```sh
just run
```

In a separate terminal in the same worktree:

```sh
just smoke &&
just c2-ipc-qual /tmp/yabai-c2-ipc.json
```

The read-only probe includes current candidate CLI, raw legacy and framed requests, malformed/negative/oversize/truncated frames, slow-peer concurrency and post-failure recovery, plus read-only SA status. No window mutation. Stop foreground daemon with Ctrl-C after checks. Supply transcript, native-case JSON and IPC JSON. If a comparable C0 reference exists, separately run `just c0-compare /tmp/yabai-c0-baseline.json /tmp/yabai-c2-compare.json off` while the test daemon runs; this is provisional screening because prior baseline was not strictly quiet. Do not run `--load-sa`, `--install-service`, or full SA smoke as part of this gate.

## Outstanding acceptance

- Q1 macOS compile/sign/preflight/live transport, legacy compatibility and exact provenance; no-SA/unsupported path, not SA behavioral acceptance.
- Full off-owner serialization, SA peer executable identity/private runtime directory, actual native backend settlement, remote allocations and running-operation cancellation, stale install and signing adversarial fixtures, SA handler main-queue ownership, safe animation patch qualification, 27.2+ exact build compatibility. Preserve the C1 recovery and race-proof obligations rather than declaring them passed.
- No performance/production acceptance until matched runtime measurements and later diagnostic/behavior gates. No merge to main yet.


## Q1 observed 2026-12-01 — functional pass, comparative performance fail

Exact candidate 68b5d9012279de87e75e95f74e46da52c7bdd2da, signed binary SHA-256 bbe8d7dac741fa1a1311b243cd4dc49e51dc919d0d9b2f230f6110618851081d; native fixture SHA-256 a1becd2ce6ca79303da768f4a29cbddabd68b90b0bf58f85b194e96090ab22c2. 106 Python tests, 51 native fixtures twice, 153 isolated runs, portable queue and C2 transport/sanitizer checks, fresh arm64e payload and loader, optimized signed arm64 and preflight passed. Live IPC 12/12 passed, including slow peer isolation (1.1605 s test), 12 concurrent queries (28.17 ms group), legacy raw compatibility, malformed requests and recovery. Existing SA 2.1.31 detected as outdated; no SA mutation tested. All 360 baseline workload queries succeeded; counts stable 3 displays/5 Spaces/7 windows. CPU/RSS within budgets. Comparison failed:

| Repeat (1-based) | Metric | Observed ms | Ceiling ms |
|---|---|---:|---:|
| 2 | spaces.p95 | 66.821 | 39.828 |
| 2 | windows.p99 | 174.646 | 45.973 |
| 3 | displays.p50 | 24.142 | 21.612 |
| 3 | spaces.p95 | 45.834 | 39.828 |
| 3 | windows.p50 | 29.181 | 26.108 |
| 3 | windows.p95 | 46.553 | 42.910 |
| 3 | windows.p99 | 224.491 | 45.973 |

Do not reinterpret the failed gate as a pass. Original comparison measured process launch through completion, not owner latency. With n=40 each repeat/domain, p99 is max; an isolated fixture took 216.65 ms wall for 0.1485 ms internal, indicating substantial non-handler variability. Causation not established. Use separate attribution benchmark on exact C0/C1/C2 and timed C2; keep existing thresholds unchanged.
