# S02 existing Space move handler

Source-level hardening of opcode `0x05` in [payload.m](../src/osax/payload.m).
This accompanies the [transfer audit](c3-transfer-audit.md). Window transfers
use the separate [S01 executor](s01-executor.md). The existing platform gate
still requires arm64 on build 26A434 plus the image and symbol checks. Neither
the wire format nor the platform allowlist changed. No new dispatch ABI,
signature, offset, loader or payload installation is part of this change.

## Scope and provenance

The pinned [AhsanFazal handler](https://github.com/AhsanFazal/yabai/commit/ad8d5adfdc39c76399599ae79a264f2525f6ca5e)
and [LCS handler](https://github.com/LCS-Dev-Ergos/Yabai/commit/7aec949a58626ae61c134cefce905248569baff4)
with the [LCS follow-up](https://github.com/LCS-Dev-Ergos/Yabai/commit/4da5636ed950869cdd5e392c07d7a318b2ce11ec)
identify the main-queue, destination position, replacement and remaining
source user Space constraints. This adaptation keeps the existing native
move function and desktop picture manager on the admitted build. The
alternate 27.x WindowManager reporting path, other architecture slices,
reduced attribute masks and 27.2/27.3 support remain unqualified.

Previously the connection worker looked up Dock controller objects, switched
the source, invoked the native move and wrote current Spaces. It dispatched
only the picture-manager call to the main queue. The capability bit depended
solely on a function address. An unchecked current Space could become nil.

## Current behavior

* At startup MOV_SPACE requires admitted platform, move function, Dock and
  picture-manager objects, object ivar metadata and the required selectors.
  The handshake uses that snapshot. The owner rechecks dependencies before use.
* The move request copies three 64-bit IDs and one byte before queuing.
  The connection worker waits at most the remaining payload budget for
  main-queue work. One pending slot covers queued and running moves.
  A timeout leaves that slot occupied until its block drains. A late block
  rechecks the deadline and cannot start an expired move. An already-running
  native call cannot be interrupted safely. The block owns the copied request,
  result storage and autorelease pool independently of the connection buffer.
  Other opcodes retain their own dispatch behavior.
* The main queue checks the live display inventories, current controller
  objects, user source and anchor, and the replacement before any mutation.
  Reads are bounded to 128 display records and 4096 relevant Space entries
  per inventory. Same-display reordering uses no replacement. Cross-display
  movement must leave another user Space. The visible destination must be
  the anchor. Moving a visible source requires a distinct replacement on its
  own display, including when that display lacks global focus. A hidden
  source cannot request focus or a replacement.
* A failed precondition before mutation returns REFUSED. After replacement
  starts, a readback mismatch or expired budget returns UNCONFIRMED. The
  handler checks that the moved Space follows the requested anchor and the
  source display retains its expected current Space before submitting picture
  management. Requested destination focus also requires a stable controller
  and a current-Space readback. No automatic retry or rollback occurs.
  ACCEPTED still requires caller verification of final topology and focus.
  A transport timeout can prevent any acknowledgement from reaching the client.

## Evidence and limits

The source compiled to a private temporary arm64e object with Clang at
`-O3 -fPIC -mmacosx-version-min=11.0`. No embedded payload was regenerated
by this check. No installed code, live Dock, private operation or desktop
interaction was exercised.

Five targeted pytest cases passed across test_s02_move.py,
test_sa_crash_regression.py and test_space_reorder.py. The [move fixture](../tests/native/s02_move.m)
builds the production move case, dispatch helper, capability logic and
inventory checks with ASan, UBSan and stack-use-after-return detection.
It links Foundation with synthetic controller objects, time and operations.
It excludes the payload constructor and the actual native move function.
A real dispatch worker submits to the main queue. Tests hold the main queue
until the worker returns, and separately block inside the simulated move
until the request buffer is gone. Both paths verify the pending-slot lifetime.
Controls cover user and nonuser Spaces, same low 32 bits on distinct IDs,
visible and hidden sources, duplicate or missing entries, wrong replacement,
capability loss, expiry at successive stages, no effect, wrong order and
failed current-Space changes. The fixture records move, show, hide,
selection and picture-management calls independently.

Q3 still requires signed candidate and payload identity, exact Dock build and
architecture, independent before/after order and display observations,
actual key and menu-bar focus, delayed convergence and failure handling.
The private function's behavioral compatibility and wallpaper convergence
cannot be established by these tests. The bounded wait covers this opcode
only. No promotion is implied.
