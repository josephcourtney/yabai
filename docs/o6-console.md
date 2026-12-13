# O6 attach-only diagnostic console · 2026-12-13

First external client increment. It cannot launch a daemon, change service
state, run configuration, issue window/Space commands or request screenshots.
Closing the console leaves the daemon and any independently started
[O5 broker](o5-stream.md) alone. Recording stays unchanged unless explicitly
selected. The only daemon writes are a quick mark and a diagnostic profile.

## Use

From the repository root, choose the executable already running. The
finite CLI uses Python 3.10+ without a dashboard dependency. The interactive
client adds Textual in an isolated environment.

```sh
python3 scripts/diagnostic_console.py --binary ./bin/yabai --view overview
python3 scripts/diagnostic_console.py --binary ./bin/yabai --view windows --filter '"id":9433'
python3 scripts/diagnostic_console.py --binary ./bin/yabai --view timeline --filter WINDOW_CREATED
uv run --no-project --isolated --with-requirements requirements-dashboard.txt \
  python scripts/diagnostic_console.py --binary ./bin/yabai --ui
```

IDs are illustrative. Add `--socket PATH` to the UI for an existing O5
broker, and `--directory PATH` to allow explicit private export. No broker
is needed for finite requests. `--interval` accepts 5–60 seconds, default 5.

| Key | Finite CLI | Purpose |
| --- | --- | --- |
| 1 | `--view overview` | Session, PID, profile, model totals, current capabilities and counters |
| 2 | `--view topology` | Internal Space IDs, layouts, root nodes, gaps and padding |
| 3 | `--view windows` | ID, generation, PID, admission, eligibility, float reasons, cached geometry and layout effect |
| 4 | `--view bsp` | Indexed nodes, links, ratios, zoom, raw areas and stack IDs |
| 5 | `--view timeline` | Newest events first, ring overwrite, subscription gaps and client evictions |
| 6 | `--view incidents` | Retained mark, completeness, pre/post loss and history |
| 7 | `--view performance` | Event wall, wait and CPU nanosecond distributions and queue counters |
| / | `--filter TEXT` | All space-separated terms must match the compact JSON row, ignoring case. Empty clears. |
| Space, r | Repeat a query | Pause or resume presentation, request refresh |
| p | `--profile LEVEL` | Type off, minimal, standard or trace and press Enter to apply. Escape cancels. |
| m | `--mark` | Request the daemon's retained slot only if recording is active and the slot is empty |
| e | `--export --directory PATH` | Export a complete retained incident to an owner-only directory |
| q | — | Quit the console |

Inspect an exported file with `--offline PATH` in place of `--binary PATH`,
optionally adding `--ui`. Offline mode accepts a bounded private incident
file, never contacts the daemon and rejects controls. It displays the
retained snapshot and pre/post events. No interpolation or reconstruction
of unrecorded history is attempted.

## Boundaries

- Live finite requests reuse the existing watchdog's executable/PID check
  around status and compare session IDs on subsequent responses. A missing
  or ambiguous daemon fails attachment. Reconnection replaces the sample.
  Controls revalidate the displayed session before sending. The legacy
  daemon does not offer an atomic session precondition. A concurrent restart
  or timed-out reply may leave an operation unconfirmed. Inspect the current
  state before deciding to retry. The console never retries controls.
- A single UI worker serializes finite refreshes with three-second bounded
  client calls and the capture helper's 8 MiB reply limit. The UI retains
  the last sample on failure. The optional stream reader has an independent
  identity check, a 12-second frame deadline and 5–30 second reconnect
  delays. It retains at most 4096 events and rejects pages over 256 rows,
  rows over 2048 encoded characters and unannounced cursor gaps. Initial
  and replacement snapshots start a new event interval. Pausing freezes the
  displayed sample while the reader continues bounded retention.
- Finite timeline and performance queries use the retained daemon ring.
  Stream mode uses only events since its snapshot or resumed cursor.
  Percentiles use nearest rank on retained event rows, excluding nested
  API spans. They cannot certify a workload. Filtering is local and capped
  at 80 characters. Output is escaped for the terminal and limited to 256
  matching rows, clipping individual rows over 1024 characters.
