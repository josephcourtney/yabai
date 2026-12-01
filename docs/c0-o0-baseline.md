# C0/O0 — pinned baseline and diagnostic integration contract

**Date:** 2026-12-01. **Source baseline:** [`037a9a419a449fba7b656adda3085850ac158290`](https://github.com/josephcourtney/yabai/commit/037a9a419a449fba7b656adda3085850ac158290). The earlier `ad5f190` is the design baseline, and `037a9a4` adds the integration decision ledger and plan. **Status: source and native functional reference accepted on 2026-12-01; see [native reference qualification](c0-o0/native-reference-2026-12-01.md).** C1 may proceed. Operational measurements support provisional numerical thresholds, not strict quiet matched-workload acceptance. No production management code, Dock payload, installed service, SIP or user configuration changed.

## Reproducibility and upstream provenance

The [decision ledger](upstream-integration-decisions-2026-12-01.md) remains the decision authority. The [provenance index](c0-o0/provenance/) records 215 distinct commit references from every ledger row with a scheduled stage, including reference-based test work and retained local commits: repository, short and full SHA, decision IDs, exact upstream filenames and available unified-diff hunk headers. All 215 references resolved. Fifteen JSON batches (00–14) retain the fetched evidence. Empty/missing patch data is explicitly indicated; GitHub did not provide text patches for some files in `bb25b2940`, `34c73e2ff`, `b4828a645` and `41c68a351`. Fetch the exact commit locally before relying on omitted hunks. Hunk locations identify source changes, not automatic cherry-pick applicability. Source mapping is functional; exact behavioral equivalence and complete per-hunk ownership/lifetime review still belong to each implementation batch.

| Source | Pinned review commit |
| --- | --- |
| asmvik/yabai master | `477e859d26dd4489095c55057692abfe809e7502` |
| Christian-SC26/yabai master | `c8120a3543d0266a65d6f819af8c0ee07fadb536` |
| performave/yabai-plus master | `90d0d69c4075a0e355aaea3144a5b336b63a5e23` |
| performave rust-port | `c70994c4449d08cb5f9f601ba81fccff6f55e29d` |
| wxwern/yabai master | `c72829ca67ee30e1f05d7bafc8abbcd894aa4470` |
| jpatrolla showcase/animations-core | `aacac231be61bc284375c84b3969617f04d3a90d` |
| jpatrolla fix/native-tabs | `9fe6fe1c9ca153d293e99fb08d42083b33649fc0` |
| jpatrolla showcase/animations-core-public | `0659efee1a0da3e4839d4143a76154ea5318f10b` |
| jpatrolla fix/spaces-byte-pattern-free-ops | `f1abaef242f7efdc365dd657350310d462fbb77d` |
| LCS-Dev-Ergos/Yabai dev | `024d94ac4fd14bcb263692698177239509bdcf53` |
| AhsanFazal/yabai | `ad8d5adfdc39c76399599ae79a264f2525f6ca5e` |
| jurplel/InstantSpaceSwitcher | `2b883a995d1c81fbc6d75704372a6a0b546bb1ff` |
| m4r1vs/yabai | `1d3cb00a097f26028066d292cd974c345758f5db` |
| pomortl / farhantamzid / jackielii (reviewed changes, not branch-tip claims) | `ca57b75e6ff05cfeecb439e90a77edc3efe9d719`, `693a4df776eb1addc650cb1877783cec3202ecca`, `d8324ccc05ed0a66eb324b8e90f317686ec2a148`; merged changes counted via Christian |

Review heads are historical pins, not automatically updated. Preserve all historical qualification documents, test logs and exact build stamps. Any new upstream change requires a ledger decision.

## Local ownership and source audit

Locations refer to the pinned local revision. This map is a source survey, not a proof of concurrency correctness. Main initialization currently starts the event loop before all managers have initialized; snapshots must not become available until explicit model readiness. Runtime ownership is more complicated than a single-thread claim: process callbacks modify a separate process table, callbacks retain AX/CG objects or pass window/process pointers, animations and Dock payload run other threads. The C1 contract must resolve these before any diagnostic reader is allowed to access state.

| Area | Current locations and evidence | Boundary for integration |
| --- | --- | --- |
| Event queue and temporary storage | `src/event_loop.c:2103–2192` run/post/begin; `src/event_loop.h`; `src/misc/memory_pool.h:29`; `src/misc/ts.h` | Fixed 512 KiB wrapping pool, linked head/tail and named semaphore; no admission, generation or loss counters. Existing consecutive motion coalescing releases superseded retained CGEvent. Owner resets transient storage per dispatch; never borrow it across events. C1 replace ownership and preserve motion barriers. |
| Process / AX lifecycle | `src/process_manager.c:149–207` process_handler; `src/application.c:1–74` notification/observer; `src/window.c:7–26`; `src/workspace.m` notification handlers | Process handler inserts/removes its table, marks termination, enqueues process pointers. AX callback retains created elements, posts IDs or window pointers and atomically invalidates destroy context. Specify transfer/disposal for every admitted/rejected event; no off-owner mutable window reads. |
| Mouse / preview | `src/mouse_handler.c:21–70,291–369`; `src/bsp_resize_preview.c`; `src/event_loop.c` MOUSE handlers; `src/view.c:525` direct flush | Retained CGEvent contexts, dedicated retained CFRunLoop and join; coalescing and cancellation barriers. Existing preview shadow tree, overlay and min-size readback are local features. Preserve all. Tap state reads require synchronization; do not wait for owner on joined thread. |
| SLS and Mission Control | `src/mission_control.c:1–35,65–83`; `src/yabai.c:330–377`; `src/event_loop.c:104–158,1123–1225,1253–1283,1890–2004` | Callback copies 1327/1328/808/804 payload without length validation; 1204 modern diagnostic probe. Dock AX and poll paths, generation and delayed membership retries; duplicate-exit guard and geometry reconciliation already present. Type-3 MC Space lifecycle not yet handled. Subscription buffer grows and warns; capacity limit not established. |
| Window and layout owner | `src/window_manager.c:302,1918,2662–2990`; `src/view.c:927,1016,1047`; `src/space_manager.c:113,130,1123,1167` | Stack admission after source mutation remains defect; traversal and feedback lifetime audit; current validate/check functions may mutate and are never diagnostic oracles. Snapshot stable item/window/process generation, memberships, trees, effective rules, feasible geometry and dirty state. |
| Production reconciliation | `src/message.c:1170–1204,2234–2246`; `src/event_loop.c:2058`; `src/window_manager.c:2823,2864,2908` | Zen-only automatic reconciliation defaults on, 750 ms with atomic pending flag; event loop runs production repair. MC correction independently rehomes/flushes. Record before/after and causal generation; no checker invokes repair. |
| Focus / menu / fullscreen | `src/window_manager.c:1387–1442,2378–2443`; `src/event_loop.c:2006–2027`; `src/space_manager.c:944–1002` | Synthesized focus, global menu count and unbounded active-Space wait. C1 bounded failure/menu accounting; C3 precedence and actual focus, D3 asynchronous settlement. |
| Animations and external signals | `src/window_manager.c:595–760`; `src/event_signal.c:60–99` | CVDisplayLink and worker threads use animation lock/proxy resources; event loop may join workers; signal flush forks. Do not use transient animation pointers or raw shell args as diagnostic data. Record typed operation outcomes, retain existing animation behavior. |
| Daemon IPC / config | `src/message.c:3233–3303`; `src/event_loop.c:2063–2092`; `src/yabai.c:88–139` | Accept thread posts socket fd, owner reads length/body and writes response synchronously, no length/deadline guard; socket chmod 0600 after bind. C2 bounded off-owner I/O and explicit refusal; O5 separate bounded stream, never block owner. |
| Rules / persistence | `src/rule.c:180–202`; `src/window_manager.c:179–226`; `src/layout_store.m:225–659` | Rule order and allocation lifetime gaps; app+title unique matching and several type checks already local. Port missing validation only, retain strict matching and partial-failure behavior. |
| Space operations / SA | `src/space_manager.c:682–731,908–1002`; `src/sa.m:239–300`; `src/osax/common.h`; `src/osax/arm64_payload.m`; `src/osax/payload.m:157,284–388,958–1110`; `makefile` | Bridge first, direct/SA/compat fallbacks, void move APIs; requested success not observed. SA 2.1.31, handshake parsing assumes bytes after NUL; scanner not executable-section bounded; generated payload depends only on .m entry files. C2 wire/loader hardening then C3 confirmed operations and exact capability support. |
| Service / qualification | `src/misc/service.h:132,218–314,400–628`; `scripts/qualify_runtime.py`; `scripts/qualification_build_stamp.py`; `justfile` | Local path/identity/status/atomic install/readiness policy present. Parent creation only one mkdir; verify narrow fix, no wholesale replacement. Signed stamp and foreground guard mandatory; no automatic service, Dock or SIP changes. |

## Local overlap and implementation batch mapping

Status is source presence, not native acceptance. “Verify” means check exact upstream hunks and retain existing equivalence; it does not authorize blindly re-porting. The provenance index maps every scheduled ledger ID to its commits/files/hunks. Implementation-specific exact local hunk selection and tests are to be recorded beside the resulting commits.

| IDs | Current overlap and primary target | Qualification / dependency |
| --- | --- | --- |
| Q01–Q04, Q06 | Outstanding bounded queue, private wakeup, SLS validation/registration and resource fixes; partial local coalescing, retained runloop and preview cleanup. event_loop, memory_pool, mission_control, mouse_handler, view | C1: wrap/saturation/multiple producers/shutdown; context disposal, duplicate registration, tap teardown, gesture termination. Q01/Q02 before recorder/observer traffic. |
| B01–B02 | Stack mutation ordering still wrong; view traversal and feedback ownership need targeted patch. window_manager, view, mouse_handler | Preflight before change; 31/32/33 capacity, no orphan tile or stale feedback; prerequisite N and D. |
| B03–B05 | Scratchpad/CF/AX/CG lifetime, rule stable removal, JSON/parser finite values and regex cost; local persistence validation partially present. window_manager, rule, message, layout_store | C1 malformed/NaN/Inf, precedence, allocation/failure and strict matching tests; no double-release. |
| B06–B08 | Fullscreen wait unbounded, global menu counter, incomplete payload build dependencies. window_manager, event_loop, makefile | C1 fake clock/deadline, process termination, stale menu event, dependency rebuild. |
| B09/B10/O04 | Existing native C suite and Python qualification; new isolated case runner, reference read-only IPC/resource benchmark and AX/CG probe. | C0 source scaffolding; 13 portable tests pass; native and deeper C1/C2 fault/fuzz/sanitizer fixtures pending. |
| I01–I04/I07 | Legacy socket owner waits, permissive payload parsing, handshake/pattern bounds and auth need port. message, event_loop, sa, osax | C2 malformed/truncated/slow/disconnect/peer/timeout, explicit failure, exact protocol/capability; avoid new privileges. |
| O01–O05 | No independent checker or bounded recorder yet; local Zen and MC repairs are production behaviors, subscription growth already local. application/window, event_loop, mission_control, window_manager | O1–O4 use registry, immutable evidence, fake and controlled positive/negative cases; O05 capacity proof C3. |
| N01–N04 | No complete native tab logical group; existing window placement and visibility assumptions. application, window, window_manager, event_loop, view | N after capacity/visibility contracts, opt-in, real native tabs, hidden member negative controls; Zen separate. |
| M01–M03, M05–M07 | Local MC probes/reconciliation/duplicate exits and focus paths partially address source fixes; type-3 notification absent. mission_control, event_loop, window_manager, space_manager, display_manager | C3 unify lifecycle/precedence; native rapid switch, empty/PiP, topology and focus, retain local fixes. |
| S01–S02/S04 | Bridge-first/void moves, 27.0 patterns and SIP gesture implementation present; later build capabilities not qualified. space_manager, sa, osax | C2 validation + C3 confirmed membership and supported backends, guard exact OS/Dock build; no SIP modification. |
| R01 | Live resize/direct flush, coalescing barriers, preview and min-size/anchor source present. mouse_handler, view, bsp_resize_preview, event_loop | Verify retained behavior, port missing hunks only; exact native resize qualification not inferred. |
| R02 | MC visible/hidden membership and stale geometry generation repair source present. event_loop, window_manager | Retain and test long/delayed transfer, hidden views, undersize, duplicate events. |
| R03 | Prior Zen, hybrid/eligibility, layer, strict restore and FFM sources retained. message, window_manager, layout_store, mouse_handler | Re-run guarded evidence, no re-port merely because SHA differs. |
| R04 | Startup config manage read before window_manager_begin; other inactive-Space and explicit-managed cases need verification. yabai, space_manager, window_manager | C3/I startup-no-transient tile, inactive restore, explicit manage. |
| R05 | Local service install/status/ready path safety and canonical paths; parent-directory creation only one level. misc/service.h, yabai, qualification scripts | C2 narrow parent fix if needed; I service identity and competing service tests. |
| F01 | No new optional focus-dependent policy scheduled before D5; current layer logic is authoritative. window_manager, message, native group/executor | Separate post-D5 opt-in and layer resolver; no default change. |
| A01/A02, S06 | Rust core and LCS architecture are reference-only for scoped planner/executor fixtures and necessary module boundaries. | D1/D3 and O interface extraction; no wholesale rewrite or extra navigation policy. |

## Capability and coverage matrix

These are source capabilities and intended independent witnesses, not measured API availability. No new permission prompts. Unknown, denied, unsupported, stale and partial results retain distinct causes. For each observer record monotonic interval, attempted/successful counts, source identity, topology/revision/generation, failure and partial-coverage status. Do not equate a missing record with a destroyed window. For each check report eligible, evaluated, pass, transient, violation, unobservable, exempt, pending and skipped/deferred counts; percentages use explicit denominators.

| Witness | Current baseline | Independent observation / limitation | Qualification |
| --- | --- | --- | --- |
| Internal window/view/rule data | Legacy CLI query, not immutable coherent snapshots | O2 owner capture; one revision, no live pointer | Structural fixtures |
| AX windows/role/focus/frame | Existing daemon AX observer and readbacks | Public AX enumeration with independent refs, timeouts; app may be inaccessible/hidden; separate probe TCC is not daemon TCC | Probe attempts at most 8 regular apps; AX trusted flag, count and latency; no AX permission request |
| CG on-screen geometry | Existing CG/SLS uses | Public CGWindowListCopyWindowInfo, on-screen subset, not hidden-Space membership; screen-capture permission can limit metadata | Probe aggregate only; no screenshot or titles, explicit permission status |
| SLS membership/order/visibility | Private SPI; queries and notification callbacks | O3 separate read-only adapter, capability-test by exact OS/build; no observer mutation | Not independently measured at baseline; inactive Space and transient observations unknown |
| Notifications and queue | Event dispatch and coalescing; no coverage or depth counters | O1/C1 sequence, admission/dispatch/reclamation, expected-vs-accepted and delivery witness | Not measurable before counters; no claim zero drops |
| Focus/topology | Workspace/AX/SLS handlers | AX system/app focus, display geometry, independent SLS where supported | Capability-specific, compare only coherent samples |
| Feasible geometry/operations | Local minimum-size preview and repair logic | Intent/target, constraint witness and independent observed frame/membership, not production repair output | O2/O4; current end-to-end convergence unmeasured |
| SA | Source OSAX 2.1.31; existing handshake check | `just smoke-sa` only when deliberately available; not required for read-only CG/AX probe | Record matching payload/build/capability separately; do not load/restart Dock |
| OS/SIP support | Source recognition includes macOS 27 and arm64/arm64e payload code | No assumption for 27.1/27.2+ or Intel based on matching version. Historical 27.0 behavior separate from current evidence. | Exact macOS product/build, architecture, SIP status, optional verified SA; no-SA scenario remains valid |
| Watchdog/resources | Signed process identity and read-only CLI, ps | External monotonic client round trip, CPU time delta, RSS; not event processing latency | C0 reference workload; O5 independent watchdog |

The [check registry](c0-o0/check-registry.json) specifies initial IDs, scope, sources, triggers, provisional deadlines, severity, exemptions and fixtures. These are **not implemented checks**. Use monotonic deadlines fixed at transition start; do not repeatedly extend on unrelated events. Immediate structural violations need comparable coherent evidence, not a partial snapshot. External discrepancies become persistent only with applicable comparable evidence after deadline, ordinarily two samples. Unknown does not pass; checkers never call production repair. Use global logical points, transforms, feasible targets and documented exemptions. Proposed tolerances/deadlines are starting engineering values to validate in O3/O4.

## Measurement contract and resource budgets

The uninstrumented baseline must be captured on a verified signed daemon with source identical to the pinned revision (scripts/docs/test harness may differ), in an inert configuration with Scroot closed and stable disposable desktop. No mutation, restart, user hooks or forced SA loading is part of measurement. The collector verifies checkout and build digest, process identity/generation, supported configuration readbacks and repeated query counts. It stores only aggregate counts, times, OS/build/hardware/SIP and test provenance, not titles, paths, window IDs or raw query replies. Artifacts are private atomic 0600 files. A changed identity/config/count or incomplete run fails the gate. Stable counts alone cannot prove matching desktops; the operator must keep the same apps, displays, Spaces, workload and SA availability for comparison.

Default workload: three independent repetitions of 15 s idle and 120 serial ID-only queries (40 each for displays, Spaces and windows), at most one request per 150 ms. Keep all per-query client round-trip samples; report nearest-rank p50/p95/p99/max and n per repetition/category (p99 for 40 samples is the maximum). Sample ps CPU cumulative time and RSS approximately once per second, calculate percent of one core from CPU delta/monotonic elapsed and RSS distribution/peak. Probe AX/CG separately before timing; probe latency is not future observer-thread latency. No live queue/dispatch/snapshot/convergence data can be measured independently from this uninstrumented binary; mark them unmeasured and calibrate through C1/O1–O4 controlled witnesses.

Predeclared comparison thresholds for **standard** profile and conservative first comparisons (not measured values): for each workload and metric use the worst observed reference repeat plus headroom:

| Metric | Ceiling |
| --- | --- |
| Daemon CPU, percentage points of one core | reference max + max(1 pp, 20% of reference max) |
| Peak sampled RSS, MiB | reference max + max(8 MiB, 10% of reference max) |
| Query p50/p95/p99, per domain | worst reference percentile + max(1 ms, 10% of that percentile) |
| Normal/off/minimal and trace | compare against same initial ceiling; define separate profile budgets only from explicit evidence, not looser assumptions |

These thresholds are engineering decisions subject to review before promotion; the collector derives concrete numbers from actual samples. Record candidate-versus-reference outcome, unmatched factors and each violation. Trace is not an excuse for unbounded overhead. Additional provisional hard constraints for metrics absent from the uninstrumented baseline:

| Resource | Initial cap / criterion to qualify |
| --- | --- |
| Diagnostic work on owner | p99 <= 0.5 ms; no single diagnostic slice > 2 ms; no synchronous I/O or observer wait; skip/defer oversized capture with accounting |
| Authoritative queue | zero unaccounted loss; no critical lifecycle/gesture termination loss under normal matched workload; target high-water <= 80% of configured capacity; explicit overload outcome |
| Observer work | one job in flight; light interval 5 s, full interval 60 s; per-call AX timeout target 250 ms, light job budget 1 s, full job 5 s; missing sources unobservable |
| Recorder | 60 s target history subject to <= 8 MiB and <= 32768 entries; 10 s posthistory; gap counters; caps are maxima not reservations |
| Snapshot | <= 2 MiB normalized payload per capture, bounded by time/coverage; oversized/incomplete snapshots not treated as coherent full evidence |
| Incident memory/retention | <= 16 MiB per incident and <= 32 MiB in-flight aggregate; bounded writer, no owner wait; adaptive caps must also meet measured RSS ceiling; detailed retention policy at O1 |
| Client/subscriber | O5 bounded queues and admission, explicit cursor gaps and disconnect; owner nonblocking |
| Convergence | registry per-operation deadlines, independent evidence; sample counts and p50/p95/p99, no false successful outcome |

Absolute caps are provisional design constraints, not measurements. C1/O1–O4 must instrument counters and confirm/update them with actual baseline-matched workloads; fail closed when unavailable. Standard profile's measured total RSS ceiling can require a smaller adaptive cap than the maxima above.

## Test adaptation

Christian B09/O04 and LCS B10: existing local C test binary keeps default invocation and adds exact `--list` and `--case NAME`; the Python runner runs each fixture in a fresh process in reproducible shuffled order (seed 20261201, three repeats by default), reports per-case internal and wall time, aborts on failure/timeout, and stamps binary digest/checkout. No new native desktop mutations. Portable tests cover percentile and CPU unit calculation, malformed query responses, budget comparison, unmatched evidence, aggregate-only observer output, atomic private artifacts, case inventory/order, one-case process and timeout. **13 new portable pytest cases passed in the available Linux environment; actual Objective-C/native fixtures and public probe cannot be compiled or exercised there.** Existing suite is not claimed to have run on macOS.

C1/C2 implementation-dependent fixtures: fake monotonic clock for fullscreen/IPC deadlines and observer transitions; mock OS adapters with missing/delayed/duplicate/reordered events, stale generations, no desktop access; queue producer/reclamation and capacity fuzz, parser and SA payload malformed/trickle/disconnect fuzz, lifetime ASan/UBSan and race checks where supported. Extend existing tests at each affected implementation; no empty coverage claims or arbitrary desktop mutation. Preserve `just test-local` and local signing.

## Native acceptance instructions

In a clean isolated worktree checked out to the C0/O0 documentation/tooling commit (or a docs-only descendant), with ordinary service stopped by explicit operator action and no Scroot, use:

```bash
just test-local
just c0-native-cases /tmp/yabai-c0-native-cases.json
just build
just qualify-preflight
```

Start the existing inert foreground qualification daemon using `just run` in the test desktop; keep it running. In a second terminal, do not change apps, displays, Spaces or settings during measurement:

```bash
just smoke
just c0-baseline /tmp/yabai-c0-baseline.json
```

If a matching SA is already intentionally available, record `just smoke-sa` separately; otherwise state SA not available. Do not enable Accessibility or Screen Recording for the separate probe merely to make it pass. Stop the test daemon and restore ordinary service only through explicit existing operator procedures. Keep the two JSON artifacts and native gate transcript outside `bin` (build removes it). Provide those to review and record actual measured thresholds, capability coverage and any unavailable witnesses. If the public probe build fails, use `python3 scripts/measure_c0_baseline.py --output /tmp/yabai-c0-baseline.json` after `just qualify-running` and explicitly record probe blocked; no false capability claim.

For later signed candidates on the same workload and OS/build, use `just c0-compare /tmp/yabai-c0-baseline.json /tmp/yabai-candidate.json standard` after explicitly selecting the intended profile (the label does not change daemon configuration).

**Exit status:** source provenance, ownership map, capability/coverage specification, check registry and measurement tooling prepared. Native tests, signed build, reference artifact and provisional numeric budgets reviewed in the [native reference qualification](c0-o0/native-reference-2026-12-01.md). C0/O0 functional reference accepted for C1. Quiet matched performance measurement is still required before strict overhead acceptance; queue/event/observer/convergence metrics remain unavailable until instrumentation. Preserve the immutable baseline; no silent promotion.
