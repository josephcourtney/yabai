#ifndef YABAI_LAYOUT_LEARNING_H
#define YABAI_LAYOUT_LEARNING_H

#include "layout_geometry.h"
#include "layout_effect.h"

// Test-only evidence reducer. A context changes on manual intent, policy,
// font, tab, state or membership changes. Never schedule writes from here.
struct lg_context {
    uint64_t token, sid, epoch, context;
    int max_rounding;
};
struct lg_sample {
    struct lg_context key;
    uint64_t revision, serial;
    enum layout_effect_state state;
    unsigned attempted;
    int status[5];
    bool interference;
    struct layout_effect_frame requested, settled;
};
struct lg_pair { int request, actual; };
struct lg_learning {
    struct lg_context key;
    uint64_t revision, serial;
    struct lg_pair pairs[8];
    int count, minimum, period, residue;
    enum lg_axis axis;
    bool conflict;
};
enum lg_evidence { LG_IGNORED, LG_RECORDED, LG_CONFLICT, LG_EXHAUSTED };

static inline bool lg_context_equal(struct lg_context a, struct lg_context b)
{
    return a.context && a.context == b.context && a.epoch == b.epoch &&
           a.token && a.token == b.token && a.sid && a.sid == b.sid &&
           a.max_rounding == b.max_rounding && a.max_rounding >= 1 && a.max_rounding <= LG_LIMIT;
}

static inline bool lg_settled_write(const struct lg_sample *s)
{
    if (s->interference || (s->attempted != 14 && s->attempted != 31) ||
        !layout_effect_valid(s->requested) || !layout_effect_valid(s->settled)) return false;
    for (unsigned i=0; i<5; ++i)
        if ((s->attempted & (1u<<i)) && s->status[i]) return false;
    return s->state == (layout_effect_equal(s->requested,s->settled)
                       ? LAYOUT_EFFECT_MATCH : LAYOUT_EFFECT_DIVERGED);
}

// One axis per reducer. Require the other extent and origin to be stable.
// All input pairs come from distinct, current, completed P0.5 effects.
static inline enum lg_evidence lg_learn(struct lg_learning *l, struct lg_context live,
                                        uint64_t revision, uint64_t serial,
                                        const struct lg_sample *s, enum lg_axis axis)
{
    if (axis != LG_WIDTH && axis != LG_HEIGHT) return LG_IGNORED;
    if (!lg_context_equal(l->key,live) || l->axis != axis)
        *l = (struct lg_learning){.key=live,.axis=axis};
    if (!s || !lg_context_equal(live,s->key) || !revision || revision != s->revision ||
        !layout_effect_current(s->key.token,live.token,s->serial,serial,s->key.epoch,
                               live.epoch,s->key.sid,live.sid) ||
        revision < l->revision || serial <= l->serial ||
        !lg_settled_write(s)) return LG_IGNORED;
    if (l->conflict) return LG_CONFLICT;
    struct layout_effect_frame a=s->requested, b=s->settled;
    double wanted = axis == LG_WIDTH ? a.w : a.h;
    double got = axis == LG_WIDTH ? b.w : b.h;
    if (a.x != b.x || a.y != b.y || (axis == LG_WIDTH ? a.h != b.h : a.w != b.w) ||
        wanted > LG_LIMIT || got > LG_LIMIT || wanted != floor(wanted) || got != floor(got))
        return LG_IGNORED;
    l->revision = revision;
    l->serial = serial;
    int request = (int)wanted, actual = (int)got;
    for (int i=0; i<l->count; ++i) {
        struct lg_pair p = l->pairs[i];
        if (request == p.request && actual == p.actual) return LG_IGNORED;
        if (request == p.request || (request < p.request && actual > p.actual) ||
            (request > p.request && actual < p.actual)) goto conflict;
    }
    if ((l->minimum && actual < l->minimum) ||
        (l->period && (actual%l->period != l->residue ||
                       actual-request > live.max_rounding || request-actual > live.max_rounding))) goto conflict;
    if (l->count == (int)(sizeof l->pairs / sizeof l->pairs[0])) {
        // No further hypotheses in this context once the bounded sample is full.
        l->minimum = l->period = l->residue = 0;
        return LG_EXHAUSTED;
    }
    l->pairs[l->count++] = (struct lg_pair){request,actual};
    int low = LG_LIMIT, high = 0, plateau = 0, rounded = 0;
    bool near = true;
    for (int i=0; i<l->count; ++i) {
        struct lg_pair p = l->pairs[i];
        if (p.actual < low) low = p.actual;
        if (p.actual > high) high = p.actual;
        if (p.actual != p.request) ++rounded;
        if (p.actual-p.request > live.max_rounding || p.request-p.actual > live.max_rounding)
            near = false;
    }
    for (int i=0; i<l->count; ++i)
        if (l->pairs[i].actual == low && low-l->pairs[i].request > live.max_rounding) ++plateau;
    if (plateau >= 4 && high > low) l->minimum = low;

    // Require four consecutive levels and multiple rounded requests. A sparse
    // sample cannot prove that the inferred period is the fundamental period.
    if (near && rounded >= 3 && (high-low)%3 == 0) {
        int step = (high-low)/3;
        if (step > 1 && step <= live.max_rounding+1) {
            unsigned levels = 0;
            for (int i=0; i<l->count; ++i) {
                int delta = l->pairs[i].actual-low;
                if (delta%step) return LG_RECORDED;
                levels |= 1u << (delta/step);
            }
            if (levels == 15) {
                l->period = step;
                l->residue = low%step;
            }
        }
    }
    return LG_RECORDED;
conflict:
    l->minimum = l->period = l->residue = 0;
    l->conflict = true;
    return LG_CONFLICT;
}

// Tighten only a known reported envelope. Never replace a conflicting
// lattice or promote unknown limits to a complete geometry observation.
static inline enum lg_status lg_tighten(const struct lg_learning *l, struct lg_context live,
                                        enum lg_axis axis, struct lg_range *range)
{
    if (!lg_context_equal(l->key,live) || l->axis != axis || l->conflict ||
        !range->known || (!l->minimum && !l->period)) return LG_UNKNOWN;
    struct lg_range r = *range;
    if (!lg_range_valid(r)) return LG_INVALID;
    if (l->minimum > r.min) r.min = l->minimum;
    if (!r.unlimited && r.max < r.min) return LG_INFEASIBLE;
    if (l->period) {
        if (r.step != 1 && (r.step != l->period || r.residue != l->residue))
            return LG_UNKNOWN;
        r.step = l->period;
        r.residue = l->residue;
    }
    // A nonempty interval may contain no member of the inferred lattice.
    // Compute the distance to its first member without overflowing int.
    if (!r.unlimited) {
        int delta = r.residue - r.min%r.step;
        if (delta < 0) delta += r.step;
        if (delta > r.max-r.min) return LG_INFEASIBLE;
    }
    *range = r;
    return LG_OK;
}
#endif
