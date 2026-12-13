# O8 offline diagnostic replay · 2026-12-13

The [replay helper](../scripts/diagnostic_replay.py) consumes one private
schema-1 observation, incident or reduced replay fixture. It calls the
existing passive diagnostic decisions with recorded inputs. It cannot
contact the daemon, reconstruct unrecorded effects, issue window commands
or emulate macOS. The [O7 inspector](o7-history.md) handles exact model
checkpoints and deltas separately.

## Commands

```sh
python3 scripts/diagnostic_replay.py observation.json
python3 scripts/diagnostic_replay.py observation.json --fault late-read
python3 scripts/diagnostic_replay.py incident.json --fault duplicate-event
python3 scripts/diagnostic_replay.py incident.json --extract ./private-replay
```

Successful replay returns 0, including when the checker finds candidates.
Unobservable decisions return 1. Invalid input, wrong fault family,
missing positive controls, unsafe paths and refused extraction return 2.
A retained event interval can be incomplete. Inspect the loss counts,
completion flag and explicit uncertainties even when replay succeeds.

## Decision paths

| Source | Actual implementation exercised | Injected faults |
| --- | --- | --- |
| Observation | O7 checkpoint validation, external `diagnostic_capture.compare` and its AX/CG and geometry predicates when applicable | `observer-timeout`, `cg-partial`, `ax-denied`, `late-read`, `reused-window` |
| Incident | O7 mark validation, O5 `diagnostic_stream.Feed.sample` and cursor page validation, O7 delivered-order and clock checks, O6 retained event percentiles | `drop-event`, `duplicate-event`, `swap-events`, `regress-clock` |

The observation adapter keeps its bracketing observations separate and
ignores any stored comparison verdict. Denied AX can leave positive CG
evidence. No missing observation proves absence or geometry convergence.
The event adapter uses sequence order, including when times are equal.
The fake ring floor is the first retained incident row. Its simulated
overwrite count describes only that interval. No wall-clock sleeps,
sorting or fabricated snapshots fill gaps. The known mark is the only
state checkpoint in an incident. Timing records alone cannot establish
the state after the mark or causation.

Each fault first executes the unmodified decision. An invalid baseline
cannot serve as a passing injection test. A regression from a zero initial
clock would be impossible using unsigned timestamps. A review caught an
early fixture allowing that precondition failure to look like a detected
clock fault. The adapter now checks it before entering the detection
path, injects into a delivered page and distinguishes refusal from an
observed discontinuity. Tests cover both outcomes.

## Fixture extraction and bounds

Extraction selects only numeric fields required by these paths, normalizes
session identity, retains the finite AX outcome when present and replaces
event names with generic labels except for the mark. It removes user text,
original comparison results, extra app details and unrelated metadata.
Recorded IDs, geometry and timing are still sensitive. A replay fixture
contains the reduced inputs, assumptions and a SHA-256 integrity check.
The digest does not authenticate the writer. Reduction is refused if the
recomputed decision changes, including when an omitted field revealed an
intervening model change. This is decision-specific reduction, without
a claim of global minimality.

O7 private file checks limit input to 4 MiB. Each observation source is
limited to 1024 rows. The incident caps are 512 prehistory and 256
posthistory rows. O5 delivers at most 256 rows per page. Export uses
the existing exclusive private writer and its 0700 directory, 0600 file,
64-file, 4 MiB per file and 64 MiB total limits. No captures are deleted.

## Evidence and open work

```sh
uv run --no-project --isolated --with-requirements requirements-test.txt \
  --with-requirements requirements-dashboard.txt python -m pytest -q \
  tests/test_diagnostic_replay.py tests/test_diagnostic_history.py \
  tests/test_diagnostic_console.py tests/test_diagnostic_capture.py tests/test_diagnostic_stream.py
```

107 tests passed, including 17 replay tests. Synthetic controls witnessed
the actual comparison call, three cursor pages, tied timestamps, malformed
evidence, fault rejection, private round trips and changed digest refusal.
Tests forbid the replay adapter from invoking live commands or connecting
to the stream. Tested Git blobs were
`5d224bacfc5da0226c1dd2fdf8959bfd313f36d1` (helper) and
`db99c0828c67654db23249fbac180042097cdada` (tests).

This increment covers diagnostic decisions only. Real archived incident
qualification, normalized production event dispatch through fake OS
adapters, effect settlement replay and the later shared planner remain
open. No native or performance qualification was performed.

## Visibility records after 7155d64b

[O02](o02-visibility.md) comparison now survives offline fixture extraction. The reduction retains numeric Space lists and frame pairs, typed owner eligibility, flags, active Space and effect state, and the observer status from a fixed list. It drops titles, arbitrary debug fields and connection identifiers. Replayed visibility scope is part of the decision comparison. Partial reads, changed generations, late reads and incomplete CG observations cannot establish a hidden-Space discrepancy.

The original reducer failed nine controls. All 26 replay cases passed after the change, including a 512-Space user list, multiple memberships, sticky and possible PiP exemptions, incomplete coverage and rejection of out-of-range or unsafe inputs. Only synthetic evidence was used.
