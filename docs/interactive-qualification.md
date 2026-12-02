# Local interactive qualification

This is a candidate integration harness, not a qualified macOS GUI capability. The existing read-only staged Zen harness remains available. All tests execute locally; no GitHub Actions, service stopping, Dock injection, SIP modifications, or normal user browser-profile changes.

## Architecture

- Python orchestration: exact signed candidate build verification; optional owned foreground diagnostic daemon; daemon PID and session identity; explicit persistent Space identity and labels; bounded cooperative polling with two consecutive equal samples and separate subprocess timeouts; native stimulus issued once; checkpointed private evidence and cleanup.
- Native Objective-C adapter: independent AX window inventory with AX-to-CG ID bridge, public CG visible inventory and frame observations; frontmost PID and exact AX focused window before keyboard actions; AX-scoped close; bounded AX chrome traversal with unique visible tab match; guarded real Quartz drag within the source fixture window; no blind clicks, arbitrary key scripts or general desktop coordinates.
- One isolated Zen process launched directly with a fresh private profile, no remote forwarding and local HTML pages with unique titles. A launcher that delegates/exits or opens outside the designated Space is an explicit failure. Never terminate an ordinary browser process.
- Scope: exact window IDs, tracked generation, eligible managed Space, exact BSP leaf identities, cached/native title convergence, independent AX/CG/cached geometry agreement within 8 points, structural checks and diagnostic history. The geometry tolerance is provisional; agreement is not proof of ideal tile feasibility or pixel-exact gap geometry.
- Failure: preserve report and last diagnostic history, do not retry mutations; terminate only the direct child, delete only private fixture profile when no matching process remains, restore provisioned empty Spaces only after identity/property checks, restore original focus only from a test Space. No forced cleanup of an occupied or reindexed Space.

## Run

Use a clean signed build and signed UI driver:

    just test-local
    just build
    just build-qualification-ui-driver
    just qualification-ui-probe

The probe must report AX trust and event-post permission. An unlocked desktop is required; do not use mouse/keyboard during the test. Grant Accessibility permission for the signed driver using System Settings if necessary. The runner can attach to an already-running exact candidate in standard diagnostics or start and stop its own inert foreground candidate when no yabai daemon is running. It refuses an unrelated daemon. No other automation (Scroot) may run.

Select an explicitly disposable **empty** Space, by both index and persistent ID. By default it must already be labeled yabai-zen-qualification and BSP. Optionally provide a separate empty Space labeled yabai-zen-qualification-return for round trip. With explicit --provision-empty, the runner temporarily labels empty unlabeled Spaces and sets the source BSP, restoring original properties after the run. Never designate an ordinary work Space, even if temporarily empty.

    just qualify-zen-auto 3 2475 /tmp/yabai-zen-auto-NEW --provision-empty

    just qualify-zen-auto 3 2475 /tmp/yabai-zen-auto-NEW --provision-empty --return-index 4 --return-id 12345

IDs above are examples; check current inventory. Use a fresh report directory. Default Zen bundle is /Applications/Zen.app; --zen-app can select another installed Zen bundle. This runner does not install Zen or create/destroy Spaces. If automated focus is unsupported, stop and use the manual harness; do not bypass identity checks.

Phases: baseline, ordinary new window, two actual tab drag attempts, existing-window title updates, optional Space round trip, closure of both detached windows. Success requires asynchronous title-worker counter progress. Periodic recovery is marked exercised only if admission counters increase; a successful detach alone does not establish missing-notification recovery. If a Zen release does not expose uniquely identifiable chrome tabs, or the guarded drag does not tear off a tab, report failure rather than guessing coordinates or using a different operation and claiming detachment passed.

Output: report.json and per-phase histories; failures retain diagnostic status/history and scoped native fixture observations when available. History contains event timing for the daemon, no arbitrary desktop title inventory. Check history overwrite counts when interpreting coverage. Report status passed_partial_coverage means round trip was not requested. Source and native driver have not yet undergone macOS GUI qualification.

## Subsequent gates

