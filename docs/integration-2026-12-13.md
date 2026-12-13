# R1 integration and qualification evidence

Continues the [K1/K2 candidate](k1-k2-qualification.md) on the local registration branch. These are development commits. Component tests below do not qualify the combined tree.

| Area | Revision and evidence | Remaining gate |
| --- | --- | --- |
| C1 | [4d9fe41f](c1-queue-followup.md) queue rollover and delayed reservation stress | Q1/Q2 matched loads and cancellation |
| C2 | [c4d9d0c4](c2-transport-followup.md) connect and incomplete replies, [7618548e](c2-owner-lifetime.md) finite worker lifetime and immutable snapshots | Real sockets under load, SA lifecycle, remaining owner formatting |
| RQ | [aaef5410](rq-harness-followup.md) suppression and retirement evidence | Controlled RQ1–4 and combined FQ/P0.5 |
| O3/O4 | [c4d06b54](o3-observer.md) AX sampling and [eeca81ec](o4-comparison.md) watchdog and independent geometry comparison | Permissions, coverage, overhead and real session loss |
| O2/O5 | be766eee cursor paging and immutable history export | Q5 sustained volume, responsiveness and consistency |
| C3 U17/M01 | [9c18745a and 4ebadef2](c3-mission-control.md) named temporary Spaces, shared exit and bounded loss detection | Q3 live notification ordering, focus, transfers and topology |
| G1 U07 | [42093e01](g1-probe.md) symbol availability and synthetic ABI controls | Controlled private ABI validation and independent app witnesses |

## History protocol

A snapshot carries its recorder sequence at capture. Request `diagnostics --history AFTER` with a decimal unsigned 64-bit cursor and match the session separately. Consume at most 256 events strictly after the cursor. Advance only through received contiguous rows. The sequence in the envelope can be newer than the last returned row. A cursor outside retained history or ahead of the writer yields an explicit gap with no rows. Resnapshot on a gap or session change. The original no-argument request remains available. Recording off can leave the sequence unchanged across mutations. It cannot certify unchanged layout.

Workers serialize history and management history from owned copies. The portable recorder tests and native socket-pair tests passed with address and undefined behavior sanitizers. The separate native thread sanitizer run passed. Ordinary queries, incident, registration history and check output still need owner-cost review. No earlier performance failure has been cleared.

Keep the separate daemon running until the operator schedules an isolated session. Repeat the clean build, identity and preflight checks before launch. No promotion to main.

## Combined candidate 55cc213cd2e566d7d0f05acf5635be5741322d7a

Includes the [O5 broker](o5-stream.md) at 0194370d, the [N0 subscription storage guard](n0-native-tabs.md) at b978cdde and [O6 attach-only console](o6-console.md) at 55cc213. The compile fixture accepts an eighth subscription and rejects a ninth before an eight-bit mask can overflow. No tab subscription was added. Synthetic console integration exposed a broker shutdown timeout. Repeated disconnect and headless dashboard tests passed after the fix.

On macOS 27.0.1 (26A434), just test-local passed 337 Python cases, skipped the optional Textual pilot, passed 56 native cases and completed the portable tests including sanitizer variants. Five CoreVideo deprecation warnings in native tests remain. The optional dependency run is recorded in the O6 report. Tracked files stayed clean. An untracked N0 review note briefly appeared during the gate and is outside the build inputs.

Local just build generated and verified Apple Development signed arm64 yabai-v7.1.25, SHA-256 `680742c3dceec0e4e295eebf0347e5a0e4a6ab70a6672462879d0d83737f034a`. The signed diagnostic observer verified at `9f573a3aac837c637b023e45f13b919cd4cdba43ced3e946d35855f66a49fde1`. Temporary build and test logs were collected in `/private/tmp/yabai-gate.ciuLAy`.

Read-only just qualify-preflight verified the stamp and refused PID 25784, identified independently as the separate yabai-r1-qual checkout. Zero invalid-window messages in its 30-second sample precede any candidate launch and provide no behavioral evidence. Neither process was started, stopped or replaced. Operator-controlled isolation is still necessary for Q1–6, RQ, FQ, GQ and app qualification. The broker does not prove recorder completeness and the console still lacks the full launch, observer, incident and history workflows.

## Subsequent R1 increments through cd64de04

| Area | Implementation and scoped evidence | Unresolved |
| --- | --- | --- |
| C3 M02/M05/M07 | [e1c79b6d, a431a688 and f26dcd57](c3-focus.md) synthetic key bytes, typed selectors and explicit precedence, [90fd4270](c3-display-focus.md) ranked focus eligibility | Native keyboard, menu-bar, sticky/PiP and empty display |
| C3 S04 | [c7b8e461](c3-gestures.md) gesture serialization and deadline | OS-specific payloads, signed direction and real settlement |
| C3 M06 | [cd64de04](c3-topology.md) checked reconnect and two-phase remap | Conflicting populated views, Finder and recycled IDs |
| C3 S01/S02 | [Transfer audit](c3-transfer-audit.md) | Unchecked cross-display swaps and scratchpad handling, capability and membership |
| N1 U06 | [d202f7fb](n1-policy.md) offline group identity and predecessor deadline | Real discovery, handover and N2 |
| G2 U08–U11 | [9df5d9b1 and 830770b5](g2-geometry.md) pure feasible sets and settled hypotheses | Offline only, G1 and N/R evidence required |
| O7/O8 | [10ecfd03](o7-history.md) checkpoint/delta inspection and [7396e86c](o8-replay.md) passive replay | Periodic capture, dashboard integration, native archives and effect replay |

