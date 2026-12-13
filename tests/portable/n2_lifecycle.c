#include <assert.h>
#include "misc/native_tabs.h"
#ifdef N2_OBSERVATION
#include "misc/native_tab_observation.h"
#endif

static const struct nt_scope scope = { UINT64_C(0x200000007), 8, 9, 10, 11, true, true, false };
static const struct nt_snapshot empty = { .complete = true };

static struct nt_member member(unsigned i)
{
    return (struct nt_member){ {42, 19}, i, UINT64_C(0x800000000) + i };
}

static struct nt_group strip(unsigned first, unsigned count, unsigned selected, unsigned revision)
{
    struct nt_group g = {
        .id = { {42, 19}, first }, .sid = scope.sid, .revision = revision,
        .selected = member(selected), .count = count
    };
    for (unsigned i = 0; i < count; ++i) g.members[i] = member(first + i);
    return g;
}

#ifdef N2_OBSERVATION
static struct nt_observation result(struct nt_group g)
{
    return (struct nt_observation){
        .scope = scope, .started_ns = 1, .finished_ns = 2, .tabs = g.count,
        .status = NT_SELECTED, .candidate = g
    };
}
#endif

// Run the same complete proposals through the owner boundary on macOS.
// The registrations are a separate, differently ordered value snapshot.
static void check(struct nt_snapshot s, struct nt_group g, enum nt_result expected)
{
    assert(nt_change(s, scope, scope, g.revision - 1, &g, NT_COMPLETE_SELECTED_IN) == expected);
#ifdef N2_OBSERVATION
    struct nt_observation out = result(g);
    struct nt_member registrations[NT_MAX_MEMBERS];
    for (unsigned i = 0; i < g.count; ++i) registrations[i] = g.members[g.count - 1 - i];
    assert(nt_observation_decide(&out, scope, s, registrations, g.count, 3) == expected);
#endif
}

static void rapid_additions(void)
{
    struct nt_group groups[] = { strip(1, 2, 1, 1), strip(100, 2, 101, 7) };
    struct nt_snapshot current = { groups, 2, true };
    check(empty, groups[0], NT_SEED);
    for (unsigned n = 3; n <= NT_MAX_MEMBERS; ++n) {
        struct nt_group next = strip(1, n, n, n - 1);
        struct nt_group other = next;
        other.selected = groups[0].selected;
        check(current, other, NT_UPDATE);
        check(current, next, NT_SWITCH);
        groups[0] = next;
        check(current, next, NT_STALE);
        check(current, other, NT_STALE);
        const struct nt_group *owner;
        for (unsigned i = 1; i <= n; ++i) {
            assert(nt_lookup(current, scope, member(i), &owner) == (i == n ? NT_SELECTED : NT_HIDDEN));
            assert(owner == groups);
        }
        assert(nt_lookup(current, scope, member(101), &owner) == NT_SELECTED && owner == groups + 1);
    }
}

static void leave_or_close(void)
{
    struct nt_group groups[] = { strip(1, 3, 2, 5), strip(10, 2, 10, 3) };
    struct nt_snapshot current = { groups, 2, true };
    struct nt_group remaining = strip(1, 2, 2, 6);
    check(current, remaining, NT_UPDATE); // hidden 3 leaves
    remaining.members[1] = member(3);
    remaining.selected = member(3);
    check(current, remaining, NT_SWITCH); // selected 2 leaves
    assert(nt_change(current, scope, scope, 5, &remaining, NT_INCOMPLETE) == NT_UNKNOWN);
    struct nt_group merge = strip(1, 5, 10, 6);
    merge.members[3] = member(10);
    merge.members[4] = member(11);
    check(current, merge, NT_CONFLICT);
    merge.selected = member(2);
    check(current, merge, NT_CONFLICT);

    groups[0] = remaining;
    const struct nt_group *owner;
    assert(nt_lookup(current, scope, member(2), &owner) == NT_ABSENT && !owner);
    current.complete = false;
    assert(nt_lookup(current, scope, member(2), &owner) == NT_UNKNOWN && !owner);
    current.complete = true;
    struct nt_group lone = strip(1, 1, 1, 7);
    check(current, lone, NT_SWITCH);
    groups[0] = lone;
    ++lone.revision;
    check(current, lone, NT_UNCHANGED);
    check(empty, strip(1, 1, 1, 1), NT_UNKNOWN);
    lone.count = 0;
    assert(nt_change(current, scope, scope, 7, &lone, NT_INCOMPLETE) == NT_UNKNOWN);
    assert(nt_change(current, scope, scope, 7, &lone, NT_CONFIRMED_END) == NT_END);
    assert(nt_change(empty, scope, scope, 7, &lone, NT_CONFIRMED_END) == NT_STALE);
}

