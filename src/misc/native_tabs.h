#ifndef YABAI_NATIVE_TABS_H
#define YABAI_NATIVE_TABS_H

#include <stdbool.h>
#include <stdint.h>

// Pure event-owner decisions. Inputs are value snapshots, never live AX objects.
#define NT_MAX_GROUPS 32u
#define NT_MAX_MEMBERS 32u
#define NT_DELAY_NS UINT64_C(300000000)
#define NT_GRACE_NS UINT64_C(100000000)

struct nt_app { int32_t pid; uint64_t incarnation; };
struct nt_member { struct nt_app app; uint32_t wid; uint64_t event_token; };
struct nt_group_id { struct nt_app app; uint64_t serial; };
struct nt_group {
    struct nt_group_id id;
    uint64_t sid, revision;
    struct nt_member selected;
    unsigned count;
    struct nt_member members[NT_MAX_MEMBERS];
};

struct nt_scope {
    uint64_t sid, configuration, topology, mission, intent;
    bool enabled, visible_user_space, transition;
};

struct nt_snapshot {
    const struct nt_group *groups;
    unsigned count;
    bool complete;
};

enum nt_result {
    NT_OFF, NT_UNKNOWN, NT_STALE, NT_CONFLICT, NT_CAPACITY,
    NT_ABSENT, NT_SELECTED, NT_HIDDEN,
    NT_SEED, NT_UPDATE, NT_SWITCH, NT_UNCHANGED, NT_END,
    NT_ARM, NT_WAIT, NT_EXPIRED, NT_VISIBLE, NT_ORDINARY_HIDDEN
};

static inline bool nt_same_app(struct nt_app a, struct nt_app b)
{
    return a.pid == b.pid && a.incarnation == b.incarnation;
}

static inline bool nt_same_group(struct nt_group_id a, struct nt_group_id b)
{
    return nt_same_app(a.app, b.app) && a.serial == b.serial;
}

static inline bool nt_valid_member(struct nt_member m)
{
    return m.app.pid > 0 && m.app.incarnation && m.wid &&
           (m.event_token >> 32) && (uint32_t)m.event_token == m.wid;
}

static inline bool nt_same_member(struct nt_member a, struct nt_member b)
{
    return nt_same_app(a.app, b.app) && a.wid == b.wid && a.event_token == b.event_token;
}

static inline enum nt_result nt_check_scope(struct nt_scope live, struct nt_scope observed)
{
    if (!live.enabled) return NT_OFF;
    if (!observed.enabled || live.sid != observed.sid || live.configuration != observed.configuration ||
        live.topology != observed.topology || live.mission != observed.mission ||
        live.intent != observed.intent) return NT_STALE;
    if (!live.sid || !live.configuration || !live.intent || live.transition || observed.transition ||
        !live.visible_user_space || !observed.visible_user_space) return NT_UNKNOWN;
    return NT_UNCHANGED;
}

static inline enum nt_result nt_validate_group(const struct nt_group *g)
{
    if (g->count > NT_MAX_MEMBERS) return NT_CAPACITY;
    if (!g->count || !g->revision || !g->id.serial || !g->sid || !nt_valid_member(g->selected))
        return NT_UNKNOWN;
    bool selected = false;
    for (unsigned i = 0; i < g->count; ++i) {
        struct nt_member m = g->members[i];
        if (!nt_valid_member(m) || !nt_same_app(m.app, g->id.app)) return NT_CONFLICT;
        for (unsigned j = 0; j < i; ++j)
            if (g->members[j].wid == m.wid) return NT_CONFLICT;
        if (nt_same_member(g->selected, m)) selected = true;
    }
    return selected ? NT_UNCHANGED : NT_CONFLICT;
}

