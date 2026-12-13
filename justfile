# yabai development helpers. Run from the repository/worktree root.
set shell := ["bash", "-euo", "pipefail", "-c"]

sign_id := env_var_or_default("YABAI_SIGN_ID", "Apple Development")
config_file := env_var_or_default("YABAI_CONFIG", env_var("HOME") + "/.config/yabai/yabairc")
qualification_config := justfile_directory() + "/scripts/qualification.yabairc"

# List available recipes.
default:
    @just --list

# Run the Python qualification suite with isolated pytest via uv.
test-python:
    uv run --no-project --isolated --with-requirements requirements-test.txt python -m pytest -q tests

# Run the existing native C unit suite locally.
test-c:
    make -C tests

# Full offline/local unit-test gate (no GitHub Actions).
test-local: test-python test-c test-c1-portable test-c2-portable test-o1-portable test-p0-portable test-float-policy test-registration-recovery test-geometry test-native-tabs test-topology

# Portable C2 transport/SA parser and sanitizer fixtures.
test-c2-portable:
    #!/usr/bin/env bash
    set -euo pipefail
    tmp=$(mktemp -d)
    trap 'rm -rf "$tmp"' EXIT
    clang -std=c11 -Wall -Wextra -Werror -O2 -pthread tests/portable/c2_transport.c -o "$tmp/c2"
    python3 -c 'import subprocess,sys; subprocess.run([sys.argv[1]], timeout=20, check=True)' "$tmp/c2"
    clang -std=c11 -Wall -Wextra -Werror -O1 -g -pthread -fsanitize=address,undefined tests/portable/c2_transport.c -o "$tmp/c2-sanitized"
    python3 -c 'import subprocess,sys; subprocess.run([sys.argv[1]], timeout=30, check=True)' "$tmp/c2-sanitized"

# Portable queue stress and ASan/UBSan gate; requires clang, no macOS APIs.
test-c1-portable:
    #!/usr/bin/env bash
    set -euo pipefail
    tmp=$(mktemp -d)
    trap 'rm -rf "$tmp"' EXIT
    clang -std=c11 -Wall -Wextra -Werror -O2 -pthread tests/portable/event_queue.c -o "$tmp/queue"
    python3 -c 'import subprocess,sys; [subprocess.run([sys.argv[1]], timeout=20, check=True) for _ in range(10)]' "$tmp/queue"
    clang -std=c11 -Wall -Wextra -Werror -O1 -g -pthread -fsanitize=address,undefined tests/portable/event_queue.c -o "$tmp/queue-sanitized"
    python3 -c 'import subprocess,sys; subprocess.run([sys.argv[1]], timeout=30, check=True)' "$tmp/queue-sanitized"

# Validate a patch without modifying files.
check-patch file:
    git apply --check --index {{quote(file)}}

# Apply and stage a patch, then inspect its summary.
apply file: (check-patch file)
    git apply --index {{quote(file)}}
    git diff --cached --check
    git diff --cached --stat

# Optimized build, sign, and verify (does not install system-wide).
build:
    make install
    codesign --force --sign {{quote(sign_id)}} ./bin/yabai
    codesign --verify --verbose=2 ./bin/yabai
    @./bin/yabai --version
    @lipo -archs ./bin/yabai
    python3 ./scripts/qualification_build_stamp.py write

# Clean/regenerate embedded scripting addition, then optimize and sign.
rebuild-sa:
    make clean
    make
    just build

# Read-only safety check before starting a foreground qualification daemon.
qualify-preflight:
    python3 ./scripts/qualify_runtime.py preflight

# Confirm the running daemon is this worktree's binary, not Homebrew yabai.
qualify-running:
    python3 ./scripts/qualify_runtime.py running

# Default qualification daemon uses a deliberately inert startup config.
# The user's yabairc can register Dock hooks or launch external processes.
run: qualify-preflight
    env -u YABAI_QUAL_RECOVERY -u YABAI_QUAL_REGISTRATION -u YABAI_QUAL_STARTUP_TRACE YABAI_QUAL_NO_PROMPT=1 ./bin/yabai --verbose --config {{quote(qualification_config)}}

# Explicit opt-in: execute normal user yabairc, including arbitrary hooks.
# Not suitable for isolated regression qualification.
run-user-config: qualify-preflight
    @printf '%s\n' 'WARNING: executing user yabairc; Dock and topology hooks may run' >&2
    ./bin/yabai --verbose --config {{quote(config_file)}}

# Read-only daemon checks that do not require an injected Dock payload.
smoke: qualify-running
    @printf 'Displays: '; ./bin/yabai -m query --displays | jq length
    @printf 'Spaces:   '; ./bin/yabai -m query --spaces | jq length
    @printf 'Windows:  '; ./bin/yabai -m query --windows | jq length

