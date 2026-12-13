#include <assert.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include "../../src/misc/event_queue.h"

#define CAP 64
#define PRODUCERS 4
#define N 20000

static struct event_queue q;
static struct event_queue_slot slots[CAP];

// Reconstruct an empty ring at an arbitrary ticket without 2^64 operations.
// No other thread may use the queue during initialization.
static void seed_empty(uint64_t ticket)
{
    assert(event_queue_init(&q, slots, CAP));
    q.reserved = q.consumed = ticket;
    for (unsigned i = 0; i < CAP; ++i)
        slots[(ticket + i) & (CAP - 1)].sequence = ticket + i;
}

static void counter_rollover(void)
{
    const uint64_t start = UINT64_MAX - 2;
    seed_empty(start);
    uint64_t tickets[CAP];
    struct event_queue_item item;
    assert(!event_queue_reserve(&q, 0, &tickets[0]));
    assert(!event_queue_reserve(&q, CAP + 1, &tickets[0]));
    for (int i = 0; i < CAP; ++i) {
        assert(event_queue_reserve(&q, CAP, &tickets[i]));
        assert(tickets[i] == start + i);
    }
    assert(q.reserved == start + CAP && q.high_water == CAP);
    // Publish backwards across both the physical slot and the ticket wrap.
    for (int i = CAP - 1; i >= 0; --i) {
        assert(!event_queue_pop(&q, &item));
        assert(!event_queue_push(&q, CAP, (struct event_queue_item){0}));
        event_queue_publish(&q, tickets[i], (struct event_queue_item){1, i, &tickets[i], tickets[i]});
    }
    for (int i = 0; i < CAP; ++i) {
        assert(event_queue_pop(&q, &item) && item.param1 == i);
        assert(item.context == &tickets[i] && item.receipt_ns == start + i);
        // Reuse each reclaimed slot before draining the next one.
        assert(event_queue_push(&q, CAP, (struct event_queue_item){2, i, NULL, 0}));
    }
    for (int i = 0; i < CAP; ++i)
        assert(event_queue_pop(&q, &item) && item.type == 2 && item.param1 == i);
    assert(!event_queue_pop(&q, &item) && q.consumed == q.reserved);
}

static bool held, finish;
enum { REQUEST, COMPLETION, BACKLOG, STOP };

static void *held_producer(void *arg)
{
    uint64_t ticket;
    assert(event_queue_reserve(&q, CAP, &ticket));
    __atomic_store_n(&held, true, __ATOMIC_RELEASE);
    while (!__atomic_load_n(&finish, __ATOMIC_ACQUIRE)) sched_yield();
    int *payload = arg;
    *payload = 42;
    event_queue_publish(&q, ticket, (struct event_queue_item){COMPLETION, 0, payload, 0});
    return NULL;
}

// Deterministic fake owner shutdown. Stop admitting producers, let the one
// outstanding producer finish, consume through the stop marker, then join
// before storage reuse. No production daemon shutdown API is assumed.
static void reentrant_shutdown(void)
{
    for (int round = 0; round < 32; ++round) {
        seed_empty(UINT64_MAX - (uint64_t)round);
        struct event_queue_item item;
        held = finish = false;
        int *payload = malloc(sizeof *payload);
        assert(payload);
        assert(event_queue_push(&q, CAP, (struct event_queue_item){REQUEST, 0, NULL, 0}));
        pthread_t thread;
        assert(!pthread_create(&thread, NULL, held_producer, payload));
        while (!__atomic_load_n(&held, __ATOMIC_ACQUIRE)) sched_yield();
        for (int i = 0; i < CAP - 2; ++i)
            assert(event_queue_push(&q, CAP, (struct event_queue_item){BACKLOG, i, NULL, 0}));
        assert(event_queue_pop(&q, &item) && item.type == REQUEST);
        // The owner posts while handling REQUEST. Normal admission is full,
        // but exactly one reserved slot is available to terminate the drain.
        struct event_queue_item stop = {STOP, round, NULL, 0};
        assert(!event_queue_push(&q, CAP - 1, stop));
        assert(event_queue_push(&q, CAP, stop));
        assert(!event_queue_push(&q, CAP, stop));
        assert(!event_queue_pop(&q, &item));
        __atomic_store_n(&finish, true, __ATOMIC_RELEASE);
        while (!event_queue_pop(&q, &item)) sched_yield();
        assert(item.type == COMPLETION && item.context == payload && *payload == 42);
        free(payload);
        for (int i = 0; i < CAP - 2; ++i)
            assert(event_queue_pop(&q, &item) && item.type == BACKLOG && item.param1 == i);
        assert(event_queue_pop(&q, &item) && item.type == STOP && item.param1 == round);
        assert(!pthread_join(thread, NULL));
        assert(!event_queue_pop(&q, &item) && q.consumed == q.reserved && q.high_water == CAP);
    }
}

