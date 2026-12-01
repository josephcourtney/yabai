# C0/O0 native reference qualification — 2026-12-01

**Disposition:** functional baseline accepted; C1 may proceed. Resource and latency reference accepted provisionally for the observed operational workload, not as proof of quiet matched conditions or diagnostic overhead. Controlled matched measurements remain required before strict performance acceptance at Q2 (and subsequent native gates). Preserve the unmodified reference checkout for repeat measurements. No production implementation changed.

## Evidence and provenance

- Source baseline `037a9a419a449fba7b656adda3085850ac158290`; qualified checkout [`98ce3860755fbce5c0b8c5b5e6f63fc7aa257a95`](https://github.com/josephcourtney/yabai/commit/98ce3860755fbce5c0b8c5b5e6f63fc7aa257a95), clean tracked files.
- Signed arm64 binary yabai-v7.1.25, SHA-256 `4bac25b4b424adb10a3ac0db03fc1553fc23143bc7e148cd6c2232811f36b6be`. Native fixture binary SHA-256 `5258a89190af8d2221406d3a33d259c248c8711c78419e66f136c384d9e22b02`.
- macOS 27.0.1 (26A434), arm64, Mac14,7, 24 GiB RAM, SIP disabled as reported; no change requested. SA availability/version/capability not measured; no SA acceptance. Other builds and SIP-on unqualified.
- User-supplied raw artifacts (retain privately; this report contains reviewed aggregates, not copies):

| Artifact | SHA-256 |
| --- | --- |
| Pasted text(9).txt | `afcf959fd98d70bcb6634033a63109fab4abafeb313c1981e163f5cedefd9b80` |
| yabai-c0-baseline.json | `96dedc23e65e88e2a83bd6843ffc475e8603076a4f68a477b576c4230dd14e42` |
| yabai-c0-native-cases.json | `42ed24972da2c02786c289884165e0c26703ee4f6065d583f3ccfb30791af7bc` |

## Functional gate

106 Python tests passed; 4 pytest cleanup warnings involving busy old temporary directories. Native C suite passed 43/43 twice (ordinary gate and isolated runner build); 5 existing CVDisplayLink deprecation warnings per compile. Isolated runner seed 20261201, three distinct orders, 43 unique identical fixture names each repeat; 129/129 passed with exit code zero. Optimized build, Apple Development codesign verification, build stamp, and two preflight checks passed; Scroot absent and no existing daemon at preflight. Foreground daemon used inert config and --verbose. Runtime log shows all three ordinary smoke queries and 120 ID-only queries per category, consistent with successful measured artifact and collector identity/configuration checks; separate smoke-command return transcript not supplied. Exit 130 at operator Ctrl-C after measurement is not a crash. No native desktop mutation scenarios claimed.

Pre-existing WindowServer invalid-window message counts 742 and 726 in respective 30-second preflight windows **before the candidate daemon started**; the intervals can overlap and must not be added. These are a relevant background condition, not proof of causation or a candidate regression. Retain as diagnostic witness for later matched before/after comparisons.

## Workload and measured budgets

Profile label off (no new diagnostic subsystem), legacy verbose logging enabled. Configuration: manage on, reconciliation on (750 ms), BSP live resize on, BSP preview off, automatic sublayer on. Three repetitions, each 15 s idle-designated sample followed by 120 serial ID-only requests at 150 ms target period. All counts stable: 3 displays, 5 Spaces, 7 windows. Transcript shows application/front-display changes, mouse activity and background app events during collection. Count matching alone does not demonstrate the same quiet desktop; no causal assignment of latency spikes to individual events is justified. No raw titles or identifiers copied into this report.

| Workload | Repeat CPU (% one core) | Repeat peak RSS (MiB) | Max CPU | Max RSS | Proposed CPU ceiling | Proposed RSS ceiling |
| --- | --- | --- | ---: | ---: | ---: | ---: |
| Idle-designated | 0.066507, 0.066494, 0.133030 | 21.125, 22.453125, 23.296875 | 0.133030 | 23.296875 | 1.133030 | 31.296875 |
| Query | 0.217469, 0.265236, 0.217947 | 22.453125, 22.515625, 23.328125 | 0.265236 | 23.328125 | 1.265236 | 31.328125 |

Latency in ms; pooled nearest-rank percentiles (n=120 per category) are descriptive, while the existing budget rule uses the worst per-repeat percentile (n=40 per category/repeat).

| Domain | Pooled p50 | Pooled p95 | Pooled p99 | Max | Ceiling p50 | Ceiling p95 | Ceiling p99 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Displays | 19.259 | 29.035 | 40.939 | 402.758 | 21.612 | 35.111 | 443.034 |
| Spaces | 21.133 | 33.262 | 52.431 | 296.626 | 26.451 | 39.828 | 326.289 |
| Windows | 22.138 | 33.670 | 40.955 | 41.794 | 26.108 | 42.910 | 45.973 |

Recomputed all nine per-repeat/domain nearest-rank p50/p95/p99 summaries and all proposed ceiling formulas from raw samples; they agree. Note that each n=40 p99 is the maximum, so two isolated spikes in repetition 2 inflate the display/Space p99 budgets. Do not delete these observations or silently relax the performance policy. Use p50/p95 and pooled tail/max together as context; the original thresholds remain provisional screening values until a controlled quiet reference and matched candidate comparison. CLI round trips include process launch, IPC and handling; they are not owner dispatch latency.

## Independent observation and limitations

Public probe sampled successfully: screen capture and AX trust true; CG enumeration 22 on-screen records, 10 normal-layer, 77.426 ms; AX 6 regular apps attempted/6 successful, 7 AX windows, 217.121 ms aggregate. Different scope means CG normal-layer counts do not imply untracked windows; matching AX and daemon counts do not prove identity/eligibility agreement. Separate probe permission is not a guarantee for future observer context. No independent SLS membership/notification coverage or SA handshake test. Event queue depth, drops, receipt-to-dispatch, snapshot cost, AX/SLS runtime observer latency, convergence and invariant coverage remain unmeasured (not zero or passed).

## Gate handoff

C0/O0 source and functional reference collection accepted with the above scope. Proceed with C1 foundational safety in isolated development; preserve the reference commit and raw artifacts. Before strict performance qualification, capture quiet repeats on the pinned unmodified source and comparable signed candidate with the same verbose mode, configuration, OS/build, desktop topology, app workload and SA availability explicitly recorded. Avoid interaction during sampling; if needed use an explicitly separate representative interactive workload. Do not rely on stable counts alone. Additional repeated samples are needed for reliable p99 estimates; if protocol changes, remeasure both reference and candidate. Internal instrumentation and actual behavioral qualification remain at C1/C2/O1–O4/C3/N/R/I. This result does not promote a new daemon or qualify previously untested capabilities.
