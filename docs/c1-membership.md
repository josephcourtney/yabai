# C1 and K1 window membership reads

A failed `SLSCopySpacesForWindows` previously left a zero membership count. The registration qualification fixture specifically permits a pending case when it observes zero memberships and has a separately validated anchor. Treating a failed read as zero could admit that exception on missing evidence. A malformed later element could also leave the first Space usable by some callers while the list reader rejected it.

## Read contract

The window helpers share one decoder and retain the original WindowServer selector 7. A zero window ID makes no native call. The decoder checks the array type and count before narrowing or allocating, then validates every ID as a positive non-floating CFNumber convertible to signed 64 bits. It rejects duplicate IDs, preserves encounter order, and caps the array at 4096 entries, consistent with the managed display inventory limit. Narrow native numbers are converted into an explicit 64-bit destination.

| Observation | List result and count | Single Space | Legacy Space lookup | Sticky |
| --- | --- | --- | --- | --- |
| Failed, malformed or oversized | NULL, -1 | 0 | 0 | false |
| Verified empty | NULL, 0 | 0 | Current Space on the resolved display if available | false |
| One valid ID | List, 1 | That ID | That ID | false |
| Multiple distinct valid IDs | List, positive count | 0 | First observed ID | true |

Only the list reader copies to owner temporary storage. Missing storage or insufficient aligned capacity returns NULL and -1. Scalar, singleton and sticky reads validate locally, so they remain usable without owner storage. A failed or empty singleton read never invents an active Space.

The display reader checks that the direct result is a canonical UUID string. Only a missing direct result invokes bounds fallback. Bounds must have successful status, positive dimensions and finite extents. The fallback display must pass the same validation. A negative origin is valid. Display resolution delegates to the existing checked UUID converter.

## Callers and limits

- The qualification exception checks exactly zero. Display focus, scratchpad and Space query callers require a non-null list. Sticky scratchpad membership requires multiple distinct entries.
- Recovered placement, transfer confirmation and focus following require a positive singleton. Validation uses a conflicting positive singleton to reject stale membership. An unknown singleton alone does not prove the window moved.
- The legacy Space lookup still serves current-display and first-membership behavior. It cannot establish a singleton for a move. Sticky and active-Space predicates return false for unknown observations, so false alone cannot establish nonmembership. Deminimize skips active placement on that result.
- Direct display and bounds observations can race a transition, and the native APIs are synchronous. No provenance or generation is inferred from a validated UUID or Space ID. A current identity and final readback remain necessary before dependent effects.

## Verification

The native fixture substitutes WindowServer and display-resolution calls. It checks absent and malformed containers, invalid and duplicate IDs, mixed widths, INT64_MAX, a high-bit window ID, the 4096/4097 boundary, unavailable and nearly full scratch, verified empty fallback, failed bounds, nonfinite rectangles, malformed display references and negative-origin displays. Existing placement, restore, scratchpad and resize adapters now replace the shared observation boundary so scalar reads cannot escape to the desktop. Mocked transfer destinations are restricted to their fixture Spaces.

This offline run passed 38 checks, including the ASan/UBSan native controls and caller wiring tests.

```
python3 -m pytest -q tests/test_c1_membership.py tests/test_p0_observer_lifecycle.py \
  tests/test_k1_tree.py tests/test_k2_admission.py tests/test_s01_scratchpad.py \
  tests/test_s01_restore.py tests/test_r_resize.py tests/test_query_ids.py tests/test_c3_move.py
```

No running service, desktop state or live WindowServer data was used for qualification.

## Owner integration

Unhide, fullscreen exit, insertion direction, split toggle, focus reconciliation and the explicit focus diagnostic require singleton evidence. An unknown Space no longer creates a zero-key view or redirects fullscreen recovery to the active Space. An unresolved display selector reports failure before serialization. The qualification record stores an unavailable count with status -1 and detail zero. The pending exception still requires an observed zero. Opacity reset no longer treats two zero results as matching Spaces. Native controls also cover both missing display selectors. These stricter reads can defer placement until a later normal validation.

### CF number lists and failed allocation

After 00b24156 the R1 singleton query checked for a null array, but the common constructor still built arrays containing null numbers and would release those nulls. A failing second creation triggered the synthetic ownership assertion. The helper now rejects invalid counts and strides, uses inline storage for up to 16 references and bounded heap storage for larger inventories, and releases only the successfully created prefix. The upper bound accommodates 32 displays with 4096 Spaces each. The three legacy singleton accessors return their existing zero sentinel if construction fails. Zero alone cannot be used to prove root status or normal level. R1 uses [checked evidence](r1-target.md).

The legacy process Space reader also guards failed lists, queries and iterators and bounds its scan. No current call site was found. Its synthetic adapter exercises reference balance on failure and positive selection. The membership, R1 target and K2 suites passed 45 checks. The separate Space inventory test passed with the process reader. Allocation failure controls use substituted constructors and heap failure under ASan/UBSan. No live memory pressure or WindowServer failure was induced.