# Additionally require a version-matching, healthy Dock scripting addition.
smoke-sa: smoke
    ./bin/yabai --check-sa

# Read-only live IPC checks; never install or inject a payload.
c2-ipc-qual output: qualify-running
    python3 scripts/qualify_c2_ipc.py --output {{quote(output)}}

# Refresh missing accessibility windows manually.
refresh:
    ./bin/yabai -m window --refresh

# Enable or disable general visible-window reconciliation.
auto state="on":
    ./bin/yabai -m config window_reconciliation {{quote(state)}}
    ./bin/yabai -m config window_reconciliation

# Read-only staged Zen tab-detachment qualification in a disposable BSP Space.
# Requires a verified running daemon; only the local state JSON is written.
qualify-zen phase space_index space_id state="/tmp/yabai-zen-qualification.json" *options: qualify-running
    python3 ./scripts/qualify_zen_reconciliation.py {{quote(phase)}} --binary ./bin/yabai --space-index {{quote(space_index)}} --space-id {{quote(space_id)}} --state {{quote(state)}} {{options}}

# Record WindowServer errors during an idle interval (no desktop mutation).
ws-idle phase seconds="30":
    python3 ./scripts/diagnose_windowserver.py idle {{quote(phase)}} --seconds {{quote(seconds)}}

# Bracket a manually performed desktop operation with read-only timestamps.
ws-start phase:
    python3 ./scripts/diagnose_windowserver.py start {{quote(phase)}}

ws-finish phase:
    python3 ./scripts/diagnose_windowserver.py finish {{quote(phase)}}

# List active WindowServer phases to avoid overlapping measurements.
ws-status:
    python3 ./scripts/diagnose_windowserver.py status

# Archive a stale/interrupted phase marker without deleting the evidence.
ws-abandon phase reason:
    python3 ./scripts/diagnose_windowserver.py abandon {{quote(phase)}} --reason {{quote(reason)}}

# Parse a previously collected macOS WindowServer log without a daemon.
ws-analyze file:
    python3 ./scripts/diagnose_windowserver.py analyze {{quote(file)}}

# Read-only audit of potential stale sublayers on floating Spaces.
qualify-layers *options: qualify-running
    python3 ./scripts/qualify_layout_layers.py {{options}}

# Mutates ONLY an active BSP/stack Space labeled yabai-layer-qualification,
# with EXACTLY the two specified managed Kitty test windows. It can reorder them.
# The persistent Space ID prevents silent retargeting after macOS reindexes Spaces.
qualify-layer-cycle space space_id kitty1 kitty2 *options: qualify-running
    python3 ./scripts/qualify_layout_layers.py --cycle-index {{quote(space)}} --expected-space-id {{quote(space_id)}} --test-window-ids {{quote(kitty1)}} {{quote(kitty2)}} --allow-layout-mutation {{options}}

# Stop the existing launchd service explicitly.
stop-installed:
    /opt/homebrew/bin/yabai --stop-service

# Restore the existing launchd service explicitly.
start-installed:
    /opt/homebrew/bin/yabai --start-service

# Test a sequence of Mission Control Space transfers with one test daemon.
# The operator performs each drag; setup, assertions and teardown are automatic.
mc-test source destination trials="1" *options:
    python3 ./scripts/qualify_mission_control.py --source {{quote(source)}} --destination {{quote(destination)}} --trials {{quote(trials)}} --allow-layout-mutation {{options}}

# Alternate source/destination direction on every second trial.
mc-test-reverse source destination trials="2" *options:
    python3 ./scripts/qualify_mission_control.py --source {{quote(source)}} --destination {{quote(destination)}} --trials {{quote(trials)}} --reverse --allow-layout-mutation {{options}}

# C0/O0: compile a public, read-only AX/CG capability probe (no permission prompts).
c0-observer:
    mkdir -p bin
    xcrun clang -O2 -Wall -Wextra -framework AppKit -framework ApplicationServices -framework CoreGraphics scripts/c0_observer.m -o bin/c0-observer

# Collect the signed unmodified reference workload in an already verified foreground daemon.
# Keep the artifact outside bin, which just build replaces.
c0-baseline output: qualify-running c0-observer
    python3 scripts/measure_c0_baseline.py --observer ./bin/c0-observer --output {{quote(output)}}

# Compare a later signed candidate against the same reference workload.
c0-compare reference output profile="standard": qualify-running c0-observer
    python3 scripts/measure_c0_baseline.py --observer ./bin/c0-observer --reference {{quote(reference)}} --output {{quote(output)}} --profile {{quote(profile)}}

# Isolate existing native fixtures in fresh processes; no running daemon required.
c0-native-cases output:
    make -C tests
    python3 scripts/c0_native_cases.py --output {{quote(output)}}

