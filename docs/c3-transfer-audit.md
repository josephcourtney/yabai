# C3 window transfer audit and acceptance plan

## Cross-Space warp and stack

Warp moves the acting window. Stack moves the selected window. Both now
use the same single-window transfer checks with a stationary anchor. The
owner captures window and application identities, Space and display
bindings, the destination leaf, layout and insertion direction. It checks
registration, WindowServer ownership, exact membership, managed links,
capacity and the shared three-second deadline before transfer and before
editing the trees. Managed same-Space operations retain their local paths.

- A focused warp verifies the rank candidate's registration, direct owner
  and source membership, the current focus and both operands after rank
  lookup. An empty rank result retains the Finder fallback. Raising can
  block on AX, so verify the move and anchor again after the focus request.
- A floating window needs a single observed source. A sticky window first
  needs a valid nonempty observation, current identity and a verified
  anchor. Send only the unstick request, leaving FLOAT in place. Record the
  unstick only after acknowledgement, a single observed Space and a renewed
  check of the moving window. If already at the destination, omit the move.
  Clear FLOAT through the existing state transition only at stack commit.
- Uncertainty after a request schedules one membership probe. An unstick or
  focus request may already have succeeded. Do not compensate or retry.
  A lost unstick acknowledgement can leave the cached flag stale. Separate
  reads still race native changes and the owner deadline cannot interrupt
  in-flight native work. No live behavior or Q3 qualification is inferred.

The first 36 new [native scenarios](../tests/native/c3_move.m) failed 26
cases against the previous implementation. Three additional scenarios
first failed when the focus request expired, invalidated the moving window
or displaced the anchor. The corrected run passed 123 offline pytest
cases, including 117 ASan/UBSan move fixture scenarios. The fixture uses
in-memory transfer transport, mocks native effects and checks prohibited
imports before execution. Cases cover both focus paths, rank and owner
drift, retirement, delayed or failed unstick, stale sticky membership,
local and remote floating placement, and cumulative expiry across unstick
and move. Checks include exact request and probe counts, unchanged leaf
contents on failure, float and sticky state, and dependent effects.

```
python3 -m pytest -q tests/test_c3_move.py tests/test_k1_tree.py \
  tests/test_space_swap.py tests/test_s01_executor.py tests/test_c1_membership.py \
  tests/test_s01_restore.py tests/test_s01_scratchpad.py
```

## Cross-Space managed window swaps

The two leaves involved in a managed window swap can each hold 32 windows.
Before observing visibility or displays, capture the ordered IDs and each
window's registration, event token, application PID and generation. Bind
both views to their Space, UUID reference and display. Use the ordinary
send's topology, Mission Control and three-second deadline checks across
both requests. Same-Space swaps bypass this transfer path.

| Checkpoint | Left stack membership | Right stack membership | Authorized action |
| --- | --- | --- | --- |
| Before the first request | A | B | Send left to B |
| Before the second request | B | B | Send right to A |
| Before local changes | B | A | Swap leaves, remap and update focus and presentation |

Every checkpoint verifies direct owner and exact membership for each
member, then rechecks endpoints, registrations, leaf contents, ordering
and mappings. Check the pending batch last before each request. If evidence
fails before any request, refuse. After an attempted request, uncertainty
schedules one membership probe and stops without local publication, retry
or compensating move. The executor retains its existing acknowledgement
and cleanup policy.

The original code failed 18 of the first 28 swap cases and the K1 check for
a destroyed background member. Two further controls change an earlier
member's token during the final read and move a pending window away during
first-leg confirmation. The latter initially permitted a second dispatch
and drove the observation ordering change.

The following run passed 84 offline pytest cases, including 78 scenarios
in the ASan/UBSan [move fixture](../tests/native/c3_move.m). The
[K1 fixture](../tests/native/k1_tree.m) checks both managed maps and trees
after refusal, delay and success. Controls include a missing token at the
end of a full stack, same-stack swaps without transfer registration, PID
ownership changes, unregistering a peer application, topology and Mission
Control changes, view retirement, clock regression, expiry across two
1.5-second legs and success one nanosecond inside the bound.

```
python3 -m pytest -q tests/test_c3_move.py tests/test_k1_tree.py \
  tests/test_space_swap.py tests/test_s01_executor.py tests/test_c1_membership.py \
  tests/test_s01_restore.py tests/test_s01_scratchpad.py
```