- Validate actual native permission behavior, direct isolated Zen launch, AX chrome representation and detach gesture on supported Zen/macOS combinations. Calibrate geometry tolerance with native evidence; add stronger target tile feasibility assertions.
- Add deterministic missed-creation injection in a separate, clearly distinguished test-only daemon build; scope by fixture PID, persistent Space identity and one-shot target, prove ordinary behavior unchanged in release build. Extend native delayed/failed/stale title and registration tests to the actual worker/event dispatch, not only pure guards.
- Implement automated Mission Control drag transfer (distinct from Space focus round trip) after independently identifying source/destination surfaces. Add bounded repeated scenarios and resource/latency attribution, populated BSP, native-tab grouping and resize/transfer fixtures.
- Do not treat this implementation as Q1/Q2 or P0 acceptance. The current native smoke at 508efd7 passed, and manual Zen baseline/ordinary/two detach phases passed; actual recovery admission attribution and full live coverage remain open.

## Space navigation correction

The 0610bcc native report (2026-12-02) reached daemon readiness and passed UI permission and temporary Space provisioning, but candidate space --focus returned without an observed cached focus transition (31 polls, unchanged diagnostic epoch); cleanup passed. The report did not retain live visibility, so the cause cannot be distinguished retrospectively.

The default keyboard backend now submits exactly one Ctrl-Left/Right Mission Control shortcut at a time, on a single active display, and verifies both SLS visibility and cached focus before continuing. Enable the standard Move left/right a space shortcuts in System Settings > Keyboard > Keyboard Shortcuts > Mission Control; the harness does not change these settings. Do not use the keyboard or mouse during execution. Cross-display or fullscreen traversal is rejected. The report preserves initial and last observed visibility, expected intermediate IDs, and backend selection. No automatic fallback/retry after an ambiguous action. --focus-backend yabai explicitly exercises candidate navigation; --focus-backend preselected requires the empty source already focused and visible and does not support round trips. For preselected mode, start from another terminal using a delay and switch to the empty Space before execution begins. Cleanup uses the same selected backend, only from an authorized test Space, and reports incomplete restoration rather than navigating unexpectedly.

This is a harness correction, not a production Space-focus fix; native keyboard operation still requires qualification.

## Zen first-run correction and newly observed P0 latency (2026-12-02)

The cfcbe57 preselected native run (binary SHA256 430717c3a31d102608a6afc9ce95e6b4f7252c84b48ea4e36530245679764e89) passed isolated launch and baseline: window 87610, exact AX/CG/BSP IDs, zero geometry discrepancy, title matching local base fixture, two consecutive observations. First new-tab stimulus returned submitted, but native AX title remained Zen Browser rather than detach1 fixture. One asynchronous title job submitted/completed/applied; 32 reconciliation jobs submitted/completed, no registrations attempted, no rejected IPC or overflow. Cleanup passed. The operator observed Zen's first-run wizard blocking interaction; Firefox AboutWelcome suppression alone does not disable Zen onboarding. Set zen.welcome-screen.seen=true in the temporary user.js before launch (see https://github.com/zen-browser/desktop/discussions/12748). Do not touch the user's profile or automate clicking through wizard choices. The report records intended profile policy, individual driver actions and scoped native/cached title evidence, with separate native-title versus cache convergence errors. Retain the existing native input mechanism until the onboarding correction is tested; do not conflate this change with an unverified AX address-entry rewrite. Native verification that this preference works with the installed Zen version remains required.

The same history contains two APPLICATION_LAUNCHED dispatches at approximately 2552 and 930 ms wall, with under 2 ms thread CPU each, and subsequent queue wait of approximately 2.52 s. These warrant a separate P0 launch/discovery attribution and coverage-preserving off-owner observation batch; neither the precise blocking API nor causality is yet established. Do not hide this latency by broadening timeouts. No daemon runtime change in this correction.

## Scripting-addition navigation blocker (2026-12-02)