# Four exact signed revisions, forward/reverse quiet read-only attribution.
c2-attribution workspace output:
    python3 scripts/measure_c2_attribution.py --workspace {{quote(workspace)}} --output {{quote(output)}}

# Resume incomplete attribution with original signed binaries and a fresh report.
c2-attribution-resume workspace prior output:
    python3 scripts/measure_c2_attribution.py --workspace {{quote(workspace)}} --resume {{quote(prior)}} --output {{quote(output)}}


# Portable diagnostic recorder fixtures.
test-o1-portable:
    #!/usr/bin/env bash
    set -euo pipefail
    tmp=$(mktemp -d)
    trap 'rm -rf "$tmp"' EXIT
    clang -std=c11 -Wall -Wextra -Werror -O2 tests/portable/diagnostic_ring.c -o "$tmp/diag"
    "$tmp/diag"
    clang -std=c11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined tests/portable/diagnostic_ring.c -o "$tmp/diag-sanitized"
    "$tmp/diag-sanitized"

run-diagnostic: qualify-preflight
    env -u YABAI_QUAL_RECOVERY -u YABAI_QUAL_REGISTRATION -u YABAI_QUAL_STARTUP_TRACE YABAI_QUAL_NO_PROMPT=1 ./bin/yabai --diagnostic --config {{quote(qualification_config)}}


# Independent observer, explicitly launched from a qualification worktree.
build-diagnostic-observer:
    mkdir -p bin
    xcrun clang -O2 -Wall -Wextra scripts/diagnostic_observer.m -framework Cocoa -framework ApplicationServices -framework CoreGraphics -o bin/diagnostic-observer
    codesign --force --sign {{quote(sign_id)}} bin/diagnostic-observer
    codesign --verify --verbose=2 bin/diagnostic-observer

diagnostic-observe directory: qualify-running
    python3 scripts/diagnostic_capture.py --binary bin/yabai --observer bin/diagnostic-observer --directory {{quote(directory)}}

diagnostic-export directory: qualify-running
    python3 scripts/diagnostic_capture.py --binary bin/yabai --incident --directory {{quote(directory)}}

diagnostic-management-export directory: qualify-running
    python3 scripts/diagnostic_capture.py --binary bin/yabai --management --directory {{quote(directory)}}


# Optional separate foreground observer. Ctrl-C stops only this process.
diagnostic-watch directory: qualify-running
    python3 scripts/diagnostic_capture.py --binary bin/yabai --observer bin/diagnostic-observer --watch --directory {{quote(directory)}}


# Single disposable foreground-daemon diagnostic smoke, no service/SA changes.
diagnostic-native-qual output: qualify-preflight
    python3 scripts/qualify_diagnostics.py --output {{quote(output)}}

test-p0-portable:
    #!/usr/bin/env bash
    set -euo pipefail
    tmp=$(mktemp -d)
    trap 'rm -rf "$tmp"' EXIT
    clang -std=c11 -Wall -Wextra -Werror -O2 tests/portable/reconcile_observation.c -o "$tmp/reconcile"
    "$tmp/reconcile"
    clang -std=c11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined tests/portable/reconcile_observation.c -o "$tmp/reconcile-sanitized"
    "$tmp/reconcile-sanitized"
    clang -std=c11 -Wall -Wextra -Werror -O2 tests/portable/title_observation.c -o "$tmp/title"
    "$tmp/title"
    clang -std=c11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined tests/portable/title_observation.c -o "$tmp/title-sanitized"
    "$tmp/title-sanitized"
    clang -std=c11 -Wall -Wextra -Werror -O2 tests/portable/qualification_recovery.c -o "$tmp/recovery"
    "$tmp/recovery"
    clang -std=c11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined tests/portable/qualification_recovery.c -o "$tmp/recovery-sanitized"
    "$tmp/recovery-sanitized"
    clang -std=c11 -Wall -Wextra -Werror -O2 tests/portable/creation_revision.c -o "$tmp/creation"
    "$tmp/creation"
    clang -std=c11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined tests/portable/creation_revision.c -o "$tmp/creation-sanitized"
    "$tmp/creation-sanitized"
    clang -std=c11 -Wall -Wextra -Werror -O2 tests/portable/layout_effect.c -o "$tmp/effect"
    "$tmp/effect"
    clang -std=c11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined tests/portable/layout_effect.c -o "$tmp/effect-sanitized"
    "$tmp/effect-sanitized"

# Build signed helpers following a fresh daemon build and record their identities.
build-qualification-suite:
    python3 scripts/qualification_build_stamp.py suite-build

verify-qualification-suite:
    python3 scripts/qualification_build_stamp.py suite-verify

