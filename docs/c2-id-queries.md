# C2 ID-only list queries

This change covers exactly `query --displays id`, `query --spaces id` and `query --windows id`. The worker matches the entire command body, including terminators. Other queries, selectors, multiple properties and commands continue through the existing parser.

## Ownership and compatibility

The owner captures one allocation containing the kind, count and ordered numeric IDs. The request owns that allocation until its last reference is released. Worker serialization needs only these values, the response stream and the original monotonic operation deadline. Neither CF objects nor temporary allocator pointers escape capture.

- Displays follow the active Core Graphics order. The count and list helpers share the instrumented CG call with capture. Capture uses one bounded call with a spare slot to detect truncation.
- Spaces use one managed-display inventory, matched in CG order with the existing `display_spaces_matching_uuid` validator. Each display keeps its original Space order. ID-only capture uses the observed IDs directly, avoiding the legacy lookup that can create a missing view.
- Windows use `space_read_windows` with connection filter zero and minimized windows included. Its existing registered and unregistered window filters and iterator order are authoritative. Only a complete observation can publish an empty list. A short or long iterator fails the request even if some rows were usable.
- JSON preserves tabs, newlines, commas, final newline and signed decimal formatting. For example, a CG ID of 2147483648 prints as -2147483648. Space IDs retain their 64-bit range through INT64_MAX.

The capture limits are 32 displays, 4096 total Spaces and 65536 raw window rows. Missing, duplicate or inconsistent display and Space inventories, exhausted scratch headroom, a failed read or an expired deadline produce no snapshot. An oversized count, failed write or expiration during rendering fails the reply. The existing 8 MiB output limit and time budgets are unchanged. OS calls already in progress cannot be preempted by these deadline checks. Separate CG and SLS observations do not provide an atomic topology transaction.

## Offline evidence

`python3 -m pytest -q tests/test_query_ids.py tests/test_ipc_lifetime.py` passed three tests under ASan and UBSan. The native ID fixture replaces the OS inventory functions and clock. It runs the production owner inventory and legacy serializers, checks the exact expected bytes, overwrites temporary storage and compares worker output byte for byte. Controls include reversed display order between CG and SLS, signed boundaries, a minimized registered window, a filtered child, unregistered windows, empty results, refused observations, oversize counts, scratch exhaustion and expiry. The worker also renders 65536 rows and rejects an oversized count, a failing stream and a deadline crossed while writing.

This is synthetic functional evidence. Live latency, broader immutable query coverage and signed-build acceptance remain open.
