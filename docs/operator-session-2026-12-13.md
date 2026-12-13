# Controlled GQ1–3 and RQ session · 2026-12-13

Source review on `feature/r1-registration-recovery-20261211` at `61ca5033`. The procedure incorporates the following launcher changes and requires a fresh build. No live launcher, probe, daemon, UI input or capture ran for this review. Earlier [preflight refusals](integration-2026-12-13.md), [Zen findings](interactive-qualification.md) and [failed RQ trials](registration-recovery-2026-12-11.md) remain evidence for their original builds only. Never use a historical PID or Space ID.

**Do not launch on the ordinary desktop.** Even the inert [qualification config](../scripts/qualification.yabairc) starts with management on. [Startup](../src/yabai.c) imports windows before the launcher can check the disposable Space. An empty test Space alone cannot isolate unrelated work. The same issue applies to a temporary inventory daemon.

## 1. Operator prerequisites and build

The operator chooses an unlocked disposable macOS login or test machine, with no personal windows or browser profiles in use. Arrange a quiet session with no running yabai instance, service respawn, Scroot, borders or competing input automation. If another daemon exists, leave it alone. Only its owner can arrange a separate maintenance window or alternate host. Process checks can also see other logins. Keep a controlling terminal on another display when possible. Have an empty, unlabeled user Space on a stable nonmirrored display. Use a separate Space for the terminal on a single display. Leave Displays have separate Spaces enabled. Use a non-root login, installed Zen at `/Applications/Zen.app`, Python 3.11+ for `hashlib.file_digest`, just, uv, the Apple toolchain and a usable development signing identity.

Never install or replace the production daemon, run personal startup configuration, load a scripting addition, inject or restart Dock, change SIP, alter keyboard shortcuts, grant permissions automatically, move or delete ordinary windows or Spaces, or upload evidence. No activation of a service is part of cleanup. If permission changes are needed, stop and let the operator decide separately in System Settings. Keep the candidate and helpers fixed throughout.

From the repository root verify the intended commit and a clean checkout. Stop on a failure or unexpected input. Use a clean shell without personal hooks or exported `YABAI_QUAL_*` overrides. The Python launchers clear inherited qualification flags and set `YABAI_QUAL_NO_PROMPT=1`. The two recovery recipes each enable only their own lease. Run the commands individually. `just build` replaces the checkout's generated `bin` directory, so keep evidence elsewhere and ensure no process uses those artifacts. Build helpers **after** the daemon.

```sh
git status --short
git rev-parse HEAD
python3 --version
just test-local
just build
just build-qualification-suite
just verify-qualification-suite
git status --short
umask 077
session=$(mktemp -d /private/tmp/yabai-operator.XXXXXXXX)
```

Confirm the session directory exists and is private before using it. Record provenance there. The daemon stamp checks tracked changes and daemon bytes. The suite recipe requires fresh helper paths, checks untracked files, verifies signatures and records all five executable hashes and platform details. Repeat `just verify-qualification-suite` before each group and after the session. Compare against the private copy. This local record cannot attest to the signer or exclude races during execution. The fixture-only report has no daemon stamp.

```sh
cat bin/qualification-suite.json > "$session/suite.json"
cat bin/qualification-build.json > "$session/build.json"
shasum -a 256 bin/yabai bin/qualification-ui-driver bin/qualification-capture \
  bin/FloatQualification.app/Contents/MacOS/float-fixture > "$session/sha256"
codesign --verify --strict bin/yabai
codesign --verify --strict bin/qualification-ui-driver
codesign --verify --strict bin/qualification-capture
codesign --verify --strict bin/FloatQualification.app
just qualify-preflight
just qualification-ui-probe
```

Require the intended signing identity from the build, matching commit and hashes, no existing daemon, and both `ax_trusted` and `event_post_allowed` true for the driver. Preflight now checks Scroot and borders. Require the separate `Candidate Accessibility: trusted` line. After build provenance checks, preflight runs the candidate's [nonprompting trust probe](../src/yabai.c) with a five-second timeout. The UI driver probe cannot establish daemon trust. The controlled startup path checks trust again without requesting a prompt. Unexpected prompts invalidate the run. A 30-second WindowServer log count is context only.

