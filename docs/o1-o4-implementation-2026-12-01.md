# Diagnostic foundation candidate — 2026-12-01

Source implementation, not native qualification. C2 attribution completed across 8 blocks / 7400 observations after interruption. C2 retains the original failed Q1 comparative gate. C1/C2 functional offline and read-only tests passed; do not install/load SA or promote main. The attribution run spans sessions and older SA acceptance differs. No transport redesign or threshold adjustment.

## Initial increment

- Default off; independent --diagnostic startup, runtime --profile off/minimal/standard/trace. Trace currently aliases standard; no category selection.
- Single owner ring 4096 records with sequence and monotonic time, dispatch wall/thread CPU/wait, queue counters; timestamps carried on queue items. Revision is a dispatch sequence, not a precise mutation counter. Epoch covers display/Space events. No event arguments/pointers/titles.
- Selected AX copy and SLS inventory spans; no call behavior change. 50 ms event wall threshold marks one bounded in-memory incident; no implication of a functional violation. Structural checks every 5 s in standard/trace; manual --check all/structural; no repair.
- Normalized owner-captured windows, views and tree links (local indices); caps 1024 windows/128 views/512 nodes/depth64. Cached frame is not independent observed geometry. Truncation explicit. Structural check covers cycle/shared node, reciprocal parent, child pairing, count and order. No dangling-pointer proof. No semantic membership or geometry verdict yet. Owner JSON formatting bounded but not offloaded.
- --mark, --incident, --clear-incident, --history, --snapshot, --status, --statistics. One retained incident with 512 pre/256 post records and 10 s deadline; overflow explicit. No disk I/O on owner; persistence and asynchronous external observer integration still pending. Mark text intentionally not accepted until annotation storage exists.
- Event type integers currently source enum, API codes in diagnostics.h; schema not stable beyond this candidate. No raw pointers, titles, paths, URLs, command bodies or environment captured.
- Unqualified: native compile, on/off overhead, AX/SLS API timing coverage, observer correlation, independent eligibility, trigger-specific convergence, incident deduplication/retention, runtime profile resource limits, dashboard. Q2 remains open. O1–O4 checkboxes remain unchecked.

Local offline: just test-local; just build; just qualify-preflight. Foreground: just run-diagnostic. No automatic service/Dock/SA changes.


## Second increment

External one-shot public CG visible-window ID/PID/frame and bounded AX application counts, with explicit unavailable SLS, inaccessible/partial scope and hard subprocess deadline. Bracket by adjacent same-session snapshot revisions and monotonic times; reject stale observations, no inferential eligibility or geometry convergence verdict. Candidate discrepancies only. Private atomic 0600 exports in 0700 directory, cap 64 files / 64 MiB / 4 MiB each; refuse full retention, no automatic deletion or upload. No independent observer worker scheduling or full SLS/membership adapter yet. CLI --ipc-profile -m ... emits timings to stderr for successful complete replies (not process launch or dyld; external wall remains required). CG display calls, selected AX/SLS spans. Owner structural recording remains finite but native overhead unmeasured. Off-owner JSON serialization, periodic independent observers, trigger-specific convergence, reliable identity generation, native AX/SLS coverage, async writer/dedup and O4 geometry remain outstanding. 


## Third increment and offline evidence

Recorder fixture compiled and ran on Linux with clang -O2 -Wall -Wextra -Werror, and separately with ASan/UBSan. Exact Git blobs: recorder header 665faca814bd3c433b967fb54c75cc61e21ff4f2; portable fixture d63dad87b0ea1ae607077cf918ebd8dec0e8eed4. Wrap, cursor, bounded pre/post incident and deadline assertions passed. This is not native daemon qualification.

Instrument both display-space inventory calls, AX setters and notification subscription result. Capture raw tree area/zoom indices/padding/gaps, cached frame, learned minimum and last live submitted frame separately; do not assert feasible geometry or settlement. Structural checks triggered at relevant owner boundaries (250 ms throttle) in standard/trace; periodic check remains 5 s. External foreground watcher serializes CG-only lightweight probes and 60 s full AX/CG probes; stale revision/transition rejects, preserves candidates with rate limits and explicitly exports completed incident without clearing it. Writer lock serializes quota enforcement and accounts for abandoned temporary files. Observer cannot establish independent SLS membership, AX ID matching or raw-to-feasible geometry. Incident slot remains single bounded slot; automatic incidents may be suppressed while occupied. No automatic repair, no promotion, no service/SA mutation.


## Local checkpoint

Python observation/export tests: seven passed on Linux, exact blobs script 3c16eae74477ba67bc6a61c74856aefb7615d83e and tests 51d0515ed61e37ed2918d97c08e48f5bf1c7d4ae. Native daemon and observer build and runtime are pending. Read-only smoke now checks default off, invalid commands, profiles, bounded history/sequence, structural result, manual mark and private export, independent observer, client phase output, and unchanged production config/counts using a disposable candidate daemon. It preserves naturally triggered incidents before clearing the test slot. Short profile samples are screening only, not Q2 acceptance. It never installs or loads SA, or changes launchd. Use a quiet desktop; if topology changes the comparison is incomplete. Native qualification should be run before extending further into private API adapters or modifying query behavior.

    just test-local
    just build
    just build-diagnostic-observer
    just diagnostic-native-qual /tmp/yabai-diagnostics-native.json

Status after this increment: O1–O4 implementation partial; no planned batch or Q2 checkbox closed. Event/API records now include stable human-readable source names. 