static inline enum nt_result nt_validate_snapshot(struct nt_snapshot s)
{
    if (s.count > NT_MAX_GROUPS) return NT_CAPACITY;
    if (s.count && !s.groups) return NT_UNKNOWN;
    for (unsigned i = 0; i < s.count; ++i) {
        const struct nt_group *g = &s.groups[i];
        enum nt_result valid = nt_validate_group(g);
        if (valid != NT_UNCHANGED) return valid;
        for (unsigned j = 0; j < i; ++j) {
            const struct nt_group *prior = &s.groups[j];
            if (nt_same_group(g->id, prior->id)) return NT_CONFLICT;
            if (g->id.app.pid == prior->id.app.pid && !nt_same_app(g->id.app, prior->id.app))
                return NT_STALE;
            for (unsigned a = 0; a < g->count; ++a)
                for (unsigned b = 0; b < prior->count; ++b)
                    if (g->members[a].wid == prior->members[b].wid) return NT_CONFLICT;
        }
    }
    return NT_UNCHANGED;
}

// A missing group in an incomplete inventory cannot prove absence.
static inline enum nt_result nt_lookup_validated(struct nt_snapshot s, struct nt_scope live,
                                                 struct nt_member target, const struct nt_group **owner)
{
    *owner = 0;
    const struct nt_group *found = 0;
    for (unsigned i = 0; i < s.count; ++i) {
        const struct nt_group *g = &s.groups[i];
        if (g->id.app.pid == target.app.pid && !nt_same_app(g->id.app, target.app)) return NT_STALE;
        for (unsigned j = 0; j < g->count; ++j) {
            if (g->members[j].wid != target.wid) continue;
            if (!nt_same_member(g->members[j], target)) return NT_STALE;
            if (found) return NT_CONFLICT;
            found = g;
        }
    }
    if (!found) return s.complete ? NT_ABSENT : NT_UNKNOWN;
    if (!live.sid || found->sid != live.sid) return NT_STALE;
    *owner = found;
    return nt_same_member(found->selected, target) ? NT_SELECTED : NT_HIDDEN;
}

static inline enum nt_result nt_lookup(struct nt_snapshot s, struct nt_scope live,
                                       struct nt_member target, const struct nt_group **owner)
{
    *owner = 0;
    if (!live.enabled) return NT_OFF;
    if (!nt_valid_member(target)) return NT_UNKNOWN;
    enum nt_result valid = nt_validate_snapshot(s);
    if (valid != NT_UNCHANGED) return valid;
    return nt_lookup_validated(s, live, target, owner);
}

enum nt_evidence { NT_INCOMPLETE, NT_COMPLETE_SELECTED_IN, NT_CONFIRMED_END };

// Complete observations must identify every live member, including the selected
// ordered-in representative. An empty proposal needs independent final-close proof.
static inline enum nt_result nt_change(struct nt_snapshot s, struct nt_scope live,
                                        struct nt_scope observed, uint64_t expected_revision,
                                        const struct nt_group *proposal, enum nt_evidence evidence)
{
    enum nt_result check = nt_check_scope(live, observed);
    if (check != NT_UNCHANGED) return check;
    if (!s.complete || !proposal || !proposal->id.serial || (s.count && !s.groups)) return NT_UNKNOWN;
    if (proposal->sid != live.sid) return NT_STALE;
    check = nt_validate_snapshot(s);
    if (check != NT_UNCHANGED) return check;
    const struct nt_group *old = 0;
    for (unsigned i = 0; i < s.count; ++i) {
        if (!nt_same_group(s.groups[i].id, proposal->id)) continue;
        if (old) return NT_CONFLICT;
        old = &s.groups[i];
    }
    if ((old && (old->sid != live.sid || old->revision != expected_revision)) ||
        (!old && expected_revision) || expected_revision == UINT64_MAX ||
        proposal->revision != expected_revision + 1) return NT_STALE;
    if (evidence == NT_CONFIRMED_END)
        return old && !proposal->count ? NT_END : NT_CONFLICT;
    if (evidence != NT_COMPLETE_SELECTED_IN) return NT_UNKNOWN;
    check = nt_validate_group(proposal);
    if (check != NT_UNCHANGED) return check;
    if (!old && proposal->count < 2) return NT_UNKNOWN;
    if (!old && s.count == NT_MAX_GROUPS) return NT_CAPACITY;
    unsigned retained = 0;
    for (unsigned i = 0; i < proposal->count; ++i) {
        const struct nt_group *owner;
        check = nt_lookup_validated(s, live, proposal->members[i], &owner);
        if (check == NT_ABSENT) continue;
        if (check != NT_SELECTED && check != NT_HIDDEN) return check;
        if (owner != old) return NT_CONFLICT;
        ++retained;
    }
    if (!old) return NT_SEED;
    if (!retained) return NT_CONFLICT;
    if (!nt_same_member(old->selected, proposal->selected)) return NT_SWITCH;
    if (retained != old->count || retained != proposal->count) return NT_UPDATE;
    return NT_UNCHANGED;
}

