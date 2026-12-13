# C2 / R05 service audit · 2026-12-13

Reviewed [the R05 decision](upstream-integration-decisions-2026-12-01.md), [service contract](../doc/yabai.asciidoc), [local service implementation](../src/misc/service.h) and the [pinned upstream change](https://github.com/Christian-SC26/yabai/commit/afc8d60094d04328b565f31f5d7549aedc16a450). The upstream patch walks path components and creates missing parents. Local `ee61e208` already created both missing parents, with a temporary-directory regression in `tests/src/core_safety.c`. Preserve local canonical executable selection (`b4158c1f`), explicit replacement, generated plist validation (`b208833b`) and delayed readiness (`f227d38f`). The optional U12 stable-copy mode remains deferred.

## Corrections

- The recursive check used to return immediately for an existing LaunchAgents directory even if Library was a symlink. The installer now opens the existing home and each directory below it separately, checks ownership and refuses symlink components at these boundaries. Only missing Library and LaunchAgents children are created. The home itself must already exist. Creation and publication use descriptors relative to the verified directory.
- The reader opens the plist without following its final symlink, verifies a single-link owner-held regular file up to 1 MiB, and parses bounded bytes once. Status obtains custom arguments from that same observation. Accept only the expected label, string arguments without embedded NULs, an absolute first argument and, if present, a matching Program string. A conflicting Program can override the first argument at launch. Existing valid custom arguments survive idempotent install.
- A fresh install previously used unconditional rename after deciding the destination was absent. It now uses exclusive rename. Explicit replacement rechecks the observed device, inode, size, ownership, link count and change timestamp before publication. A private same-directory staging file is checked byte-for-byte against the parsed generated plist, synced, closed and revalidated before atomic publication. The installed mode remains 0644. Temporary files are removed on ordinary failures.
- The account name for the message socket and logs now comes from the effective UID, consistent with the daemon. Readiness requires the matching canonical executable and an IPC peer with both the effective UID and the reported process ID. A different same-user listener cannot satisfy it. Restart refuses an unavailable job or known running executable mismatch and waits for a PID distinct from the previous observed process. A monotonic 30-second budget covers retries and socket connection, with a one-second socket budget for status.

## Offline evidence

At checkout `7e6ab92a` with this increment, the [standalone fixture](../tests/service_guards.m) passed via pytest and separately under AddressSanitizer and UndefinedBehaviorSanitizer. The combined native test translation unit also passed syntax checking. Initial fixture compilation exposed missing and colliding mock declarations, corrected in the test harness. No signing, launchctl command, real socket, home-directory service path, configuration hook or daemon start was used.

```sh
d=$(mktemp -d)
UV_CACHE_DIR=.cache/uv uv run --no-project --isolated --with-requirements requirements-test.txt \
  python -m pytest --basetemp="$d/pytest" -q tests/test_service_guards.py
xcrun clang -O1 -Wall -Wextra -Werror -Wno-unused-function -fno-objc-arc -framework Foundation \
  -g -fsanitize=undefined,address -fno-sanitize-recover=all tests/service_guards.m -o "$d/service & sanitized"
mkdir "$d/fake-home"
"$d/service & sanitized" "$d/fake-home"
xcrun clang -fsyntax-only tests/src/tests.m -DTESTS -DPROFILE=1 \
  -F/System/Library/PrivateFrameworks -Wno-deprecated-declarations
```

The fixture uses Foundation and actual temporary filesystem operations. It substitutes the home, account, launchd output, process path, socket connection, peer metadata and clock. Its process adapter accepts synthetic print inspections only and rejects attempts to execute a service mutation. Controls include XML metacharacters in the executable path, canonical aliases and deletion, missing parents, an existing symlinked ancestor, symlinked and hardlinked plists, conflicting Program, nonstring arguments, idempotence, loaded-job refusal, replacement mismatch, destination appearance, failed and corrupted writes, authorized replacement, absent listener, mismatched peer UID/PID and previous-PID timeout.

## Bounded launchd inspection after 25e86674

The original shell command, blocking reads and unconditional process wait could run past the readiness budget. Worse, a failed inspection looked like a missing job. The launcher now uses a direct, fixed `/bin/launchctl print gui/UID/LABEL` argument vector with the C locale and a nonblocking output pipe. It collects stdout and stderr together up to 128 KiB. Each inspection uses at most two seconds of the remaining monotonic readiness budget for reading and waiting. On timeout it attempts to terminate only the unreaped inspection child and allows up to 50 one-millisecond reap retries. System scheduling, process creation and kernel calls are outside any hard real-time guarantee. Explicit mutating commands still use their synchronous waits. Failed enable and bootout requests now stop the corresponding action sequence.

The installed Apple manual `/usr/share/man/man1/launchctl.1` (print, Caveats and Exit Status) documents zero on success, distinguishes nonzero errors and warns that the output format can change. [Apple's troubleshooting example](https://developer.apple.com/documentation/network/troubleshooting-packet-traces) shows missing-service wording for another command and domain. I found no Apple guarantee for an exact GUI print absence code. [A published GUI-domain reproduction](https://github.com/openclaw/openclaw/issues/173765) reports exit 113 with a diagnostic naming the service and UID. Treat that pairing as a narrow compatibility assumption. An optional leading `Bad request.` line is accepted. Code 113 alone, a missing domain, generic nonzero exits, different labels or UIDs and extra diagnostic text all give **unknown**.

Successful inspection needs a complete matching target envelope, recognized top-level state and one unambiguous positive PID for running jobs. Nested PID lines cannot supply the top-level identity. Unknown results prevent an affected install, start, restart or stop decision. Competing jobs must be positively absent before startup or restart. Status distinguishes unknown from absent. If this host prints a different format, gather separately authorized read-only evidence before changing the parser. Do not infer absence from a version number.

The commands above passed again on the follow-up, including AddressSanitizer and UndefinedBehaviorSanitizer. The fixture exercises actual local pipes with fake process creation, polling, child exit, clock and cancellation. Positive controls include loaded running and stopped jobs, exact absence and reachable status. Negative controls include alternate codes, changed output, invalid or duplicate PIDs, truncation, excess bytes, failed spawn, failed wait, signal exit, open writer and child stall after EOF. A 27 ms remaining budget and a standalone two-second timeout were both exercised. No actual process inspection or signal delivery took place.

## Remaining evidence

PID output parsing, actual Darwin peer credentials and restart sequencing still need operator-controlled native validation. The probe checks connection identity only. It cannot establish request dispatch, application readiness, binary digest or signing identity. Exclusive first publication is atomic. Replacement still has a window between its final metadata check and rename under concurrent same-user modification. This audit establishes neither crash durability of directory metadata nor behavior under hostile same-user namespace changes. The install checks deliberately reject unusual linked or oversized files. Uninstall and native service lifecycle effects were outside this increment. Keep deployment and service changes separate from repository qualification.

## Read-only host control on build 26A434

After the synthetic run, a read-only print of a random, nonexistent GUI label returned 113 with the two-line diagnostic above. A separate temporary tool compiled the production inspection and parser functions with the standard signal declaration. The initial isolated compile lacked that header. The tool recognized an absent random GUI label and a loaded Finder job with a positive PID. It printed only boolean outcomes. No job was started, stopped, installed or changed. This confirms these two observations on this build. It does not cover a stopped job, the yabai peer, other macOS versions or restart readiness.