- Snapshots and status are distinct observations. The client does not infer
  actual Space membership, display visibility, applied geometry or eligibility
  from the internal tree alone. This increment does not yet provide a launch
  preset, independent observer comparison, check execution, effective rule
  inspection, incident annotation, screenshots, detailed reports or replay.
  Native attach/detach, restart, live mark and profile behavior, resource use
  and matched Q5 responsiveness remain unqualified.

## Offline verification

The headless Textual pilot exercised input, pause, filtering, resume,
profile selection, mark/export, disconnection and session replacement.
A synthetic O5 server on a real private Unix socket exposed an intermittent
shutdown timeout in `server.wait_closed()`. Broker task completion now
owns transport cleanup. The original socket test passed after the change.
No real daemon, ordinary desktop or configuration was used.

```sh
uv run --no-project --isolated --with-requirements requirements-test.txt \
  --with-requirements requirements-dashboard.txt python -m pytest -q \
  tests/test_diagnostic_console.py tests/test_diagnostic_stream.py tests/test_diagnostic_capture.py
```

59 tests passed, including six console tests, with Textual 8.2.8. The
ordinary dependency set skips the optional pilot. Tested client blobs
were `9e5f75a01be088cf169a6bed2001db79cdf1c286` (CLI),
`5ba4251871d6a901aeb091308565687b42058644` (UI) and
`b1bde7337c09dd521360f6886fa04f5a92075a89` (tests).

## Offline revision navigation and comparison

The console also accepts ordered private [O7 evidence](o7-history.md) files. Keep terminal output private. This read-only mode opens no daemon or broker connection. The examples assume the named files contain revisions 120 and 124 from one session.

```sh
python3 scripts/diagnostic_console.py --history earlier.json later.json --revision 120 --view windows
python3 scripts/diagnostic_console.py --history earlier.json later.json --compare 120 --revision 124
uv run --no-project --isolated --with-requirements requirements-dashboard.txt \
  python scripts/diagnostic_console.py --history earlier.json later.json --ui
```

| Key | Finite CLI | Action |
| --- | --- | --- |
| b, n | Choose a listed revision | Move backward or forward one retained checkpoint |
| g | `--revision N` | Select an exact revision. The initial default is the latest retained revision. |
| c | `--compare EARLIER` | Compare an earlier revision with the selected one in Overview. Enter on an empty prompt clears comparison. |

Changing revision clears comparison. Comparison rows include focus, active Space, generation-aware window changes, changed views and changed BSP paths. Other views inspect the selected endpoint. The filter applies to rows and leaves warnings visible. An incident contributes events only at its anchored checkpoint. The simpler `--offline` mode still accepts a single incident export under its original contract.

The console loads each file once. O7 checks the full chain on selection and validates local deltas. File count, permissions and canonical byte limits follow O7. Textual runs subsequent reconstruction in a single background worker. No history is persisted by this client. The retained revision list, gaps across the full chain, first observed structural issue, event loss and missing watermarks remain visible when applicable. A missing exact revision yields no snapshot. An endpoint comparison can cross a revision gap without explaining the intervening changes. Truncation, a topology epoch change or invalid tree links prevent structural comparison. The O7 comparison limit is 128 changes per category before the console's row limit.

Finite `--history` returns 0 for a retained checkpoint or available endpoint comparison, 1 for a missing or truncated selection or unavailable comparison, and 2 for refused inputs. Event loss and structural issues are reported separately from checkpoint availability. These outcomes make no claim about current desktop state.

### Verification of the offline integration

At checkout `afda0d31` with this increment, 154 combined tests passed. They include two headless Textual pilots and an isolated Python `-S` console invocation with site packages disabled. The history tests used private synthetic records, including a delta, missing revisions, mixed sessions, repeated revisions, incomplete incidents, invalid trees and topology changes. No live daemon or desktop was used.

```sh
d=$(mktemp -d)
UV_CACHE_DIR=.cache/uv uv run --no-project --isolated --with-requirements requirements-test.txt \
  --with-requirements requirements-dashboard.txt python -m pytest --basetemp="$d/pytest" -q \
  tests/test_diagnostic_{console,capture,stream,history,replay,images}.py
```

## Single window still

The optional [manual terminal flow](gq4-images.md#single-manual-request-from-a-terminal) uses `--still` with a private manual policy and dedicated review directory. It needs no Textual installation. Ordinary inspection and incident exports remain image-free. Buffered and incident capture remain dashboard-only.
