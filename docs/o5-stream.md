# O5 diagnostic subscription broker

The external broker attaches to a running, matching yabai. It never starts or stops the daemon, changes recording settings, marks incidents, captures pixels or executes management commands. Use a private local directory and keep the socket path short enough for macOS.

```sh
runtime=$(mktemp -d /tmp/yabai-stream.XXXXXXXX)
python3 scripts/diagnostic_stream.py --binary bin/yabai --socket "$runtime/live"
```

Pass the same socket path to the console. Ctrl-C and SIGTERM stop the broker and remove its socket only if the path still names the bound inode. An existing file or socket is never unlinked on startup. The direct parent must already be an owner-only directory with mode 0700. The endpoint is mode 0600. Both sides verify peer UID with getpeereid on macOS or SO_PEERCRED on Linux. This restricts access to the same user. It does not authenticate a particular code signer or protect against other processes running as that user.

## Protocol 1

Use `diagnostic_stream.connect(path, timeout=5)` for an authenticated blocking socket. Send one newline-terminated UTF-8 JSON object within three seconds, at most 1,024 bytes including newline. Further input closes the stream. A fresh request looks like this.

```json
{"schema":1,"op":"subscribe","request_id":"cli"}
```

To resume, include both `session` and `after` from the last fully applied snapshot or events frame. An optional `kinds` list filters event rows by numeric kind. Omit it or supply an empty list for all kinds. At most 32 unique values from 0 through 255 are allowed. The cursor is an unsigned 64-bit integer. Request and session IDs use 1–64 ASCII letters, digits, periods, underscores or hyphens. Unknown and duplicate keys are refused.

```json
{"schema":1,"op":"subscribe","request_id":"cli","session":"example","after":42,"kinds":[1,2]}
```

Read complete newline frames up to MAX_FRAME (2 MiB including newline). Every frame carries schema, request_id, type, session, sequence and counters. The initial hello has no session. It advertises capabilities and the frame bound. The broker rejects malformed requests with an error frame and closes. A peer or admission refusal may simply close the connection.

| Type | Client behavior |
| --- | --- |
| snapshot | Replace the model with the nested snapshot. Preserve its truncated and structural status. Save the frame's session and sequence. |
| events | Append up to 256 filtered events after the previous cursor. Advance using the frame sequence even on an empty heartbeat. |
| gap | Discard incremental continuity. Expect a fresh snapshot. Reasons include session_changed, cursor_ahead, history_gap and replay_expired. |
| unavailable | Show stale state and retain the last applied cursor. A later poll can recover without a restart. |
| EOF | Reconnect with the last fully applied cursor. Never consider a partially read frame committed. |

Snapshot and events frames also include a watchdog-checked status sampled **before** history and snapshot queries. Its sequence is a separate observation. Session IDs must agree. The broker does not reconstruct current geometry from event rows. Finite query, execute and export operations remain separate from this read-only endpoint.

## Resource limits and evidence

A single serial worker serves all active subscriptions. Each poll brackets a one-second status request with the existing process inventory checks, then requests at most one history page and one fresh snapshot, each with a one-second invocation timeout. No new poll starts until at least one second after completion. There is no source polling without subscribers. The broker retains up to 1,024 event rows, each at most 2 KiB. Cursor expiry forces an explicit resnapshot. Sustained event rates above one 256-row page per cycle can exhaust history. A disconnected reader may miss evidence.

Up to eight connections can be admitted, including handshakes. Each subscriber has a four-frame pending queue plus a writer with a five-second drain timeout. Overflow or timeout disconnects that client. Frames carry counters for subscribers, polls, rejected clients, slow disconnects, gaps and source failures. A disconnected client observes EOF and can inspect counters after reconnecting.

The initial synthetic timing trial found that scheduling the first worker could shorten the interval between actual source requests. Starting the interval after worker completion fixed that failure. Offline tests use a fake provider and private local sockets. They cover daemon absence, timeout and recovery, malformed requests, partial handshake deadline, UID and mode refusal, path replacement, session turnover, pagination, cursor gaps, filtered replay, slow-reader isolation and shutdown. No live daemon was queried. Signed Q5 attach/detach, native responsiveness, recorder overhead, prolonged resource use and actual daemon failure handling remain open.

The synthetic console integration subsequently exposed an intermittent shutdown timeout in server.wait_closed. A task cancellation could skip transport disposal before the handler's first step or interrupt an awaited cleanup. The handler completion callback now owns final transport disposal and late accepts are refused during shutdown. The new control exercises 40 shutdowns across initial read, handshake and EOF timing. All 31 broker checks plus the synthetic console integration passed with asyncio debug enabled after the correction.

## Tart smoke · December 13

[5a062f8 and e41a979](tart-qualification-2026-12-13.md) now supply native evidence for reconnect, stale-cursor gaps, incident export and offline inspection, disconnecting a stalled reader, supervised daemon exit and bounded stall recovery on a two-vCPU guest. Runtime overhead, prolonged use, visible human interaction and production acceptance remain open.