static void *produce(void *arg)
{
    int id = (int)(intptr_t)arg;
    for (int i = 0; i < N; ++i) {
        uint64_t *payload = malloc(sizeof *payload);
        assert(payload);
        *payload = (uint64_t)id * N + i;
        struct event_queue_item item = { id, i, payload, *payload };
        while (!event_queue_push(&q, CAP, item)) sched_yield();
    }
    return NULL;
}

int main(void)
{
    struct event_queue_item item;
    uint64_t first, second;
    assert(!event_queue_init(&q, slots, 3));
    assert(event_queue_init(&q, slots, CAP));
    assert(event_queue_reserve(&q, CAP, &first));
    assert(event_queue_reserve(&q, CAP, &second));
    event_queue_publish(&q, second, (struct event_queue_item){2, 2, NULL, 0 });
    assert(!event_queue_pop(&q, &item)); // publication hole cannot be skipped
    event_queue_publish(&q, first, (struct event_queue_item){1, 1, NULL, 0 });
    assert(event_queue_pop(&q, &item) && item.type == 1);
    assert(event_queue_pop(&q, &item) && item.type == 2);
    assert(!event_queue_pop(&q, &item));

    for (int round = 0; round < 100; ++round) {
        for (int i = 0; i < CAP - 8; ++i)
            assert(event_queue_push(&q, CAP - 8, (struct event_queue_item){1, i, NULL, 0 }));
        assert(!event_queue_push(&q, CAP - 8, (struct event_queue_item){0, 0, NULL, 0 }));
        for (int i = CAP - 8; i < CAP; ++i)
            assert(event_queue_push(&q, CAP, (struct event_queue_item){1, i, NULL, 0 }));
        assert(!event_queue_push(&q, CAP, (struct event_queue_item){0, 0, NULL, 0 }));
        for (int i = 0; i < CAP; ++i)
            assert(event_queue_pop(&q, &item) && item.param1 == i);
        assert(!event_queue_pop(&q, &item));
    }

    assert(q.reserved == q.consumed && q.high_water == CAP);
    counter_rollover();
    reentrant_shutdown();
    seed_empty(UINT64_MAX - N);
    pthread_t threads[PRODUCERS];
    int expected[PRODUCERS] = {0};
    for (int i = 0; i < PRODUCERS; ++i)
        assert(!pthread_create(&threads[i], NULL, produce, (void *)(intptr_t)i));
    for (int i = 0; i < N * PRODUCERS; ++i) {
        while (!event_queue_pop(&q, &item)) sched_yield();
        assert(item.type >= 0 && item.type < PRODUCERS);
        assert(item.param1 == expected[item.type]++);
        assert(item.receipt_ns == (uint64_t)item.type * N + item.param1);
        assert(item.context && *(uint64_t *)item.context == item.receipt_ns);
        free(item.context);
    }
    for (int i = 0; i < PRODUCERS; ++i) {
        assert(!pthread_join(threads[i], NULL));
        assert(expected[i] == N);
    }
    assert(!event_queue_pop(&q, &item));
    assert(q.reserved == q.consumed && q.high_water > 0 && q.high_water <= CAP);
    puts("event queue: reserve, rollover, publication holes, reentrant drain and 80000 concurrent contexts passed");
    return 0;
}
