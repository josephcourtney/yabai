# O7 offline history inspection · 2026-12-13

The [history inspector](../scripts/diagnostic_history.py) reads saved
schema-1 data and prints JSON. It does not open IPC, look up live identifiers,
run a daemon or replay effects. This increment follows [O6](o6-console.md).
The [offline dashboard](o6-console.md) supports direct revision navigation. Periodic checkpoint persistence and native incident qualification remain open.

## Inspection

Supply ordered owner-only regular files from a single daemon session.
A direct snapshot envelope, management export, observation pair or incident
export contains at least one model checkpoint. A bare event history has
none. An optional revision selects that exact state. Without one, selection
defaults to the latest retained checkpoint.

```sh
python3 scripts/diagnostic_history.py incident.json
python3 scripts/diagnostic_history.py earlier.json later.json --revision 124
python3 scripts/diagnostic_history.py earlier.json later.json --compare 120 --revision 124
```

Exit 0 means a retained state or valid endpoint comparison, even if the
observed model contains structural violations. Exit 1 means a partial or
unobservable result. Exit 2 refuses malformed, mixed or ambiguous input.
Output can include complete internal window and geometry records. Keep
terminal logs and redirected JSON private.

## Evidence semantics

- `load(path)` rejects symlinks, nonregular files, foreign owners, shared
  permissions, duplicate JSON keys, nonfinite numbers and inputs above
  4 MiB. Processing is capped at 32 records and 16 MiB of canonical JSON.
  Comparison details stop at 128 entries per category and signal clipping.
- `checkpoints(record)` extracts normalized envelopes. An observation's
  before and after states remain separate. A management history has its
  own sequence space and cannot advance the general recorder watermark.
  A quick mark captures the snapshot before appending the mark, so its
  event ID must equal the captured sequence plus one when present.
  Incident context preserves reported losses, completion and up to four
  neighboring events on each side. Proximity does not establish cause.
- `reconstruct(records, revision=None)` validates the entire chain, including
  data after the requested revision. It returns an outcome, checkpoint or
  null, retained revisions, coverage gaps, incident context and the first
  retained structural issue. Data with the same revision is ambiguous and
  rejected, even when one observation appears to match. A legacy checkpoint
  without a sequence has a null watermark. The next known cursor cannot
  regress behind the last known value. No event, elapsed time, count or
  absence of intervening evidence supplies a missing state.
- `compare(before, after)` matches windows by PID, application generation,
  window ID and window generation. Reuse produces separate only-before
  and only-after entries. A revision gap permits endpoint differences
  without inferring intermediate changes. Topology epoch changes,
  truncation or broken tree links prevent a structural comparison.
  Node references resolve to Space and root-relative paths to avoid
  treating snapshot array order as identity. The independent tree pass
  detects invalid references, cycles, conflicting parent links, duplicate
  leaf membership, orphan nodes and disagreement with the captured map.
  It cannot verify unrecorded map values or actual WindowServer membership.

## Delta contract

`delta(before, after)` derives a local `snapshot_delta` only from adjacent
complete retained revisions in the same session and epoch. It copies target
metadata and replaces changed windows, views and nodes as whole sections.
`apply_delta(base, change)` checks canonical SHA-256 digests of both
envelopes, validates the reconstructed structure and reproduces the delta
before returning a detached copy. Hashes detect mismatches, without
authenticating an untrusted writer. The daemon does not emit these deltas.
To derive one locally, provide the base and target revision explicitly.

```sh
umask 077
python3 scripts/diagnostic_history.py a.json b.json --delta 120 --revision 121 > change.json
python3 scripts/diagnostic_history.py a.json change.json --revision 121
```

## Offline evidence

The first cycle fixture also contained a conflicting parent link, which
the independent pass correctly reported before the cycle. The refined
fixture isolates the cycle and checks the invalid-reference outcome.
No validator was relaxed. Thirty-one history tests include malformed
chains, generation reuse, missing revisions, untrusted evidence, digest
tampering, event gaps, legacy marks and exact differential recovery of
all 30 states from a seeded chain.

```sh
uv run --no-project --isolated --with-requirements requirements-test.txt \
  --with-requirements requirements-dashboard.txt python -m pytest -q \
  tests/test_diagnostic_history.py tests/test_diagnostic_console.py tests/test_diagnostic_capture.py
```

59 tests passed with synthetic input. Tested Git blobs were
`ebcd486d4e8b08567dd10c469f3d9d2c19f03e7e` (inspector) and
`003933195592c416a04bc2e0070583f62131e1e7` (history tests).
No live incident or production behavior is qualified by these results.

## Incident recording continuity

The ten-second deadline can elapse even if recording is disabled and then re-enabled between rows. The owner now records two additional booleans on the existing incident. `post_profile_changed` tracks any change before the deadline. `post_recording_interrupted` tracks a switch to off. The console flags interrupted collections as partial. History and reduced replay retain both fields, with unknown coverage for older records. Stable profiles still have different coverage, and neither field establishes uninterrupted delivery, prehistory coverage or a cause. The slot count and explicit clearing policy are unchanged.

The diagnostic smoke now persists the report before clearing the disposable process's slot. It checks the session, mark ID and event anchor, retained order, completion, private readback and cleared status. A changed or unknown recording profile during the manual control fails the run. Natural incidents can legitimately span changes between screening blocks. No extra requests occur inside the measurement blocks.

Portable simulated-clock checks cover no-op, profile change, disable and re-enable, and a change at the exact deadline. The prehistory copy also stops after its bounded count when a mark lands at UINT64_MAX. This addresses a wrapping loop at the last sequence only. A recording session spanning a full counter rollover remains unsupported. The isolated IPC fixture initially lacked ipc_query_cases.inc in its temporary copy. After restoring that fixture dependency both adapters passed, including immutable incident output after owner clearance. The smoke suite passed 44 synthetic controls including session substitution, an unfinished mark, recording gap, wrong anchor and failed clear. No live smoke was run.
