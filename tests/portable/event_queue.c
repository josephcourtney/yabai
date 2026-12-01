#include <assert.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include "../../src/misc/event_queue.h"

#define CAP 64
#define PRODUCERS 4
#define N 20000

static struct event_queue q;
static struct event_queue_slot slots[CAP];

static void *produce(void *arg)
{
    int id = (int)(intptr_t)arg;
    for (int i = 0; i < N; ++i) {
        struct event_queue_item item = { id, i, NULL, 0 };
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

    pthread_t threads[PRODUCERS];
    int expected[PRODUCERS] = {0};
    for (int i = 0; i < PRODUCERS; ++i)
        assert(!pthread_create(&threads[i], NULL, produce, (void *)(intptr_t)i));
    for (int i = 0; i < N * PRODUCERS; ++i) {
        while (!event_queue_pop(&q, &item)) sched_yield();
        assert(item.type >= 0 && item.type < PRODUCERS);
        assert(item.param1 == expected[item.type]++);
    }
    for (int i = 0; i < PRODUCERS; ++i) {
        assert(!pthread_join(threads[i], NULL));
        assert(expected[i] == N);
    }
    assert(!event_queue_pop(&q, &item));
    assert(q.reserved == q.consumed && q.high_water == CAP);
    puts("event queue: reserve, wrap, publication order and 80000 concurrent events passed");
    return 0;
}