Prior gate results refer only to their stated revisions. D0–D5 and promotion remain gated.

## Combined candidate 49a5824d000e12af66e7024f7728d6a7b086ce0b

On macOS 27.0.1 (26A434), just test-local passed 389 Python and 56 native cases plus all portable gates, including geometry, learning, group membership and topology. One optional Textual pilot skipped. The signed arm64 yabai-v7.1.25 Apple Development build verified at SHA-256 `de88c7c2fbce972ccc203d21b843dfa929158e0dc4cec6c5a2046d5e38c77f08` and the observer at `b5844153220037594c4c65f2a4011b1ccc09e10f5e726a10fb71cc09f81bfcb2`. Both used clean tracked inputs. Untracked GQ4 development files were outside build and test collection. Temporary logs were collected in `/private/tmp/yabai-gate.UXcSQ1`. Read-only preflight verified the build and refused the existing separate PID 25784. No candidate was launched. Earlier failed performance gates and the need for an isolated operator session stand.

## Combined candidate 54e89df9266d39125c8c5c0955348fc03bd308c1

This supersedes the earlier S01/S02 and dashboard gap inventory for source status only.

- afda0d31 and a3637584 cover [shared dispatch](s01-executor.md), [scratchpads](s01-scratchpad.md), [cross-display permutations](s01-swaps.md) and [restore validation](s01-restore.md). Delayed transfer intent, hidden-Space convergence and live evidence remain open.
- 61ca5033 and 54e89df9 cover [ordered receipts](s02-reorder.md) and [Dock main queue move lifetime](s02-move.md). The simulated permutation test covers 1,144 cases. No injection or compatibility expansion.
- eee0a192 adds [immutable worker responses](c2-owner-lifetime.md). Socketpair controls passed ASan/UBSan and TSan. General query cost and Q1 remain open.
- 197dab12 covers [offline retention](gq4-images.md) and 07f532c1 adds [historical navigation](o6-console.md). The separate Textual-enabled suite passed 154 cases. Live capture, capture overhead and replay completeness remain open.

On macOS 27.0.1 arm64 (26A434), just test-local passed 441 Python cases, 56 native cases and portable checks. Two optional Textual pilots skipped. Clean tracked inputs produced Apple Development yabai-v7.1.25 SHA-256 `e7efc3fb5ad40338c6718dc2d928f4f7189aaee20f1f929ba6baab29a3ee650b`, observer `52e45934d829cb69068ef9c8a8791df95ee03140671ea5b96e8b86a7a218723e`, payload_bin.c `4f818032b05c7d5fa64a643a7deebf75b1d0e4b4fa48bc177633712ad351c920` and loader_bin.c `f25ce666a36049d1915257787bc755e19dc82880fd46d99f87937626df924890`. Temporary logs in /private/tmp/yabai-gate.KdxBoW include five CoreVideo deprecation warnings. Preflight refused existing PID 25784. No launch or promotion.

Post-build 3b17411f fixes three reproduced [R0 failures](r0-resize.md). Seven focused tests passed independently. A new combined build and controlled interactive session remain necessary.

## Combined candidate 6b3130a70ad889b175fd5851895151ddf152fc36

- 77586bb2 implements [controlled startup and packaging](operator-session-2026-12-13.md). 188 qualification cases passed, including the synthetic entry probe. The nonprompting check is independent of driver authorization. Staged Zen state alone cannot prove a successful archive.
- 8b9087bf and 6c2ef4a3 implement [shared Dock dispatch](s02-dispatch.md) and [create/destroy receipts](s02-reorder.md). a9c70e04 adds [one withheld release sample](r0-resize.md) with negative controls. 6b3130a7 adds [delayed retirement validation and view-owned cleanup](c3-topology.md). Real timing, delayed convergence, identity reuse and private-call ownership remain open.
- f1ebb12 checks [raw C0 measurements and complete C2 blocks](c2-attribution-audit.md). The 261 joint offline cases do not change the seven historical Q1 failures.

On macOS 27.0.1 arm64 (26A434), just test-local passed 514 Python cases, 56 native cases and all portable checks. Two optional dashboard cases skipped. Collection excluded the two uncommitted O05 and N1 test paths. The in-progress native-tab adapter header was outside the unity manifest. Five CoreVideo warnings remain. Clean tracked sources produced Apple Development yabai-v7.1.25 SHA-256 `6012bedb59948837d5227754dff3c9c467c2efe4e0e6bcd7bc4ea6eb59eb2114`, observer `7a0208a1ad10875ea6719bca6cb826d9149c126ae417944754dfb4d46eb0729d`, payload_bin.c `016675c9a64f82cc074519cafa17d7afc6ec83b32dde0bcc2a6dee6e43b268bf` and loader_bin.c `f25ce666a36049d1915257787bc755e19dc82880fd46d99f87937626df924890`. Logs at /private/tmp/yabai-gate.suIyWy are temporary.

The signed candidate reported trusted Accessibility without prompting. No Scroot or borders process was detected. Read-only preflight refused existing PID 25784. No daemon started, no service or permission changes, no promotion. [Operator prerequisites](operator-session-2026-12-13.md) still apply. Any further candidate requires fresh gates.

## Development changes after 6b3130a7