Native build 26A434, macOS 27.0.1: initially loaded v2.1.31 was rejected by v2.1.32 client. Operator explicitly loaded v2.1.32; handshake mask 0xBE, platform admitted, dock.spaces missing, animation patch intentionally disabled. Dock logs show signature lookup failed before ADRP/ADD decoding; remaining five private API signatures resolved. Compared with main, the signature/offset are unchanged but scanner now enforces nibble masks, ARM64 alignment, bounded executable section, and uniqueness. Determine zero vs multiple matches using the read-only file audit:

    python3 scripts/audit_dock_signature.py > /tmp/yabai-dock-signature.json

No sudo, Dock restart, payload reload or binary rebuild required. Report all ARM64 slices and exact image hashes, hardened/legacy-bounded/full-text counts and candidate decoded slots; never select ambiguous matches or change live state. File evidence does not verify a live object. Health mask currently incorrectly requires animation modification; correct separately without weakening required operation-specific bits. Do not promote until native focus, payload compatibility and safe operation-specific admission are qualified.

### Candidate method-anchored correction

File census for SHA256 b704affba65f732ffd6676c3bb22c94abc737ee73af8bdf29a5ef02650cde33e: ARM64e subtype 0x80000002 has two matches (0x30a98 -> 0x409bb0 and 0x6df78 -> 0x409ba0 relative to image); both satisfy decoded-slot guards. Alternate subtype 0x8000000c has one in bounded range but two in full text, and the first full-text match is excluded by the legacy offset. Disassembly of the inspected slice shows 0x30a98 belongs to a command dispatch with 9001–9003 cases, while 0x6df78 belongs to a mouse event jump table followed by CGEventGetLocation. Method name presence alone is not proof of IMP identity. Candidate v2.1.33 admits only exact build and inspected CPU subtype, uniquely resolves the actual doBindingCommand:display: instance-method IMP in Dock image metadata, requires image-relative IMP 0x30a2c, checks method-relative +0x6c and preceding command branch context, verifies the decoded slot 0x409bb0 and existing region guard, then checks object class metadata for Space selectors and ivar. No generic first match, no alternate slice guess, no arbitrary invocation or executable patch. If runtime method metadata does not agree, refuse capability. Health mask now 0xBF; animation is optional and remains disabled. Native payload installation, initialization log, focus and remaining operation-specific qualification are required; class and method witnesses are not proof that private mutation succeeds.

The a722f17 native offline run stopped on a synthetic census fixture: its ADD instruction encoded x8,x0 rather than x8,x8. Correct the positive fixtures and retain explicit mismatched-register rejection. This is a test-data correction, not a change to the runtime decoder or signature admission. Use `just rebuild-sa` for the first qualification of v2.1.33 to explicitly regenerate the embedded payload and loader; `just build` also declares their source/header prerequisites.

### Native crash regression and containment (2026-12-02)

52b90f1 passed 162 Python, 53 native, all portable/sanitizer tests, explicit arm64e payload regeneration, signing, and v2.1.33 handshake 0xBF. The next privileged Zen qualification failed Space convergence and Dock crashed at 08:28:25 in objc_release -> AutoreleasePoolPage::releaseUntil -> objc_autoreleasePoolPop -> payload handle_connection+328. MRC ownership audit identified explicit releases of autoreleased NSArray literals in do_space_focus (2), do_space_move (3), do_window_move (1). Remove all six releases. Execute focus controller lookup and mutation on Dock main queue with deadline check before starting; require Dock/SLS source agreement and SLS destination readback. Drain operation pool before acknowledgement. Refuse gesture fallback after unconfirmed SA mutation; do not misrepresent an accepted payload as cached-focus convergence. Keep existing private _currentSpace ownership behavior unchanged pending separate validation. Increment payload and wire to 2.1.34/0x34 so client cannot use prior crashing payload. Qualification requires exact healthy SA before each explicit yabai focus, tracks Dock PID/executable, aborts desktop mutations/restoration after Dock restart, and does not attempt cleanup navigation after a failed transition. This is a source fix and containment, not proof of crash elimination. First verify offline/build; then explicitly load only on a disposable session and run one isolated focus trial before wider GUI qualification. Do not reload 2.1.33. Other private mutations and unprivileged gesture convergence remain unqualified.
