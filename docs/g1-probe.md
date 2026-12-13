# G1 WindowServer size probe · 2026-12-12

[December 13 Tart results](tart-qualification-2026-12-13.md#g1-visible-mismatch) cover controlled guest trials. Host qualification remains open.

[Tart qualification](tart-qualification-2026-12-13.md) records the 9cb25b22 guest build and the first G1 mismatch on 26B123. The ABI remains inconclusive. Subsequent G2 and FQ corrections require fresh combined qualification.

**Status** — The helper resolved the required symbols on macOS 26A434 arm64.
The ABI remains unverified. No real iterator call, window creation, change
to yabai, or production geometry decision occurred in this investigation.
The [earlier WindowServer investigation](windowserver-constraints-investigation.md)
concerns unrelated log attribution. Its pause remains in effect.

## Source comparison

- Christian-SC26/yabai [5c1c0b783982a9ed5c09278fe12f5fb852b8d731](https://github.com/Christian-SC26/yabai/commit/5c1c0b783982a9ed5c09278fe12f5fb852b8d731)
  adds a one-window SLS query and synchronous serialization. The R1
  lineage already declares the query, copy, count, advance and ID operations.
  G1 isolates the new function in a helper. There is no daemon query overhead.
- [92a4c892dc26184160218ab22a2f599fe07d770c](https://github.com/Christian-SC26/yabai/commit/92a4c892dc26184160218ab22a2f599fe07d770c)
  revises the proposed ABI interpretation for an advanced iterator. The
  first two CGSize outputs are frame limits. The third may be historical.
  It must never supply the current frame. The fourth should remain
  untouched. These are hypotheses to check on the exact target build.
- [6b59a780a334c03da9aa2be4505b8af173a994d1](https://github.com/Christian-SC26/yabai/commit/6b59a780a334c03da9aa2be4505b8af173a994d1)
  consumes limits in the tree. Its tests cover split clamping and
  shortfall allocation. [02a5c68279e6ba84dde508acebf0db72d0d243e8](https://github.com/Christian-SC26/yabai/commit/02a5c68279e6ba84dde508acebf0db72d0d243e8)
  describes late publication and [b7913b3377abd213804a179c8e3e9f6f5787724f](https://github.com/Christian-SC26/yabai/commit/b7913b3377abd213804a179c8e3e9f6f5787724f)
  handles nonresizable frames. Zero limits alone establish neither
  resizability nor a fixed frame. G1 records the independently read
  AppKit frame and fixture style separately.
- [5b00a301fcb9988675ccaad58ff36a42a1ac47d8](https://github.com/Christian-SC26/yabai/commit/5b00a301fcb9988675ccaad58ff36a42a1ac47d8)
  adds overflow policy. U11 defers that policy. Per-axis comparisons here
  describe a single observed size. Even agreement on both axes does not
  prove layout feasibility, identify resize steps or establish settlement.

## Evidence

Built from the working tree based on `aaef5410`. Probe source Git blob
`bdba28f53632a087a623f0a5e65420fc9a28d264`, synthetic provider
`acc0ebc2bd586279e88db3efe9a275462c1860a9`, Python controls
`875d515d328daa0329df937a2d47ccc121c8f9be`.

```sh
tmp=$(mktemp -d)
clang -Wall -Wextra -Werror -fobjc-arc scripts/constraint_probe.m -framework Cocoa -o "$tmp/g1"
"$tmp/g1" --capabilities
python -m pytest -q tests/test_constraint_probe.py
clang -Wall -Wextra -Werror -fobjc-arc -O1 -g -fsanitize=address,undefined \
  tests/native/constraint_probe.m -framework Cocoa -o "$tmp/g1-synthetic"
"$tmp/g1-synthetic"
```

The lookup executable SHA-256 was
`f5a77896f8045b188634a358fc3356e20ddc7431977e49684f706e7e4ef8390a`.
It reported `symbol_present=true`, `dependencies_present=true`,
`observations=[]` and `abi=unverified`. Four pytest tests passed.
The ASan/UBSan synthetic executable SHA-256 was
`9e972a391eb172b8f2f2a4286660507ad531a4252058cb19d94413bf2d82f85a`.
It emitted all 16 scenarios without a sanitizer diagnostic.

The controls exercise a successful query, missing symbol, failed query
and iterator, nonunique result, failed advance, wrong ID, altered guard,
unexpected fourth write, partial write, reversed limits, unpublished
limits, independent fixed size, nonfinite and negative values, potential
unlimited sentinels, and mixed axes. Nonfinite values become JSON null
with an invalid state. Only exact 100000 and DBL_MAX upper bounds are
marked as unlimited candidates. Unrecognized large values stay unknown.
The third output is checked for writes and excluded from geometry.

## Next native gate

After source gates and operator isolation, record the helper digest, OS
build and architecture. In a disposable macOS session only, use a supervised
subprocess with an external timeout and private output to run
`"$tmp/g1" --verify-fixture EXACT_BUILD` with the previously checked build.
It rejects mismatched builds and arbitrary window IDs. Only exact-build
fixture modes call the private function. The original mode uses two asymmetric min/max
controls and a fixed control on its own unshown windows. It does not
order windows front, activate the app, enumerate desktop windows or issue
AX effects. The process has a five-second alarm. Stop after the first
mismatch, refusal, timeout or crash and retain the result. Guards cannot
make an unknown calling convention safe inside a daemon.

Even a fixture match would cover only the observed controls. Additional
independent coverage is required for delayed publication, unlimited
sentinels, System Settings, Activity Monitor, terminals, native tabs,
inaccessible targets, generation/freshness rejection and overhead.
Integration into immutable owner snapshots, requested versus feasible
geometry and G2 are still pending.

## Supervised operator trial

From a clean checkout in a trusted shell, `python3 scripts/qualify_constraints.py --directory "$session/g1"` compiles a fresh helper and checks symbols only. Use the private session directory in the [operator procedure](operator-session-2026-12-13.md). Verify the result, architecture and exact build against the machine. No acceptance follows from symbol resolution.

Only in the arranged disposable login with no daemon, competing automation or personal work, after preflight and before launching any other fixture, the operator may run the following once. Supply the independently reviewed build string from the preceding inspection as EXACT_BUILD. Do not select a target WID.

```sh
python3 scripts/qualify_constraints.py --directory "$session/g1" --disposable-fixture EXACT_BUILD
```

The supervisor compiles the same tracked source in a private temporary directory. It fingerprints the source and executable, checks isolation before and after the fixture, limits each child to seven seconds and 64 KiB, and validates all three observations against independently encoded controls and the host. The executable is transient. Each invocation writes an initial private receipt and a final JSON report referencing its basename. Preserve both, including any failure, separately from UI evidence. An initial receipt alone means incomplete. Exit 1 from the helper preserves its bounded JSON for inspection. There is no retry. A crash or timeout may provide no rows. Even a matched fixture remains local to that build and those controls.

The supervisor was tested against fake reports and short shell subprocesses, including changed identity, invalid bounds, failure output, crash and timeout adapters. The combined constraints and diagnostic run passed 328 tests with Textual. No private ABI call or AppKit fixture ran.

## Publication control after 26B123 mismatch

The [immediate unshown fixture](tart-qualification-2026-12-13.md) reported four zero limits. A separate timing hypothesis is that a pending AppKit update has not run. The opt-in `--after-run-loop` argument requires the exact-build `--disposable-fixture` gate. It schedules a run-loop witness and services default mode for 250 ms before taking a single observation of each owned unshown window. It checks elapsed monotonic time (at least 200 ms), window identity, visibility, style and AppKit limits. The original five-second alarm, outer timeout, output guards and stop-on-first-mismatch rule remain in force. Never use it as an automated retry. Immediate and delayed observations are distinguishable in the retained report. Neither can establish visible-window publication. The guest source copy passed 31 focused tests including delayed, early, missing and wrong-mode controls.

At [9152123 on Tart](tart-qualification-2026-12-13.md#deferred-publication-and-guarded-drag-on-9152123), the witnessed delay left all four limits unpublished. Do not retry either unshown condition on that build. A visible-window trial requires the separate scope below. Keep geometry consumers disconnected.

### Visible publication experiment

Only in a disposable single-display login with an independently verified empty desktop, preflight and the same exact-build symbol check, use `--disposable-fixture EXACT_BUILD --after-run-loop --show-controls` in a separate session. Do not run this automatically on failure. This changes the presentation of the same three controls. Accessory activation policy must succeed. Each control ignores mouse input and is centered within the visible display and ordered front without activating the application or posting input. Its frame must remain unchanged and contained at both checks. Before showing a control the helper checks the on-screen CG list for absence of ordinary windows. It checks the sole ordinary window's PID, ID and AppKit visibility on both sides of the one-shot read. It closes its own window and requires an empty inventory before proceeding. No pixel capture or external WID selection. The supervisor requires the visibility bit and delayed run-loop timing on every successful row. Independently check cleanup after exit even on failure. This cannot establish publication for arbitrary applications.