- 32badcfc adds the [O05 delivery analysis](o05-coverage.md). Synthetic requests and observed delivery are separate evidence. No verified ceiling or subscription batching. 1c6df959 adds [N1 observation](n1-observation.md). No live tab policy or independently verified member binding.
- 4ae7e76a covers [menu pairing](c1-menu.md), 5ba59b22 [fullscreen deadlines](c1-fullscreen.md), ff88f98d and af0d241a [observer identities and stale 804](c1-ax-identity.md). 56c06d82 adds [dispatcher saturation](c1-dispatch.md). C1 still needs durable overload handling, live lifecycle and performance evidence.
- 7e6ab92a and 63a17750 move [status and statistics](c2-owner-lifetime.md) and [exact ID queries](c2-id-queries.md) to request-owned worker replies. Preserve original thresholds and include worker serialization in interpreting the trailer. 25e86674 and fd3fc9dd cover [service inspection and publication](c2-service.md). No service actions were taken.
- 611c9b7a checks [integer spacing](r0-resize.md), 94563547 covers [compound numbers and escaped JSON](c1-json.md). f61adb65 distinguishes [unavailable membership](c1-membership.md) from confirmed empty and refuses unresolved display selectors.
- 7bb85f7d carries [R1 page evidence](r1-page-evidence.md), f01fa786 with 71f8b864 covers [delayed startup](k2-disabled.md). Test the pair together because the fixture locates the extracted helper. ecae4ff1 checks [F1 exclusion evidence](f1-evidence.md). 0be3d48a adds bounded [P0.5 observation wakeups](p05-settlement.md). Live timing and application-specific AX omissions remain open.
- 879e0bad exercises [production transfer dispatch](c3-move-tests.md) through owner settlement. Destination withdrawal after acknowledgement previously permitted a stale placement. All 23 synthetic cases passed after the correction. Late convergence and active topology changes still require controlled observation.

## Combined candidate f085db2b685b73fcc00efefc113eaffc941998d7

Clean checkout on macOS 27.0.1 arm64 (26A434). The full local gate passed 637 Python cases, 56 native tests and all portable checks. Two optional dashboard cases skipped. With requirements-dashboard.txt installed the separate diagnostic suite passed 201 cases including the pilots. IPC lifetime passed ASan/UBSan and TSan. Apple Development yabai-v7.1.25 SHA-256 `5c2fd12d0643b967341011061e8cf5033ffcac0c556de810cbdea645461e6382`, observer `e353fe11f5c9d7a22b873ce3e2053b0ed332d08f9c82a63b78d01faadc74c3e6`, payload_bin.c `016675c9a64f82cc074519cafa17d7afc6ec83b32dde0bcc2a6dee6e43b268bf`, loader_bin.c `f25ce666a36049d1915257787bc755e19dc82880fd46d99f87937626df924890`. Temporary logs in /private/tmp/yabai-gate.3nE2Ne.

Preflight verified the stamp and nonprompting Accessibility trust, found no Scroot or borders and refused existing PID 25784. The WindowServer log query timed out. Its error count is unknown. No daemon launch or live qualification. Original performance failures remain. The [operator prerequisites](operator-session-2026-12-13.md) still apply.

A subsequent sustained owner test reproduced [unbounded temporary retention](c1-dispatch.md) at this build's source. The correction requires new combined gates.

## Combined candidate 82defdc7dff311aa22246c2a934ef3690b58b678

- 43993ca6 bounds [owner pool lifetime](c1-dispatch.md). 58fe07df adds a [private bind and legacy socket link](c2-runtime-endpoint.md). 977edfeb rejects [unavailable or malformed query values](c1-query-observation.md).
- 1fb76b2c adds [N2 lifecycle controls](n2-lifecycle.md) with synthetic bindings. No runtime grouping.
- 692aa093 restricts [management bootstrap](c3-startup-audit.md) to standalone literal invocations. 7f02a197 bounds [ordering probes and stale geometry writes](r0-resize.md). 82defdc7 protects [newer tree owners](c3-topology.md) during ordinary validation.

With clean inputs on macOS 27.0.1 arm64 (26A434), the local gate passed 680 Python cases, 56 native tests and all portable checks. Two optional dashboard cases skipped. The separate Textual-enabled diagnostic suite passed 201 cases including the pilots. IPC lifetime passed ASan/UBSan and TSan. Apple Development yabai-v7.1.25 SHA-256 `8388beea2aad15ee825256d75c878c28a9a598047d0e3ad76aafcb2441a28edc`, observer `9f371ab66e4c745da51a67765b6c740df5ea132b9e3e44702f71f7bee8289c3c`. The two embedded source hashes match f085db2 above. Temporary logs in /private/tmp/yabai-gate.Rt6Gtm.

The candidate passed provenance and nonprompting Accessibility checks. No Scroot or borders process. Existing PID 25784 prevented isolation. Preflight counted ten invalid-window messages in the preceding 30 seconds before any candidate daemon launch. No attribution is established. No live session, performance rerun or promotion. Use the [controlled procedure](operator-session-2026-12-13.md) on a fresh exact build. All Q gates retain their prior status.

## Combined candidate 7506a7e559af7b23074a0b8eeb92ee682c476bd1

- 3cd6ab10 and dccd6614 implement a [cancellable image worker](gq4-images.md) and pin the three executables. Synthetic inputs only. No UI enablement, native capture or comparative result.
- d81ab9f8 joins [constraint inputs and displayed splits](g2-geometry.md) to typed member identities. No native constraint API call or layout behavior change.
- 4a3815f4 rejects [failed application AX reads](k2-disabled.md). 7506a7e5 rechecks [both swap legs and final publication](c3-transfer-audit.md). The earlier failure dispatched both batches after a source changed. Controlled tests now show refusal before either submission.
- a19e27a9 adds [archive readback and offline verification](operator-session-2026-12-13.md). 214 qualification checks passed. All five historical RQ pairs verified, including three failed runs. No live coverage gained.