Screenshots are **off by default** and explicitly disabled in the commands below. Only after separate informed consent to fixture-window pixels, run `just qualification-capture-probe`. Require `supported` and `authorized` true before replacing `--screenshots off` with `--screenshots window` on that approved run. No display or all-display scope. Missing authorization leaves GQ2 open. Keep raw logs, titles, manifests and images private even on failure.

## 2. Daemon-free Zen fixture

Identify the CG display number from the driver's display list. The following filters out the unrelated window inventory before printing. Set `display_id` in this shell to the selected positive decimal CG ID.

```sh
./bin/qualification-ui-driver desktop | python3 -c 'import json,sys; print(json.load(sys.stdin)["displays"])'
just qualify-zen-fixture "$session/fixture" --display-id "${display_id:?}" --screenshots off
```

Each interactive recipe includes explicit UI authorization. Run only in the agreed session. While preparing, select the disposable empty Space, place the pointer on its display, and leave the keyboard and mouse untouched once ready. Optional `--audible` uses spoken progress if the terminal cannot remain visible. The default stable interval is one second, followed by a conditional 15-second countdown within a 120-second preparation deadline. Do not bypass readiness or use external delays. The independent fixture checks display geometry, ordinary CG windows and pointer location. It cannot identify the persistent Space ID. The operator must recognize the intended desktop.

Require `passed`, independent AX/CG observations of the base and ordinary new window, both actual tab detachments preserving prior identities and matching local titles, exact closures, final pair, and verified cleanup and packaging below. A wizard, redirected launch, missing native action, ambiguous tab or wrong display invalidates this path. Never click through or substitute another creation. A fixture-only failure blocks the managed Zen step. RQ uses an independent AppKit fixture and can proceed after a clearly isolated Zen-only failure and verified cleanup.

## 3. Establish current Space identity

Use a current trusted mapping if available. The UI driver reports display IDs only. If the mapping is missing and startup has been authorized in the isolated session, run `just run-diagnostic` in the foreground in the first terminal. In a second terminal in the same checkout require `just qualify-running` to pass before issuing these read-only inventory requests.

```sh
./bin/yabai -m query --displays
./bin/yabai -m query --spaces
```

Match the CG display `id` to its display `index`, then to the Space's `display`. Record the Space's distinct `index` and persistent `id` as positive decimal shell variables `space_index` and `sid`. Require the intended empty, unlabeled, nonfullscreen Space of type float or bsp. If ambiguous, stop. End **only** the foreground inventory command with Ctrl-C in its own terminal. Require a fresh `just qualify-preflight` before any managed trial. Do not attach to an existing daemon. Repeat inventory if the topology changes. Never derive a persistent ID from an index.

## 4. Managed trials

Before each trial verify initial isolation, unchanged inputs and a fresh output name. Recheck `just qualify-preflight` and `shasum -a 256 -c "$session/sha256"`. The runners start a fresh inert-config daemon **before** preparation. Select the designated Space during preparation and give it focus. For RQ the entire target display must be clear of ordinary windows. Use the empty desktop there to focus it if required. The runners may temporarily set BSP and a fixture-specific label only on the authorized Space. The preselected Zen backend avoids automatic Space navigation. It relies on operator selection and does not accept a display ID.

```sh
just qualify-zen-auto "${space_index:?}" "${sid:?}" "$session/managed" \
  --focus-backend preselected --provision-empty --exercise-recovery \
  --require-feasible-layout --screenshots off
```

