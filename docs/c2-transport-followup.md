# C2 transport follow-up

December 12, 2026. This is local transport evidence for I01/I02/I04 on the R1 development branch. The [C2 implementation report](c2-implementation-2026-12-01.md) records the original contract and provenance. Reviewed the existing bounded transport from `fbd93ec5`, framed replies from `ee61e208`, and the CLI, message workers, SA client and payload callers. This correction changes no wire fields, reply limits or timeout budgets.

## Reproduction and change

The input header blob was `fde6bc50590d153361eb275811b79c3894431755`. A private AF_UNIX listener accepted an immediate connect with an already expired deadline, returning fd 4. The local success path skipped the poll deadline. A separate socket pair delivered one byte of the response header and then EOF. The reader rejected it, but left the supplied length at 42 and retained the caller's previous timeout error.

The helper now checks the deadline before connecting and before handing off the descriptor. Pending completion checks both the socket error and peer association. A truncated field or incompatible frame reports EPROTO. Insufficient capacity reports EMSGSIZE. Failed replies publish zero bytes, and invalid nonempty writes fail before any header is sent. The same local probes now return fd −1 and size 0 with EPROTO for the short frame.

## Verification and limits

On macOS build 26A434 arm64 with Homebrew Clang 23.1.7, `just test-c2-portable` passed both optimized C11 and ASan/UBSan runs. Tested header blob `9096e2b2829af6a4f987a340c703fa4d116c4d4f` and fixture blob `1cd3cac176244efd02bffd2efaba9f7e9525f2cd`.

- An expired connect leaves the private accept queue empty. A subsequent valid connection carries the expected byte.
- Every prefix of a three-byte reply fails until the full header and body arrive. A trailing byte fails, as does a complete body without final EOF. A short buffer and incorrect magic fail before the body is available.
- A rejected outgoing frame writes no prefix. A patterned 8 MiB reply round-trips through a socket with a requested 16 KiB send buffer. Existing blocked-writer, trickle, disconnect, parser and malformed-data controls also ran.

These fixtures use private sockets and no running yabai service. They did not force platform-specific asynchronous backlog behavior, qualify the signed daemon or SA, measure matched performance, or address owner serialization. Q1 comparative acceptance and applicable native gates remain open.