Clean macOS 27.0.1 arm64 (26A434) local gate passed 753 Python tests with two optional skips, 56 native tests and all portable checks. Separate Textual-enabled suite passed 242 diagnostic tests including the pilots. IPC lifetime passed ASan/UBSan and TSan. Apple Development yabai-v7.1.25 SHA-256 `ed23b67265335b965c7be1a8725bc304dcd1cef55d6522bcbf4b9453eb0bad0d`, observer `cc960b16e3f6d3b84b452db2b5bc017479f476eb35bca61808b05aee488d86aa`. Embedded source hashes unchanged. Temporary logs in /private/tmp/yabai-gate.1XjjrX.

Preflight verified provenance and candidate Accessibility trust. No Scroot or borders process. Separate R1 checkout PID 25784 prevented isolation. Ten invalid-window log messages in the preceding 30 seconds without a candidate launch give no causal attribution. Existing service left alone. No live, comparative, architecture or promotion gate advanced. Keep the [operator procedure](operator-session-2026-12-13.md) and recheck the exact revision before a controlled session.

## Signed candidate 702a9d8d316a3d829b0695243f531944fd4e5638

| Revision | Development evidence |
| --- | --- |
| a0b1c8e5 | [N2 managed switch](n2-lifecycle.md) uses the local tree and map in a synthetic owner. The production daemon still does not group tabs. |
| 9544b0e6, 87e19edb | [GQ4 console controls and private review](gq4-images.md) require independent pins and explicit per-window consent. Optional, off by default. No native capture result. |
| 8d2f825d | [K2 / R1](k2-disabled.md) validates ID and PID at launch and refresh. Bad rows preserve valid peers. Native overhead unresolved. |
| d2d80c9c | [C1 terminal marker](c1-dispatch.md) and immutable status copy tested across local helper processes with both sanitizer configurations. Exit 75 remains a fail-stop. |
| 45e33f92 | [C3 ordinary transfers](c3-transfer-audit.md) verify application, window and Space identity, membership and deadlines. Real SA and no-SA outcomes remain open. |
| 702a9d8d | [GQ1–3](operator-session-2026-12-13.md) refuse malformed permission reports and distinguish partial coverage in progress output. |

Clean macOS 27.0.1 arm64 (26A434) build. The local gate passed 873 Python tests with three optional skips, 56 native tests and all portable checks. Five existing CVDisplayLink deprecation warnings in the native tests. The separate Textual-enabled diagnostic run passed 260 tests including all pilots. IPC lifetime passed ASan/UBSan and TSan. Apple Development verification passed for the daemon, observer, UI driver, capture helper and fixture bundle. SHA-256 for the signed executables follows.

```text
ca3358cf0b5121457bd42c4c2587395a4813385a38a408bf05566b2aa6a65fd3  bin/yabai
dd0aeee4337017650d92d80f49d33b475ff67bdae8c8630bcd7e6a50df5f9ac0  bin/diagnostic-observer
b33f4b813a1ccda15bf1472d608fa45fac5f5d9b0f4d6935ebd97103293f7128  bin/qualification-ui-driver
bbaee9e09678d7ffa21b55ef141b1fae06f035fa2496766fed17299c1bfbebb6  bin/qualification-capture
44395e2474eb2de23dec015497b0a86452369af1fda44a9f46f4ce114ad33826  bin/FloatQualification.app/Contents/MacOS/float-fixture
```

Embedded payload and loader source hashes unchanged. Temporary logs in /private/tmp/yabai-gate.jVVrPP. No UI, fixture or capture helper was launched. Preflight verified the stamp and nonprompting Accessibility trust. No Scroot or borders process. Separate daemon PID 25784 prevented isolation. Ten invalid-window messages preceded any candidate launch, with no attribution. No live or comparative pass, promotion, install or service change.

After signing, 1923f74 corrects [C0 comparison evidence](c2-attribution-audit.md). A separate 318-case targeted run passed. Rebuild the exact checkout and repeat the gates before any controlled session. The seven original Q1 failures stay open.

## Signed checkout 0267ec1e4c0cb473d031b06b421148d7ed49af2e

| Change | Evidence and limits |
| --- | --- |
| 2d1310b5 | [C3 and R1](c3-mission-control.md) distinguish incomplete CG inventories from absence. 57 focused cases and optimized and sanitized registration checks. |
| 3da3b963 | [Fixture driver](operator-session-2026-12-13.md) rejects ambiguous targets. 236 qualification tests. |
| 946ba916 | [C3 swap](c3-transfer-audit.md) checks both complete stacks around each leg. 84 focused cases. Observations remain non-atomic. |
| 0267ec1e | [Suite verification](operator-session-2026-12-13.md) binds clean HEAD, platform and executable digests. 19 targeted checks followed by real build and verification. |

Clean macOS 27.0.1 arm64 (26A434) checkout passed 919 Python tests with three optional skips, 56 native tests, portable gates, separate IPC lifetime ASan/UBSan and TSan, and 262 Textual-enabled tests. Signed executable SHA-256 values follow.

```text
b5d0bb2a74681995b3d4493c10b67d8ddf7fa133ce933c32ee461d2bfceec348  bin/yabai
6cce6ec7151dc284e8bcc9241f5ed5eb2b571b01df03f82740b48c86895d47cb  bin/diagnostic-observer
8a1e1304e53598901bfe49157776639a10ffbf33f1fecedee7defad74a394cab  bin/qualification-ui-driver
126cccfc1acd405719f43e504eecde908d1d824cf1693825658d9068ad4b2933  bin/qualification-capture
94389a32c8c99ea0ba734b43389991085db93bc5eac270b3f953b4a049d1907e  bin/FloatQualification.app/Contents/MacOS/float-fixture
```

