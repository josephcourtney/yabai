# C3 Mission Control lifecycle

December 12, 2026. Candidate source and synthetic evidence for U17/M01 on the R1 development branch. Q3 is open.

## Provenance

Inspected asmvik/yabai [b2dc8b4c892d74738a6e865d73048ed2dc3c9ed1](https://github.com/asmvik/yabai/commit/b2dc8b4c892d74738a6e865d73048ed2dc3c9ed1), [0b4818bdc4dfa641cad8cedcdfe26af3ddf334ac](https://github.com/asmvik/yabai/commit/0b4818bdc4dfa641cad8cedcdfe26af3ddf334ac) and the reviewed head [b96339d1f8c2bbb45387154da830e96c987a116c](https://github.com/asmvik/yabai/commit/b96339d1f8c2bbb45387154da830e96c987a116c). The local macOS 27 checks already cover the reviewed notification sites, feedback-window path, window level and Mach sublevel selection, fullscreen transition handling, Dock observer registration and restart. Existing dynamic subscription storage and bounded fullscreen handling stay in place. These upstream patches did not include tests.

Type 3 alone can identify unrelated temporary Spaces. The corrected identification requires Golden Gate, type 3 and the exact name `SpacesBarWindowController`. Copy-name ownership ends immediately after comparison. The owner admits a marker only when the matching SLS destruction subscription succeeded. AX observer registration requires at least one enter mode and an exit subscription. AX callbacks pass a registration generation to reject retired observers.

## Owner transitions

- The first enter cancels provisional resize, advances the existing reconciliation generation and emits one enter signal. Repeated AX or named Space evidence shares the session. Show-all evidence can upgrade a narrower mode for reconciliation.
- Up to 32 temporary IDs are retained, including recently retired IDs for duplicate destruction. An ordinary create releases the retired ID for reuse. Active IDs are never evicted. Named markers take precedence over AX exit until the last matching destruction. A Dock restart retires the previous observer and markers.
- A matched destruction never enters the ordinary view deletion path. Known temporary IDs are excluded from display and Space publication and immediate exit inventory invalidation. An ordinary type 0 or 4 Space retains its normal lifecycle.
- Older systems' exit polls now carry the entering generation and reuse the existing Dock overlay observation. Failed CG inventory defers exit. At most one such poll is scheduled by the active legacy session at a time.
- All exit sources use the same completion path, including the floating recovery opportunity. The immediate pass and three 150, 450 and 1200 ms follow-ups remain. Duplicate exits leave the generation unchanged, and a newer session rejects old callbacks. The independent membership watchdog and stale BSP geometry repair remain in place.

## Evidence and remaining limits

On Darwin arm64, `tests/test_c3_mission_control.py` and `tests/test_mission_control_assertions.py` passed all 11 tests. The new ASan/UBSan fixture builds actual event handlers and queue with synthetic Space metadata, CG inventory, signals, effects and timer dispatch. It checks both AX/SLS orders, same-low-word IDs, wrong and absent names, missing destruction coverage, duplicates, observer retirement, generation checks, delayed callbacks, ordinary ID reuse, legacy failed/visible/clear observations and non-Space modes. Compilation emitted the existing sprintf and CoreVideo deprecation warnings.

The fixture does not establish macOS delivery, private naming stability, live UI timing, focus precedence, physical geometry, signed identity or performance. Missing a named destruction can leave the mode active until a matching event or Dock lifecycle change. Capacity overflow is logged and can limit coverage. An AX event from the current observer has no independent OS session ID. Keep these cases open for fault injection and Q3. Use the [disposable-Space qualification](mission-control-bsp-transfer-qualification.md) after the combined gates, including cancel, immediate switch, long drag, hidden and visible transfers, duplicate signals and delayed source geometry. No live service or Dock changes were made here.