static void delayed_hide(void)
{
    struct nt_group before = strip(1, 2, 1, 1), after = strip(1, 2, 2, 2);
    struct nt_snapshot first = { &before, 1, true }, switched = { &after, 1, true };
    struct nt_pending p = {0};
    struct nt_sample sample = { scope, member(1), NT_DELAY_NS + 1, NT_ORDER_OUT, NT_GROUPED };
    assert(nt_defer(&p, scope, empty, member(1), 1, 1) == NT_ARM);
    assert(nt_resolve(&p, 1, sample.sampled_ns, scope, switched, sample) == NT_HIDDEN);
    assert(nt_defer(&p, scope, first, member(1), 2, 1) == NT_ARM);
    assert(nt_resolve(&p, 2, sample.sampled_ns, scope, switched, sample) == NT_STALE);
    sample.relation = NT_STANDALONE;
    assert(nt_defer(&p, scope, switched, member(1), 3, 1) == NT_ARM);
    assert(nt_resolve(&p, 3, sample.sampled_ns, scope, empty, sample) == NT_STALE);
    assert(nt_defer(&p, scope, empty, member(1), 4, 1) == NT_ARM);
    assert(nt_resolve(&p, 4, sample.sampled_ns, scope, empty, sample) == NT_ORDINARY_HIDDEN);
}

#ifdef N2_OBSERVATION
static void supersession(void)
{
    struct nt_group g = strip(1, 2, 1, 1);
    struct nt_observation out = result(g);
    struct nt_scope live = scope;
    assert(nt_observation_decide(&out, live, empty, g.members, 2, 3) == NT_SEED);
    ++live.intent; // owner invalidation after retirement, even with matching registrations
    assert(nt_observation_decide(&out, live, empty, g.members, 2, 3) == NT_STALE);
    live = scope;
    live.enabled = false;
    assert(nt_observation_decide(&out, live, empty, g.members, 2, 3) == NT_OFF);
    live.enabled = true;
    ++live.configuration;
    assert(nt_observation_decide(&out, live, empty, g.members, 2, 3) == NT_STALE);
    struct nt_snapshot current = { &g, 1, true };
    out = result(strip(1, 2, 2, 2));
    uint64_t expiry = out.started_ns + RECONCILE_RESULT_AGE_NS;
    assert(nt_observation_decide(&out, scope, current, g.members, 2, expiry-1) == NT_SWITCH);
    assert(nt_observation_decide(&out, scope, current, g.members, 2, expiry) == NT_EXPIRED);
    assert(nt_observation_decide(&out, scope, current, g.members, 1, 3) == NT_STALE);
    struct nt_member regs[] = { member(1), member(2) };
    regs[0].event_token += UINT64_C(1) << 32;
    assert(nt_observation_decide(&out, scope, current, regs, 2, 3) == NT_STALE);
    regs[0] = regs[1];
    assert(nt_observation_decide(&out, scope, current, regs, 2, 3) == NT_STALE);
}
#endif

int main(void)
{
    rapid_additions();
    leave_or_close();
    delayed_hide();
#ifdef N2_OBSERVATION
    supersession();
#endif
    return 0;
}