Temporary logs and suite manifest in /private/tmp/yabai-gate.8KKUUq. Nonprompting Accessibility trusted. Scroot and borders absent. No invalid-window messages in the preceding 30 seconds. The separate R1 daemon (PID 25784) still prevented isolated qualification. Left it running. No candidate daemon, UI action, capture or fixture launch. All earlier Q1 failures remain open.

Subsequent ca3fd63 [capture consent](gq4-images.md) passed 266 diagnostic tests with Textual. A fresh combined gate and suite build are required before the operator session. No promotion.

## Signed checkout 7a7337a0a02e6309af45a1e2b18560ffa284b166

| Change | Evidence and limits |
| --- | --- |
| ca3fd63f | [Consent expiry](gq4-images.md) integrated. Real media remains untested. |
| e1de0e57 | [Profile screening](c2-attribution-audit.md) checks ID sets and rejection reasons. 379 synthetic checks. |
| 2924506b | [C3](c3-transfer-audit.md) guards warp, stack and sticky transitions around native effects. 123 focused cases. A completed unstick or focus effect can persist after refusal. |
| 00b1552f | [N2](n2-lifecycle.md) fixtures cover additive arrival, closing a hidden member and a selected successor. No production grouping. |
| 7a7337a0 | [O05](o05-coverage.md) publishes owner request outcomes and leaves per-ID delivery unknown. No new subscription policy. |

Clean 00b1552f passed 996 Python tests with three optional skips, 56 native tests, portable checks, 300 Textual tests and separate IPC sanitizers. No signed build for that intermediate checkpoint. The same clean gates at 7a7337a0 passed 997 Python tests with three optional skips, 56 native tests, portable checks, 301 Textual tests and IPC ASan/UBSan and TSan. macOS 27.0.1 arm64 (26A434). Five existing CVDisplayLink warnings in native tests. Signed suite SHA-256 follows.

```text
1d61c5a324085fdc6db7d84a5edeaac721690f14e90b724460d1e30d3b348c1d  bin/yabai
46a16d53900f9e22f6a0adba8a8edf7f0e8bc4dac630021862582b39f95b446f  bin/diagnostic-observer
ebfdb3e50ca29849849bac1e5e38c2f78aba790f88557604aaa7235cd5d8dfaa  bin/qualification-ui-driver
5ab7973394fd89bfc266ea4a23e68a163ff9d915687170802d3d2dc8c277b48f  bin/qualification-capture
89ff1ae58e7205a7563bbfb32b81257a2703e8f9176eb2f3c74295d3668b9c6b  bin/FloatQualification.app/Contents/MacOS/float-fixture
```

Temporary logs in /private/tmp/yabai-gate.2spcQB. Accessibility trusted, Scroot and borders absent. PID 25784 from the other R1 checkout prevented isolation. Ten invalid-window messages preceded any candidate daemon launch. Attribution unknown. No interactive pass, service change or deployment. Retain the seven Q1 failures and the [operator gates](operator-session-2026-12-13.md).

Post-build f5256463 [G1 supervisor](g1-probe.md) passed 328 combined diagnostic and constraint checks. Its symbols-only helper on 26A434 had SHA-256 e00a58e7a31b70c506b8227cb5ff13779fd5e76dc319dab309031850bfc115dc. No invocation of the private ABI. Subsequent 332619f3 [K2](k2-disabled.md) requires checked ownership on the inline and fallback paths. Repeat the combined gates before any operator trial.

## Signed checkout af1b04fcd4819683eb3723bc79b772d6ffd0d9c3

This supersedes 7a7337a0 for source testing. It includes f5256463 G1 supervision and 332619f3 K2 owner checks above. No live gate advanced.

| Change | Evidence and limits |
| --- | --- |
| 00b24156 | [R1](r1-target.md) requires a matching, complete row for normal root recovery. Seven previous false positives. 60 focused tests. |
| a14171a3 | [C1](c1-membership.md) bounds CF number construction and cleans partial allocations. 45 focused cases plus the separate process reader. |
| af1b04fc | [K1](k1-tree.md) matches every iterator ID before trusting inventory completeness. Duplicate and substituted rows previously passed. Five focused tests. Added owner cost unmeasured. |

Clean arm64 macOS 27.0.1 (26A434) local gate passed 1036 Python tests with three optional skips, 56 native tests, all portable recipes and separate IPC ASan/UBSan and TSan runs. The Textual-enabled diagnostic suite passed 301 cases. Five existing CVDisplayLink warnings in native tests. Signed suite SHA-256 follows.

```text
540c4a60c0b3f236f93264f4562db1454af2a10fac622c5121c51f2d25ae75da  bin/yabai
19a8964ed2f930e6f4c2e83110ddcdb5a0f47003da52d2fefd3975dd29c4eee3  bin/diagnostic-observer
74b3ef1645b59663955f7bf299c63b5f938f842f05603b8eb7b8d13fa42fcd47  bin/qualification-ui-driver
248a34cb7061f9ebb06e96f11a70016fc58851bab40fa95a8d569238e614038a  bin/qualification-capture
b89265b0d5d31cceac8a7f69b0fa54903e503a9d1f132efbeb59f765a7f8aa67  bin/FloatQualification.app/Contents/MacOS/float-fixture
```