These sequential reads cannot prevent server changes after observation.
The owner deadline gates entry to each request and local publication.
Backend calls already underway keep their own timeouts. Live Q3 is open.

## Ordinary single-window sends

The first expanded [move fixture](../tests/native/c3_move.m) failed 25 of
51 cases against the previous implementation. It allowed sends after losing
the application registration and accepted local effects after a display
change, an expired clock or invalidation during focus selection. Three
additional failures during development exposed a destination withdrawn
during membership readback and a destroyed or reused focus candidate.

The ordinary send now uses one three-second budget from the initial source
lookup through authorization of dependent effects. A regressed clock fails
the check. The owner records the following evidence for this call only.

- Capture the moving window pointer, event token, PID and application
  generation. Verify both registrations, atomic liveness, WindowServer
  ownership, managed mapping and initial leaf consistency.
- Bind both Space IDs to their displays, table entries and view UUID
  references. Reject retiring or replaced views, topology epoch changes
  and Mission Control transitions. A rule can still move a window before
  its first managed placement. An absent destination view is created
  during tiling only after confirmation.
- Recheck exact source membership before dispatch, including for the
  same-Space case. Use the existing batch executor once. After focus rank
  lookup, verify any selected candidate, exact destination membership,
  destination validity and both endpoints before changing focus, front
  process, layers or tree. A lost acknowledgement can succeed only with
  positive independent evidence. Partial or refused requests stop.
  Uncertainty after a request schedules one reconciliation probe without
  dispatching another move.

The following offline run passed 61 pytest cases. The 57 move and window
swap scenarios use ASan and UBSan, synthetic native observations and a
linkage check before execution. Controls include one nanosecond inside the
deadline, expiry during late reads, lazy destination success and refusal,
rule admission and stale same-Space requests.

```
python3 -m pytest -q tests/test_c3_move.py tests/test_k1_tree.py \
  tests/test_space_swap.py tests/test_s01_executor.py tests/test_c1_membership.py
```

The deadline cannot interrupt native calls or roll back effects already
underway. Separate reads still race server changes. Reuse of a display ID
requires a visible epoch or view change to distinguish the replacement.
An empty focus result still follows the existing Finder fallback. Later
rule effects and live Q3 qualification remain outside this change.

## Cross-display swap follow-up

The initial review below describes a historical baseline. The shared
[executor](s01-executor.md), [swap implementation](s01-swaps.md),
[window move cases](c3-move-tests.md), [scratchpad checks](s01-scratchpad.md)
and [session checks](s01-restore.md) subsequently landed. This follow-up
examined the remaining interval between observations and mutations.

The pre-fix native fixture changed one source membership while the second
display's inventory was being read. The implementation submitted both
moves, permuted the local views and returned success. The regression
reported `scenario=15 sides=3 result=0 expected=12 calls=2 probes=0`.
The corrected result is refusal with no submissions, probes or local edits.

- Capture each window token, PID and application generation. Check the
  active application registration, matching window, non-sticky state and
  atomic liveness marker. Check direct ownership and source membership
  after both inventories have been collected, with the first group last.
- Include the initial display animation checks in the existing three-second
  budget. Recheck local identities and time after native observations
  before dispatch, before the second leg and before local publication.
  Prior source observations cannot count as completed destination moves.
- When a view is missing, obtain its empty root and native geometry while
  detached. Revalidate both sides after the calls and discard unpublished
  views on failure. Do not cancel a live preview while dropping an empty
  detached root. Preserve the existing recovery probe after ambiguous or
  partial moves. Never submit a compensating move.

The synthetic [native swap fixture](../tests/native/space_swap.m) exercises
32 scenarios, including invalidation during a later member's observation,
a retired application, a replaced generation, timing out during the last
display check, one nanosecond inside the deadline, and lazy view success,
invalidation and timeout. It checks dispatch count, probe count, view keys,
UUIDs, labels, insertion points, managed links, updates and flushes.

The following offline run passed 29 pytest cases, including the native
ASan/UBSan fixture. No live service or desktop operation was used.

```
python3 -m pytest -q tests/test_space_swap.py tests/test_k1_tree.py \
  tests/test_c3_move.py tests/test_s01_executor.py tests/test_s01_scratchpad.py \
  tests/test_s01_restore.py tests/test_c1_membership.py
```

