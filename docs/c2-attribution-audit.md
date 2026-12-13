# C0 comparison and C2 attribution audit · 2026-12-13

Reviewed the [C0 baseline collector](../scripts/measure_c0_baseline.py), [attribution harness](../scripts/measure_c2_attribution.py), [native reference](c0-o0/native-reference-2026-12-01.md) and [historical attribution protocol](c2-performance-attribution-2026-12-01.md). The C0 script before this change matched the collector at `98ce3860`. The four pinned attribution revisions are C0 `98ce3860`, C1 `ead3304c`, C2 `68b5d901` and instrumented C2 `5709c126`. All four have byte-identical inert startup configs, SHA-256 `51e72e605b5dabdf06b8cebd90a967f491c9cad7e03ca0e00428380bd9244418`. The timing trailer and phase boundaries were checked against the last revision's `src/message.c`.

**No new native performance claims.** The seven original Q1 latency violations remain failed. Q2 and exact integrated-candidate performance remain open. This audit used simulated data and existing source and documentation only. The private historical JSON was not accessed or regraded.

## Comparison evidence

The C0 collector already calculated a stability flag. Its comparison function trusted the report and compared only the first repeat's counts. A later count change, missing repeat, nonfinite CPU or changed ceiling could escape review. The updated schema-1 reader checks both records against the original collector's protocol, provenance fields, configuration, complete repeat and domain counts, stable min/max populations, finite resources, ordered RSS summaries and exact latency sample lengths. It reproduces every nearest-rank latency summary and the reference budgets before applying the unchanged limits to each candidate repeat. Duplicate JSON fields and duplicate query IDs are rejected. Missing or contradictory evidence yields an unmatched comparison. Genuine measured violations remain failures.

The formulas, per-repeat scope and full tails remain unchanged. The original reference retains count-only matching and aggregate CPU/RSS evidence. Its profile field is a collector label. Verify actual profile, logging, ambient activity, SA availability, signed binaries and checkout separately. A recalculated budget cannot establish that a report came from a trusted source. Preserve the original reference digest. Never replace a failed comparison with the attribution results.

## Attribution evidence

- New runs use schema 2. Each timed ID query compares both count and SHA-256 of sorted unique unsigned 64-bit IDs encoded big-endian, calculated after the timed interval. Each block also checks every domain after warmup and at the end. Same-count substitution now leaves the conflicting observation in an incomplete block. Digests are private, linkable evidence. They cannot distinguish ID reuse or detect every intervening desktop change.
- Previously, an incomplete set of timing fields could reproduce its own summary. The script now requires each mode's expected fields and checks finite nonnegative values, client socket interval consistency and the five server phases against the elapsed interval. It retains the original deterministic schedule, forward and reverse rounds, warmups, gaps, timed scope and percentiles. The historical four-stage experiment does not include the integrated candidate.
- A block is eligible for pooling only after final verification, owned child shutdown and an idle check. Forced termination, cleanup failure or drift leaves an incomplete block. A resumed run verifies build hashes, order, schedule, workload, config, SA status presence, measurements, exit and summary. It preserves interrupted blocks separately. The final pooled summary requires all eight complete blocks.
- Resume accepts a private owner-only regular file up to 64 MiB and hashes the bytes actually parsed. Legacy count-only schema 1 attribution cannot establish the new ID comparisons. Preserve those historical reports and use a fresh workspace and output for schema 2. Resumption still spans sessions and lacks continuous workload observation.

## Offline controls and remaining gates

The following joint run passed 261 tests, including synthetic complete and interrupted blocks, mid-block and final same-count changes, abnormal shutdown, malformed timings, invalid resume files, stale summaries, inconsistent budgets, later-repeat count changes and all nine latency failures injected into a final repeat.

```sh
d=$(mktemp -d)
UV_CACHE_DIR=.cache/uv uv run --no-project --isolated --with-requirements requirements-test.txt \
  python -m pytest --basetemp="$d/pytest" -q tests/test_c{0_baseline,2_attribution}.py \
  tests/test_qual*.py tests/test_diagnostic_profile_workload.py
```

