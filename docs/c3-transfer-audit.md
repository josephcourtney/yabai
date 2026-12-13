# C3 window transfer audit and acceptance plan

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
