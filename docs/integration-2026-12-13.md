# R1 integration evidence through 4ebadef2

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
