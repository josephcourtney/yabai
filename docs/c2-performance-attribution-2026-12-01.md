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

The two paths must be new. The harness creates detached worktrees, builds and signs all four with the existing just build recipe, launches only its own foreground subprocesses one at a time and stops only those child processes. It never changes the original worktree, launches user hooks, installs services, or loads SA. Accessibility approval may be needed for new executable paths. On any failure, a partial private JSON is saved and the currently owned child is stopped. Worktrees are intentionally retained for inspection, not automatically deleted. The harness does not resume an existing workspace; use new paths on retry. No native benchmark has been executed by the assistant.

Supply the report. The original Q1 gate remains failed until a separately matched comparison satisfies the original limits; attribution results do not automatically promote C2. Actual SA execution and other C1/C2 design blockers remain outstanding.
