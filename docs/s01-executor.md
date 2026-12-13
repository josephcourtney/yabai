# S01 window transfer dispatch

Development implementation on the R1 lineage following 197dab12. The
[transfer audit](c3-transfer-audit.md) records the starting code and pinned
diff comparison. This change covers backend selection and dispatch outcomes.
Q3 and native qualification remain open.

## Source and decisions

Adapted the ordering from performave/yabai-plus
[fc8d9e708](https://github.com/performave/yabai-plus/commit/fc8d9e708711351f5ef7e147eb1dc126f4790606)
and Christian-SC26/yabai
[16b3e9e5c](https://github.com/Christian-SC26/yabai/commit/16b3e9e5c7b6cb4342c0f1131ebe71d42eac6a46)
and the shared list path from LCS-Dev-Ergos/Yabai
[7ffbe28bf](https://github.com/LCS-Dev-Ergos/Yabai/commit/7ffbe28bf575fa0aa94a96fbe6b3092678602096).
The merge patches contain the same move diffs. The latter reports rejection
on 26C5047e and explicitly extrapolates to later releases. The executor skips
the bridge on that exact build. Other builds retain the existing bridge
candidate when available, including when build identification is unavailable.
A resolved symbol and a submitted request cannot establish actual membership.

* [The shared validator](../src/misc/space_transfer.h) checks nonzero IDs,
  uniqueness and count without reordering input. Both list dispatch and the
  SA list sender enforce a 1019-ID maximum from the 4096-byte frame less 17
  bytes of headers and fixed arguments. Empty swap legs are caller-owned.
* [The executor](../src/space_manager.c) requires a destination display and
  user or fullscreen Space, preserving caller-specific fullscreen restrictions.
  It excludes active Mission Control and known owner-side temporary Spaces.
  Workaround systems try the existing [SA client](../src/sa.m) first.
  The payload and wire are unchanged. Version 2.1.34 and PLATFORM are
  required for list dispatch. MOV_SPACE applies to whole-Space moves.
  In addition to the major/minor checks discussed in the audit, the payload's
  [exact platform check](../src/osax/platform.h) currently admits only
  arm64 build 26A434. This change does not add 27.2 or 27.3 SA support.
* Only a definite SA refusal, including inability to establish a capable
  connection before mutation, allows another path. Recheck the destination
  and remaining operation budget first. A bridge needs the symbol, class,
  initializer and a constructed request. Otherwise the existing direct or
  compatibility path is available according to the workaround flag.
  Allocation failures refuse before dispatch. Once invoked, a bridge has
  no retry. The compatibility path attempts cleanup even on move failure.

| Result | Meaning and caller obligation |
| --- | --- |
| SPACE_TRANSFER_REFUSED | No window move was submitted or the backend definitively refused it. Do not commit requested placement. |
| SPACE_TRANSFER_ACCEPTED | SA acknowledged, the direct call returned or the compatibility operations reported success. Check each actual destination membership. |
| SPACE_TRANSFER_UNCONFIRMED | Asynchronous submission, uncertain transport result or compatibility move error. Never retry blindly. Observe the operation before committing effects. |
| SPACE_TRANSFER_PARTIAL | Compatibility cleanup failed. Even correct final membership cannot clear that independent failure. |

All production integrations now consume the typed list result, including
one-element requests. A void wrapper cannot communicate cleanup failure
through membership alone. Source and incarnation checks, full-set settlement,
aggregate multi-move deadlines, supersession and delayed recovery remain
caller responsibilities. No owner may infer a completed move from the
dispatch enum alone.

## Evidence

Seven targeted pytest cases passed together during integration across
test_s01_executor.py, test_k1_tree.py, test_sa_crash_regression.py,
test_space_swap.py and test_s01_scratchpad.py. A subsequent run during
caller migration passed six cases including the executor and K1. The
separate in-progress swap fixture reported pending instead of partial for
scenario 11. Consult the combined gate for the final caller revision.

The new Darwin fixture compiles
the production SA pack/send functions, validator, executor and membership
helper with ASan and UBSan. It substitutes synthetic transport, process
build, SkyLight, Objective-C bridge class and membership observations.

Checks include 1019/1020 IDs, duplicate and zero IDs, preserved input order,
full-width destination IDs, fullscreen eligibility, withdrawn destinations,
version and capability mismatches, expiry, short writes, lost and malformed
acknowledgements, definite refusal, exact rejected versus neighboring build,
missing class and initializer, failed allocation, direct dispatch, compatibility
setup, move and cleanup failures. Independent counters check that ambiguous
operations do not trigger a second mutation. A one-window accepted request
remains unconfirmed until a separate synthetic membership observation agrees.

No installed payload, real socket, WindowServer move, desktop operation or
native transfer behavior was exercised. Q3 still requires exact candidate,
build and payload evidence for supported SA and no-SA configurations,
including hidden destinations, cross-display motion, asynchronous settlement,
lost completion, operation supersession and partial effects. This fixture
does not establish promotion eligibility.
