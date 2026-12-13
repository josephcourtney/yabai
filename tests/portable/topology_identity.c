#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../src/misc/topology_identity.h"

static bool same(const void *a, const void *b)
{
    return strcmp(a, b) == 0;
}

#define PLAN(a, b) topology_plan_reconnect(a, sizeof(a)/sizeof((a)[0]), b, sizeof(b)/sizeof((b)[0]), same, &plan)

static void placeholders(void)
{
    char before[] = "space-A", now[] = "space-A";
    struct topology_identity old[] = { { 2, now, true }, { UINT64_C(0x100000002), before, false } };
    const struct topology_identity live[] = { { 2, now, false } };
    struct topology_plan plan;
    assert(PLAN(old, live) == TOPOLOGY_OK && plan.count == 1);
    assert(plan.moves[0].source == 1 && plan.moves[0].destination == 0 && plan.moves[0].placeholder == 0);
    assert(old[1].sid == UINT64_C(0x100000002));
    struct topology_identity saved = old[1];
    old[1] = old[0];
    old[0] = saved;
    assert(PLAN(old, live) == TOPOLOGY_OK && plan.count == 1);
    assert(plan.moves[0].source == 0 && plan.moves[0].placeholder == 1);
    old[1].discardable = false;
    assert(PLAN(old, live) == TOPOLOGY_CONFLICT && !plan.count);
    old[1].sid = 3;
    assert(PLAN(old, live) == TOPOLOGY_CONFLICT && !plan.count);
    old[1].uuid = "unrelated";
    assert(PLAN(old, live) == TOPOLOGY_OK && plan.count == 1);
    assert(plan.moves[0].placeholder == TOPOLOGY_NONE);
    old[1].sid = 2;
    old[1].discardable = true;
    assert(PLAN(old, live) == TOPOLOGY_CONFLICT && !plan.count);
}

static void moves(void)
{
    const struct topology_identity old[] = { { 1, "A", false }, { 2, "B", false }, { 5, "E", false } };
    struct topology_identity live[] = { { 1, "B", false }, { 2, "A", false }, { 3, "C", false } };
    struct topology_plan plan;
    assert(PLAN(old, live) == TOPOLOGY_OK && plan.count == 2);
    assert(plan.moves[0].source == 1 && plan.moves[0].destination == 0);
    assert(plan.moves[1].source == 0 && plan.moves[1].destination == 1);
    live[0].sid = 4;
    live[2].sid = 1;
    assert(PLAN(old, live) == TOPOLOGY_OK && plan.count == 2);
    live[2].sid = 5;
    assert(PLAN(old, live) == TOPOLOGY_CONFLICT && !plan.count);
    live[2].sid = 2;
    assert(PLAN(old, live) == TOPOLOGY_CONFLICT && !plan.count);
    live[2].sid = 7;
    live[2].uuid = "A";
    assert(PLAN(old, live) == TOPOLOGY_CONFLICT && !plan.count);
    assert(PLAN(old, old) == TOPOLOGY_OK && !plan.count);
    assert(topology_plan_reconnect(NULL, 0, old, 3, same, &plan) == TOPOLOGY_OK && !plan.count);
}

static void capacity(void)
{
    struct topology_identity old[TOPOLOGY_LIMIT], live[TOPOLOGY_LIMIT];
    char names[TOPOLOGY_LIMIT][16];
    struct topology_plan plan;
    for (unsigned i = 0; i < TOPOLOGY_LIMIT; ++i) {
        snprintf(names[i], sizeof names[i], "uuid%u", i);
        old[i] = (struct topology_identity){ i + 1, names[i], false };
        live[i] = (struct topology_identity){ (i + 1) % TOPOLOGY_LIMIT + 1, names[i], false };
    }
    assert(PLAN(old, live) == TOPOLOGY_OK && plan.count == TOPOLOGY_LIMIT);
    for (unsigned i = 0; i < plan.count; ++i) {
        assert(plan.moves[i].source == i && plan.moves[i].destination == i);
        assert(plan.moves[i].placeholder == TOPOLOGY_NONE);
    }
    assert(topology_plan_reconnect(old, TOPOLOGY_LIMIT + 1, live, 1, same, &plan) == TOPOLOGY_CAPACITY && !plan.count);
    assert(topology_plan_reconnect(old, 1, live, TOPOLOGY_LIMIT + 1, same, &plan) == TOPOLOGY_CAPACITY && !plan.count);
    live[TOPOLOGY_LIMIT - 1].uuid = NULL;
    assert(PLAN(old, live) == TOPOLOGY_UNKNOWN && !plan.count);
}

static void missing(void)
{
    struct topology_identity old[] = { { 1, "A", false }, { 1, "B", false } };
    struct topology_identity live[] = { { 1, "A", false } };
    struct topology_plan plan;
    assert(PLAN(old, live) == TOPOLOGY_CONFLICT && !plan.count);
    old[1].sid = 0;
    assert(PLAN(old, live) == TOPOLOGY_UNKNOWN && !plan.count);
    old[1].sid = 2;
    old[1].uuid = NULL;
    assert(PLAN(old, live) == TOPOLOGY_UNKNOWN && !plan.count);
    assert(topology_plan_reconnect(NULL, 1, live, 1, same, &plan) == TOPOLOGY_UNKNOWN);
    assert(topology_plan_reconnect(NULL, 0, live, 0, same, &plan) == TOPOLOGY_UNKNOWN);
    assert(topology_plan_reconnect(NULL, 0, NULL, 1, same, &plan) == TOPOLOGY_UNKNOWN);
    assert(topology_plan_reconnect(NULL, 0, live, 1, NULL, &plan) == TOPOLOGY_UNKNOWN);
    assert(topology_plan_reconnect(NULL, 0, live, 1, same, NULL) == TOPOLOGY_UNKNOWN);
    live[0].sid = 0;
    assert(topology_plan_reconnect(NULL, 0, live, 1, same, &plan) == TOPOLOGY_UNKNOWN);
}

int main(void)
{
    placeholders();
    moves();
    capacity();
    missing();
    puts("topology identity policy passed");
    return 0;
}
