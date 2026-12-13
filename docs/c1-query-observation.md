# C1 query observation failures

The window serializers now reject an unavailable requested owner, PID or frame through the existing JSON failure flag. The IPC formatter discards the complete reply on this flag, including any earlier successful rows. Registration debug output uses the same AX serializer on stdout and preserves the surrounding command's failure status.

- An unregistered window needs a successful WindowServer owner lookup and a nonzero connection before asking for a PID. The PID lookup must succeed and return a positive value. Only an app query asks for a name. The process buffer is local and initialized, and an unsuccessful, empty or oversized name fails the reply.
- Bounds for an unregistered window must have a successful read status. All four components start as NaN so an unwritten component cannot masquerade as a legitimate zero. Both the cached AX and WindowServer frames must have finite coordinates and dimensions, nonnegative sizes and no infinite-rectangle sentinel. Zero dimensions and negative display origins are valid.
- Both serializers reject nonfinite opacity. The existing opacity helper still returns an initialized default on an unavailable native read. This change does not establish a status contract for opacity, level or other fields.
- Unrequested properties trigger none of the new lookups. Existing formatting, including four fractional digits and JSON escaping, is preserved for valid data.

## Evidence

Before the serializer changes, the first regression run reported 32 unexpectedly successful observations. These included failed native calls that supplied plausible values, missing owner or PID, a process-name failure immediately after a good read, invalid cached and native frames and nonfinite opacity. The corrected fixture additionally covers successful calls leaving owner, PID or bounds unwritten, partial bounds, isolation from debug output and successful recovery after a failed reply.

The native fixture uses synthetic Space inventory, process and WindowServer functions with the real property parser, window table, registered and unregistered serializers and command reply formatter. Python checks the resulting JSON for an escaped Unicode name, negative coordinate, zero height and an all-zero frame.

`python3 -m pytest -q tests/test_c1_query_observation.py tests/test_c1_json.py tests/test_c1_membership.py tests/test_query_ids.py` passed four ASan/UBSan-backed checks. No service or live desktop was used. Successful reads are separate observations, so process exit or ID reuse across calls remains possible.

## F1 and R1 property reads

F1 previously tested the default values of two separate lookups. A failed parent read looked like a root and a failed level read could look normal. R1 and F1 now share a singleton reader requiring an exact ID and a complete iterator. It publishes neither field on failure. F1 preserves the older OS level path, requiring a successful written result there before reading the parent. It rechecks age, gesture state and candidate eligibility after the lookup. Positive AX application parent evidence retains its existing precedence once the read succeeds. Ordinary scalar accessors still supply their historical defaults to callers that lack a status channel.

The first local extraction missed the normal level declaration. An initial test also expected a row lookup after stale membership, which correctly stops earlier. After correction 40 focused cases passed including the F1 handler, R1 inventory, Zen guards, queries and ID formatting. The 14 R1 cases passed again with additional simulated older OS checks for a negative level, failed status with output, unwritten success and unchanged outputs on refusal. F1 injected unknown, expired, destroyed and gesture-interrupted rows, verifying no insertion or policy rewrite. No live OS compatibility, FQ or recovery acceptance follows.
