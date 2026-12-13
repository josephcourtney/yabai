# O05 notification coverage

**Offline checks pass. The macOS ceiling, subscription semantics and live delivery remain unverified.** Passive request accounting only. Keep the C3 qualification item open.

## Source audit

The O05 pins in `docs/c0-o0/provenance/` and the December 1 integration ledger describe several distinct changes.

- [LCS-Dev-Ergos 096b3f3b9](https://github.com/LCS-Dev-Ergos/Yabai/commit/096b3f3b9f5ea028930f1c7c0e0facf3223152e2) grows a native list, tests the 1025th entry and skips submission on allocation failure. This exercises collection safety.
- [jpatrolla e053301e9](https://github.com/jpatrolla/yabai/commit/e053301e9e2a1073231da72d4143088d67f35702) bounds the list at array capacity. [3ce3272a7](https://github.com/jpatrolla/yabai/commit/3ce3272a770102fc5ba57d372f2d4e5274e93070) claims total failure beginning at 1024 and caps at 1023. [2d56a293f](https://github.com/jpatrolla/yabai/commit/2d56a293fcfa8e2285359d885439583808d6b9e5) carries that cap into tab adoption. The patches do not establish the target build's behavior or the coverage of excluded identities.
- [Christian-SC26 6388c8621](https://github.com/Christian-SC26/yabai/commit/6388c86211f9f0f0a204fd79e480b7f2eab17c16) depends on ordered-out and ordered-in behavior around 816/815. Neither event is a substitute for local 808 or 804. N03 needs separate evidence.

Locally, `src/event_loop.c` builds one request for all tracked windows on Sequoia, Tahoe and GoldenGate, or feedback targets elsewhere. The stack capacity is 1024, followed by doubling. On failure to grow it discards the attempted update. The warning at >=1024 resets below that threshold. The previous subscription's effective state after an error is unknown.

`src/yabai.c` registers 808 generally and 804 on those three modern branches. `src/mission_control.c` validates payloads and posts events. The owner handles ordering for feedback and membership probes, and destruction for a still-valid tracked window. At standard recording level or above, owner spans in `src/diagnostics.h` can report request timing and result. They lack the ordered request IDs, per-ID acceptance, independent stimuli and complete callback trace. The diagnostic snapshot's 1024-window limit in `src/diagnostics.c` is independent of subscription size. Neither owner history nor the absence of a warning establishes delivery.

## Offline reproduction

Run `python -m pytest -q tests/test_o05_coverage.py` with pytest and Clang available. The fixture compiles the production builder, hashtable and callback against local substitutes under ASan and UBSan. It links no macOS window frameworks and opens no connections. The 36 passing cases include the following checks.

- All four version selections send exactly the intended IDs once at 0, 1, 1023, 1024, 1025 and 2049 entries. A simulated 1024 rejection reaches the span and error output without retry. Repeated large requests warn once per crossing.
- First allocation and subsequent reallocation failures produce no partial request and release owned storage. The signed capacity guard rejects overflow. Both callback types admit a valid ID once and reject null, short and zero payloads before enqueue.
- Synthetic trials through 4096 entries distinguish full delivery, accepted prefix loss, outright rejection, mixed retention, replacement and extension patterns. Tests reject connection changes, malformed input and over-budget data. Incomplete traces, unverified controls and stale, duplicate or late callbacks block inference.

## Evidence contract

`python scripts/notification_coverage.py trial.json` analyzes one isolated trial. Exit zero means the evidence parsed. Inspect the returned fields for the outcome. The tool reads a regular UTF-8 JSON file up to 4 MiB. It emits counts and indices, with no window identifiers. A minimal synthetic overlap example follows.

```json
{
  "schema": 1, "source": "synthetic", "event": 808, "registration_error": 0, "control": 9,
  "phases": [
    {"connection": 7, "request": [1,2], "error": 0,
     "start_ns": 100, "deadline_ns": 150, "through_ns": 160, "complete": true,
     "stimuli": [[1,110],[2,110],[9,110]], "callbacks": [[1,120],[2,120]]},
    {"connection": 7, "request": [2,3], "error": 0,
     "start_ns": 200, "deadline_ns": 250, "through_ns": 260, "complete": true,
     "stimuli": [[1,210],[2,210],[3,210],[9,210]], "callbacks": [[2,220],[3,220]]}
  ]
}
```

Use one connection generation, one event kind and stable positive fixture tokens per file. Keep the ordered request and the signed registration and request result codes. Zero indicates call success. Per-ID acceptance stays null. Each pair is a fixture token and monotonic timestamp in nanoseconds. Start at request return. Record independent observed transitions in stimuli, never intentions alone. Record raw matching-kind callback arrivals separately. Include a never-requested control. Use at most 4096 distinct requested identities across phases and 8193 entries per trace array. Mark complete only for uninterrupted observation, no identity reuse or unrelated subscription changes, and reliable timing. The analyzer relies on these witness declarations. It cannot authenticate a recording.

A deadline miss counts a witnessed requested ID lacking a timely callback. An incomplete interval yields null misses. The first missing index is zero-based in request order. Full delivery requires complete controls and clean capture. In an overlapping pair, removed IDs are counted separately. The example yields replacement-consistent. Adding a timely callback for 1 in phase two yields extension-consistent. A missed removed callback can also reflect loss. Neither pattern alone proves API semantics.

## Pending controlled qualification

Under separate approval, use isolated disposable fixtures and independent witnesses. Preserve build, architecture, fixture inventory, timing policy, connection provenance, raw evidence and failures privately. Start each size trial on a fresh connection. Repeat small baselines and 1023, 1024, 1025 and larger feasible sizes with reversed request order, recording any fixture or resource limit. Test 804 separately on fresh disposable identities since destruction consumes the stimulus. For 808, compare overlapping requests on the same connection with a quiet drain interval and reversed roles across fresh trials. Include rejected second requests and inspect retained delivery separately. Compare callbacks to owner enqueue, handling and subsequent reconciliation before any fallback decision. Missing observations, mixed results and untested builds remain unresolved. No truncation, batching or production repair is authorized by this evidence.


## Passive request accounting after 00b1552f

The startup thread records 808 and, where attempted, 804 registration results before owner activation. The owner copies the latest update scope, collected count, submission flag, request length and API result into status and statistics. The overview includes this record. Counters saturate. No ID list, retry, extra OS call or delivery inference. A failed allocation increments incomplete and omits requested and request_error even after a prior success. An API failure increments rejected. The previous effective subscription is unknown after either failure. accepted_identity_count and delivered stay null even for a zero API result. Always distinguish feedback-only scope from tracked-window scope.

51 notification and console cases passed including the production builder with injected allocation and API failures, and a headless overview with unknown delivery. The socket-pair fixture verifies immutable status after the owner state changes, with absent, rejected and incomplete requests. These controls cannot qualify actual delivery or determine whether macOS replaces prior subscriptions.