Temporary logs in /private/tmp/yabai-gate.oM6zlD. Preflight verified provenance, nonprompting Accessibility and absence of Scroot and borders. No invalid-window messages in its 30-second interval. The same separate daemon (PID 25784) prevented isolation. No live launch, production replacement, UI effects, service change, private ABI trial or promotion. All seven prior Q1 failures stand.

After signing, c8f5b869 [offline tree capture](g2-geometry.md) passed the native model fixture with K1 and tab checks plus the separate optimized and sanitized geometry gate. It is excluded from the daemon. Repeat all gates on the exact checkout for the [controlled operator session](operator-session-2026-12-13.md).

## Follow-up through 22aea5bb

On the local registration branch after af1b04fc, ef996123 added [manual terminal capture](gq4-images.md#single-manual-request-from-a-terminal) and 10591f4e added the private comparison diagram. 3a90f0f3 adds [workload churn checks](c2-attribution-audit.md) with no latency threshold change. Clean 3a90f0f31279b96e593e54edca985d8bdc6f12ae passed 1,078 Python cases with three optional skips, 56 C tests, the portable gates, 332 Textual-enabled diagnostic cases and both IPC sanitizer runs. Temporary logs in /private/tmp/yabai-gate.UjxvkY. No signing or new native desktop evidence at that revision.

2b5aeb9e and 22aea5bb share [checked parent and level observations](c1-query-observation.md) across R1, F1 and window queries and reject unavailable alpha in query output. These are local corrections under existing C1, F1 and R1 decisions. F1 fault controls, legacy level and iterator fixtures and negative query tests are recorded there. The next controlled session must cover query compatibility under window churn, float recovery and matched timing. The GQ4 controls used only synthetic images. No new upstream disposition, qualification or deployment.

## Signed checkout 54455c6f897d586ab2cce3b394584bd0d33ca544

After 22aea5bb, clean 232ba5eb passed 1,078 Python cases, 56 native tests, portable checks, IPC sanitizers and 332 dashboard-enabled cases. 50dedde7 added [Q06 bounded border sends](c1-border-notifications.md) and passed the same gates with 1,079 Python cases. Neither intermediate revision was promoted. 54455c6f added [C3 dependent rule guards](c3-transfer-audit.md#rule-dependencies-after-50dedde7). The 120 focused cases cover mocked transfer responses and IPC lifetime.

Clean arm64 macOS 27.0.1 build 26A434 passed `just test-local` with 1,080 Python cases, three optional skips, all 56 native tests and the portable optimized and sanitizer checks. Five existing CVDisplayLink deprecation warnings. The Textual-enabled diagnostic run passed 332 cases including the optional pilots. These suites overlap. The IPC lifetime fixture passed ASan/UBSan and TSan, then ten additional runs under each. Repeating the one-slot section of the private Mach fixture 10,000 times in one optimized process passed rights, two timeout disposals and resumed delivery on every cycle. The external time utility could not read the system clock rate in the sandbox. A direct checked subprocess rerun passed. This synthetic stress trial cannot establish real animation behavior, long-run RSS or Q1 timing.

The G1 supervisor verified symbols and dependencies only. Its temporary helper SHA-256 was e00a58e7a31b70c506b8227cb5ff13779fd5e76dc319dab309031850bfc115dc. Zero observations, ABI unverified. The checkout-only signed yabai-v7.1.25 suite passed provenance and signature verification.

```text
ba57d52147f261900054eaccb5c44e51634dec614b28e0d5c5d5f4e8e95e7e8c  bin/yabai
6d8d6a01a34e485f80416c979643aa4b3955ef74407f300c336364ba16a268d7  bin/diagnostic-observer
c707b5a2cb3d225abb4974183bf81848be27f3e1b8e0383ce532766471843ec7  bin/qualification-ui-driver
e725ababd78d70ef793bb7fa29a372df0c44214cf149a0a409aedd5a75cf6cf3  bin/qualification-capture
8e67c37e10d67e2f8fa2152e9dd1815038d0c808314fae193a1d1f9ef150065e  bin/FloatQualification.app/Contents/MacOS/float-fixture
```

The preflight failed isolation. Candidate Accessibility trusted, no Scroot or borders found, zero invalid-window messages in the preceding 30 seconds. Existing PID 25784 was using the separate yabai-r1-qual checkout. No candidate daemon launch, UI stimulus, service change, capture, Dock operation or permission change. Temporary logs at /private/tmp/yabai-gate.w6xrPo. Later records-only commits change HEAD, so rebuild and reverify before the [operator session](operator-session-2026-12-13.md).

### Acceptance dependencies

- K1, K2, P0.5, F1 and R1 require a quiet disposable login or test Mac. Run preflight, the daemon-free control, managed recovery and paired RQ trials in the documented order. Retain failed or partial receipts. The seven earlier Q1 failures require a fresh matched reference and candidate with unchanged budgets.
- C1/C2 and O1–O6 need native saturation, actual observer and subscriber timing, controlled faults and compatible service and payload identities. Full query serialization, graceful shutdown, delayed transfer settlement and SA peer policy remain incomplete. No permission to inject or deploy is implied.
- C3 and R need native Space, focus, movement and gesture witnesses. In particular verify rule focus while switching displays, pending gesture refusal, grid placement on a hidden target, sticky and scratchpad interactions, and normal animation after an optional border receiver falls behind. The ordinary desktop is excluded.
- G1 requires a supervised disposable fixture on the exact build. N needs independent control-to-window bindings, including actual closure and detach. Synthetic membership and layout models cannot justify enabling N or G2. GQ4/GQ5 still require separate pixel consent and matched overhead, privacy and failure trials. O7/O8 remain offline tools.
- Phase I and Q6 require qualified predecessors. D0–D5, SVC and F01 have not passed their entry gates. No merge to main.

## Signed checkout 9c463c0f4744bce5babab8f759161ea4698a3c1b

[C2 handoff](c2-owner-lifetime.md) progressed through abc5af27 (policy lists), d01ddbc5 (window properties), f9fc323 (dispatch fixture) and 9c463c0f (displays, Spaces and shared selectors). These close source gaps in the existing IPC implementation. 75 window rows and 12,544 topology rows matched independent wire expectations. Missing or partial inventories now fail the reply. Preserve the first d01ddbc5 gate as failed with 30 dispatcher setup errors. The isolated fixture correction and the final combined run passed.

Clean macOS 27.0.1 arm64 26A434 passed `just test-local` with 1,082 Python cases, three optional skips, all 56 native cases and portable suites. The overlapping Textual run passed 332 cases including those skips. IPC lifetime passed separate ASan/UBSan and TSan builds, including an additional TSan run with synthetic query adapters. Five existing CVDisplayLink deprecation warnings remain. Checkout-only signed yabai-v7.1.25 and helper suite verified.

```text
10d4d3474b08c635f7157f736959b806e7dcf740d462b75c1eec69682ef4ab4f  bin/yabai
8b76774a6a6296e51aa76d113496c8a0fdbf423291acba5c1cd8435937e8d83a  bin/diagnostic-observer
306e324e8907015a0ab969ccc5bd5f005c40f22cd78608fd8ee5bd868aa7108b  bin/qualification-ui-driver
fe422949128cee10e07410b536e332e1515db7691d3b567435081a6719537b3f  bin/qualification-capture
e3cc4cb1196a6ad614e1002f74448ca987d383dda88665678984ae9c123811d8  bin/FloatQualification.app/Contents/MacOS/float-fixture
```

Preflight confirmed the build and Accessibility trust, no Scroot or borders and zero preceding invalid-window messages over 30 seconds. It refused isolation because PID 25784 still used the separate yabai-r1-qual checkout. Logs in /private/tmp/yabai-gate.vJKFgG. No candidate daemon, input, screenshot or deployment. The [operator prerequisites](operator-session-2026-12-13.md) above still apply. Measure full-query latency, owner OS calls, partial-read frequency, compatibility and memory under concurrent traffic. Earlier Q1 failures remain unresolved. Rebuild on the selected revision before any qualification.

## Signed checkout aa05dca9155ddde883f0d18db33148622f7c8282

964fbb7d and fae521a4 add opt-in [GQ5 UI measurement and offline screening](gq4-images.md#gq5-console-measurements). 92f9eed3 adds [K2 registration identity checks](k2-disabled.md#reused-ids-during-delayed-activation-after-fae521a). The clean intermediate run passed 1,096 Python cases, four optional skips, all 56 native cases, portable and IPC sanitizer checks and the 342-case Textual run. No intermediate signing or live run. aa05dca9 extends startup activation coverage and checks the age of prepared identities after slow owner reads.

On clean arm64 macOS 27.0.1 build 26A434, `just test-local` passed 1,105 Python cases, four optional skips, 56 native cases and portable checks. Separate IPC ASan/UBSan and TSan passed. The concurrent dashboard run failed waiting for the second private review page after successful export and refusal of a reused code. 341 passed and one failed. No evidence identifies the cause. A follow-up with identical limits completed 50/50 synthetic trials and 100 page writes, with median write time 0.71 ms and maximum 299.04 ms. The standalone Textual rerun passed 342/342 including the skipped pilots. Retain the timeout as an unresolved reliability observation.

The checkout-only signed yabai-v7.1.25 suite verified.

```text
7c08064a253fcd49ee3cd584c098b9b2ad2e023d8efbbbb6214601689495a7a8  bin/yabai
90aa665b27b59b417fe8209c18382fbeba7d0420654b2d41ab0fa187a3a5f6b8  bin/diagnostic-observer
33c124c2f528f95a8b3f2932981b0ad89d912bb5cb74c1fcc0c286c105b707ab  bin/qualification-ui-driver
79434999b6bc6f9c0c423ec88267b328352554377023b5b4f14213063c67d57b  bin/qualification-capture
d244b595448c007cb035d2039f4eeb5f48aa137d9859cc63f06db32549ffa9a1  bin/FloatQualification.app/Contents/MacOS/float-fixture
```

Preflight verified provenance and Accessibility trust, no matching Scroot or borders, and zero preceding invalid-window messages over 30 seconds. Existing PID 25784 on the separate yabai-r1-qual checkout prevented isolation. Temporary logs in /private/tmp/yabai-gate.mwd7Wr. No live management or visual evidence. No change to the earlier Q1 failure, phase dependencies or promotion eligibility. Repeat the clean gate in an isolated session, including the [operator plan](operator-session-2026-12-13.md) and the new delayed activation controls.

## Visibility, recording coverage, release safety and geometry

- 7155d64b adds an [opt-in independent visibility comparison](o02-visibility.md). The clean run passed 1,222 Python tests, four optional skips, 56 native cases, portable checks, IPC ASan/UBSan and TSan, and 459 tests with Textual. The observer was linked and the synthetic adapter executed. No live membership conclusion.
- 27b953c9 preserves those observations in [redacted replay](o8-replay.md). c65a382b distinguishes [recording gaps from incident finalization](o7-history.md) and persists smoke evidence before clearing. The clean run passed 1,246 Python tests, four optional skips, 56 native cases, portable checks, IPC ASan/UBSan and TSan, and 483 tests with Textual. Neither intermediate build was signed.
- 98c5b461 fixes an ordinary preview release that could still resize a window on a different Space. The [R0 fixture](r0-resize.md) covers a Space change during preflight or rollback and exact registration replacement. Live and classic resizing have separate behavior. 03df9c01 adds a [final-close proof for a native tab in a surviving stack](n2-lifecycle.md). a1e2efbe withdraws a [discrete resize hypothesis](g2-geometry.md) on contradictory readback. The N and G2 changes have no production call site.
- The clean combined checkout a1e2efbedb41bf91812602f45a40723136e2b87f passed 1,246 Python tests, four optional skips, all 56 native cases, portable checks and separate IPC ASan/UBSan and TSan. The Textual suite passed 483 cases, including the four optional pilots. The dashboard ran after the local suite. These results leave the earlier concurrent review timeout and all seven Q1 failures open.

The arm64 27.0.1 build 26A434 signed suite verified on the host. The existing daemon still uses the separate R1 qualification checkout. No host launch, input or capture. The selected isolated target is a disposable Tart clone of the cached Golden Gate base image at digest `sha256:4859ea9483a1f6e377301f23a5243798044266a373fc36635e9dcd045e09292f`. Use the exact commit and the following hashes. Host trust does not transfer to a guest. VM observations require their own OS build, capability and permission records.

```text
be29bab785cc2f1b5d99d4e492ba35ff562d722fb9d43dd315098c8241250f94  bin/yabai
5718c1b7b2e3e9933ba4683bfbcf44e68ed99e1fd48bcfd833b378bd575342e9  bin/diagnostic-observer
af472e7692851c41e8e0a19b49e3b0b2cc3ae6b4ed7f1f7e1e1a9bc03aef1626  bin/qualification-ui-driver
91b7e62819c4931f7373ec04b3db8004b3281ffcc2884243340ecde5b701d98b  bin/qualification-capture
d3bd47b8744a0bc079ea116ce47cfd8b70e43ee278b0bca57907575939649d99  bin/FloatQualification.app/Contents/MacOS/float-fixture
```

## Decision coverage at a1e2efbe

This crosswalk supplements the two pinned ledgers. The linked component reports describe scope and exclusions. A commit here identifies a development implementation or a witness. No row establishes combined approval.

| Decisions | Code and evidence | Still needed |
| --- | --- | --- |
| U01, B01–02 | 54a6654b and 82defdc7 [tree and map](k1-tree.md), a3637584 [restore](s01-restore.md) | Live transfer, insertion, capacity and recovery |
| U02–03, Q06 | da2da765 [tap](k1-tap.md), 50dedde7 [border sends](c1-border-notifications.md) | Controlled revocation and recovery, rights and latency under load |
| U04–05, R04 | 39f0f2a0 through aa05dca9 [admission](k2-admission.md), [disabled recovery](k2-disabled.md), 692aa093 [startup](c3-startup-audit.md) | Exact RQ, FQ, P0.5 and inactive-Space cases, config parity |
| Q01–04, B03–10 | [C1 baseline](c1-implementation-2026-12-01.md), 56c06d82 [dispatch](c1-dispatch.md), ff88f98d [identity](c1-ax-identity.md), 5ba59b22 [fullscreen](c1-fullscreen.md), 4ae7e76a [menu](c1-menu.md) | Lifecycle and resource evidence, clean and parallel build dependency tests, matched load |
| I01–04, I07, R05 | [C2 baseline](c2-implementation-2026-12-01.md), 58fe07df [endpoint](c2-runtime-endpoint.md), 9c463c0f [workers](c2-owner-lifetime.md), fd3fc9dd [service](c2-service.md) | SA peer policy and exact compatibility, service identity, native faults and Q1 |
| O01–05 | c4d06b54 [independent observer](o3-observer.md), 7155d64b [visibility](o02-visibility.md), 0be3d48a [settlement](p05-settlement.md), 32badcfc [delivery](o05-coverage.md), [attribution](c2-attribution-audit.md) | Q2, actual notification delivery and capacity, availability and cost |
| M01–03, M05–07, U17, S04, R02 | 9c18745a [MC](c3-mission-control.md), f26dcd57 [focus](c3-focus.md), 90fd4270 [display focus](c3-display-focus.md), cd64de04 [topology](c3-topology.md), c7b8e461 [gestures](c3-gestures.md) | Q3, real reconnect, keyboard focus, transfers, direction and transient visibility |
| S01–02 | [transfer audit](c3-transfer-audit.md), 7506a7e5 [swaps](s01-swaps.md), 8b9087bf [dispatch](s02-dispatch.md), 6c2ef4a3 [reorder](s02-reorder.md) | Exact supported Dock build and capability evidence, no forced activation |
| U06, N01–04 | [N0](n0-native-tabs.md), 1c6df959 [observations](n1-observation.md), 03df9c01 [owner fixtures](n2-lifecycle.md) | Independent live bindings, destruction reservation, merge, detach, opacity, focus and toggling before Q4 |
| R01–03, U07–11 | 98c5b461 [resize](r0-resize.md), 42093e01 [G1](g1-probe.md), a1e2efbe [G2](g2-geometry.md) | G1 ABI and independent client evidence, owner cost, current resize qualification and G2 settlement before activation |
| U12, F01 | [Ordered prerequisites](../PLAN.md) | SVC awaits foundational qualification. Layer policy awaits I and D5. |

I06 remains audit-only. Reference, rejected and deferred decisions retain their original dispositions. No optional stable path, floating-layer policy, automatic overflow floating, or D-stage behavior was activated.
