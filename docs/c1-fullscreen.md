# C1 native fullscreen deadlines

[B06 upstream 62d54be8c](https://github.com/Christian-SC26/yabai/commit/62d54be8c5b1fe3cd421acf69105c0b5af8891c2) bounded the wait for the active Space using a retry count. The local candidate already had three-second monotonic polling phases and reported failure through the command handler. This follow-up preserves those phases and the existing failure contract.

## Reproduction

A fake-clock run against the previous implementation passed 13 cases and failed seven.

- A target becoming active at exactly three seconds, or a successful active-Space lookup returning after three seconds, still authorized the AX write.
- An AX state read or exit Space observation completing after its deadline still reported success.
- A failed probe taking 2975 ms incurred another full 100 ms sleep.
- An unknown active Space could pass the modern user-Space check when the type adapter returned zero.
- A missing first legacy display ID was cached throughout settlement, preventing recovery when the display became available.

## Current contract

In `src/window_manager.c`, the target Space must become active **before** the first phase deadline. The toggle issues at most one AX write. On success, a second phase waits for an actual Boolean reversal. Fullscreen exit additionally waits for settlement in a third phase, also used independently by the resize handler. The modern branch requires nonzero user-Space observations for both the target and active Space. They can differ on multiple displays. Legacy settlement re-reads the display ID while waiting for animation to end. AX reads pass through the existing diagnostics wrapper and release returned objects on error and wrong type.

Each phase uses unsigned monotonic elapsed time. Sleeps request up to 100 ms, clipped to the remaining whole microseconds. Late results cannot advance the operation. An individual OS call or scheduler delay can exceed the budget. These synchronous checks can still occupy the owner for several phases. A false return after submission leaves the actual OS outcome uncertain. No write is retried. Existing Space lookup fallbacks and the legacy animation API's error ambiguity remain. This change does not establish exact membership or asynchronous settlement.

## Offline evidence

Run `python -m pytest -q tests/test_c1_fullscreen.py` on macOS. All 24 cases passed under ASan and UBSan. The fixture compiles the current production fullscreen section with synthetic AX, focus, Space, display, timer and sleep adapters. It uses local CoreFoundation objects and checks retain balance. Additional cases include a slow final Space-type lookup, malformed readback throughout confirmation, a permanently absent legacy display and late legacy animation completion.

Positive controls include entering after delayed activation, transient AX failure followed by success, timer wrap and successful exit after 2.9 seconds in each of three phases. Negative controls include invalid initial AX values, missing Space, write rejection, missing readback and unsettled exit. Tests verify write count and direction, focus attempts and elapsed fake time. They do not execute command IPC, resize reconciliation, actual Accessibility operations or desktop transitions. Live qualification and D3 asynchronous settlement remain open.
