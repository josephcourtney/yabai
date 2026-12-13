#ifndef YABAI_LAYOUT_OBSERVATION_H
#define YABAI_LAYOUT_OBSERVATION_H

#include "layout_learning.h"
#include "native_tabs.h"

// Offline boundary between independent constraint evidence, a placement
// snapshot and the existing partition kernel. No AX or SLS references.
enum lg_limit_state {
    LG_MISSING, LG_FINITE, LG_UNPUBLISHED, LG_UNLIMITED_CANDIDATE,
    LG_VERIFIED_UNLIMITED, LG_READ_FAILED
};
struct lg_limit { enum lg_limit_state state; double value; };
struct lg_axis_report {
    struct lg_limit lower, upper;
    // An independent fixed-size witness requires both nonresizability
    // and an observed frame. Neither follows from unpublished limits.
    bool fixed;
    double fixed_extent;
};
struct lg_binding {
    struct nt_member member;
    uint64_t group, group_revision; // both zero for a standalone window
    struct lg_context context;
};
struct lg_report {
    struct lg_binding binding;
    uint64_t revision, sampled_ns;
    bool verified_source;
    struct lg_axis_report axis[2];
};
struct lg_evidence_view {
    const struct lg_binding *slots;
    const struct lg_report *reports; // one per co-placed member, order independent
    unsigned count;
    uint64_t revision, now_ns, max_age_ns;
    struct nt_snapshot groups;
    struct nt_scope scope;
};

static inline enum lg_status lg_normalize_axis(struct lg_axis_report axis, struct lg_range *result)
{
    struct lg_limit lo=axis.lower, hi=axis.upper;
    if (lo.state==LG_VERIFIED_UNLIMITED || lo.state==LG_UNLIMITED_CANDIDATE ||
        (unsigned)lo.state>LG_READ_FAILED || (unsigned)hi.state>LG_READ_FAILED) return LG_INVALID;
    if ((lo.state==LG_FINITE && (!isfinite(lo.value) || lo.value<=0)) ||
        (hi.state==LG_FINITE && (!isfinite(hi.value) || hi.value<=0)) ||
        (lo.state==LG_FINITE && hi.state==LG_FINITE && hi.value<lo.value)) return LG_INVALID;
    if (axis.fixed) {
        double n=axis.fixed_extent;
        if (!isfinite(n) || n<=0 || (lo.state==LG_FINITE && n<lo.value) ||
            (hi.state==LG_FINITE && n>hi.value)) return LG_INVALID;
        if (n!=floor(n)) return LG_UNKNOWN;
        if (n>LG_LIMIT) return LG_INFEASIBLE;
        *result=(struct lg_range){(int)n,(int)n,1,0,true,false};
        return LG_OK;
    }
    if (lo.state!=LG_FINITE || (hi.state!=LG_FINITE && hi.state!=LG_VERIFIED_UNLIMITED))
        return LG_UNKNOWN;
    if (lo.value>LG_LIMIT) return LG_INFEASIBLE;
    bool unlimited=hi.state==LG_VERIFIED_UNLIMITED;
    // Intersect finite bounds with integer points, never round outwards.
    int lower=(int)ceil(lo.value);
    int upper=unlimited ? 0 : (int)floor(fmin(hi.value,LG_LIMIT));
    if (!unlimited && upper<lower) return LG_INFEASIBLE;
    *result=(struct lg_range){lower,upper,1,0,true,unlimited};
    return LG_OK;
}

