#include <assert.h>
#include <stdio.h>
#include "../../src/misc/native_tabs.h"

static const struct nt_scope live = { UINT64_C(0x100000003), 2, 3, 4, 5, true, true, false };
static const struct nt_snapshot empty = { .complete = true };

static struct nt_member member(uint32_t wid)
{
    return (struct nt_member){ {42, 17}, wid, (UINT64_C(2) << 32) | wid };
}

static struct nt_group pair(uint32_t first)
{
    return (struct nt_group){ .id = { {42, 17}, first + 100 }, .sid = live.sid,
        .revision = 1, .selected = member(first), .count = 2,
        .members = { member(first), member(first + 1) } };
}

static enum nt_result change(struct nt_snapshot s, struct nt_group next)
{
    return nt_change(s, live, live, next.revision - 1, &next, NT_COMPLETE_SELECTED_IN);
}

static void lifecycle(void)
{
    struct nt_group groups[] = { pair(1), pair(3) };
    struct nt_snapshot s = { groups, 2, true };
    struct nt_group g = groups[0];
    const struct nt_group *owner;
    assert(change(empty, g) == NT_SEED);
    assert(nt_lookup(s, live, member(1), &owner) == NT_SELECTED && owner == groups);
    assert(nt_lookup(s, live, member(2), &owner) == NT_HIDDEN && owner == groups);
    assert(nt_lookup(s, live, member(3), &owner) == NT_SELECTED && owner == groups + 1);
    g.count = 1;
    assert(change(empty, g) == NT_UNKNOWN);
    g = groups[0];
    g.revision++;
    g.members[0] = member(2);
    g.members[1] = member(1);
    assert(change(s, g) == NT_UNCHANGED);
    g.members[g.count++] = member(5);
    assert(change(s, g) == NT_UPDATE);
    groups[0] = g;
    for (int i = 0; i < 100; ++i) {
        g.revision++;
        g.selected = member(i % 2 ? 1 : 5);
        assert(change(s, g) == NT_SWITCH);
        groups[0] = g;
        assert(change(s, g) == NT_STALE);
    }
    g.revision++;
    g.count = 2;
    assert(change(s, g) == NT_UPDATE); // close hidden
    groups[0] = g;
    g.revision++;
    g.count = 1;
    g.selected = member(2);
    assert(change(s, g) == NT_SWITCH); // close selected
    groups[0] = g;
    g.revision++;
    g.count = 0;
    assert(change(s, g) == NT_UNKNOWN);
    assert(nt_change(s, live, live, g.revision - 1, &g, NT_INCOMPLETE) == NT_UNKNOWN);
    assert(nt_change(s, live, live, g.revision - 1, &g, NT_CONFIRMED_END) == NT_END);
}

static void adversarial(void)
{
    struct nt_group groups[NT_MAX_GROUPS];
    for (unsigned i = 0; i < NT_MAX_GROUPS; ++i) groups[i] = pair(2 * i + 1);
    struct nt_snapshot s = { groups, NT_MAX_GROUPS, true };
    assert(change(s, pair(99)) == NT_CAPACITY);
    s.count++;
    assert(change(s, pair(99)) == NT_CAPACITY);
    s.count = 2;
    struct nt_group g = pair(1);
    g.revision++;
    g.members[1] = member(3);
    assert(change(s, g) == NT_CONFLICT);
    g.members[1] = member(1);
    assert(change(s, g) == NT_CONFLICT);
    g.members[1] = member(2);
    g.members[1].event_token += UINT64_C(1) << 32;
    assert(change(s, g) == NT_STALE);
    g.members[1].app.incarnation++;
    assert(change(s, g) == NT_CONFLICT);
    g.members[1] = member(2);
    g.selected = member(99);
    assert(change(s, g) == NT_CONFLICT);
    g.selected = g.members[0] = member(8);
    g.members[1] = member(9);
    assert(change(s, g) == NT_CONFLICT);
    g.count = NT_MAX_MEMBERS + 1;
    assert(change(s, g) == NT_CAPACITY);
    g = pair(5);
    g.members[1].event_token = 6;
    assert(change(s, g) == NT_CONFLICT);
    g.members[1].event_token = member(7).event_token;
    assert(change(s, g) == NT_CONFLICT);
    g = pair(5);
    g.sid = 3;
    assert(change(s, g) == NT_STALE);
    g = pair(5);
    s.complete = false;
    assert(change(s, g) == NT_UNKNOWN);
    s.complete = true;
    const struct nt_group *owner;
    groups[1].id = groups[0].id;
    assert(nt_lookup(s, live, member(1), &owner) == NT_CONFLICT && !owner);
    groups[1] = pair(2);
    assert(nt_lookup(s, live, member(2), &owner) == NT_CONFLICT && !owner);
    assert(change(s, pair(5)) == NT_CONFLICT);
    groups[1] = pair(3);
    g = pair(5);
    g.id.app.incarnation++;
    g.selected.app = g.members[0].app = g.members[1].app = g.id.app;
    assert(change(s, g) == NT_STALE);
    struct nt_scope changed = live;
    changed.topology++;
    assert(nt_change(s, live, changed, 0, &g, NT_COMPLETE_SELECTED_IN) == NT_STALE);
    changed = live;
    changed.enabled = false;
    assert(nt_change(s, changed, live, 0, NULL, NT_INCOMPLETE) == NT_OFF);
    assert(nt_lookup(s, changed, member(1), &owner) == NT_OFF);
}