These checks cannot make separate native reads atomic or preempt an
already-running OS or backend call. A server-side change can still race
the final observation. Late settlement and supersession across owner events
remain open. No Q3 or exact
build acceptance is inferred.

## Original audit

Read-only review of R1 at `c7b8e4611db1f2f0d64064a7d5db1cb469e1c345`.
**S01 remains open.** The highest risk is a cross-display Space swap that
changes both views even if neither list moves. The next is scratchpad
recovery that can raise a window before observing its destination. Ordinary
window sends already check membership. Preserve those K1 checks.

This audit inspected source and existing fixtures only. It ran no daemon,
payload, Dock, Space changes or acceptance tests. The proposed checks below
are outstanding. See the [decision ledger](upstream-integration-decisions-2026-12-01.md),
[K1 tree evidence](k1-tree.md) and [C2 transport changes](c2-transport-followup.md).

## Pinned upstream decisions

Compared the five S01 GitHub patch responses. SHA-256 prefixes below cover
the diff beginning at the first diff header, stripped of mail trailer and
outer whitespace, per individual patch in a merge response.

| Source | Evidence and disposition |
| --- | --- |
| performave/yabai-plus [fc8d9e708711351f5ef7e147eb1dc126f4790606](https://github.com/performave/yabai-plus/commit/fc8d9e708711351f5ef7e147eb1dc126f4790606) | Diff `9c403cee634f0b54` prefers SA for a single window. Adapt the ordering through the shared list executor. Exclude unrelated loader, signing and documentation changes. |
| Christian-SC26/yabai [16b3e9e5c7b6cb4342c0f1131ebe71d42eac6a46](https://github.com/Christian-SC26/yabai/commit/16b3e9e5c7b6cb4342c0f1131ebe71d42eac6a46) and [916d56d0f6ae63c1a56a74fcb39800c48a275485](https://github.com/Christian-SC26/yabai/commit/916d56d0f6ae63c1a56a74fcb39800c48a275485) | Both yield `7e0bab81b1ad40bd`. One change prefers Dock for single and list moves on workaround systems. Adapt once. Preserve the local prohibition on a second mutation after an ambiguous reply. |
| LCS-Dev-Ergos/Yabai [7ffbe28bf575fa0aa94a96fbe6b3092678602096](https://github.com/LCS-Dev-Ergos/Yabai/commit/7ffbe28bf575fa0aa94a96fbe6b3092678602096) and [38bfa6cc9b08decc484ac3e3274e7f087929b249](https://github.com/LCS-Dev-Ergos/Yabai/commit/38bfa6cc9b08decc484ac3e3274e7f087929b249) | The move diff `96ae6880722bae13` occurs again as patch 2 of 3. The other two change ignore rules and the changelog. Adapt single-through-list and explicit command/rule failure. Upstream's boolean describes synchronous versus asynchronous execution. Its asynchronous branch still allows dependent effects without readback. Retain the stricter local condition. Navigation and veil tests are reference cases only. |

The LCS patch identifies 27.3 build `26C5047e` as rejecting bridged
operations even though the symbol resolves. Its extension to all later
versions is explicitly an assumption. Christian-SC26 reports hidden and
visible failures. Neither report establishes local acceptance. Exclude a
known-rejected build, keep unsupported cases explicit, and require exact
build evidence before enabling a private path or declaring a fix.

### S02 and wire dependencies

Moving windows between existing Spaces and moving a Space between displays
are different operations. Window lists use opcode `0x12` and singles
`0x13`. Opcode `0x05` moves a Space itself. In
[src/osax/protocol.h](../src/osax/protocol.h) only the latter requires
DOCK_SPACES, DPPM and MOV_SPACE. Both endpoints also require PLATFORM.
A successful window-move handshake therefore establishes platform admission
and wire compatibility, without a distinct validated window-transfer bit.
Do not gate window moves on MOV_SPACE. If an explicit capability is added,
update the payload, client, masks, status, version, wire revision and tests
together. Preserve legacy rejection and the existing single opcode until
wire compatibility is addressed.

The audited [payload](../src/osax/payload.m) admits only minor 0 within
major 27 for both architecture branches. Neither 27.2 nor 27.3 is admitted.
The 27.0.x check alone cannot qualify an exact OS and Dock build.
For moving a **Space**, evaluate the pinned AhsanFazal series
[c1877381f](https://github.com/AhsanFazal/yabai/commit/c1877381ff8feba0d91407056eca9c2822b6d821),
[992eff032](https://github.com/AhsanFazal/yabai/commit/992eff03200255594b25f6ebca7ac688dbc88563)
and [ad8d5adfd](https://github.com/AhsanFazal/yabai/commit/ad8d5adfdc39c76399599ae79a264f2525f6ca5e)
with the LCS [handler](https://github.com/LCS-Dev-Ergos/Yabai/commit/7aec949a58626ae61c134cefce905248569baff4)
and [correction](https://github.com/LCS-Dev-Ergos/Yabai/commit/4da5636ed950869cdd5e392c07d7a318b2ce11ec).
The correction requires valid insertion position, a remaining source user
Space, a replacement on that display, guarded refresh and the entire Dock
operation on the main queue. Local do_space_move still performs controller
lookups and writes outside that queue. Only the picture-manager call is
dispatched there. Preserve the pre-execution deadline check used by local
Space focus. The ledger's Christian-SC26 68ebd66e7, fd4bca9e5, 62d54be8c,
5343d99a2 and wxwern 113d92c79 variants inform reduced capabilities and
compatibility review. Do not mix their masks, fallback implementations or
loader assumptions into the S01 change. S02 needs separate qualification.

## Local source gaps

| Path | Existing protection | Required follow-up |
| --- | --- | --- |
| [space_manager.c](../src/space_manager.c) single/list functions | SA_RESULT_UNCONFIRMED already stops the compatibility fallback. | Both void functions try the dynamically resolved bridge first, ignore its result and duplicate the dispatch sequence. Check class, selector and allocation before submission. Treat a submitted bridge as pending until actual membership is established. Preserve the pre-workaround direct path only where supported. Check compatibility setup, mutation and cleanup results separately. |
| [sa.m](../src/sa.m), [common.h](../src/osax/common.h), payload | Version 2.1.34, revision 0x34, one 1000 ms handshake and operation budget, strict envelope and acknowledgement checks. Unknown transport results after attempted write stay unconfirmed. | Preflight all IDs and uniqueness. The 4096-byte frame allows floor((4096 − 17) / 4) = **1019 IDs** after envelope, destination and count. The preliminary 1024 bound relies on later pack checks. Reject oversized input before trying a backend. Do not let a pack failure enable an alternate mutation. Payload validation checks existence, without an application incarnation witness. Its void SkyLight call returning yields an accepted dispatch. |
| [window_manager.c](../src/window_manager.c) send, stack, warp and swap, [message.c](../src/message.c) and rules | K1 requires exact single membership, including for no-op sends. Immediate failure preserves source placement. Rule follow checks success. IPC reports unconfirmed membership. | Distinguish unsupported, refused before submission, pending, ambiguous and partial. Revalidate destination type, topology, identity and every operand before dependent effects. The stack swap currently requests each member in both directions before checking either group. Bound the aggregate deadline and stop issuing new requests after failure. Review later rule fullscreen, grid and other destination-dependent effects independently. |
| Cross-display space --swap and --switch in space_manager_swap_space_with_space_on_display | Animation checks and lazy view lookup. | Current list calls include minimized windows, lack completeness evidence and can include overlapping sticky IDs. View keys, sids and UUIDs change before requests. Labels and flushes follow without confirmation. Obtain complete inventories with the same minimized scope, validate disjoint operands and current tree occupants, preflight both directions, and defer every view, label, focus and flush effect until all postconditions agree. Propagate failure to both command branches. |
| Scratchpad toggle mode 3 and removal with unfloat | Existing visible and hidden paths preserve user policy. | Mode 3 moves then orders and raises unconditionally. Removal drops the label before mode 3 and ignores its result before unfloat. Preserve recoverability, ordering, float origin and label on unconfirmed movement. Avoid describing a known label with a failed move as unknown. |
| [layout_store.m](../src/layout_store.m) session restore | Complete Space inventory, exact source, capacity, prevalidated layout, immediate per-window checks and later Space index validation. | Recheck the complete intended set before rebuilding. Earlier moved members can diverge while later members are dispatched. Report partial movement without resubmission or committing a requested tree on stale observations. |
| [event_loop.c](../src/event_loop.c), [mouse_handler.c](../src/mouse_handler.c) and R1 | R1 admissions validate application identity, generation and observed Space. Existing bounded probes can repair visible membership. Mouse-up uses release geometry. | A global probe generation can be superseded by unrelated ordering. Mismatch detection uses window_space, which can fall back to display state. No operation intent survives for hidden Spaces. Mouse stack, swap, warp and no-target drops can mutate trees from cursor and frame evidence. Require actual membership before committing a cross-display drop, including all swap participants. Do not send a second move for a drag already completed by macOS. |

## Proposed implementation order and tests

1. Share a bounded list executor and use it for one ID. Reject zero,
   duplicate, over-capacity and stale inputs before any write. Select the
   supported backend once. Only a proven pre-mutation refusal or unavailability
   can permit another path. Retain the exact first result before any later
   SA call overwrites thread-local state. Test simulated absent, stale,
   reduced-mask and accepted payloads, bad replies, partial write, timeout,
   bridge present but rejected, missing class or initializer, direct and
   compatibility errors, and 1019/1020 IDs. Count every mutation independently.
2. Integrate the owner callers above. Preserve K1 tree/map invariants and
   fail pending commands explicitly. Carry a bounded owner record with
   request generation, application identity, window incarnation, exact source
   and target, topology and Mission Control epochs, placement revision,
   deadline and observed subset. Use existing owner scheduling. Reacquire
   objects by identity, never retain scratch pointers across events. Recheck
   all members on settlement. A later explicit operation supersedes old
   effects. A partial transition needs observed-state reconciliation without
   blind rollback, duplicate movement or late focus theft.
3. Extend [K1 tests](../tests/test_k1_tree.py), whose adapter currently
   replaces the move function itself. Separately exercise production dispatch
   using fake external effects. Extend [transport cases](../tests/portable/c2_transport.c)
   for both opcodes. Cover source = destination, same low 32 bits on distinct
   Spaces, full stack, minimized and sticky windows, missing or conflicting
   observations, delayed success, lost completion, withdrawn destination,
   destruction and ID reuse, supersession, first/second-leg partial swaps,
   empty lists, session restore, hidden targets, rules, scratchpad and mouse
   release. Assert tree, map, labels, dirty views, insertion points, focus,
   order and probe counts before and after each result.
4. Q3 requires controlled disposable windows and Spaces, matched running
   daemon and payload identities, exact OS build, Dock image and architecture,
   and independent before/after membership, AX/CG geometry, focus and visible
   display observations. Keep supported SA and no-SA runs separate. Include
   visible to hidden, hidden to visible, cross-display, Mission Control,
   rapid replacements, lost completion and delayed settlement. Unavailable
   environments remain open. This audit grants no promotion evidence.

## Rule dependencies after 50dedde7

The prior follow guard still allowed a grid write and a fullscreen request after both refused and unconfirmed moves. The first fixture reproduced all four cases, then stopped on a zero destination reaching the move adapter. The test now exercises 34 grid and fullscreen combinations plus four follow-only cases. The corrected harness keeps the fake deadline clock consistent and avoids a macro collision with the window ID field.

The rule path uses the send identity and three-second elapsed check. Explicit Space takes precedence over display. A confirmed transfer is necessary for dependent writes. Follow and geometry recheck membership, owner, registration, display association and lifecycle. For targeted fullscreen the requested Space must be active after successful or already-current focus, with no pending gesture. The AX flag records a successful call only. The shared grid implementation checks the expected display before computing the frame and checks the destination again after calculating it. Ordinary grid commands supply no transfer. Independent settings on a live window retain their order. Rule selection, consumption and explicit management stay unchanged. There is no automatic retry.

The diagnostic counter `rule_placement_withheld` counts skipped or failed operations at these guards, including rejected grid and AX requests, explicit follow failure and retirement. It cannot identify unique windows or prove settlement. 120 tests passed across the rule fixture, transfer paths and IPC lifetime. Native timing, focus, animations, hidden displays, sticky and scratchpad combinations, asynchronous moves and observer order remain Q3 cases. A later change between final observation and OS action remains possible. A pending gesture or newly sticky window without singleton evidence can leave placement incomplete. General deferred settlement remains open.
