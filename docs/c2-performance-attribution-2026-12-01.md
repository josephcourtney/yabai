# C2 performance attribution

The Q1 comparison at 68b5d90 had seven latency failures, not functional IPC failures. This benchmark is explanatory, not a replacement acceptance gate. The original reference and thresholds remain unchanged.

## Protocol

Four independent clean, signed worktrees: C0 98ce386, C1 ead3304, original C2 68b5d90, timed C2 5709c12. Each executes a forward and reverse round (C0, C1, C2, timed C2; then reverse), with 100 observations per supported mode/domain/round, 200 pooled observations, and a deterministic randomized interleaving of three ID-only query domains and a version-only process control. Minimum gap 30 ms; quiet logging (unlike the original verbose comparison). Identical inert config, no explicit layout mutation, no installed service changes, no scripting-addition loading, Dock restart or SIP changes. Verify running executable and signed binary provenance before and after blocks, match configuration and counts; mismatched workload aborts. Counts are not a full desktop identity or background load match. Record read-only SA status at each stage; the old payload may be present, but no SA mutation is exercised.

Modes:
- CLI: process creation through reply collection; same scope as original gate.
- Version control: process creation, initialization and trivial version output; proxy, not exact startup cost of a query.
- Raw legacy socket: connect, send, first byte, EOF and total; no process startup. Available on all four revisions.
- Raw framed socket: same timing, on C2 and timed C2.
- Timed read-only socket: special reserved prefix accepted only for exact ID-only queries. Same UID restriction, bounded framing, six monotonic nanosecond timestamps in a fixed 56-byte trailer following the normal framed reply. Owner timestamps are before command handling and after reply formatting/flush, before signaling worker completion. Differences yield admission/read/validation, queue wait, owner execution including serialization, worker resumption, and reply-write duration (kernel acceptance, not client receipt). Excludes accept backlog before worker entry, trailer/close, and owner work after completion signal. External total includes all. Untimed ordinary responses remain wire-compatible. The extra clock reading on worker entry and extra fields can perturb timed-build performance, so compare it separately to unmodified C2. C0/C1 do not contain internal phase timestamps.
- No subtraction of independent quantiles as an exact decomposition. Compare raw and CLI distributions, check launch controls, then use timed phases to localize recurrent long delays. Keep all observations and per-round summaries. 100 per round means p99 is second largest; even 200 pooled tail samples are noisy. Repeated independent quiet measurements can establish reproducibility, not prove causation from one run.

## Run

Stop your own foreground yabai or existing service, close Scroot, leave desktop idle and topology unchanged. From the clean qualification worktree at the current candidate branch:

    just c2-attribution ~/code/yabai-c2-attribution /tmp/yabai-c2-attribution.json

The two paths must be new. The harness creates detached worktrees, builds and signs all four with the existing just build recipe, launches only its own foreground subprocesses one at a time and stops only those child processes. It never changes the original worktree, launches user hooks, installs services, or loads SA. Accessibility approval may be needed for new executable paths. On any failure, a partial private JSON is saved and the currently owned child is stopped. Worktrees are intentionally retained for inspection, not automatically deleted. Resume support accepts an existing workspace and incomplete report, verifies all four original build hashes, validates each completed block's schedule/counts/configuration/summary, retains completed blocks, archives the interrupted block separately and restarts that block in full. A new output is mandatory; the original report remains intact. Resuming spans sessions and does not retroactively control background load. No native benchmark has been executed by the assistant.

Supply the report. The original Q1 gate remains failed until a separately matched comparison satisfies the original limits; attribution results do not automatically promote C2. Actual SA execution and other C1/C2 design blockers remain outstanding.

## Preliminary interrupted run

All four native signed builds and 116 Python tests passed. Five complete blocks (5,000 samples) and 54 incomplete C2 round-two observations; desktop count changed mid-block during normal computer use. First-round CLI medians C0/C1/C2 (ms): display 16.157/17.478/20.890, Spaces 16.695/17.778/22.374, windows 17.170/18.145/22.498, version 15.683/16.800/19.358. Legacy median displays 0.153/0.166/0.152, Spaces 0.763/0.940/0.829, windows 1.389/1.231/1.192. C2 framed medians 0.135/0.829/1.147. C2 timed pooled 600 requests: 40 of 43 requests exceeding 5 ms spent over half total in owner execution; this wall time includes scheduling and external API waits. Largest timed query 53.297 ms (queue 14.946, owner 32.397). Admission/worker/socket-write typical costs are microseconds. Stable raw medians but variable tails; no reproducible transport regression established. Complete reverse C2/C1/C0 under quiet conditions, retaining original evidence; the resumed run is exploratory because early blocks were not guaranteed idle. Then assess original matched performance gate separately; do not change thresholds or claim Q1 acceptance.

    just c2-attribution-resume ~/code/yabai-c2-attribution /tmp/yabai-c2-attribution.json /tmp/yabai-c2-attribution-resumed.json