Require baseline asynchronous observer admission, exact ordinary identity before navigation, both detachments, two retained identities after closure, title-worker progress, AX/CG/cache and BSP agreement, zero structural faults, and `observed_fit` at every reported geometry phase. Inspect creation paths separately for prepared baseline (5), ordinary and first detach (1), then exact second-detach suppression and recovery (3) within the 20-second lease. Require matching PID, application generation, Space, suppressed/recovered ID and asynchronous retirement. Missing prepared paths can leave coverage open even on successful exit. This minimal route yields at most `passed_partial_coverage`. A separate round trip with two authorized disposable Spaces and a verified navigation backend is still outstanding.

Run RQ1 independently. Inspect its complete evidence and cleanup before RQ2. The two commands below are **separate decisions**. Never chain or retry automatically.

```sh
just qualify-registration "${space_index:?}" "${sid:?}" "${display_id:?}" "$session/rq1" \
  --provision-empty --screenshots off
```

Only after RQ1 passes and preflight is again clean, run the recording-off control.

```sh
just qualify-registration "${space_index:?}" "${sid:?}" "${display_id:?}" "$session/rq2" \
  --provision-empty --recording-off --screenshots off
```

For each, inspect the named phase, acknowledged anchor and second creation, `registration_witness`, `registration-history.json`, `observer_retirement` and cleanup. Require ordinary anchor admission and unchanged generation, distinct target, matching nonce titles, independent PID/AX roles and capabilities, exact Space membership and both BSP leaves, matching geometry, and one application generation. The same scoped lease must show suppression and recovery of the target within 20 seconds, creation path 3 and cause `missed`. Require a contiguous ledger without overwrite, matching `qualification_suppressed` count, `missing`, then `ax_found` after both missing and suppression, one `registered`, and no residual candidate. Missing can precede suppression. Ordinary path 1 remains a failed recovery even with perfect geometry. RQ1 standard recording advances. RQ2 starts standard, turns recording off before either window and holds the recorder sequence fixed during the stimulus while the operational ledger advances. Each successful recipe returns `passed_partial_coverage`. [RQ3 and RQ4](rq-harness-followup.md) remain separate.

## Stop and preserve

- Stop the affected sequence at the first unmet guard, permission dialog, service restart, changed identity or topology, foreign window, timeout, unexpected focus, crash or missing stimulus. Let the runner finish guarded cleanup. If safety requires interruption, interrupt the controlling foreground runner once from its terminal, never send shortcuts to the fixture. Avoid repeated interruption during cleanup. Do not force restoration, kill processes by name or silently rerun. Uncertain cleanup or a shared prerequisite failure stops all further trials.
- Check `report.json` and `cleanup.result` even on exit 0. Require verified child exit, no profile references left behind, Space restoration where applicable, and no replacement daemon. Check the target independently for residual windows. Preselected mode records focus after manual selection. It cannot promise return to the terminal. Preserve the exact failure phase, error, startup and diagnostic evidence even when the archive is missing.
- Check `timeline.jsonl`, `environment.json`, `report.html`, `manifest.json` and the sibling `.tar.gz`. Compare manifest paths, lengths and SHA-256 digests with retained files and archive members. Verify private permissions, capture metadata, timestamps, PID/window selection, raw PNG dimensions and mapping when requested. Review dropped records, gaps and redaction locally. Packaging failure now fails the run. An earlier successful phase or manually staged state file can survive this failure. Preserve it for diagnosis and withhold acceptance. Missing or inconsistent evidence blocks the affected claim. Screenshots and approximate SVG overlays cannot replace structural witnesses.
- Record each run's exact commit, binary and helper hashes, OS, Zen version, display mapping, consent scope, result, open coverage and private evidence location. Native permission denial/revocation, interruption, countdown reset, transform and timing controls, other guided recipes and matched performance gates still require focused trials. This procedure alone does not qualify promotion.


## Offline guard verification

The following unit run passed 187 cases with the launcher changes. Synthetic controls covered failed or stale provenance, ambiguous or denied trust and timeout, unavailable or occupied borders inventory, opt-in screenshots, child environments intercepted before launch, and archive collisions across the managed Zen, fixture-only Zen, AppKit registration, staged Zen and layer runners. Collisions left the original archive intact and refreshed failed local manifests. If local writes also fail, even the failure report can be incomplete. The native trust probe and actual desktop behavior still need separate verification.

