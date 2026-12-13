#ifndef EVENT_QUEUE_H
#define EVENT_QUEUE_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

// Bounded multi-producer/single-consumer FIFO. Reservations are ordered by
// consecutive unsigned ticket (modulo 2^64). A producer publishes only its own slot;
// the consumer never skips an unpublished head or reclaims a live slot.
// No locks, allocations, or wait for the consumer on a producer path.
struct event_queue_item {
    int type;
    int param1;
    void *context;
    uint64_t receipt_ns;
};

struct event_queue_slot {
    uint64_t sequence;
    struct event_queue_item item;
};

struct event_queue {
    struct event_queue_slot *slots;
    uint64_t capacity;
    uint64_t reserved;
    uint64_t consumed;
    uint64_t high_water;
};

static inline bool event_queue_init(struct event_queue *q,
                                    struct event_queue_slot *slots,
                                    uint64_t capacity)
{
    if (!slots || !capacity || (capacity & (capacity - 1))) return false;
    q->slots = slots;
    q->capacity = capacity;
    q->reserved = q->consumed = q->high_water = 0;
    for (uint64_t i = 0; i < capacity; ++i) slots[i].sequence = i;
    return true;
}

// limit <= capacity reserves the remaining capacity for critical events.
// Failed admission does not reserve a ticket and leaves item ownership with
// the caller. Once a ticket is reserved, publish is mandatory.
static inline bool event_queue_reserve(struct event_queue *q,
                                      uint64_t limit, uint64_t *ticket)
{
    if (!limit || limit > q->capacity) return false;
    uint64_t pos = __atomic_load_n(&q->reserved, __ATOMIC_RELAXED);
    for (;;) {
        uint64_t consumed = __atomic_load_n(&q->consumed, __ATOMIC_ACQUIRE);
        // Two independently sampled cursors can be stale. A coherent pair
        // always has distance <= capacity, even across UINT64_MAX. Absolute
        // comparison would spin on a wrapped tail behind an unpublished head.
        uint64_t used = pos - consumed;
        if (used > q->capacity) {
            pos = __atomic_load_n(&q->reserved, __ATOMIC_RELAXED);
            continue;
        }
        if (used >= limit) return false;
        if (__atomic_compare_exchange_n(&q->reserved, &pos, pos + 1, true,
                                         __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {
            *ticket = pos;
            uint64_t depth = used + 1;
            uint64_t high = __atomic_load_n(&q->high_water, __ATOMIC_RELAXED);
            while (depth > high &&
                   !__atomic_compare_exchange_n(&q->high_water, &high, depth, true,
                                                 __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {}
            return true;
        }
    }
}

static inline void event_queue_publish(struct event_queue *q, uint64_t ticket,
                                       struct event_queue_item item)
{
    struct event_queue_slot *slot = &q->slots[ticket & (q->capacity - 1)];
    slot->item = item;
    __atomic_store_n(&slot->sequence, ticket + 1, __ATOMIC_RELEASE);
}

static inline bool event_queue_push(struct event_queue *q, uint64_t limit,
                                    struct event_queue_item item)
{
    uint64_t ticket;
    if (!event_queue_reserve(q, limit, &ticket)) return false;
    event_queue_publish(q, ticket, item);
    return true;
}

static inline bool event_queue_pop(struct event_queue *q, struct event_queue_item *item)
{
    uint64_t pos = __atomic_load_n(&q->consumed, __ATOMIC_RELAXED);
    struct event_queue_slot *slot = &q->slots[pos & (q->capacity - 1)];
    if (__atomic_load_n(&slot->sequence, __ATOMIC_ACQUIRE) != pos + 1) return false;
    *item = slot->item;
    __atomic_store_n(&slot->sequence, pos + q->capacity, __ATOMIC_RELEASE);
    // Only the single consumer writes consumed; release publishes reclamation.
    __atomic_store_n(&q->consumed, pos + 1, __ATOMIC_RELEASE);
    return true;
}

#endif
