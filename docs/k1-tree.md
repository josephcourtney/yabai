# K1 managed placement and registration

December 12, 2026. Development candidate on the R1 lineage at `c3dad9d2`. The integration ledger tracks the resulting commit. This is offline evidence only.

## Source and adaptation

Reviewed Christian-SC26 [91a2e48a4a0fd7bed6805ad1730a1b285787816a](https://github.com/Christian-SC26/yabai/commit/91a2e48a4a0fd7bed6805ad1730a1b285787816a) and its correction [0003c8ffa06ff7c2bd52d054a61fe401dbe65a09](https://github.com/Christian-SC26/yabai/commit/0003c8ffa06ff7c2bd52d054a61fe401dbe65a09), the reviewed head. The first change required a leaf before registration, already present in R1. The correction moved three premature registrations and cleared a consumed insertion. Its sibling warp, cross-Space warp and asymmetric stack swap tests informed the isolated cases below.

| Callers | Placement and failure behavior |
| --- | --- |
| Window manager warp, stack, swap | Check live occupants, capacity and exact observed membership before committing. Sibling stack warp places before registration. Ordinary same-view warp retains its existing map. Both insertion points follow the new occupants in a cross-view swap. Stack remapping follows the list exchange. A sticky floating window stays floating during unstick to avoid an extra tile. |
| Window manager send, float and sticky transitions | Send checks stack capacity before requesting movement. Failed observation prevents dependent focus and retile. Unfloat and unstick use the tile helper before registration. A full stack layout can leave a window unmanaged at normal layer. |
| Space validation | Require exact membership and available stack capacity before displacing a source. Reuse an existing leaf when recovering a lost map entry. Do not consume an unrelated insertion in this case. |
| Mouse stack, swap, warp and no-target drop | Stack already checks room and reacquires its node after untile. Warp and no-target check capacity before removal. Swap shares the command path's preflight and list exchange. Mouse release retains its own frame-based behavior. |
| Application admission, unhide, creation, fullscreen exit, deminimize, floating recovery | Tree placement precedes registration. Failed admission is observable through the boolean result or a subsequent map lookup, including the F1 retry path. |
| Single-Space and session restore | Matched windows use the reconstructed tree. Remaining windows are inserted before registration. Restore reports partial failures. |

The passive snapshot checker compares copied leaf IDs against copied window-to-Space rows in both directions. It checks for duplicate or unregistered leaves, missing leaves, stale map pointers, wrong Spaces and map keys without a tracked window. Unknown map pointers are compared by identity without dereferencing. The checker skips absence conclusions on truncated snapshots and never initiates repair.

## Evidence and limits

`tests/test_k1_tree.py` passed on Darwin arm64 with Clang ASan and UBSan. It builds a temporary copy of the existing unity manifest, replacing only named external-effect and observation boundaries. Missing adapters fail the test before execution. The production placement, validation, diagnostic capture, view and hash table implementations run against synthetic IDs, including two 64-bit Spaces with equal low words.

Controls cover early registration rejection, consumed insertion, lost registration and repeated validation, missing occupant, unequal stacks, unknown or delayed membership, exact transfer, map-only and duplicate leaves, orphan keys, full stack refusal, validation at capacity and partial multi-window transfer. Assertions check movement and probe counts as well as final state. An initial run reported unrelated pytest cleanup warnings under an old temporary directory. A private temporary base passed cleanly.

No live desktop effects, user interaction, signed daemon identity or performance were qualified by this fixture. The immediate exact membership read can report an unconfirmed operation while WindowServer is still processing it. The owner preserves source bookkeeping and schedules existing bounded probes without issuing a second move. Partial OS changes can still occur. C3/D3 must qualify delayed placement intent, hidden-Space convergence, backend capability and focus behavior. Mouse transfers and live stack, float, restore and recovery interactions still need their applicable native gates. This candidate is ineligible for promotion.

## Inventory identity after a14171a3

A synthetic iterator returning an ID twice in place of a missing peer passed the row count guard. Both the Space inventory and immutable ID query fixtures failed their refusal checks. The shared inventory reader now validates the requested CF numbers and checks each iterator ID against a sorted scratch copy before applying any row filter. Exact cardinality plus unique matching is required for completeness. Reordering is permitted. Signed 32-bit and positive 32-bit representations of the same ID compare equal. A short iterator can still supply positive partial evidence to existing read-only users. Invalid, foreign, repeated or excess rows cannot authorize pruning. Missing temporary capacity refuses collection.

Five focused tests passed for Space inventory, query parity, managed placement, cross-display swap and restoration. Cases include reordered results, filtered substitutions, signed high-bit IDs, malformed numbers, zero IDs, 65536 unique rows, failed heap growth and alignment-sensitive temporary exhaustion. These are local adapters. The check adds O(n log n) work and bounded scratch storage on the owner. Real list representation, multi-Space duplicates, timing and memory cost require live checks. No native coverage or performance pass is inferred.

## Insertion feedback evidence

[Live sibling and direct stack results](tart-qualification-2026-12-13.md#k1-same-space-placement-on-7d4878c) exposed a missing observation. The owner snapshot now copies the view's insertion_point, each node's insert_dir and the actual feedback_id. These numeric fields are additive. Older snapshots without them cannot prove clearance. Zero means no point, direction or feedback ID respectively. The copy adds eight bytes per node (4 KiB at 512 nodes) and uses the existing view tail padding on arm64. No new desktop queries or actions. The guest sanitizer fixture verifies captured values after the live ID is cleared and checks consumption after sibling stack warp. A live control must independently match the daemon process, CG ID and exact node area and refuse any extra ordinary window. Never use a snapshot alone to authorize UI input.

### Explicit marker and drag ownership

The local correction a833fa2a resolves an existing insertion point to its leaf before comparing it with the selected window. The [documented repeat-to-cancel operation](../doc/yabai.asciidoc) applies to the leaf even if its front window differs from the selected stack member. The sanitizer control retains the ordered and membership arrays, and the [live cancellation pair](tart-qualification-2026-12-13.md#combined-guest-at-fc684fbad7dc9fc52178a0c697bb879f6ed81fca) covered both members.

A separate failure exposed temporary hover direction as persistent insertion state. At 70e4d156 the mouse owns its transient direction and target. A leaf with an explicit command retains its marker. An incoming explicit command takes over from the preview on that leaf. Moving away or cancelling the gesture clears only transient feedback. A nonzero feedback ID with zero insert_dir can therefore indicate a preview. The view's placement algorithms read only explicit directions. Failed marker allocation leaves the layout intent intact. The control covers region failure, empty-region failure, failed window creation, a zero window ID and null drawing context. It does not simulate every WindowServer drawing failure.