# Native fixture UI adapter: separate executable, signed locally.
build-qualification-ui-driver:
    mkdir -p bin
    xcrun clang -O2 -Wall -Wextra -fobjc-arc scripts/qualification_ui_driver.m -framework Cocoa -framework ApplicationServices -framework CoreGraphics -o bin/qualification-ui-driver
    codesign --force --sign {{quote(sign_id)}} bin/qualification-ui-driver
    codesign --verify --verbose=2 bin/qualification-ui-driver

qualification-ui-probe:
    ./bin/qualification-ui-driver probe

# Capture is optional evidence, never an input or daemon permission dependency.
build-qualification-capture:
    mkdir -p bin
    xcrun swiftc -O -parse-as-library scripts/qualification_capture.swift -framework ScreenCaptureKit -framework CoreGraphics -framework ImageIO -o bin/qualification-capture
    codesign --force --sign {{quote(sign_id)}} bin/qualification-capture
    codesign --verify --verbose=2 bin/qualification-capture

qualification-capture-probe:
    ./bin/qualification-capture probe

build-qualification-helpers: build-qualification-ui-driver build-qualification-capture

# Independent fixture-only qualification, without any yabai daemon.
qualify-zen-fixture output *options:
    python3 scripts/qualify_zen_fixture.py --allow-ui --output {{quote(output)}} {{options}}

# Explicitly designated empty BSP Space; optional second empty labeled Space.
# No normal browser profile, installed service, SA or Dock changes.
qualify-zen-auto space_index space_id output *options:
    python3 scripts/qualify_interactive.py --allow-ui --space-index {{quote(space_index)}} --space-id {{quote(space_id)}} --output {{quote(output)}} {{options}}

# Portable float policy regression, including explicit-intent and stale-result guards.
test-float-policy:
    #!/usr/bin/env bash
    set -euo pipefail
    tmp=$(mktemp -d)
    trap 'rm -rf "$tmp"' EXIT
    clang -std=c11 -Wall -Wextra -Werror -O2 tests/portable/float_policy.c -o "$tmp/float-policy"
    "$tmp/float-policy"
    clang -std=c11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined tests/portable/float_policy.c -o "$tmp/float-policy-sanitized"
    "$tmp/float-policy-sanitized"

# Native, independently observable AppKit fixture (no daemon required).
build-float-fixture:
    mkdir -p bin/FloatQualification.app/Contents/MacOS
    cp scripts/float_fixture_Info.plist bin/FloatQualification.app/Contents/Info.plist
    xcrun clang -O2 -Wall -Wextra -fobjc-arc scripts/float_fixture.m -framework Cocoa -framework CoreGraphics -o bin/FloatQualification.app/Contents/MacOS/float-fixture
    codesign --force --sign {{quote(sign_id)}} bin/FloatQualification.app
    codesign --verify --strict --verbose=2 bin/FloatQualification.app

# Owns a fresh candidate daemon. Stop the production daemon yourself first.
qualify-float space_index space_id display_id output *options:
    python3 scripts/qualify_float_recovery.py --allow-ui --space-index {{quote(space_index)}} --space-id {{quote(space_id)}} --display-id {{quote(display_id)}} --output {{quote(output)}} {{options}}

test-registration-recovery:
    #!/usr/bin/env bash
    set -euo pipefail
    tmp=$(mktemp -d)
    trap 'rm -rf "$tmp"' EXIT
    clang -std=c11 -Wall -Wextra -Werror -O2 tests/portable/registration_recovery.c -o "$tmp/r1"
    "$tmp/r1"
    clang -std=c11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined tests/portable/registration_recovery.c -o "$tmp/r1-sanitized"
    "$tmp/r1-sanitized"

# Real non-Zen two-window missed-creation scenario, using the same guarded fixture.
qualify-registration space_index space_id display_id output *options:
    python3 scripts/qualify_float_recovery.py --registration-only --allow-ui --space-index {{quote(space_index)}} --space-id {{quote(space_id)}} --display-id {{quote(display_id)}} --output {{quote(output)}} {{options}}

# Pure split feasibility and exhaustive reference comparisons.
test-geometry: (_test-policy "layout_geometry layout_learning layout_observation")

# Group identity and deferred visibility classification.
test-native-tabs: (_test-policy "native_tabs")

# Space correspondence on display reconnect.
test-topology: (_test-policy "topology_identity")

_test-policy units:
    #!/usr/bin/env bash
    set -euo pipefail
    tmp=$(mktemp -d)
    trap 'rm -rf "$tmp"' EXIT
    for flags in '-O2' '-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all'; do
        for unit in {{units}}; do
            clang -std=c11 -Wall -Wextra -Werror $flags "tests/portable/$unit.c" -lm -o "$tmp/policy"
            python3 -c 'import subprocess,sys; subprocess.run([sys.argv[1]], timeout=30, check=True)' "$tmp/policy"
        done
    done