```sh
d=$(mktemp -d)
UV_CACHE_DIR=.cache/uv uv run --no-project --isolated --with-requirements requirements-test.txt \
  python -m pytest --basetemp="$d/pytest" -q tests/test_qual*.py
```

## Retained evidence check

Run `python3 scripts/verify_qualification.py "$run_directory"` locally after cleanup. Supply the original retained directory beside its same-name archive. Exit zero means integrity checks passed. Read the recorded outcome, cleanup and loss counters separately. Missing timelines or archives fail verification even when intentionally omitted. Preserve the directory on failure.

The writer now checks the manifest inventory and streams the temporary archive back before publication. The reviewer checks private ownership and modes, member names, types, bounds, sizes and digests, report and manifest agreement, timeline framing, scoped capture IDs, intervals, PNG headers and declared annotations. It never extracts an archive. Use it on quiescent local sessions. There is no external signature, protection against concurrent replacement, pixel inspection, independent build authentication, timing or mapping qualification. Review those separately.

Offline checks passed on five original December 11 local RQ pairs (on 163756, 164251, 165423, 165949 and off 170229). The first three recorded failures, the last two partial coverage. Each recorded passed cleanup and zero dropped timeline or capture records. These historical outcomes remain unchanged. Synthetic tests also rejected corrupt or extra archive data, unsafe entries, mismatched outcomes, swapped targets and suppressed publication after forced readback failure.

### Typed permission and completion checks

The shared driver and capture preflights no longer interpret a nonempty string as a grant. UI driver permission checks accept booleans and legacy CF Boolean integers 0 and 1 only. A malformed or missing capability remains unobservable. The Swift screenshot probe requires true booleans and rejects ambiguous display inventories. Duplicate observation fields are refused. Managed Zen, fixture-only Zen, registration and floating checks now announce partial coverage distinctly and require verified cleanup for successful completion announcements. Check report coverage even on process exit zero.

Nine controls initially failed across invalid capture authority and inaccurate completion messages. The qualification suite passed 235 tests after correction. This synthetic evidence cannot establish native permission behavior.

### Driver targeting controls

A synthetic foreground row with unreadable bounds previously exposed the fixture behind it to a click. The driver now requires a bounded, well-formed CG inventory before hit testing and rejects ambiguous AX rows, foreign owners and invalid action arguments before acting. The close control must belong to the same process and focus must still match. All 236 qualification-related tests passed including the sanitized synthetic driver. No input was sent. Observation and dispatch remain separate OS calls, so isolation is still essential.

## Optional two-point fixture inset on 26B123

In Tart, the first RQ1 anchor had cached frame [0,31,1440,788]. The matching CG ID and PID occupied [-1,30,1442,790] on the 1440 × 900 display. The scope guard correctly stopped the test and the runner restored the empty Space. The measurements are consistent with an extra point on every side. The cause remains unproven.

On an explicitly authorized **empty** target only, add `--fixture-inset` alongside `--provision-empty` to RQ or FQ to characterize this condition. The opt-in provisioner requires enabled zero padding and an empty BSP root in the current session. It applies two points on each edge and checks readback and scope. After guarded cleanup it restores zero before restoring the layout and label. A changed, missing or occupied target cannot authorize a padding write. Verify the padding evidence and restored state in the report. This trial cannot qualify original edge-to-edge placement. Do not weaken containment or infer a foreign window is safe from a small coordinate difference.

### Zen split-view control

On Zen 1.24.3b the [guest control](tart-qualification-2026-12-13.md#split-view-control) isolated an interaction with split-view drops. For a separate controlled run append `--disable-split-drop` to both the fixture and managed commands. This sets only the new profile's zen.splitView.enable-tab-drop to false and keeps the same actual tab drag. The default leaves the preference unset. Check fixture_profile_policy in both reports. Never switch modes automatically after failure or use a controlled result as default-profile evidence.
