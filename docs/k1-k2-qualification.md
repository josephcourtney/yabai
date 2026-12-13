# K1 and K2 development checkpoint · 2026-12-12

[December 13 Tart results](tart-qualification-2026-12-13.md#managed-zen-at-2880--1800-points) cover controlled guest trials. Host qualification remains open.

## Lineage

The initially clean local main was b76188e9. A fetch identified origin/main 66fbf2530e8a1dcb55a0bb7e7ccf667b52fded0a and origin/feature/r1-registration-recovery-20261211 c3dad9d20a686178ceda5713670d3a5b692c576d. Both add the December 12 planning review to their respective branches. The updated ledger matches. R1 retains its own implementation history and additional design and qualification material. The development checkout tracks the latter branch, a direct descendant of 9f9e9585. Neither main nor the detached qualification checkouts were changed.

| Decision | Local commit | Implementation and evidence |
| --- | --- | --- |
| U01 | af0d1f82995a9cb97bbc2c228b3430d27ea3ad76 | Failed list, query, iterator and incomplete inventory cannot clear a view. An empty successful inventory remains valid. The sanitizer fixture exercises each allocation failure, exact iteration, short and excess rows, size limit and reference balance. |
| U01 | 54a6654b33dcdb35f05442fdacc55ea959e383b4 | [Placement and checker](k1-tree.md). Restore requires a complete inventory, rechecks requested membership before rebuilding, clears stale insertion hints and reports potentially partial moves. Immediate confirmation can fail on an asynchronous backend. |
| U02/U03 | da2da765533329cfd6799d25c1566c6e041f275d | [Tap lifetime and permission loss](k1-tap.md) |
| U04/U05 | 39f0f2a0a79fc50cc23337aee3f54c62f7d14f2d | [Admission provenance and placement](k2-admission.md). Activation replaces the owner-side unresolved-app scan with one PID and generation hint on the existing timer when enabled. A hint expires after two configured intervals plus one second. Only due candidates qualify, at most one preferential choice per second and an ordinary turn after any displacement. The disabled path retains legacy behavior. |

The activation adaptation follows the inspected c18a36cdad, 841788ac00, 96d8184533 and c84de0ebc1 changes in the [ledger](upstream-integration-decisions-2026-12-12.md). The production worker retains exact owner and single-Space revalidation. Portable controls cover deadline, retry backoff, PID reuse, ordinary fairness, coalescing and hint expiry. The new placement path refreshes the affected visible dirty or invalid view even on another display. A submitted frame is still subject to independent settlement checks.

## Gate A at 39f0f2a0a79fc50cc23337aee3f54c62f7d14f2d

On macOS 27.0.1 build 26A434 arm64, clean tracked sources, `just test-local` passed 241 Python and 56 native tests and all portable recipes, including sanitizer runs. The initial development Python run had 236 passes and one obsolete assertion about direct release of the old refresh payload. The replacement checks duplicate handling and retained envelope ownership. The first run also reported unrelated stale pytest temporary-directory cleanup warnings. A fresh private test root avoided touching that directory. Native tests emitted five existing CVDisplayLink deprecation warnings.

`just build` regenerated the embedded payload and loader, signed with Apple Development and verified yabai-v7.1.25 arm64. No compiler warnings in the optimized build log. SHA-256 `b046db6126c428568192ca2ea6757ef19f43dabed1b2f8e030d1ee94d55bbd9b`. Private logs are under `/private/tmp/yabai-gate.7JwoHR` on the test host. Temporary evidence may expire.

**Preflight refused.** Build provenance verified. Scroot absent. PID 25784 was already running from yabai-r1-qual/bin/yabai. The log counted ten recent WindowServer invalid-window messages before any candidate launch. Their cause is unknown. No candidate started, no runtime pass, no service replacement, no SA installation or permissions change.

## Next grouped session

After final source checks, the operator must arrange an isolated desktop and stop any other daemon for the session. Verify clean exact signing, preflight, inert config, running identity and smoke before scope-sensitive work. Follow the [guided procedure](interactive-qualification.md), [RQ sequence](registration-recovery-2026-12-11.md), [FQ sequence](window-management-recovery-2026-12-10.md) and the K1/K2 controls linked above. Retain all failures, including an ordinary creation instead of recovery, and guard cleanup. Keep interactive permission tests separate from ordinary use. The Q1 and Q2 matched workloads and all later gates remain outstanding. No promotion.