No real daemon, IPC or desktop behavior was exercised. A live run requires operator-controlled isolation, quiet matched reference and candidate workloads, exact clean signed builds, matching host and config, recorded background conditions and explicit evidence of diagnostic profiles. Follow the [operator safety boundaries](operator-session-2026-12-13.md). The historical binaries predate the candidate's nonprompting startup guard. Do not rely on the child environment to prevent their permission prompts or assume an inert config prevents window management. If existing authorization for those executables cannot be established in isolation, keep historical native attribution blocked. No Dock, SIP, service or personal configuration change is authorized by this report.

## End-to-end collector shape after 702a9d8d

The initial validation fixture represented idle raw latency as an empty object. Inspection of the original 98ce3860 and 68b5d901 collectors showed three empty lists instead. A fake-clock trial using the actual measure function and a JSON round trip reproduced an unmatched verdict even against an identical record. Validation now recognizes that exact zero-sample form. Nonempty lists, partial domain sets and extra domains still fail during idle. No sample, percentile, timing boundary or budget was changed.

New candidate comparisons read diagnostics status outside the measured intervals and check schema, PID, effective profile and matching session at both boundaries. The collector never sets a profile. A mismatch or unavailable status stops the candidate measurement. The original uninstrumented C0 path does not require diagnostic commands. Historical labels still lack these witnesses. Two endpoint samples cannot exclude an intervening change.

The C0/C2, guided and profile suites passed 318 checks together. Inputs were synthetic. No historical private timing artifact was regraded, no live IPC was issued and all seven Q1 failures stand.

## Diagnostic profile screening after 0267ec1e

A synthetic replacement in round eight of twenty returned measured with unchanged counts in the separate O1–O4 smoke. Schema 2 in [qualify_diagnostics.py](../scripts/qualify_diagnostics.py) now uses the C2 order-independent ID digests for stabilization, block boundaries and individual CLI and framed requests. It requires all 120 rows per profile in order, unchanged effective profile, session and process at boundaries, and exact CLI phase accounting. Digest work occurs after the timed reads. Raw unmatched rows remain available. ID reuse and events between observations remain possible. Short screening samples cannot qualify overhead.

The four rejection controls require their specific server errors. Separate CG and full observer brackets preserve partial coverage. Structural violations and unobservable structural checks leave the run incomplete, as do unexpected termination and loss of build identity. Independent observation can still be unavailable in a measured screening report. Inspect both comparisons separately.

379 Textual-enabled diagnostic and C0/C2 tests passed, including synthetic full smoke runs with identity substitution, transport failure, unavailable observation, structural failure and PID drift. No live measurement or change to any performance budget. Historical schema 1 reports remain count-only. Follow the [isolation procedure](operator-session-2026-12-13.md) for native smoke.

### C0 same-count substitutions

The schema 1 collector previously discarded query identities after counting. Replacing one window with another could leave counts unchanged. Each new collection now compares all ID-only replies to the first set for that domain across all repetitions. Order changes are harmless. A single substitution leaves that repeat unmatched even if it reverses on the next request. The test runs after the timed request. Only three booleans per repeat are added to the report. The reader checks the declared minimum idle and query schedule against elapsed time, allowing one microsecond for rounding.

Older count-only reports remain replayable. The comparison now reports ID-check coverage separately for each input. Use fresh checks on both sides for strict qualification. Neither ID stability during query samples nor matching counts across runs establish continuous identity, application generation, quiet background work or fixture equivalence. There are no new idle probes. No threshold or sampling change.

54 baseline tests passed, including simulated schedules, equal-count changes within and between repeats, reordering, malformed coverage, missing elapsed time and mixed historical coverage. This is collector evidence only. Preserve all seven historical Q1 violations.

## Virtual CPU allocation · December 13

The Tart guest exposes VirtualMac2,1 and two logical CPUs. The model string and RAM alone cannot verify identical vCPU allocations. Eight regression cases failed in a separate guest source copy. The collector now reads hw.logicalcpu before and after measurement and requires a positive stable count. The comparator requires a matching positive integer on both sides whenever either record supplies the field. Two historical schema-1 inputs still reproduce their original comparison with cpu_count_verified false. Never retrofit a count onto an archived record. All 62 focused tests passed after the correction. This leaves budgets unchanged. Host scheduling contention and matching the real application workload still require separate controls.

The pinned 037a9a4 reference calls AXIsProcessTrustedWithOptions with prompting enabled. Guest trust for a new candidate cannot establish prior authorization for that historical executable. No old daemon was launched. The [guest diagnostic screen](tart-qualification-2026-12-13.md) cannot close comparative Q1.
