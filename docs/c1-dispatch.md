# C1 native owner dispatch

The [earlier FIFO tests](c1-queue-followup.md) exercise independent producer reservations, publication holes, ticket wrap and a modeled owner. This fixture adds the actual private semaphore and owner dispatch path for Q01–Q03. It does not start yabai or connect to a running service.

## What runs

On macOS run `python -m pytest -q tests/test_c1_dispatch.py`. The test extracts the tail of `src/event_loop.c` from `event_loop_can_coalesce` through activation verbatim. The fixture uses production queue storage, admission, release paths, startup barrier, owner pthread, semaphore signals, wake bit, prefetch, coalescing, stale-motion rejection, handler switch, process reference accounting, IPC rejection and autorelease pools. Local handlers replace model and OS work. Recording and profiling are off. No AX focus, move or resize event is submitted.

The harness pauses at the next private wait between complete drains. Every released drain must still receive a genuine dispatch semaphore wake. One producer deliberately separates the existing reserve and publish functions to hold a hole. Two deterministic posts bracket the wake clear. The harness stops the thread at a test-only checkpoint outside the autorelease pool and joins before releasing its semaphores. This is a fixture teardown mechanism.

## Results

All six ASan/UBSan cases passed with Homebrew clang 23.1.7 on arm64. Each case uses a fresh helper with a 15-second external timeout.

| Case | Evidence |
| --- | --- |
| reserve | Before activation, fill 15,360 normal slots. Verify all five refusals leave ticket count unchanged. Verify motion CF release, refresh reference and envelope disposal, retry and tick pending resets and counters, IPC failure, semaphore completion and final allocation count. Fill 1,024 reserved slots with completions. Reenter from the first handler using both reclaimed slots. Dispatch 16,386 ordered events, including a retained process, and drain the extra wake. |
| hole | A delayed head producer waits after reservation. A later completion wakes the owner but cannot bypass the hole. Publishing the head wakes the owner again and both items dispatch once in order. |
| motion | Keep the latest adjacent move and drag, preserve down and up barriers, discard an old-generation up, and check all eight owned CF references return to their original retain count. |
| wake | Post before and after clearing the wake bit. Verify the extra scheduled drain is empty. A final handler posts with no prefetched successor. The owner consumes the new event in the same drain. No semaphore credit remains at teardown. |
| overflow | With activation withheld, an extra critical event after full admission causes the isolated helper to exit 75. |
| owner-overflow | During a full drain, the handler reuses both reclaimed slots and posts a third critical event. Its isolated helper also exits 75. Both overload tests require a full-queue witness before the failing post. |

The four returning cases each passed three additional runs compiled with `-O1 -g -fsanitize=thread` in place of ASan/UBSan. A separate temporary negative control suppressed only the delayed head producer's post-publication wake. The ordinary wake case still passed and the hole case exceeded the two-second external limit. The production source was unchanged.

Git blob hashes for the tested extracts and inputs follow. The extracts are generated in the pytest temporary directory.

| Input | Hash |
| --- | --- |
| dispatch.inc | `7035d9843db217e6d1c5a5ea86bbdf0b2bb29c05` |
| ownership.inc | `db4fb1ec04def3ae42ea690e18cbde3aa09b7037` |
| src/event_loop.h | `d77b462338bda46bea33d121f99b344f2fa3156a` |
| src/misc/event_queue.h | `efd68d838a822516b3e9edcc3b850468965a19a8` |
| tests/native/c1_dispatch.m | `9c87dd99ba9e2cd22f8e3f46564fa478b9fae21e` |

## Remaining production gaps

Critical overflow increments a process-local counter and immediately exits. No durable failure record, orderly cancellation, restart/reconciliation or outstanding client outcome is proven. The real dispatcher has no stop-and-join protocol. An abandoned reservation still prevents progress, and coalescing assumes the tap generation ordering guaranteed by joining the prior producer before replacement. This fixture measures neither actual handler effects nor daemon performance, starvation, or behavior under sustained traffic. Keep the broader C1 and matched latency gates open.

The subsequent [P0.5 wake](p05-settlement.md) adds a disposable rejection and latch reset to the native fixture. The earlier blob identities describe the original dispatch qualification only.

## Continuous owner activity

A single handler posting its own successor can hold the drain open indefinitely with at most one queued successor. At f085db2 a 100,000-handler chain held 100,000 autoreleased witnesses before idle. The owner now rotates its pool after 256 iterations between complete handlers, preserving FIFO, wake state and look-ahead ownership. The updated driver checks the peak is positive and at most 256, all objects have been released at idle, every event ran in order and the extra wake drains empty. Seven cases passed each under ASan/UBSan and TSan (substitute thread for address,undefined in the fixture compile). This bounds handlers per pool, not allocations inside one handler. Handler escaping references and live overhead remain qualification obligations.

## Terminal accounting after 8d2f825d

A process-local counter disappears at exit 75. Before starting producers, the daemon now prepares one optional [shared word](../src/misc/event_overload.h) in the existing UID-private runtime directory while holding its lock. The owner-only eight-byte critical-overflow.v1 stores a format tag, a saturating count of recorded terminal episodes, an owner-handler flag and a build-local numeric event ordinal. No payload, identifiers or titles. The first terminal producer to compare and exchange the original word records that episode. Contenders do not spin, wait on the owner, format logs or initiate filesystem writes through a system call. Exit 75 remains mandatory even without a mapping. This does not change the reserve or dispatch policy.

Diagnostics status and statistics copy the **prior** record at startup. `prior_critical_overflow` is null if unavailable. Zero means no episodes recorded in this file. Deletion or reboot can lose that history. Ordinals can change across builds. This best-effort mark is independent of current-process counters and has no recovery authority. The mapping lasts for the process lifetime and assumes a trusted local runtime directory. No truncation or replacement while active. Page faults, storage errors and power loss can interrupt or lose a mark. No durable journal or exact attribution to a particular prior run is claimed.

The production dispatch fixture passed 15 cases under each of ASan/UBSan and TSan. It filled the queue on producer and owner paths, reopened a private test record across child processes, distinguished ordinary reserve refusal, raced 64 markers, saturated the count and preserved unsafe or unrecognized paths. K1 and wake checks passed alongside them. Both IPC lifetime variants parsed absent, zero and nonzero immutable records despite changing the live source before serialization. C2 portable tests also passed twice. No production runtime directory, service or daemon was used. Graceful shutdown, cancellation of pending clients, live restart behavior and comparative performance remain open.