// The caller supplies separate scratch for the joined limits. Nothing
// reaches the output frames until all members and the entire tree pass.
static inline enum lg_status lg_plan_observed(struct lg_input tree, struct lg_evidence_view evidence,
                                              struct lg_member *limits, struct lg_scratch *work,
                                              struct lg_frame *frames)
{
    if (!limits || !evidence.slots || !evidence.reports || tree.members<1 ||
        evidence.count!=(unsigned)tree.members || !evidence.revision ||
        !evidence.now_ns || !evidence.max_age_ns) return LG_INVALID;
    if (tree.members>LG_MEMBERS) return LG_BUDGET;
    if (!evidence.scope.sid || evidence.scope.transition || !evidence.scope.visible_user_space)
        return LG_UNKNOWN;
    if (evidence.scope.enabled) {
        if (!evidence.groups.complete || nt_check_scope(evidence.scope,evidence.scope)!=NT_UNCHANGED)
            return LG_UNKNOWN;
        enum nt_result valid=nt_validate_snapshot(evidence.groups);
        if (valid!=NT_UNCHANGED) return valid==NT_CAPACITY ? LG_BUDGET : LG_INVALID;
    } else if (evidence.groups.count) return LG_UNKNOWN;
    unsigned indices[LG_MEMBERS];
    for (unsigned i=0; i<evidence.count; ++i) {
        const struct lg_binding *slot=&evidence.slots[i];
        if (!nt_valid_member(slot->member) || slot->context.token!=slot->member.event_token ||
            slot->context.sid!=evidence.scope.sid || slot->context.epoch!=evidence.scope.topology)
            return LG_INVALID;
        for (unsigned j=0; j<i; ++j) {
            struct nt_member prior=evidence.slots[j].member;
            if (prior.wid==slot->member.wid) return LG_INVALID;
            if (prior.app.pid==slot->member.app.pid && !nt_same_app(prior.app,slot->member.app))
                return LG_UNKNOWN;
        }
        const struct nt_group *owner=NULL;
        if (evidence.scope.enabled) {
            enum nt_result relation=nt_lookup_validated(evidence.groups,evidence.scope,slot->member,&owner);
            if (relation!=NT_SELECTED && relation!=NT_ABSENT) return LG_UNKNOWN;
        }
        if (slot->group!=(owner ? owner->id.serial : 0) ||
            slot->group_revision!=(owner ? owner->revision : 0)) return LG_UNKNOWN;
        const struct lg_report *row=NULL;
        for (unsigned j=0; j<evidence.count; ++j) {
            const struct lg_report *next=&evidence.reports[j];
            if (next->binding.member.wid!=slot->member.wid) continue;
            if (row) return LG_INVALID;
            row=next;
        }
        if (!row || !row->verified_source || !row->sampled_ns || row->sampled_ns>evidence.now_ns ||
            evidence.now_ns-row->sampled_ns>=evidence.max_age_ns || row->revision!=evidence.revision ||
            !nt_same_member(slot->member,row->binding.member) ||
            slot->group!=row->binding.group || slot->group_revision!=row->binding.group_revision ||
            !lg_context_equal(slot->context,row->binding.context)) return LG_UNKNOWN;
        indices[i]=(unsigned)(row-evidence.reports);
    }
    enum lg_status outcome=LG_OK;
    for (unsigned i=0; i<evidence.count; ++i) {
        const struct lg_report *row=&evidence.reports[indices[i]];
        for (int d=0; d<2; ++d) {
            enum lg_status status=lg_normalize_axis(row->axis[d],&limits[i].axis[d]);
            if (status==LG_INVALID) return status;
            if (status==LG_UNKNOWN || outcome==LG_OK) outcome=status;
        }
    }
    if (outcome!=LG_OK) return outcome;
    tree.limits=limits;
    return lg_plan(&tree,work,frames);
}
// A relative drag starts at a confirmed partition, never a cached target.
// Return a candidate nominal ratio only. Caller invalidates changed-axis
// hypotheses for a new user test and replans against the new context.
static inline enum lg_status lg_relative_split(const struct lg_node *split,
    struct lg_frame parent, struct lg_frame first, struct lg_frame second,
    uint64_t current_revision, uint64_t displayed_revision, int delta, float *ratio)
{
    if (!split || !ratio || (split->axis!=LG_WIDTH && split->axis!=LG_HEIGHT) ||
        !(split->ratio>0 && split->ratio<1) || split->gap<0) return LG_INVALID;
    if (!current_revision || current_revision!=displayed_revision) return LG_UNKNOWN;
    int d=split->axis, shared=1-d;
    for (int i=0;i<2;++i) {
        if (parent.size[i]<1 || parent.size[i]>LG_LIMIT || parent.origin[i]>INT32_MAX-parent.size[i] ||
            first.size[i]<1 || first.size[i]>parent.size[i] ||
            second.size[i]<1 || second.size[i]>parent.size[i] ||
            first.origin[i]!=parent.origin[i]) return LG_INVALID;
    }
    if (split->gap>=parent.size[d] || first.size[shared]!=parent.size[shared] ||
        second.size[shared]!=parent.size[shared] || second.origin[shared]!=parent.origin[shared] ||
        first.size[d]+second.size[d]!=parent.size[d]-split->gap ||
        second.origin[d]!=parent.origin[d]+first.size[d]+split->gap) return LG_INVALID;
    float available=parent.size[d]-split->gap;
    // The planner prefers the larger extent on a tie. Only retain
    // fractional intent when ordinary rounding explains the partition.
    float base=first.size[d]==roundf(available*split->ratio) ?
        split->ratio : first.size[d]/available;
    *ratio=delta ? fmaxf(0.1f,fminf(0.9f,base+delta/available)) : split->ratio;
    return LG_OK;
}
#endif