struct nt_pending {
    struct nt_scope scope;
    struct nt_member target;
    uint64_t nonce, due_ns;
    struct nt_group_id previous;
    uint64_t revision;
};

static inline enum nt_result nt_defer(struct nt_pending *slot, struct nt_scope live,
                                       struct nt_snapshot current, struct nt_member target,
                                       uint64_t nonce, uint64_t now_ns)
{
    enum nt_result check = nt_check_scope(live, live);
    if (check != NT_UNCHANGED) return check;
    if (!nt_valid_member(target) || !nonce) return NT_UNKNOWN;
    if (slot->nonce) {
        if (slot->target.wid != target.wid) return NT_CAPACITY;
        if (!nt_same_member(slot->target, target)) return NT_STALE;
        check = nt_check_scope(live, slot->scope);
        if (check != NT_UNCHANGED) return check;
        return now_ns > slot->due_ns + NT_GRACE_NS ? NT_EXPIRED : NT_WAIT;
    }
    if (now_ns > UINT64_MAX - NT_DELAY_NS - NT_GRACE_NS) return NT_CAPACITY;
    const struct nt_group *owner;
    check = nt_lookup(current, live, target, &owner);
    if (check != NT_ABSENT && check != NT_SELECTED && check != NT_HIDDEN) return check;
    *slot = (struct nt_pending){ .scope = live, .target = target, .nonce = nonce,
                                 .due_ns = now_ns + NT_DELAY_NS };
    if (owner) {
        slot->previous = owner->id;
        slot->revision = owner->revision;
    }
    return NT_ARM;
}

enum nt_order { NT_ORDER_UNKNOWN, NT_ORDER_IN, NT_ORDER_OUT };
enum nt_relation { NT_RELATION_UNKNOWN, NT_GROUPED, NT_STANDALONE };

struct nt_sample {
    struct nt_scope scope;
    struct nt_member target;
    uint64_t sampled_ns;
    enum nt_order order;
    enum nt_relation relation;
};

// One terminal check per nonce. A stale callback cannot consume another timer.
// The owner supplies its current membership table and a fresh scoped observation.
static inline enum nt_result nt_resolve(struct nt_pending *slot, uint64_t nonce, uint64_t now_ns,
                                         struct nt_scope live, struct nt_snapshot current,
                                         struct nt_sample sample)
{
    if (!live.enabled) return NT_OFF;
    if (!nonce || slot->nonce != nonce) return NT_STALE;
    if (now_ns < slot->due_ns) return NT_WAIT;
    struct nt_pending pending = *slot;
    *slot = (struct nt_pending){0};
    if (now_ns > pending.due_ns + NT_GRACE_NS) return NT_EXPIRED;
    enum nt_result check = nt_check_scope(live, pending.scope);
    if (check != NT_UNCHANGED) return check;
    check = nt_check_scope(live, sample.scope);
    if (check != NT_UNCHANGED) return check;
    if (!nt_same_member(sample.target, pending.target) ||
        sample.sampled_ns < pending.due_ns || sample.sampled_ns > now_ns) return NT_STALE;
    const struct nt_group *owner;
    check = nt_lookup(current, live, pending.target, &owner);
    if (pending.revision && (!owner || !nt_same_group(owner->id, pending.previous) ||
                             owner->revision != pending.revision)) return NT_STALE;
    if (check == NT_SELECTED || check == NT_HIDDEN)
        return sample.relation == NT_STANDALONE ? NT_CONFLICT : check;
    if (check != NT_ABSENT) return check;
    if (sample.order == NT_ORDER_IN) return NT_VISIBLE;
    if (sample.order == NT_ORDER_OUT && sample.relation == NT_STANDALONE)
        return NT_ORDINARY_HIDDEN;
    return NT_UNKNOWN;
}

#endif