static struct nt_pending armed(struct nt_snapshot s)
{
    struct nt_pending p = {0};
    assert(nt_defer(&p, live, s, member(1), 17, 1) == NT_ARM);
    return p;
}

static struct nt_sample observation(void)
{
    return (struct nt_sample){ live, member(1), NT_DELAY_NS + 1, NT_ORDER_OUT, NT_STANDALONE };
}

static enum nt_result resolve(struct nt_scope scope, struct nt_snapshot s, struct nt_sample sample)
{
    struct nt_pending p = armed(empty);
    enum nt_result result = nt_resolve(&p, 17, p.due_ns, scope, s, sample);
    assert(!p.nonce);
    return result;
}

static void deadlines(void)
{
    struct nt_pending p = armed(empty);
    uint64_t due = p.due_ns;
    struct nt_sample sample = observation();
    assert(nt_defer(&p, live, empty, member(2), 18, 2) == NT_CAPACITY);
    for (unsigned i = 2; i < 1000; ++i)
        assert(nt_defer(&p, live, empty, member(1), i, i) == NT_WAIT);
    assert(p.nonce == 17 && p.due_ns == NT_DELAY_NS + 1);
    assert(nt_resolve(&p, 17, due - 1, live, empty, sample) == NT_WAIT);
    assert(nt_resolve(&p, 17, due, live, empty, sample) == NT_ORDINARY_HIDDEN);
    assert(nt_resolve(&p, 17, due, live, empty, sample) == NT_STALE);
    assert(nt_defer(&p, live, empty, member(1), 18, due) == NT_ARM);
    assert(nt_resolve(&p, 17, p.due_ns, live, empty, sample) == NT_STALE && p.nonce == 18);
    assert(nt_resolve(&p, 18, p.due_ns + NT_GRACE_NS + 1, live, empty, sample) == NT_EXPIRED);
    assert(nt_defer(&p, live, empty, member(1), 19, UINT64_MAX) == NT_CAPACITY);
    p = armed(empty);
    assert(nt_resolve(&p, 17, due + NT_GRACE_NS, live, empty, sample) == NT_ORDINARY_HIDDEN);
    struct nt_scope off = live;
    off.enabled = false;
    assert(nt_defer(&p, off, empty, member(1), 20, 1) == NT_OFF && !p.nonce);
    p = armed(empty);
    assert(nt_resolve(&p, 17, due, off, empty, sample) == NT_OFF && p.nonce == 17);
}

static void revalidation(void)
{
    struct nt_sample sample = observation();
    struct nt_scope scope = live;
    scope.sid = 3;
    assert(resolve(scope, empty, sample) == NT_STALE);
    scope = live;
    scope.mission++;
    assert(resolve(scope, empty, sample) == NT_STALE);
    scope = live;
    scope.configuration++;
    assert(resolve(scope, empty, sample) == NT_STALE);
    scope = live;
    scope.intent++;
    assert(resolve(scope, empty, sample) == NT_STALE);
    scope = live;
    scope.visible_user_space = false;
    assert(resolve(scope, empty, sample) == NT_UNKNOWN);
    scope = live;
    scope.transition = true;
    assert(resolve(scope, empty, sample) == NT_UNKNOWN);
    sample.scope.sid = 3;
    assert(resolve(live, empty, sample) == NT_STALE);
    sample = observation();
    sample.target.app.incarnation++;
    assert(resolve(live, empty, sample) == NT_STALE);
    sample = observation();
    sample.target.event_token += UINT64_C(1) << 32;
    assert(resolve(live, empty, sample) == NT_STALE);
    sample = observation();
    sample.sampled_ns--;
    assert(resolve(live, empty, sample) == NT_STALE);
    sample.sampled_ns += 2;
    assert(resolve(live, empty, sample) == NT_STALE);
    sample = observation();
    assert(resolve(live, (struct nt_snapshot){0}, sample) == NT_UNKNOWN);
    sample.order = NT_ORDER_UNKNOWN;
    assert(resolve(live, empty, sample) == NT_UNKNOWN);
    sample.order = NT_ORDER_IN;
    assert(resolve(live, empty, sample) == NT_VISIBLE);
    sample.order = NT_ORDER_OUT;
    sample.relation = NT_RELATION_UNKNOWN;
    assert(resolve(live, empty, sample) == NT_UNKNOWN);
    sample.relation = NT_GROUPED;
    assert(resolve(live, empty, sample) == NT_UNKNOWN);
    struct nt_group group = pair(1);
    struct nt_snapshot s = { &group, 1, true };
    assert(resolve(live, s, sample) == NT_SELECTED);
    group.selected = member(2);
    assert(resolve(live, s, sample) == NT_HIDDEN);
    sample.relation = NT_STANDALONE;
    assert(resolve(live, s, sample) == NT_CONFLICT);
    struct nt_pending p = armed(s);
    assert(nt_resolve(&p, 17, p.due_ns, live, empty, sample) == NT_STALE);
    p = armed(s);
    group.revision++;
    assert(nt_resolve(&p, 17, p.due_ns, live, s, sample) == NT_STALE);
}

int main(void)
{
    lifecycle();
    adversarial();
    deadlines();
    revalidation();
    puts("native tabs policy passed");
    return 0;
}
