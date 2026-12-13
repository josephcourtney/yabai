# O02 · Independent on-screen and Space observations

## Scope and provenance

This is an opt-in diagnostic for a controlled session. The daemon, ordinary query schema, CG-only polling and capture policy remain unchanged. No repair, Space move, focus command, transform, window title, screenshot or permission request is part of this observation.

[Christian 64d2575d1](https://github.com/Christian-SC26/yabai/commit/64d2575d1aa6a4210fad0f3dee54bfef5c462087) enumerated normal on-screen windows after Space changes, compared their memberships to visible Spaces and deduplicated debug messages by numeric ID. It excluded empty membership. Its added test checks disabled debug reporting. The local observer performs a deliberate, bounded read externally and retains the application and window generations in each candidate. This keeps failed reads out of production decisions and avoids treating a reused WID as the same incident.

[jpatrolla c6d94d2d5](https://github.com/jpatrolla/yabai/commit/c6d94d2d5e98d5354fa81862afbbb301e4cbd29a) exposed a PiP boolean in both serializers by comparing natural and composed sizes. Its [declaration](https://github.com/jpatrolla/yabai/blob/c6d94d2d5e98d5354fa81862afbbb301e4cbd29a/src/misc/extern.h) returns CGError. The patch adds no tests. A shrink of more than one point along either axis is an exemption here. Animation can produce the same observation. Both statuses and both rectangles must be valid. No claim about actual PiP state. C3 sticky and ineligible focus guards remain independent.

## Running in isolation

After the [operator prerequisites](operator-session-2026-12-13.md) and exact suite verification, with the intended candidate already running and a private output path, use the full observer explicitly.

```sh
python3 scripts/diagnostic_capture.py --binary ./bin/yabai \
    --observer ./bin/diagnostic-observer --visibility --directory "$private_directory"
```

The option also applies to full samples of the foreground watcher. Intervening CG-only samples omit it. It cannot be combined with incident-only or management-only export. A successful command can produce an unobservable record. Inspect the raw visibility outcome and comparison separately. The earlier signed aa05dca9 observer predates this flag.

## Reading a record

- The external helper resolves read-only symbols at runtime. It checks active display IDs against complete managed-display UUIDs, current Spaces, membership, connection and PID, natural bounds and composed screen rectangles. It repeats the normal on-screen inventory between observations and requires stable topology and window data. No connection ID is exported.
- The limits are 32 displays, 512 Spaces, 64 normal windows, 250 ms per window across both sides and one second for visibility. Caller timeout is six seconds for the whole helper. OS calls can still block inside cooperative deadlines. A missing symbol, malformed value, partial list, ownership change or deadline does not establish absence. An unknown Space type is excluded from positive user-Space evidence.
- Comparison requires adjacent stable owner snapshots, an in-bracket complete sample, no gesture, Mission Control or structural error, and current user Spaces on every display. A nonfocused display can be visible. A candidate requires matching PID, WID, live generations, eligibility and managed Space, one independently sampled user Space outside the visible set, compatible geometry and an idle or matched layout effect. Fullscreen, minimized, floating, sticky, multiple Space memberships and possible PiP transformations are exempt or unresolved.
- A candidate is an observation for inspection, never a policy violation by itself. The broad membership and convergence fields remain unobservable. A current model does not prove ownership continuously throughout the probe. A transient animation, missed transition, unsupported private ABI, window reuse between samples or an unmanaged child can defeat classification. This narrower scope can miss the upstream child-window example.

Live Q2 requires an isolated exact build, independent multi-display and transition controls, hidden and visible user Spaces, sticky, PiP and fullscreen exemptions, tested failure modes and matched overhead. No system support or native accuracy follows from compilation or synthetic tests.

## Offline evidence

All 176 observer and capture tests passed together. The synthetic CLI compiled under ASan and UBSan passes a hidden membership to the real comparison and suppresses the same candidate when sticky. The fixture rejects desktop API imports. Five initial failures exposed missing and repeated owner views and JSON booleans comparing equal to integer flags, revisions and epochs. Both owner endpoints now require typed observations and the managed Space must resolve to a unique view. These tests execute no live observation.
