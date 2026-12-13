#ifndef YABAI_LAYOUT_GEOMETRY_H
#define YABAI_LAYOUT_GEOMETRY_H

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

// Integer point geometry. Inputs are immutable and in postorder, root last.
// The caller owns disjoint scratch storage and an output array of count frames.
enum { LG_NODES = 511, LG_MEMBERS = 1024, LG_LIMIT = 8192 };
enum lg_status { LG_OK, LG_UNKNOWN, LG_INVALID, LG_INFEASIBLE, LG_BUDGET };
enum lg_axis { LG_WIDTH, LG_HEIGHT, LG_LEAF };
struct lg_range {
    int min, max, step, residue;
    bool known, unlimited;
};
static inline bool lg_range_valid(struct lg_range r)
{
    return r.min >= 1 && (r.unlimited || r.max >= r.min) &&
           r.step >= 1 && r.residue >= 0 && r.residue < r.step;
}
struct lg_member { struct lg_range axis[2]; };
struct lg_node {
    enum lg_axis axis;
    int first, second, gap; // child indices or start and count of co-placed members
    float ratio;
};
struct lg_frame { int origin[2], size[2]; };
struct lg_input {
    int count, members;
    const struct lg_node *nodes;
    const struct lg_member *limits;
    struct lg_frame bounds;
    int before[2], after[2];
};
struct lg_set {
    uint64_t bits[LG_LIMIT/64 + 1];
    int low, high, count;
};
struct lg_scratch {
    struct lg_set sets[LG_NODES][2];
    struct lg_frame frames[LG_NODES];
};

static inline bool lg_has(const struct lg_set *set, int n)
{
    return n > 0 && n <= LG_LIMIT && (set->bits[n/64] & (UINT64_C(1) << (n%64)));
}

static inline void lg_add(struct lg_set *set, int n)
{
    if (lg_has(set,n)) return;
    if (!set->count || n < set->low) set->low = n;
    if (n > set->high) set->high = n;
    set->bits[n/64] |= UINT64_C(1) << (n%64);
    ++set->count;
}

// A subtree can realize exactly the intersection on its shared axis and the
// sum plus gap on its split axis. Min/max alone would conceal holes in steps.
static inline enum lg_status lg_join(struct lg_set *out, const struct lg_set *a,
                                     const struct lg_set *b, int cap, int gap,
                                     bool split, int *budget)
{
    if (!split) {
        for (int n=a->low; n<=a->high; ++n)
            if (lg_has(a,n) && lg_has(b,n)) lg_add(out,n);
    } else if (a->count == a->high-a->low+1 && b->count == b->high-b->low+1) {
        int end = a->high+b->high+gap;
        for (int n=a->low+b->low+gap; n<=cap && n<=end; ++n) lg_add(out,n);
    } else {
        // Shift the other child's bitset by each permitted extent. Limit
        // work even for adversarial trees of large co-prime step sizes.
        if (a->count > b->count) {
            const struct lg_set *swap = a;
            a = b;
            b = swap;
        }
        for (int n=a->low; n<=a->high && n+gap+b->low<=cap; ++n) {
            if (!lg_has(a,n)) continue;
            int shift = n+gap, offset = shift/64, bits = shift%64;
            for (int k=b->low/64; k<=b->high/64 && k+offset<=cap/64; ++k) {
                if (!*budget) return LG_BUDGET;
                --*budget;
                uint64_t word = b->bits[k];
                out->bits[k+offset] |= word << bits;
                if (bits && k+offset < cap/64)
                    out->bits[k+offset+1] |= word >> (64-bits);
            }
        }
        out->bits[cap/64] &= UINT64_MAX >> (63-cap%64);
        for (int n=1; n<=cap; ++n) {
            if (!lg_has(out,n)) continue;
            if (!out->count++) out->low = n;
            out->high = n;
        }
    }
    return out->count ? LG_OK : LG_INFEASIBLE;
}

