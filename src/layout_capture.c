// Test-only owner adapter for G2. No OS calls, placement, writes or retries.
// Supply disjoint caller storage off the stack. Only LG_OK publishes a copy.
#include "misc/layout_observation.h"

struct lg_capture {
    struct lg_frame bounds;
    int before[2], after[2];
    unsigned count, members;
    uint64_t revision;
    struct nt_scope scope;
    struct lg_node nodes[LG_NODES];
    struct nt_member identities[LG_MEMBERS];
};

static enum lg_status lg_capture_node(struct lg_capture *out, struct window_manager *wm,
                                      struct view *v, struct window_node *node,
                                      struct window_node *parent, unsigned depth)
{
    if (!node || node->parent != parent) return LG_INVALID;
    if (depth >= 64 || out->count >= LG_NODES) return LG_BUDGET;
    if (node->zoom) return LG_UNKNOWN;
    struct lg_node row = {0};
    if (window_node_is_leaf(node)) {
        if (!managed_stack_valid(wm,v,node)) return LG_INVALID;
        row.axis = LG_LEAF;
        row.first = (int)out->members;
        row.second = node->window_count;
        for (int i=0; i<node->window_count; ++i) {
            if (out->members >= LG_MEMBERS) return LG_BUDGET;
            struct window *w = window_manager_find_window(wm,node->window_list[i]);
            struct window_send_identity id = window_send_identify(w);
            if (!window_send_registered(wm,id) || !w->is_root || !w->is_eligible || w->scratchpad ||
                w->live_resize_has_request || w->layout_effect.state == LAYOUT_EFFECT_PENDING ||
                w->float_origin != FLOAT_NONE || window_check_flag(w,WINDOW_FLOAT|WINDOW_STICKY|WINDOW_FULLSCREEN|WINDOW_MINIMIZE))
                return LG_UNKNOWN;
            struct nt_member m = {{id.pid,id.generation},id.wid,id.token};
            if (!nt_valid_member(m)) return LG_INVALID;
            for (unsigned j=0; j<out->members; ++j)
                if (out->identities[j].wid==m.wid) return LG_INVALID;
            out->identities[out->members++] = m;
        }
    } else {
        if (v->layout != VIEW_BSP || !node->left || !node->right || node->left==node->right ||
            node->window_count || !isfinite(node->ratio)) return LG_INVALID;
        // Use an already resolved split. No dependency on global defaults or
        // a stale cached area to resolve an automatic orientation.
        if ((node->split!=SPLIT_X && node->split!=SPLIT_Y) ||
            node->ratio<0.1f || node->ratio>0.9f) return LG_UNKNOWN;
        row.axis = node->split==SPLIT_Y ? LG_WIDTH : LG_HEIGHT;
        row.gap = window_node_get_gap(v);
        row.ratio = node->ratio;
        if (row.gap < 0) return LG_INVALID;
        enum lg_status status = lg_capture_node(out,wm,v,node->left,node,depth+1);
        if (status!=LG_OK) return status;
        row.first = (int)out->count-1;
        status = lg_capture_node(out,wm,v,node->right,node,depth+1);
        if (status!=LG_OK) return status;
        row.second = (int)out->count-1;
    }
    if (out->count >= LG_NODES) return LG_BUDGET;
    out->nodes[out->count++] = row;
    return LG_OK;
}

static enum lg_status lg_capture_view(struct lg_capture *out, struct window_manager *wm,
                                      struct space_manager *sm, struct nt_scope scope,
                                      uint64_t revision, struct lg_frame bounds)
{
    out->revision = 0;
    out->members = out->count = 0;
    if (!revision || !scope.sid || !scope.configuration || !scope.intent ||
        !scope.visible_user_space || scope.transition) return LG_UNKNOWN;
    struct view *v = table_find(&sm->view,&scope.sid);
    if (!v || v->retirement_token || v->sid!=scope.sid || !v->root ||
        !view_check_flag(v,VIEW_IS_VALID) || (v->layout!=VIEW_BSP && v->layout!=VIEW_STACK))
        return LG_UNKNOWN;
    out->scope = scope;
    out->bounds = bounds;
    bool pad = view_check_flag(v,VIEW_ENABLE_PADDING);
    out->before[0] = pad ? v->left_padding : 0;
    out->before[1] = pad ? v->top_padding : 0;
    out->after[0] = pad ? v->right_padding : 0;
    out->after[1] = pad ? v->bottom_padding : 0;
    enum lg_status status = lg_capture_node(out,wm,v,v->root,NULL,0);
    if (status!=LG_OK) return status;
    // Detect orphan entries as well as missing rows. Ignore other views.
    if (wm->managed_window.capacity > 4096 || wm->managed_window.count > LG_MEMBERS)
        return LG_BUDGET;
    unsigned mapped=0;
    table_for (struct view *mapped_view,wm->managed_window,{
        if (mapped_view==v) ++mapped;
    })
    if (mapped != out->members) return LG_INVALID;
    out->revision = revision;
    return LG_OK;
}

static enum lg_status lg_plan_capture(const struct lg_capture *f, struct lg_evidence_view evidence,
                                      struct lg_member *limits, struct lg_scratch *scratch, struct lg_frame *frames)
{
    if (!f->revision || f->revision!=evidence.revision || f->members!=evidence.count ||
        f->members>LG_MEMBERS || f->count>LG_NODES || !evidence.slots) return LG_UNKNOWN;
    struct nt_scope a=f->scope,b=evidence.scope;
    if (a.sid!=b.sid || a.configuration!=b.configuration || a.topology!=b.topology ||
        a.mission!=b.mission || a.intent!=b.intent || a.enabled!=b.enabled ||
        b.transition || !b.visible_user_space) return LG_UNKNOWN;
    for (unsigned i=0; i<f->members; ++i)
        if (!nt_same_member(f->identities[i],evidence.slots[i].member)) return LG_UNKNOWN;
    struct lg_input tree = {.count=(int)f->count,.members=(int)f->members,.nodes=f->nodes,
        .bounds=f->bounds,.before={f->before[0],f->before[1]},.after={f->after[0],f->after[1]}};
    return lg_plan_observed(tree,evidence,limits,scratch,frames);
}
