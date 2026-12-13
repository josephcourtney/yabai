# Tart qualification · December 13

Development branch `feature/r1-registration-recovery-20261211`. This follows the [host checkpoint](integration-2026-12-13.md) and [operator procedure](operator-session-2026-12-13.md). No production daemon, personal hook, SIP, Dock or permission changes. No screenshots. Results apply only to their listed inputs.

## Environment and negative controls

A stacked clone on the external volume did not reach agent readiness within 24 minutes. It was stopped. The private SSD copy of the same Cirrus Labs Golden Gate base (OCI digest `4859ea9483a1f6e377301f23a5243798044266a373fc36635e9dcd045e09292f`) booted with a fresh MAC address. The guest runs arm64 macOS 27.2 build 26B123 with two vCPUs and 4 GiB RAM. The test login owns the console. Source and offline dependencies entered through a read-only share. The test environment uses Python 3.13.18, uv offline, private output and umask 077.

* a1e2efbe host-signed files passed guest signature checks and the daemon trust probe. Suite verification refused untracked Python bytecode. Host and guest OS builds also differ. No interactive run used these files. The guest local suite had 1,245 passes and four optional skips. The dashboard suite had 482 passes. Both failed the same directory refusal control.
* [B08](c1-embedded-build.md) at 4c07f16c corrected duplicate build producers and partial publication. The guest local suite now had 1,256 passes, four skips and the same failure. A requested 0755 directory under umask 077 was actually private. Under 022 the negative control passed. At 9cb25b22 the fixture explicitly sets and verifies the public mode. Both masks passed the focused control. The production validator is unchanged.
* Further guest runs disable Python bytecode writes to keep the checkout clean. The guest lacks a development signing identity. Guest builds use local ad hoc signatures. No signing keys were transferred. This cannot qualify installed identity, host performance, host permission continuity or scripting addition compatibility.
* The stock [Zen 1.24.3b release](https://github.com/zen-browser/desktop/releases/tag/1.24.3b) DMG matched SHA-256 `86f6a01e786095d7661c68357396a00cd3e169d6ae5e176245077bb701af8b65`. Strict verification on the mounted image reported Finder metadata on ChannelPrefs.framework. A private copy excluding resource forks and extended attributes passed deep strict signature verification. The image was ejected. No personal app configuration or profile was copied.

## Gate A and G1 · 9cb25b22cd0e9346729a2877ea6bc79d9ed35afa

Guest `just test-local` passed with 1,257 Python passes, four optional skips, 56 native passes, portable controls and sanitizers. The separate Textual diagnostic run passed all 483. The arm64 yabai-v7.1.25 build and helper logs contained no warnings. All five ad hoc signatures and suite provenance verified. Preflight reported trusted candidate, no running daemon, Scroot or borders and zero recent invalid-window messages. The driver reported AX trust and event posting available. No consent settings were changed.

| Artifact | SHA-256 |
| --- | --- |
| yabai | c087b3a64001fbfff5689b5835176621cba24bce85c88a29e212e6300572d3b0 |
| diagnostic-observer | 79ad9c7b2b48f3b0c4205935aeaf41802c7a9bbba3e44fcf6b1fcec580c00fa4 |
| qualification-ui-driver | ad0bc9878adf4a7df774c2ca935a222fd5742171a789e348837ef35c9c372334 |
| qualification-capture | e640471938de9d08a55d8d72bf1060b0910d78d5b4d43de4912eb11106ed3f03 |
| float-fixture | 7300e6142122af12de0d7a10e6b6eca0e8c79f869ab7ec711f79d2496089ecf3 |

The [G1 supervisor](g1-probe.md) resolved the dependencies and stopped on the first unshown control. The 521 × 369 frame reported all four limits as zero despite explicit 201 × 143 and 813 × 541 bounds. Helper SHA-256 `9c98702e9bd18b66100fb5de5ecd81d45795a0bb567c2afeee4d9c7946fa4e20`, fixture exit 1, ABI inconclusive. The supervisor retained the observation and refused acceptance. No second or fixed control ran. Investigate publication timing and visibility independently before another attempt. No production use of these limits.

## Separate guest regression copies

The exact checkout remained unchanged. [G2](g2-geometry.md) failed the new one-point drag assertion before cbab5892 and passed optimized and sanitized geometry afterward. Three [FQ](window-management-recovery-2026-12-10.md) clock controls failed before 2cc5f97 and all 27 runner tests passed after. Neither change is included in the Gate A identity above.

## Native diagnostics and Gate B · 9cb25b22

On the disposable guest with one Finder window, the native diagnostic screen completed 480 requests. The display, Space and window identity sets matched across four profiles, structural violations were zero, configuration was unchanged and the manual incident finalized. Both observer comparisons returned no candidates in scope. Reconciliation and title work were unobservable. Each cell below is a sample maximum in milliseconds (nearest-rank p99 of 20). CLI times include process launch.

| Profile | Spaces CLI | Spaces framed | Windows CLI | Windows framed |
| --- | ---: | ---: | ---: | ---: |
| off | 12.328 | 1.681 | 14.245 | 1.898 |
| minimal | 27.384 | 1.460 | 13.129 | 6.290 |
| standard | 13.220 | 1.245 | 11.697 | 1.412 |
| trace | 14.352 | 1.452 | 12.846 | 2.264 |

This is a small guest screening run. Host load was uncontrolled. The seven historical Q1 violations remain open. Both this foreground child and the subsequent inventory child exited on supervised SIGINT (-2) with no replacement.

The initial guest Finder Utilities window blocked the empty Space. The fixture driver refused ambiguous inventory and Finder did not hide. A separate guest-only inspection identified one standard Utilities window and one nonwindow AXScrollArea. Guest preparation closed only the exact standard Finder window after owner, title, role, close button and CG identity checks. No Finder exception was added to the fixture guards.

A fresh diagnostic child with the inert config passed exact running identity, smoke and all 12 transport cases. One 1440 × 900 display and one visible empty unlabeled float Space were present. Their display ID, Space index and persistent ID were independently observed as 1. The optional visibility capture found no candidates. No scripting addition was loaded or exercised.

## Gate C failures · 9cb25b22

* The daemon-free Zen trial passed baseline and local base title. The first New Tab action refused initial semantic selection with count zero. It did not establish whether traversal failed or selection was missing. Managed Zen and detachments remain blocked. Profile references cleared. Archive integrity verified with 30 events and zero losses.
* Independent RQ1 acknowledged one normal fixture window. The scope guard refused a foreign or out-of-display ordinary window before the second creation. Cached geometry cannot identify the obstructing CG row. The fixture retired, original float layout and empty label were restored and both membership and visible inventory were empty. Archive integrity verified with 26 events and zero losses. RQ2 withheld.
* Both trials used screenshots off and passed cleanup. Subsequent preflight confirmed no daemon. At 5a062f8 the runners preserve the initial Zen traversal result and bounded focused chrome, or the first offending CG rows and exact bounds, before cleanup. Keep both failures even after fresh trials.
* Private local evidence-01.tgz has SHA-256 `7cecd57055a6c29ba8f5c551499c81f202a54f00d36dd3a05055a95901ee2969` on both sides of the guest transfer. The archive includes earlier negative controls, guest manifests, captures and logs. It excludes browser profiles.

## Instrumented guest · 5a062f8d2e44669de5c92dc9116d223feee59cfe

Local source gates passed 1,261 Python tests with four optional skips, 56 native cases, the portable and sanitizer gates and 483 dashboard cases. The verified suite differed from 9cb25b22 only in the UI driver SHA-256 `144503f1323d1449815abd09930db8ef61c36914ab9f4129eb158b443afa3f69`. The daemon bytes were unchanged. The CPU comparison guard at 6445997 is separate. Candidate and UI preflight, Gate B and all 12 transport cases passed. Display and Space mapping remained unchanged.

The separate supervised O5/O6 smoke on an empty guest desktop used a mode 0600 broker endpoint. The broker refused schema 2, then served snapshot 7, events through 13 and resumed through 17 after disconnect. The CLI rendered all seven views, changed the diagnostic profile to minimal then standard, marked an incident and exported a mode 0600 record after finalization. The offline reader rendered the export. A stale session received an explicit session_changed gap and a replacement snapshot at 86. The watchdog reported absent after the supervised child exited on SIGINT. The broker exited zero, removed its socket and preflight found no daemon. This covers a real exit and reconnection of a client. Native stalls, slow readers, live Textual interaction, prolonged load, matching overhead and nonempty model coverage remain open.

The retained incident replayed with complete retained events and unobservable cause. Injected loss, duplication, swaps and regressing clock each produced event_discontinuity. The visibility input from this run was unobservable due to an incompatible observation bracket. The replay refused to use it as a positive control for timeout or late-read injection. Empty guard results on the previous build do not transfer here.

The 5a062f8 RQ1 refusal showed the [fixture boundary problem](operator-session-2026-12-13.md#optional-two-point-fixture-inset-on-26b123) on the single anchor ID. RQ2 remained blocked. The [Zen selection refusal and two read-only characterizations](interactive-qualification.md#zen-1243b-in-tart--december-13) identified missing browser chrome before the application role read. All four retained reports passed integrity checks with zero losses, cleanup passed and no profile references remained. No selection or browser mutation was substituted. The guest and host copies of evidence-02.tgz matched SHA-256 `8f408ff943a3895fd432757e0083edce7033f6933e4aecce94fce84b9bd0bc02`. Replay outputs were produced separately.

## Paired registration · e41a979de36c4b2b3a3c25ef9d4ddd39f16e1af9

The guest ran 1,278 Python cases successfully with four optional skips, 56 native cases, portable and sanitizer checks, then 483 dashboard cases. No warnings in either build log. UI driver SHA-256 `f07f512d28f579d84c3b4f7e25fc236816912886ce4614aaaa8206cf9c2c7e93`. Other signed artifacts match the 9cb25b22 table. The new clean suite verified on 26B123. Candidate and driver preflight, foreground identity, smoke and 12 IPC controls passed. Inventory again showed a single visible empty unlabeled float Space on the only display. The two separate runs used the [opt-in two-point inset](operator-session-2026-12-13.md#optional-two-point-fixture-inset-on-26b123) and disabled screenshots.

| Phase | PID | Anchor → target | Ledger | Suppressed to recovered | Recorder | Timeline |
| --- | ---: | --- | --- | ---: | --- | ---: |
| RQ1 standard | 14368 | 110 → 111 | 3–6 | 705.384 ms | 503 → 847 | 34 |
| RQ2 off | 15034 | 117 → 118 | 2–5 | 1,440.934 ms | 504 → 504 | 35 |

Each anchor arrived through ax_created path 1. Each distinct second ID had exactly one suppression followed by missing, ax_found and registered, all in application generation 2 in its own session. Both recovered through missed path 3 within the lease. No history overwrite or residual candidate. AX/CG, nonce titles, Space and BSP identities matched and both windows showed zero geometry delta and observed_fit. The asynchronous observer retired after each recovery. Both archives verified with zero losses, both cleanup reports passed, padding returned to zero, float and the empty label were restored, and subsequent guest checks found no ordinary windows or running daemon. RQ2 disabled recording after diagnostic startup and before the first stimulus.

Both receipts are **passed_partial_coverage**. These two timings do not establish a recording overhead difference. RQ3 real-app launch/relaunch, RQ4 adverse timing and performance, original zero-padding edge placement, real hardware and promotion remain open.

### Further e41a979 trials

* The [floating recovery trial](window-management-recovery-2026-12-10.md) passed FQ2, FQ1, FQ9, FQ3 and FQ5. Observed automatic, user and scratchpad holds spanned 12.233, 12.853 and 12.431 seconds respectively. FQ4 refused a 2.213-second gap. The 101-event archive verified, cleanup passed and zero padding was restored. 3e9025a budgets the probe within the polling interval.
* The [two Zen trials](interactive-qualification.md) stopped before the first drag on a guest Notification Center overlay and before ordinary URL submission on changed focus identity respectively. Both archives verified (49 and 41 events), with cleanup passed and zero drops. 24c373a adds a pre-input stability check. No overlay exception was added. No managed trial on this build.
* The real guest broker and Textual test pilot exercised timeline, topology, performance, overview, pause and resume. A stalled subscriber disconnected while the healthy reader advanced to 445. A bounded SIGSTOP on the isolated empty-desktop child caused one timeout. After SIGCONT the same session delivered through 460 with no gap. Broker exit 0, daemon SIGINT, clean final preflight. This establishes the controlled failure paths only. No human interaction, nonempty UI, long-duration or overhead acceptance.
* The third private transfer included the prior replay outputs. SHA-256 `06466aa5194f0608570d69b3dfe6df83a970123540e3b50b8dd314fbc9b68dc2` matched on guest and host. The gate files and guest-only test launchers are retained outside the repository.

## Polling and focus · 24c373a6bf316e2677bbcd80c258600a73a5dbaf

The fresh 26B123 guest checkout includes 3e9025a hold scheduling and 24c373a focused-field checks. The 95 focused tests and driver syntax check passed in a separate source copy. The exact checkout passed 1,279 Python cases, four optional skips, 56 native cases, portable and sanitizer controls, and 483 Textual cases. No build warnings. The UI driver digest is `05e2a016bf4215a71ec13781c8f7084ca170e79ddc942160ba0ae834600a87d5`. The other four ad hoc signed files retain the 9cb25b22 digests. Preflight and Gate B passed on the same empty display and Space.

* The Zen fixture passed navigation and exact selection and submitted the first native drag. Its system-wide AX witnesses and CG checks matched both endpoints. The pointer subsequently read [1028,527.7], the intended destination. After 33 observations two windows remained instead of three. The 60-event archive verified with cleanup passed and no profile references or drops. Managed Zen withheld.
* FQ1, FQ2, FQ3, FQ4, FQ5, FQ9 and FQ12 passed with the opt-in inset. Fixed-to-resizable transitions retained ID 196/token 4294967492 and, with recording off, ID 205/token 25769803981. Recorder sequence held at 3840 while off. Each exclusion had 20 observations spanning 12.229–12.355 seconds, with maximum gap 0.713 s or less. FQ7 observed a distinct successor for 6.568 seconds without a deterministic in-flight barrier. Archive integrity verified with 168 events, no losses, successful cleanup and restored zero padding. Partial coverage only.

### Obsidian control on 24c373a

The official [Obsidian 1.15.1 image](https://github.com/obsidianmd/obsidian-releases/releases/tag/v1.15.1) matched release SHA-256 `e05c7e3e2262b14c965bb246dcb74a30fc9098bd669e42957c4d9f788d04fdf4`. The private guest copy passed deep strict verification (md.obsidian, 6JSW4SJWN9), executable SHA-256 `ca6cd77f27bc57ccbc6944f882b4b98fbfba9fbebab10ca001ee6e6dfd26bcc5`. The guest-only controller used an isolated new profile and vault, exact process and foreground session checks, the FQ runner's preparation and inset, independent native inventory, snapshot and cleanup. No tab actions, fault injection or personal data. No nested Tart VM was started for this control.

The first attempt requested AX inspection before any ordinary window was observed. The helper could not establish trust or a live application. Independent preflight still reported trust and the failure snapshot showed no window. Cleanup and the 28-event failure archive verified. A fresh control required an owned, in-bounds CG window before AX inspection.

| Launch | PID / WID | Application / window generations | Observed path | AX, CG and cache |
| --- | --- | --- | --- | --- |
| First | 23986 / 211 | 3 / 4294967507 | 1 ax_created | [2,33,1436,784] |
| Relaunch | 24177 / 217 | 4 / 8589934809 | 5 launch | [2,33,1436,786] |

Both managed windows reached two stable observations on Space 1 with asynchronous observer admission, exact title, role and capability checks. The operational history contained one registered row for each and no candidate gap or overwrite. Both independent visibility probes were comparable and reported no candidates in scope. Both clients exited zero. Cleanup restored original padding, label and layout. The 35-event archive verified with zero losses. This is a negative control for ordinary admission. Different heights across launches do not prove intended geometry or settlement. Neither launch demonstrates recovery of the December 11 incident.

### FQ6 and replay on 24c373a

A private guest adapter required sole Space, owned foreground fixture and independent visibility before changing global management in the supervised daemon. Four off/on cycles preserved the ordinary window's identity (223, none → global → none), explicit user float (223), scratchpad (228) and manage-off rule (229). Eight holds spanned 12.044–12.629 s with maximum gap 1.024 s. All eight archive files verified, 217 events, no losses or residual windows and restored zero padding. This adds FQ6 only. FQ7 lacks a deterministic barrier and FQ8, FQ10 and FQ11 remain open.

O7/O8 replay of the two independent Obsidian captures preserved the recorded revision gap 254 → 340. Original and extracted observations reported sampled comparable visibility with no candidates in scope. Timeout and partial CG produced unobservable results (missing observation and incomplete CG respectively). Late reads and window reuse failed bracket compatibility. Denied AX retained sampled visibility but marked AX untrusted and eligibility, membership and geometry convergence unobservable. These are injected offline controls.

Private evidence-04.tgz includes the three guest adapters, logs, manifests and records. SHA-256 `a1fbdb903d3faa0a8182b89efbba8a75f1623cea84bb58247a72d540fec0f2e7`.

## Deferred publication and guarded drag on 9152123

The clean Tart checkout at `915212340f9a50532c9b7527e17e90f302ad0d0a` passed 1,283 tests with four skips, 56 native checks and 483 dashboard tests. Signed suite verification, preflight, UI trust, running verification, smoke, C2 IPC and empty desktop capture passed on 26B123. The ad hoc daemon SHA-256 remained `c087b3a64001fbfff5689b5835176621cba24bce85c88a29e212e6300572d3b0`, driver `f46bb24d84a8bf874c43ae153a6fac11d8d3bd82c5829892ecad3823a9f434ac`.

The G1 supervisor resolved symbols and rebuilt the identical helper `9f14b70a25d0a9d3323458842bd4bdb34d6d457c903e7bdd599f35a2d0124713`. After 400,829,000 ns of run-loop service, unshown WID 231 still returned four unpublished zeros. It stopped after this mismatch. The elapsed interval alone was insufficient. Neither ABI correctness nor behavior on visible windows is established.

The first Zen attempt reached selection and refused input because WindowServer PID 167 WID 2 covered the destination. Its layer 2147483630 matched the guest's queried cursor level. The pointer independently read (1028, 527.70), exactly the previous endpoint. The 48-event archive verified, with zero losses, no profile references, passed cleanup and empty desktop. For an independent control the guest cursor was centered on the empty display before launching a fresh profile. No overlay exemption was added.

With the pointer independently verified at (720, 450) before launch, both AX and CG checks passed on WID 260. The pointer matched the origin and destination before release. The smoother drag did not produce a third window within 31 observations. The 60-event archive verified with no losses, no profile references, cleanup passed and empty desktop. No managed Zen attempt. Zen 1.24.3b's packaged browser/omni.ja contains tabbrowser/drag-and-drop.js, which calls moveTabToSplitView before the detach path, and zen-components/ZenViewSplitter.mjs, which installs dragover handling when zen.splitView.enable-tab-drop is true. Both it and browser.tabs.allowTabDetach default to true. This suggests a separate profile control, without establishing the cause.

### K1 tap mask control

A private adapter compared CGGetEventTapList rows for the single supervised child against independently computed masks, diagnostic status and config readback. The initial adapter wrongly expected off as output. The existing ffm_mode_str prints disabled. After correcting only that expectation, PID 30664 had exactly one enabled default HID tap per sample. Off (1073742046, ID 861021530) → autofocus (1073742078, ID 278722862) → autoraise (same mask and ID) → off (1073742046, ID 233665123). All reported zero failures and matched CG. No ordinary windows, no other daemon, one Space throughout. Preflight passed after shutdown. This samples steady states and does not prove transition continuity, click delivery, failure recovery or permission revocation.

Private evidence-05.tgz, SHA-256 `211e3febabb72295b35f3d0a22d4d594be88e952153aa4b4774175f49fd31ff9`, covers 9152123 through the tap control. All five private copies verified against the local checksum list.

### Split-view control

A guest-only adapter on 9152123 appended only `user_pref("zen.splitView.enable-tab-drop", false);` to the newly generated profile before launch. Both detachments from 284 succeeded and the fixture closed 303 and 308. All 15 phases and ten actions completed. The 69-event archive verified with no losses, empty desktop, no profile references and passed cleanup. This supports competition from split-view handling. It does not prove which code ran in the failing session. No managed or default-profile credit. The subsequent shared runner option passed 63 focused guest tests including the unchanged default and exact preference reporting.

## Explicit Zen control on 1bb3ce1

At `1bb3ce10ae45095c3d451501f16187c917aefe9b`, the clean checkout passed 1,285 local tests, four skips, 56 native checks and 483 dashboard tests. The ad hoc suite's five SHA-256 hashes were unchanged from 9152123. Preflight, signed suite, UI probe, running, smoke, C2 IPC and daemon shutdown checks passed on the same 26B123 guest. Inventory confirmed one empty float Space 1 on display 1.

With `--disable-split-drop` recorded, the fixture verified 15 phases. Base 319 and ordinary 330 survived both native detachments and closes of 337 and 343. The 64-event archive verified with zero drops, passed cleanup, no remaining profile references and empty desktop. This reproduces the earlier temporary adapter result on the committed runner. Both controls were scoped to fresh disposable profiles.

### Managed Zen at 1440 × 900 points

Strict result **failed**. Base 354, ordinary 365 and first detach 372 reported path 2. The scoped arm suppressed one creation of 378 for PID 34240 generation 2 on Space 1. That exact ID recovered on path 3 after 1,198.67 ms. Observer admission and the asynchronous title worker were exercised. No prepared-metadata credit and no second Space. The baseline, ordinary pair and final pair fit. Both detachment phases and titles overlapped. During detach2 the requested 360 × 394 tiles held 500 × 495 windows and the requested 720 × 394 tile held a 720 × 495 window. Four overlapping pairs were observed. These observations do not establish reported minima. The 90-event archive verified with zero losses and cleanup passed. Independent desktop, process and preflight checks found no remaining ordinary window, Zen process or daemon.

A session-only display control keeps 2880 × 1800 physical pixels while changing from 1440 × 900 points to 2880 × 1800 points. The first mode selection refused before mutation because the default mode list omitted active HiDPI mode 20. Including duplicate low-resolution modes identified both 20 and 26. Both identities and pixel dimensions are checked. The guest's display and Space remained 1. The same signed suite passed running, smoke and IPC again. Four invalid-window messages in the 30-second interval already preceded daemon launch and remained four through shutdown. A fresh preflight read zero before fixture launch. Build logs are in the parent results directory, where a separate warning check returned no matches.

### Managed Zen at 2880 × 1800 points

The standalone fixture passed all 15 phases, including native detachment and closure of 408 and 413 with original 390 and ordinary 401 preserved. No residual profile references. The managed runner used the same split-drop preference, preselected Space, suppression witness and strict feasibility requirement. **Partial coverage**. All six measured phases fit. At detach2 all four actual frames equaled their targets. Base 420, ordinary 431 and first detach 438 reported paths 0, 2 and 2. For PID 36120 generation 2 on Space 1 exactly one suppression of 444 was followed by path 3 recovery of 444 after 1,046.321 ms. Observer admission and async title worker exercised. The second Space was unavailable and the prepared-metadata paths remained unexercised.

The 65-event standalone and 89-event managed archives verified with zero losses and cleanup passed. No remaining Zen process, daemon or ordinary window. Session mode 20 restored and verified, original desktop 1440 × 900 points, identical signed suite. Available points and scaling both changed, so this does not establish a single cause. The smaller layout failure remains open.

Private evidence-06.tgz, SHA-256 `b058cee49bf7e5e324d9fdcb54b38b7dc1e0349560a93edeaf53753bcdd6b2e4`, preserves the profile experiment, mode adapters and both managed and standalone results.

## Visible limits and mouse delivery on 7d4878c

On the same Tart guest, `7d4878cbd50059198dfe3b449ca3c52c9f047ad6` passed 1,292 local tests, four skips, 56 native checks, 483 dashboard tests and Gate B. All five suite hashes matched 1bb3ce1. The earlier focused G1 run passed 38 checks.

### G1 visible mismatch

Helper SHA-256 `b424e1325f380d7d5332681bb110dd5a134939392c2e3bb409afb65c3cb066a5` resolved all dependencies on arm64 26B123. The same helper tested a centered, visible, mouse-ignoring accessory window on an empty single display. WID 455 passed the pre-read CG and AppKit identity checks after 304,040,000 ns. The first read again yielded four raw zeros. The first mismatch stopped the trial. Independent desktop check empty. Visibility and a run-loop interval were insufficient under this control. No ABI validation, automatic retry or production consumer. Further investigation needs a discriminating publication witness, such as an independently observed constraint update in a different application lifecycle.

### K1 unmodified mouse delivery

A private guest-only controller included the existing qualification UI driver's guarded CG/AX hit checks and reserved release, launching only its own AppKit receiver. The first baseline refused before input. Instrumentation on the second showed AX focus and sole window but no foreground confirmation. Servicing the controller's default run loop instead of sleeping allowed the exact foreground check to pass. All attempts retained. The final ad hoc helper hash was `fbcc0796bb20ad7a66a1322e86665d5deec5464d5e6bd5e1fba909bb5c2256e6`.

Without a daemon the receiver PID 38843 WID 468 recorded 20 events. With inert daemon PID 38908 and one independently enumerated enabled HID tap 1914544919 mask 1073742046, PID 38962 WID 474 recorded the identical event types and coordinates. Both had a down/up at (620,341), a down at (620,411), 16 drag events at ten-point increments, then release at (780,411). Endpoint and ownership checks passed, no residual daemon or ordinary window. This is ordinary unmodified synthetic HID delivery in a float Space. No modifier resize, physical input, tap refusal, permission revocation or performance claim.

Private evidence-07.tgz contains the adapters and logs. SHA-256 `33a32e39026f98905ce7858d505f3a0493908d8531dd937fdf6423198f00af38`.

### K2 creation effects on 7d4878c

Two additional runs used the RQ controller with the two-point inset. A guest adapter installed two manage-on one-shot rules, each matching one exact nonce title, plus one window_created signal restricted to the two titles. The action appended only the window ID to a fresh private local file. It sampled both rules before creation, after recovery and after a refresh of already tracked windows.

| Recording | PID | Ordinary → suppressed and recovered | Recovery ms | Sequence | Archive events |
| --- | --- | --- | --- | --- | --- |
| Standard | 39508 | 484 → 485 | 1095.759 | 651 → 1023 | 36 |
| Off | 40307 | 491 → 492 | 1489.819 | 649 → 649 | 38 |

Both anchors were ax_created path 4. Each consumed only its matching one-shot and produced the sole signal ID. The second ID was suppressed once and recovered as missed path 3 in the same application generation. Its one-shot remained pending. The signal files still contained only the anchor IDs two seconds after refresh. The final snapshots retained both generations, without truncation or structural violations. Both nine-file archives verified with zero losses, passed cleanup, restored labels, zero padding and float layout. The observation is time-bounded. Refresh of two tracked windows cannot establish the admission path of an untracked window.

In a separate float-Space trial the AppKit receiver PID 40737 created WID 494 before daemon PID 40755 started. Independent AX/CG and the Space inventory confirmed identity. The daemon reported initial path 0, generation 4294967790. Refresh preserved that generation and cause. The same fixture closed 494 and created 499, which arrived through ax_created path 1, generation 8589935091. Both were application generation 2. Final desktop and daemon inventory empty. Neither delayed startup nor multi-display placement was exercised.

Private evidence-08.tgz SHA-256 `8c46cb56cb8dcc82e3df998c00c016629ee3d80bf5764884893a471293207aed` includes both adapters, the RQ trials and the startup control. The startup adapter has raw observations and logs only.

### K1 same-Space placement on 7d4878c

After RQ1, WIDs 501 and 506 swapped and warped back. Setting stack insertion on 506 produced a third ordinary CG row, WID 507 at [720,33,718,784], owned by daemon PID 40913. The controller stopped before the next warp. Appearance and geometry alone do not prove a feedback window. The 37-event failure archive verified with cleanup passed. A separate direct stack control on 509 and 514 passed swap, sibling warp, stack and refusal of a same-stack warp. Both remained exactly [2,33,1436,784] after refusal. Independent application AX and CG observations, managed Space, generation, BSP leaf IDs and raw target areas agreed. The 36-event archive verified. Both had zero losses, restored padding, label and float layout. Private evidence-09.tgz SHA-256 `669c7de436ecdd5c94e960e90428dea082d0956eece7eb4cfd68fb38ab304dd9`.

## Insertion identity on daf2edf

Guest commit `daf2edfdf2ff2490a8ed7a0df5902d1c2b21b167`, ad hoc daemon SHA-256 `a4d5dd25d316c7ba2cf1bf573172e5b2a39c8b8e20ab249ca7f9021097b4e890`, passed 1,292 Python tests with four skips, 56 native checks and 483 dashboard tests. The four helper hashes matched 7d4878c. Signed suite, preflight, running, smoke, IPC and empty Space checks passed. The private insertion verifier accepted one positive control and refused ten invalid cases.

The fixture PID 44794 had WIDs 516 and 521 after exact RQ1 recovery of 521. Swap exchanged frames. Sibling warp restored them. After stack insertion, the controller required exactly three CG rows on display 1 including both unchanged fixture identities. Two reads agreed on daemon PID 44414, WID 522, view insertion point 521, direction 111 and node area [720,33,718,784] matching the independent overlay bounds. Only ID-addressed IPC was used. Warp placed both windows at [2,33,1436,784] in one leaf. No insertion point, direction, feedback ID or CG overlay remained. A subsequent same-stack warp was refused without placement change. No map/tree violations, truncation, dropped evidence or cleanup error. The 36-event archive verified. Padding, float layout and empty label restored. This covers one Space and does not prove cross-Space or display transfer. Private evidence-10.tgz SHA-256 `4bb20c09c8101ca994cff39b7e2010931aea14773d087ad532c381ffe2f28737`.

### Historical C0 preparation

The isolated guest checkout of 98ce3860755fbce5c0b8c5b5e6f63fc7aa257a95 has unchanged source, makefile and assets against parent 037a9a419a449fba7b656adda3085850ac158290. Inert config matches the candidate. Local results were 106 Python, 43 native, ad hoc SHA-256 `6c617b347c0506d904e65fa76c78be0f2303324f931f2f493ffccb150a228be8`. Historical preflight verified identity and no daemon. It cannot check the reference's existing AX trust. This stage did not launch the reference daemon or establish comparative performance.

## Performance at daf2edf

All trials used the same ad hoc binaries, two-vCPU guest and inert config on an empty desktop with one Space on one display. Verbose foreground children, no SA loaded by the trial, screenshots off. Host activity was uncontrolled. No acceptance for a populated workspace or host deployment.

* Candidate-only comparison, recording off then standard. Both endpoints confirmed profile and PID, with the same queried IDs and settings. Three 15-second idle and 120-request repeats per setting using the existing C0 collector's measure and budget functions. Off recorder after diagnostic startup is distinct from an uninstrumented historical build. The one violation was displays p99 in repeat 2, 29.155 ms vs 26.683 ms. With 40 domain samples per repeat this is the maximum. Private evidence-11.tgz SHA-256 `b740b03305ba0ea1e314b8f96e04411e25b3870d4b19be688ea05658b431d95f`.
* Matched C0 → candidate. After explicit authorization for the guest startup check, no prompt was observed, no grant made. The historical daemon and candidate separately passed identity, running and smoke. The current collector ran against each clean root using its corresponding build stamp and runtime identity helpers. The reference was pinned before candidate launch. Standard profile 2 verified before and after in one session. Three repeats per build, 120 queries per repeat, 150 ms requested period. Actual query blocks lasted 28.57–29.57 s, so the requested cadence was not sustained. CPU, memory, OS, counts, configuration and within-run identity checks matched. Recomputing the comparison reproduced **18 latency violations**, none for RSS or CPU. The prior seven host violations remain a separate result.
* Attribution. A fresh standard daemon received 100 seeded interleaved blocks, each containing three domains × six modes plus two version controls. Same ID digests throughout. All 2,000 observations retained. Additional inventory checks during this slower-than-expected session and variable launch times make this explanatory only. The maximum profiled invocation took 111.361 ms including 28.440 ms preparation, 1.240 ms receiving and 81.499 ms outside the inner client interval. That residual includes subprocess and exit overhead. It is not a direct launch measurement.

| Guest repeat | Violations against C0 budget |
| --- | --- |
| 1 | displays p95, spaces p50/p95, windows p50/p95 |
| 2 | displays p95/p99, spaces p50/p95/p99, windows p95 |
| 3 | displays p50/p95, spaces p50/p95, windows p50/p95/p99 |

Worst windows p99 was 68.096 ms vs 35.502 ms. Reference JSON SHA-256 `801d13ae3abf82ecf0950b228195fdcac72a183987007c50150cfa2577072e96`, candidate `82cb1afbd2000a6d0e3aadbf4c86f9b01efa3897059c2c4dbc37d951f352abba`. Private evidence-12.tgz SHA-256 `2ae735e0349f7a2ee7dc695c08b2bfe95fea818f1861c8a82bb972d2f6f67d31`.

| Attribution mode | n | Median ms | p95 ms | p99 ms |
| --- | ---: | ---: | ---: | ---: |
| C0 version | 100 | 7.191 | 17.438 | 19.697 |
| Candidate version | 100 | 7.354 | 17.886 | 22.363 |
| C0 CLI | 300 | 7.794 | 18.363 | 21.965 |
| Candidate CLI | 300 | 9.509 | 22.160 | 36.679 |
| Candidate profiled preparation | 300 | 1.616 | 3.208 | 4.273 |
| Candidate profiled receive | 300 | 0.326 | 0.745 | 1.010 |
| Raw legacy | 300 | 0.609 | 1.860 | 2.844 |
| Raw framed | 300 | 0.623 | 1.664 | 2.389 |
| Timed socket owner portion | 300 | 0.316 | 1.014 | 1.472 |

The client performs an account lookup before connection. The observations justify testing the existing UID endpoint directly. They cannot establish lookup cost or explain the prior tails by subtraction.

## Private socket client · f9eecced1ed44c93a211b68e94322109b49efa86

The [I04 change](c2-runtime-endpoint.md) selects the published UID socket before considering account discovery. Clean guest checkout, ad hoc signed yabai SHA-256 `3f09ee22d03ea4c84caed8b0bb757010d8712ab5577215f3485ed6be2ca00d29`. Guest local suite passed with 1,292 Python passes, four optional skips, 56 native passes, portable and sanitizer checks. All 483 separate dashboard tests passed. No warnings in the build and helper logs. Suite verification, preflight, running identity, smoke, 12 transport checks, visibility capture and final idle preflight passed. No ordinary windows on the single float Space.

Q1 **failed** against the same pinned C0 JSON above. The candidate used the same three-repeat collector and settings. Standard recording remained active in one daemon session. Query blocks took 28.73–29.61 s. The requested 150 ms cadence was again unsustained. The first repeat exceeded windows p99 (38.639 ms vs 35.502 ms). The second passed. The third exceeded displays p99 (61.368 ms vs 28.156 ms). All CPU, RSS, median and p95 checks passed. With 40 measurements per domain per repeat, p99 is the observed maximum. Retain both violations. Fewer violations in a different time interval do not isolate the cause.

### Interleaved clients on f9eecced

On a fresh standard daemon the previous daf2edf and new f9eecced CLI ran in 100 seeded randomized blocks. Each block had a version call per binary and seven modes per domain. Every row checked against the workload. All 2,300 observations retained, including large outliers. Additional guest progress reads and uncontrolled host activity during this run limit timing interpretation. The saved comparison and attribution summary both reproduced from raw records.

| Mode | n | Median ms | p95 ms | p99 ms | Max ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| Prior version | 100 | 7.141 | 14.888 | 20.324 | 86.147 |
| New version | 100 | 7.847 | 14.091 | 15.772 | 16.792 |
| Prior CLI | 300 | 9.435 | 17.369 | 24.645 | 33.209 |
| New CLI | 300 | 8.120 | 14.126 | 19.314 | 26.634 |
| Prior profiled preparation | 300 | 1.680 | 3.228 | 4.098 | 11.651 |
| New profiled preparation | 300 | 0.018 | 0.047 | 0.098 | 0.262 |
| New profiled receive | 300 | 0.394 | 0.876 | 1.335 | 1.531 |
| New profiled outside inner interval | 300 | 7.470 | 14.522 | 20.210 | 23.623 |
| Raw legacy | 300 | 0.584 | 1.278 | 1.737 | 2.034 |
| Raw framed | 300 | 0.568 | 1.325 | 2.924 | 29.800 |
| Timed socket owner portion | 300 | 0.306 | 0.719 | 1.244 | 4.520 |

Within the same block and domain the new client reduced profiled preparation in 300/300 pairs (median saving 1.665 ms) and unprofiled total time in 220/300 (median saving 1.570 ms). These controls support the discovery change. They cannot assign the two Q1 outliers to a phase. A future diagnostic run should retain correlated process, client and server timings for the same slow requests, separately from unchanged Q1.

Candidate JSON SHA-256 `1bd866c1c529075e1ebc7005ff6c9615e606fe1ef5619bf250a36f665eb1d9da`. Attribution JSON `9ade648fd336138cd9093b822410028812088745dbf020fc3845714ad58fdfa0`. Private evidence-13.tgz `0096a38cfa0908be21c2087b8be43a98278a5dcabae5cf60b1ee9a3b5a84d5db`. Suite identity, empty desktop and idle preflight verified after cleanup.

## In-flight FQ7 control in an isolated build

Disposable guest-only commit `72886e53f26661ce71e257c4b704f11c1c926ba9` based on f9eecced, ad hoc binary SHA-256 `2c746bff6cdcb15c76126cbaaba169281fe3877624bd19e7791d89117ba37638`. The private patch logs window removal, result eligibility and a requested 720 ms worker pause after successful movable, resizable AX collection with known negative minimized and fullscreen values. The owner keeps processing. No change to the result predicate, one-second deadline or development binary. The guest local, native, sanitizer, dashboard, signed suite and live IPC gates passed with the same counts as f9eecced.

Each run started with a new supervised daemon and small fixed AppKit fixture on the sole inset BSP Space. Both verified automatic exclusion before unlocking the same ID. Times below use the daemon monotonic clock from job submission.

| Trial | ID / token | Read held | Removed | Released | Evaluated | Result |
| --- | --- | ---: | ---: | ---: | ---: | --- |
| Live | 524 / 4294967820 | 1.076 ms | after result | 826.149 ms | 826.223 ms | current and fresh, automatic → none, tiled |
| Retire | 530 / 4294967826 | 0.877 ms | 206.263 ms | 806.477 ms | 806.524 ms | absent and fresh, no recovery |

The owner removed the retired window before release. The result was rejected within budget. A normal successor 535 / 8589935127 opened **after** evaluation and stayed managed over ten observations spanning 6.343 s (maximum gap 0.795 s). This isolates an absent target. Same-ID reuse is covered separately in the synthetic fixture. Both runs restored padding and layout. Each eight-file archive verified with no timeline loss (31 and 41 events). Final trust, suite, idle and empty desktop checks passed. Private evidence-14.tgz includes the instrumentation patch and adapters, SHA-256 `e698b1528172af1abbdf3483add6bf83bd96df0bc9d5bf437338d878fa10f61b`. This test build is excluded from promotion.

## Stack cancellation and sticky intent

Two regression controls failed against f9eecced in a separate guest copy. With an off-front target, repeating stack insertion left the marker active. After a successful synthetic sticky request and singleton membership, a valid in-flight recovery cleared WINDOW_STICKY. The first run stopped at unexpected membership access. A more specific check demonstrated the flag loss after the insertion fix. At a833fa2a cancellation compares leaves, preserving both stack orders and clearing the feedback pointer. At fc684fba sticky intent survives singleton observations. An initial implementation reused the floating revision and failed four C3 transfer checks. The separate sticky revision preserved their original assertions. All 119 focused F1, K1 and C3 tests passed twice, including the final refused-unstick and transfer controls in the second run. Sticky acknowledgements here are simulated.

### Combined guest at fc684fbad7dc9fc52178a0c697bb879f6ed81fca

Ad hoc signed daemon SHA-256 `b447e27598fb07de97db9caf87a069f978170287825aef60bff8186a208573ab`. Clean suite matched. Local 1,292 Python passes, four skips, 56 native passes, portable and sanitizer checks passed. Dashboard 483 passed separately. Preflight, identity, smoke, 12 live IPC checks and visibility export passed. Single guest display, two-point temporary inset for UI runs, screenshot capture off.

* RQ1 suppressed and recovered ID 542 in 1,008.264 ms. RQ2 recovered 552 in 1,232.008 ms with recording off. Each used one suppressed event. After RQ1 the pair 537/542 swapped and warped back, then stacked. The marker for front 537 had CG ID 544. The marker requested on 542 had CG ID 545 with 537 still front. Both matched the daemon PID and raw area and both repeated commands cleared the marker and insertion state. Both windows retained AX frame [2,33,1436,784]. Same-stack warp refused with exit 1 and preserved both frames.
* FQ1–5, 9 and 12 passed. FQ7 destroy and recreate remained partial on this build. All three eight-file archives verified with 37, 36 and 160 events respectively, no losses, successful cleanup and zero padding restored.
* Diagnostic foundation smoke measured 120 requests per profile for off, minimal, standard and trace. Workloads matched, no structural violations, configuration unchanged. This is preliminary Q2 screening.
* Q1 guest comparison **passed** with the same pinned C0 JSON and unchanged budgets. The raw records reproduced zero violations including CPU and RSS. Query blocks lasted 30.187, 29.680 and 29.407 s. Requested cadence was not sustained. Standard recording in the same session verified before and after. One empty guest comparison cannot close host or populated-workspace performance. Neither fix targets timing, so this run cannot explain the earlier tails.

| Repeat | Displays p50 / p95 / p99 ms | Spaces p50 / p95 / p99 ms | Windows p50 / p95 / p99 ms |
| --- | --- | --- | --- |
| 1 | 6.205 / 7.733 / 23.594 | 6.511 / 7.978 / 8.757 | 6.705 / 8.492 / 34.395 |
| 2 | 6.807 / 8.630 / 10.179 | 7.200 / 8.546 / 11.759 | 7.273 / 9.172 / 12.845 |
| 3 | 6.486 / 7.813 / 7.890 | 6.462 / 8.109 / 9.191 | 6.496 / 8.005 / 9.402 |

Candidate JSON SHA-256 `b731d6dd0fe63bdd480f2432e3e5d7479cd68a3e5a30cb4cc8c2d25d31f4d2ee`. Private evidence-15.tgz `20aa6c266cd4ea34417cbedbcb76acb0d816508232f8258677d32610434f98f1` includes the failed and corrected focused controls.

## Drag feedback · 70e4d156cb318847db8e79197c808d8032120f0e

The prior drag handler's unmodified marker-setting block in a guest test copy failed a first explicit stack command while hovering with the same direction. The command cancelled the preview instead of creating the requested insertion point. [Separate ownership](k1-tree.md#explicit-marker-and-drag-ownership) and guarded feedback allocation passed 119 focused guest tests across K1, resize and C3. The final guest build used ad hoc daemon SHA-256 `21fa6cc6ceb0452d8cf0533d4c2769201f0805b83a3ae509e42fb7112b29cd9c`. Clean local suite passed with 1,292 Python passes, four skips, 56 native passes, portable and sanitizer checks. Dashboard 483 passed. Signed suite, preflight, smoke, live IPC 12/12 and visibility export passed.

### Synthetic title-bar drag and simultaneous CLI

Private guest helpers used the existing driver guards, a preallocated mouse-up, fixed bounds and exact identities on the AppKit registration pair. Mouse-down at (900,46) in the right window, 36 drag events to (408,72) over the left window. Both system-wide AX hit tests matched the intended ancestors and both pointer positions matched. During each hold, the daemon feedback ID and independently visible CG frame had to match the destination node's raw area. The trial admitted only the two fixture windows and that verified marker.

* 565/570. Transient CG marker 571 had no insertion point or persistent direction. Release tiled 570 at [2,33,1436,392] and 565 at [2,425,1436,392], no residual markers.
* 577/578. First simultaneous run failed after recording marker 579, explicit north marker 580 and clear state. The failure snapshot showed the expected split. The script used 120 relative sleeps in the hold and had no individual assertion messages on the final release path. About 9.5 seconds separated the during and failure snapshots. A delayed release is plausible but the exact assertion is unproven. Retain this failure.
* 582/587. Replaced the accumulated sleeps with a 2.2 s monotonic hold, retained the six-second release response bound and instrumented release. Transient marker 588, insertion point and direction zero. The first explicit north command produced 589 on 582 with direction 360. Repeating the command cleared all three fields during the hold. Release succeeded after 2.2075 s. AX frames settled to the same top/bottom split, with 587 on top. No keyboard modifier or personal hook.

All three archives verified, 36/38/38 timeline events, no losses. Guarded cleanup restored the empty Space, padding and layout. This covers a controlled drag on one BSP Space only.

### Adverse registration timing

An additional RQ1 run paused only the supervised native fixture after the exact second ID was suppressed and both owned windows were visible. The child was stopped (ps state T) and resumed in a finally block after 3.850 s. A history request during the pause took 7.233 ms. ID 596 had suppression, missing, two AX errors, then ax_found and exactly one registered event 4,529.155 ms after suppression. No false absence. The same application generation 2 retired after fixture exit. Nine files and 36 events verified with cleanup and no losses. This adds a single RQ4 retry control. Persistent failure, broader timing and performance remain open.

The separate recording-off RQ2 stall verified ID 609. The fixture was paused for 3.849 s and the history query took 6.554 ms. Both adverse trials recorded two AX statuses of −25204, no false absence, then one exact admission. The off run saw pending membership before suppression, recovered in 4,560.960 ms, and retired the same application generation. Recorder sequence stayed at 600. Nine files and 36 events verified with cleanup and no losses. The single query during each stall cannot establish a responsiveness distribution.

### Pressed-button FQ8 control

With the signed candidate and an isolated fixed window, a private helper verified the foreground process, exact AX title, frame and system-wide hit, matching CG owner, clear initial input state and pointer before pressing an unmodified left button over blank content. It reserved a release first. The helper counted 152 positive combined-session button reads through 15.490 s, largest gap 177.020 ms. The fixture switched to resizable on the same ID 598 / token 4294967894 while held. Twenty independent observations spanned 12.275 s with maximum gap 0.718 s. The window stayed automatically excluded. Mouse-up posted and button state cleared. Management history shows one FLOAT_RECOVERY_RESULT 715.742 ms after release request, followed by verified tiling and restored empty desktop. Nine files and 51 events verified. This tests the observed button state, not a physical gesture, Mission Control or every instant between samples.

### Q1 on 70e4d156

All three repeats **passed** against the original guest C0 reference. Recomputed comparison matched with zero violations. Profile 2 remained active on the same daemon session. Elapsed query blocks were 23.369, 23.245 and 23.660 s. The 150 ms requested cadence was again unsustained. The worst p99 across repeats was 14.175 ms for displays, 13.817 ms for Spaces and 14.413 ms for windows. Candidate result SHA-256 `ac17908f1ea7fbad7c317167070b4fed1502802036e2cae05e5f7cd1f0007f75`. The quiet guest pass does not erase earlier failures or qualify a populated host session.

### Recording-off stall and steady pair

The recording-off stall above also returned AX status −25204 twice. In a separate recovered two-window trial, stable no-gap observations ran for 120.296 s with standard recording and 120.277 s off. Each phase retained 25 samples at five-second target intervals, with matching IDs, generations, AX/CG geometry and BSP membership. Scan counts advanced 28 → 189 → 350. The reconciliation counters stayed at one submission, one completion, one registration and zero errors. There were no new operational history events. Recorder sequence advanced 1028 → 1946 in standard and remained 1968 while off. Queue high water was six. Sampled RSS ranged from 61,904 to 62,000 KiB in standard and 60,176 to 62,032 KiB off. Cumulative process CPU time increased by 0.22 and 0.09 seconds respectively. Eight files verified with 45 events, no drops and successful cleanup.

The harness itself queried AX, CG, status and inventory. This witnesses no additional registration worker submissions after recovery. It cannot exclude other AX traffic, attribute overhead, establish long-run memory behavior or certify other workloads.

### R live resize failure at 70e4d156

The private Fn secondary-button helper (SHA-256 `435f306400ea8fd31589daad3d9addde4c538a1571a5d62ac57a187dafe428ea`) targeted the right member of a recovered AppKit pair with live resize enabled and preview disabled. It moved from (870,425) to (950,425) in 20 smoothstep samples and held for 2.387 s with release reserved. IDs 618 and 623 began at [2,33,718,784] and [720,33,718,784]. Both active-gesture samples and settlement gave [2,33,788,786] and [790,33,648,786]. AX and leaf geometry agreed. Root [2,33,1436,786], ratio 0.548746, padding two on every side, no gap.

The height check failed first. The split also stopped ten points short of x=800. Per-step integer truncation with the two-point threshold predicts exactly 70 points for this sequence. Re-reading constrained display bounds is a separate hypothesis for the height change. Neither observation identifies an OS cause. Stopped before classic or preview. Archive verification passed for 13 files and 38 events with zero drops and clean teardown.

Private evidence-16.tgz SHA-256 `fb18cf937a8b707708ca78759a330e4e0c084e0634411e6868ae5056937cbdbe` includes the hover, recovery, performance and failed R trials above.

## Split resize · 1ac836e4057ee9c1a2536818a6e171b22558f277

Clean detached arm64 27.2 (26B123) guest. Ad hoc signed binary SHA-256 `22dd02b5dba24f1d35f25c7c59fc664cbc558a9b3b1e9391e31a1f1c9f9956cc`. Suite identities are in travel-results/qualification-suite.json. The [R0 report](r0-resize.md#fractional-pointer-movement-and-constrained-bounds-at-1ac836e4) covers separate red, pointer-only and combined controls. The full local run passed 1,292 with four skips and 56 native successes. Dashboard passed 483 separately. Suite verification, preflight, inert startup, smoke, transport and visibility completed on one empty 1440×900 display and Space.

The private ad hoc signed helper SHA-256 `c9decf053c41cc4f1ee86fbb9dd8a929114b9ba1bbcadef3676835ca630156e0` used the same pointer trajectory as the failed control. Each scenario verified RQ1, setting readbacks, frame and generation stability, then two active-gesture samples and settlement. Every pair started at [2,33,718,784] and [720,33,718,784]. Every pair finished at [2,33,798,784] and [800,33,638,784]. The outer edge remained at x=1438. No screenshot was taken.

| Mode | Window IDs | Held seconds | Observed while held | Events |
| --- | --- | ---: | --- | ---: |
| Live | 625, 630 | 2.456 | Both AX/CG frames and leaves at final positions | 37 |
| Classic | 632, 637 | 2.356 | Only right client changed, tree unchanged | 37 |
| Preview | 639, 644 | 2.391 | Both clients and tree unchanged, yabai overlay 645 on layer 102 at [2,33,1436,784] | 36 |

Each nine-file evidence set verified without capture or timeline drops. Layout, label and padding restored. No ordinary windows, daemon or recent invalid-window reports remained. Overlay absent in the final layer inventory. These are sampled synthetic inputs on one recovered pair. Pixel accuracy, physical input, cross-display moves, native tabs, AX lag, and general R2 remain open.

### Failed Q1 at 1ac836e4

The unchanged comparison against the original C0 guest result failed. Recomputed results matched exactly. The second block (zero-based index 1) had windows p99 46.855 ms above 35.502 ms. This was the maximum of 40 window requests, with median 16.219 and p95 19.730 ms. The other window maxima were 21.052 and 19.723 ms. No other violations. Same daemon session and profile 2 throughout. Blocks lasted 23.330, 23.798 and 23.101 s for 120 requests each. The requested 150 ms cadence was unsustained. SHA-256 of standard.json `cc7ded5af4c7a690f72ece68b55e4ce2e6a3d982232f107d3625b13c590fd21f`. IPC functional checks passed 12/12.

A separate diagnostic alternated the previous 70e4d156 and current 1ac836e4 clients against one fresh 1ac836e4 daemon with the same inert configuration. Each client ran 90 queries, 90 profiled queries and 90 version controls. Order alternated within each pair, rotating the three domains and command order. Verified binary hashes, identity and empty fixture replies. Unprofiled query medians were 4.786 and 4.789 ms respectively, maxima 7.799 and 8.405 ms. Version medians were 4.432 and 4.442 ms. Median client wall time within the profiled queries was 0.315 and 0.309 ms. These observations show no sustained difference between clients in that separate workload. They cannot attribute the earlier spike or exclude daemon, launch or scheduling effects. The failed gate stands.

Private evidence-17.tgz SHA-256 `8f90b0cd061d1c89e0d163bc8770a4c459731290f6298c969499aa7418a4b298` contains focused controls, build receipts, GUI trials and Q1. Evidence-18.tgz SHA-256 `c853404e890978e4c6d7929bbe5804d3855551c3a8460482bb037aea637e5c8f` contains the paired diagnostic.

### Diagnostic profiles and separate timing screen at 1ac836e4

The stock native diagnostic harness matched all 480 identity responses on the empty guest. No structural violations or configuration changes. Manual incident finalized and exported privately. CG and full observer comparisons had no candidates. Reconciliation and title activity were unobservable. Each cell is the maximum of 20 observations in ms.

| Profile | Spaces CLI | Spaces framed | Windows CLI | Windows framed |
| --- | ---: | ---: | ---: | ---: |
| Off | 7.783 | 2.343 | 6.165 | 1.631 |
| Minimal | 6.175 | 1.561 | 5.839 | 1.895 |
| Standard | 6.108 | 1.419 | 6.356 | 2.479 |
| Trace | 51.698 | 1.208 | 8.480 | 1.591 |

The trace Spaces outlier matched its expected identity. Its row records only elapsed time. A separate screen rotated query, version and profiled query commands in 240 triplets with a 150 ms sleep **between triplets**. Profile 2 and session checked at both endpoints. Median / nearest-rank p99 / maximum in ms from samples.jsonl were 6.543 / 9.264 / 9.810 for ordinary queries, 6.004 / 8.762 / 9.820 for version controls and 6.466 / 9.293 / 9.677 for profiled queries. The child client interval from preparation through output had median 0.399 ms and maximum 0.830 ms. The slowest profiled query spent 0.656 ms inside that interval. The balance includes launch, exit and parent scheduling. The separate screen did not reproduce the Q1 or trace spikes. No attribution of those spikes or Q2 acceptance follows.

Private evidence-20.tgz SHA-256 `de16f91af1f6f71481c5e729af13bbeadf9bef5e8befbd0e9266e51e73ce81cd` and evidence-21.tgz SHA-256 `31c69b169945e937535dd15604df94f0f2ed9d576635f1067edcbc9a49571f6b` retain the native report and separate command samples.

## AppKit native tab observation

Guest-only accessory fixture on 26B123 with two owned windows and no running daemon. Separate observer process. No personal apps, input posting or pixels. The first control stopped after merging. AppKit kept 647 selected despite ordering 648 above it. The blocking input wait also coincided with AX error −25204. The revised control pumped the main loop and explicitly selected each member. The first failed trial remains archived.

* IDs 649/650, 651/652 and 653/654 each merged, switched and separated. Only the selected host appeared in AXWindows and on screen while merged. The hidden peer was ordered out with a positively empty Space list. Each tab's AXWindow was the visible host. AXTabs paging succeeded. AXSelectedChildren and the tab AXSelected attributes were unsupported. The strip AXValue pointed at the selected control and the per-tab numeric values changed correspondingly.
* The [4f47977f reader](n1-observation.md#appkit-strip-selection-on-26b123--4f47977f) was compiled as an isolated overlay on 1ac836e4. Reader helper SHA-256 `9f6d7652fad61b2b863ae1c86d1a3dddc6a6fa9eb21b7238c43f455d53790faf`. The strip reader returned indices 1 then 0 for 656 then 655. A persistent observer on 657/658 retained both original handles, WIDs and standard roles across grouping. Control arrays compared equal across selection.
* The full read-only adapter probe SHA-256 `244f48f5c2c4c3d40334e50cb2ac69fb609b67885402bc2aa211131925d2b57c` observed 659 and 660 in fixture PID 85756. First selection 660 gave two tabs but only one binding. NT_UNKNOWN, zero candidate members, 15 calls, 1.095 ms. Selection 659 gave two independent bindings. NT_SELECTED, two members, 35 calls, 2.112 ms. Exact single-row parent and level, PID, order and Space observations agreed for the visible host and retained hidden peer. After detachment both windows were ordered in on Space 1 at the same frame without a strip. Observer and fixture exited cleanly. Empty inventory verified.
* The fixture supplies identity generations and group continuity. No daemon integration or tab management occurred. A post-run checksum invocation from the parent directory compared the original helper with the full helper digest and failed. Running in each artifact's own directory verified all seven digests and signatures.

Private evidence-22.tgz SHA-256 `1a2e60dd0b28b75cb92031734854364ea23815e8148ab030864592db874b3fee` and evidence-23.tgz SHA-256 `2a0025f79b56b296d29659e7429efb0ff543d3b3aac48324ed9a239cc4f0def7` preserve source, controller, logs, test deltas and receipts.

## Combined checkpoint · f5a01f6f0892c413f07299e9cfbc8ecf5041d0da

A fresh detached Tart checkout passed 1,292 tests with four skips, 56 native cases, the portable and sanitizer gates, and 483 separate dashboard cases. The signed suite's five executable digests matched 1ac836e4, including daemon `22dd02b5dba24f1d35f25c7c59fc664cbc558a9b3b1e9391e31a1f1c9f9956cc`. Preflight, supervised smoke, 12 transport checks and visibility collection completed. One empty float Space remained. The daemon exited on supervised SIGINT and no replacement or recent invalid-window messages appeared. Private evidence-24.tgz SHA-256 `2c841867e014cd9a1df418d416b7d950935f22c3c7bc9d1664ff8a79b8ee5142`.

All 24 private archives under the ignored archive/tart-2026-12-13 directory passed SHA256SUMS. Both task-created clones were stopped and deleted. Retain the external base image. A later session needs a fresh guest, toolchain, signed build and scope checks. The GitHub API confirmed main 66fbf253 and remote development a1e2efbe after SSH agent authentication failed. No push or promotion.

The earlier Q1 failure remains. No timing retry or automatic notification load trial. [O05](o05-coverage.md#pending-controlled-qualification) calls for separate permission before the native delivery experiment. Start with the isolated small baseline if authorized. Remaining operator and platform dependencies include permission transitions, physical multi-display and multi-Space behavior, genuine missed admission, supported SA build, G1 publication and pixel consent. Q2–Q6 and the dependent architecture sequence remain open.