static inline enum lg_status lg_plan(const struct lg_input *in, struct lg_scratch *work,
                                      struct lg_frame *out)
{
    if (!in || !work || !out || !in->nodes || !in->limits ||
        in->count < 1 || in->members < 1) return LG_INVALID;
    if (in->count > LG_NODES || in->members > LG_MEMBERS) return LG_BUDGET;
    struct lg_frame root = in->bounds;
    bool parents[LG_NODES] = {0}, used[LG_MEMBERS] = {0}, unknown = false;
    int budget = 8000000;
    for (int d=0; d<2; ++d) {
        if (root.size[d] <= 0 || in->before[d] < 0 || in->after[d] < 0 ||
            root.origin[d] > INT32_MAX-root.size[d]) return LG_INVALID;
        if (root.size[d] > LG_LIMIT) return LG_BUDGET;
        if (root.size[d]-in->before[d] <= in->after[d]) return LG_INFEASIBLE;
        root.origin[d] += in->before[d];
        root.size[d] -= in->before[d]+in->after[d];
    }
    for (int i=0; i<in->count; ++i) {
        const struct lg_node *node = &in->nodes[i];
        int a = node->first, b = node->second;
        if (node->axis == LG_LEAF) {
            if (a < 0 || b < 1 || a > in->members-b) return LG_INVALID;
            for (int j=a; j<a+b; ++j) {
                if (used[j]) return LG_INVALID;
                used[j] = true;
                for (int d=0; d<2; ++d) {
                    struct lg_range r = in->limits[j].axis[d];
                    if (!r.known) { unknown = true; continue; }
                    if (!lg_range_valid(r)) return LG_INVALID;
                }
            }
        } else {
            if ((node->axis != LG_WIDTH && node->axis != LG_HEIGHT) ||
                !(node->ratio > 0 && node->ratio < 1) || node->gap < 0 ||
                a < 0 || b < 0 || a >= i || b >= i || a == b ||
                parents[a] || parents[b]) return LG_INVALID;
            parents[a] = parents[b] = true;
        }
    }
    for (int i=0; i<in->count-1; ++i) if (!parents[i]) return LG_INVALID;
    for (int i=0; i<in->members; ++i) if (!used[i]) return LG_INVALID;
    if (unknown) return LG_UNKNOWN;
    for (int i=0; i<in->count; ++i) {
        const struct lg_node *node = &in->nodes[i];
        for (int d=0; d<2; ++d) {
            struct lg_set *set = &work->sets[i][d];
            memset(set,0,sizeof *set);
            int cap = root.size[d];
            if (node->axis == LG_LEAF) {
                for (int n=1; n<=cap; ++n) {
                    bool fits = true;
                    for (int j=node->first; j<node->first+node->second; ++j) {
                        struct lg_range r = in->limits[j].axis[d];
                        if (n < r.min || (!r.unlimited && n > r.max) || n%r.step != r.residue) {
                            fits = false;
                            break;
                        }
                    }
                    if (fits) lg_add(set,n);
                }
                if (!set->count) return LG_INFEASIBLE;
            } else {
                bool split = (int)node->axis == d;
                if (split && node->gap >= cap) return LG_INFEASIBLE;
                enum lg_status status = lg_join(set,&work->sets[node->first][d],
                    &work->sets[node->second][d],cap,node->gap,split,&budget);
                if (status != LG_OK) return status;
            }
        }
    }
    int last = in->count-1;
    for (int d=0; d<2; ++d)
        if (!lg_has(&work->sets[last][d],root.size[d])) return LG_INFEASIBLE;
    work->frames[last] = root;
    for (int i=last; i>=0; --i) {
        const struct lg_node *node = &in->nodes[i];
        if (node->axis == LG_LEAF) continue;
        int d = node->axis, a = node->first, b = node->second;
        struct lg_frame parent = work->frames[i];
        int available = parent.size[d]-node->gap;
        float target = available*node->ratio;
        float best = available+1;
        int first = 0;
        for (int n=1; n<available; ++n) {
            if (!lg_has(&work->sets[a][d],n) || !lg_has(&work->sets[b][d],available-n)) continue;
            float distance = fabsf(n-target);
            if (distance <= best) { best = distance; first = n; }
        }
        if (!first) return LG_INFEASIBLE;
        work->frames[a] = work->frames[b] = parent;
        work->frames[a].size[d] = first;
        work->frames[b].size[d] = available-first;
        work->frames[b].origin[d] += first+node->gap;
    }
    memcpy(out,work->frames,sizeof *out * in->count);
    return LG_OK;
}
#endif
