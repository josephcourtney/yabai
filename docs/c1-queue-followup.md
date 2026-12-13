# C1 queue follow-up · 2026-12-12

The Q01–Q03 FIFO from `d317b6a41f8f90ab6e620165ff59bc6c35a99889`
was audited at `39f0f2a0a79fc50cc23337aee3f54c62f7d14f2d`. The
[original implementation report](c1-implementation-2026-12-01.md) records
the earlier qualification and outstanding runtime obligations.

## Reproduction and change

The existing wrap fixture reuses physical slots but leaves the ticket
counters far from overflow. A separate four-slot probe seeded the empty
ring at UINT64_MAX, then reserved twice without publishing. With the first
ticket outstanding, the tail becomes zero while the head remains UINT64_MAX.
The old absolute cursor comparison spins in the second reservation. The
probe exceeded one second on the old header (`52cc63b5064ed175da7b6a9ec421de1b93717552`).
The extended test compiled against that header exceeded two seconds as
well. Both timeouts were retained as negative controls.

Reservation now uses unsigned modular distance. A distance over capacity
cannot describe a valid simultaneous cursor pair, so it resamples the
cursors. A full valid queue still immediately refuses the reservation.
Publication, reclamation, ownership and memory ordering are unchanged.
The four-slot probe now returns with tickets UINT64_MAX and zero. This
boundary condition has no demonstrated connection to ordinary daemon stalls.

## Offline checks

Tested blobs on macOS 26A434 arm64 with Homebrew clang 23.1.7

| Source | Git blob |
| --- | --- |
| src/misc/event_queue.h | `efd68d838a822516b3e9edcc3b850468965a19a8` |
| tests/portable/event_queue.c | `617382267b585b23e6c21b6c59e237a8ef834e8e` |

- `just test-c1-portable` passed ten optimized runs and one ASan/UBSan run.
- Three TSan runs passed. Executable SHA-256 was
  `1aeb434c44f322f6c75f1ec630d392f60e36b2a440fd16dce134f7b40fcf3a28`.
  The standalone recipe below preserves timeouts.

```sh
tmp=$(mktemp -d)
clang -std=c11 -Wall -Wextra -Werror -O1 -g -pthread -fsanitize=thread \
  tests/portable/event_queue.c -o "$tmp/tsan"
python3 -c 'import subprocess,sys; [subprocess.run([sys.argv[1]], timeout=30, check=True) for _ in range(3)]' "$tmp/tsan"
```

Each run checks reverse publication across the counter boundary, inability
to bypass a hole or overwrite a live slot, immediate slot reuse, 32 fake
owner shutdown drains and 80,000 transferred heap contexts from four
concurrent producers. In each drain, a producer is held after reservation.
The owner handles a request, encounters the normal admission limit, posts a
stop marker into the last critical slot and confirms that further admission
fails. The unfinished producer then publishes. The owner checks the payload,
releases it once, drains through the marker, joins and only then reuses storage.

The fixture models a cooperative shutdown. It does not prove daemon shutdown,
private semaphore wakeups, Objective-C disposal, or recovery if a producer
abandons a reservation. Critical production overflow still exits with status
75. The new stale-cursor check adds no locks or allocations to production.
Independent samples can overestimate depth and contention can cause retries.
The fixture's heap allocations and sanitizer timing are unsuitable for
measuring production performance. Native overload, cancellation, wake and
matched Q1/Q2 performance gates remain open.
