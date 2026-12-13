// Owner-only transition for a verified selection, arrival or single close in a managed group.
// Offline until exact native bindings, effect settlement and toggle gates pass.
#include "misc/native_tab_observation.h"

// The owner has matched a token-bearing destruction event, invalidated
// id_ptr and reserved the original registration until this decision.
struct nt_close_witness {
    struct nt_member member;
    uint64_t observed_ns;
};

static enum nt_result nt_managed_context(struct window_manager *wm, struct space_manager *sm,
                                         const struct nt_scope *live, const struct nt_group *old,
                                         const struct nt_close_witness *closing,
                                         struct application **app_out, struct view **view_out)
{
    struct application *app = window_manager_find_application(wm,old->id.app.pid);
    if (!app || app->pid != old->id.app.pid || app->is_hidden ||
        app->reconcile_generation != old->id.app.incarnation) return NT_STALE;
    struct view *view = table_find(&sm->view,&live->sid);
    if (!view || view->sid != live->sid || view->retirement_token || !view->root ||
        (view->layout != VIEW_BSP && view->layout != VIEW_STACK)) return NT_UNKNOWN;

    if (closing) {
        struct nt_member m = closing->member;
        struct window *dead = window_manager_find_window(wm,m.wid);
        if (!dead || dead->id != m.wid || dead->application != app || dead->event_token != m.event_token ||
            __atomic_load_n(&dead->id_ptr,__ATOMIC_ACQUIRE) != NULL) return NT_STALE;
        if (window_manager_find_managed_window(wm,dead) != (nt_same_member(m,old->selected) ? view : NULL) ||
            dead->scratchpad || dead->layout_effect.state == LAYOUT_EFFECT_PENDING ||
            dead->live_resize_has_request || dead->float_origin != FLOAT_NONE ||
            window_check_flag(dead,WINDOW_FLOAT|WINDOW_STICKY|WINDOW_FULLSCREEN|WINDOW_MINIMIZE))
            return NT_CONFLICT;
    }
    if (app_out) *app_out = app;
    *view_out = view;
    return NT_UNCHANGED;
}

static enum nt_result nt_managed_slot(struct window_manager *wm, struct space_manager *sm,
                                      struct view *view, uint32_t before, const struct nt_group *next,
                                      const struct nt_close_witness *closing, struct window_node **result)
{
    struct window_node *slot = NULL;
    // A stale leaf in another view can exist even without a map entry.
    // Validate bounded trees before trusting absence from the managed map.
    if (sm->view.capacity > 4096) return NT_CAPACITY;
    unsigned visited = 0;
    struct window_node *pending[128];
    for (int i=0; i<sm->view.capacity; ++i) {
        for (struct bucket *b=sm->view.buckets[i]; b; b=b->next) {
            struct view *v = b->value;
            if (!v || !v->root || v->root->parent || v->sid != *(uint64_t *)b->key) return NT_CONFLICT;
            if (closing && v->insertion_point == closing->member.wid &&
                (v != view || v->insertion_point != before)) return NT_CONFLICT;
            for (unsigned j=0; j<next->count; ++j)
                if (v->insertion_point == next->members[j].wid &&
                    (v != view || v->insertion_point != before)) return NT_CONFLICT;
            unsigned depth = 0;
            pending[depth++] = v->root;
            while (depth) {
                if (++visited > 2048) return NT_CAPACITY;
                struct window_node *node = pending[--depth];
                if (!window_node_is_leaf(node)) {
                    if (!node->left || !node->right || node->left == node->right ||
                        node->left->parent != node || node->right->parent != node ||
                        node->window_count) return NT_CONFLICT;
                    if (depth+2 > array_count(pending)) return NT_CAPACITY;
                    pending[depth++] = node->right;
                    pending[depth++] = node->left;
                    continue;
                }
                if (node == v->root && !node->window_count) continue;
                if (!managed_stack_valid(wm,v,node)) return NT_CONFLICT;
                if (!window_node_contains_window(node,before)) continue;
                if (v != view || slot || node->feedback_window.id || node->feedback_window.context)
                    return NT_CONFLICT;
                slot = node;
            }
        }
    }
    if (!slot) return NT_CONFLICT;
    *result = slot;
    return NT_UNCHANGED;
}

static enum nt_result nt_switch_managed(struct window_manager *wm, struct space_manager *sm,
                                        struct nt_scope *live, struct nt_group *groups, unsigned count, bool complete,
                                        const struct nt_observation *out, uint64_t now_ns,
                                        const struct nt_close_witness *closing)
{
    if (!live->enabled) return NT_OFF;
    if (!complete || !out || out->status != NT_SELECTED || !groups || !count) return NT_UNKNOWN;
    if (count > NT_MAX_GROUPS || live->intent == UINT64_MAX) return NT_CAPACITY;
    const struct nt_group *next = &out->candidate;
    if (next->count > NT_MAX_MEMBERS || next->count != out->tabs || out->ax_error) return NT_UNKNOWN;
    struct nt_group *old = NULL;
    for (unsigned i=0; i<count; ++i)
        if (nt_same_group(groups[i].id,next->id)) old = &groups[i];
    if (!old || old->count > NT_MAX_MEMBERS) return NT_STALE;
    if (closing && (!closing->observed_ns || closing->observed_ns > out->started_ns ||
                    !reconcile_before(now_ns,closing->observed_ns,RECONCILE_RESULT_AGE_NS) ||
                    old->count != next->count + 1 || !next->count)) return NT_STALE;
    // A complete new selection can prove arrivals. A missing predecessor
    // still needs a separate close, detach or merge witness.
    for (unsigned i=0; i<old->count; ++i) {
        bool retained = false;
        for (unsigned j=0; j<next->count; ++j)
            if (nt_same_member(old->members[i],next->members[j])) retained = true;
        if (closing && nt_same_member(closing->member,old->members[i])) {
            if (retained) return NT_STALE;
        } else if (!retained) return NT_STALE;
    }

    struct application *app;
    struct view *view;
    enum nt_result check = nt_managed_context(wm,sm,live,old,closing,&app,&view);
    if (check != NT_UNCHANGED) return check;
    struct nt_member registered[NT_MAX_MEMBERS];
    for (unsigned i=0; i<next->count; ++i) {
        struct nt_member m = next->members[i];
        struct window *w = window_manager_find_window(wm,m.wid);
        if (!w || w->application != app || w->id != m.wid ||
            __atomic_load_n(&w->id_ptr,__ATOMIC_ACQUIRE) != &w->id) return NT_STALE;
        registered[i] = (struct nt_member){{app->pid,app->reconcile_generation},w->id,w->event_token};
        if (!w->is_root || !isfinite(w->frame.size.width) || !isfinite(w->frame.size.height) ||
            w->frame.size.width <= 0 || w->frame.size.height <= 0 ||
            !w->is_eligible || w->scratchpad || w->defer_active_space_tiling ||
            w->layout_effect.state == LAYOUT_EFFECT_PENDING || w->live_resize_has_request ||
            w->float_origin != FLOAT_NONE || window_check_flag(w,WINDOW_FLOAT|WINDOW_STICKY|WINDOW_FULLSCREEN|WINDOW_MINIMIZE) ||
            (!wm->manage && !window_check_rule_flag(w,WINDOW_RULE_MANAGED))) return NT_CONFLICT;
        struct view *mapped = window_manager_find_managed_window(wm,w);
        if (mapped != (nt_same_member(m,old->selected) ? view : NULL)) return NT_CONFLICT;
    }
    enum nt_result decision = nt_observation_decide(out,*live,(struct nt_snapshot){groups,count,true},
                                                     registered,next->count,now_ns);
    if (decision != NT_SWITCH && decision != NT_UPDATE) return decision;
    uint32_t before = old->selected.wid, after = next->selected.wid;
    struct window_node *slot = NULL;
    check = nt_managed_slot(wm,sm,view,before,next,closing,&slot);
    if (check != NT_UNCHANGED) return check;
    if (decision == NT_UPDATE) {
        *old = *next;
        ++live->intent;
        return NT_UPDATE;
    }
    struct table *map = &wm->managed_window;
    struct bucket **link = table_get_bucket(map,&before);
    if (!*link || *table_get_bucket(map,&after)) return NT_CONFLICT;

    // Reuse the existing key allocation. Recompute the chain after unlinking
    // because old and new IDs may hash to the same bucket. No calls out.
    struct bucket *entry = *link;
    *link = entry->next;
    *(uint32_t *)entry->key = after;
    entry->next = NULL;
    *table_get_bucket(map,&after) = entry;
    for (int i=0; i<slot->window_count; ++i) {
        if (slot->window_list[i] == before) slot->window_list[i] = after;
        if (slot->window_order[i] == before) slot->window_order[i] = after;
    }
    if (view->insertion_point == before) view->insertion_point = after;
    view_set_flag(view,VIEW_IS_DIRTY);
    *old = *next;
    ++live->intent;
    return NT_SWITCH;
}

// The destruction owner captures these together before any registration
// cleanup. An absent or unreadable AX strip cannot produce this witness.
struct nt_final_close {
    struct nt_scope scope;
    struct nt_group_id group;
    uint64_t revision;
    struct nt_close_witness closing;
};

static enum nt_result nt_end_managed(struct window_manager *wm, struct space_manager *sm,
                                     struct nt_scope *live, struct nt_group *groups, unsigned *count,
                                     bool complete, const struct nt_final_close *proof, uint64_t now_ns)
{
    if (!live->enabled) return NT_OFF;
    if (!complete || !proof || !count || (*count && !groups)) return NT_UNKNOWN;
    if (*count > NT_MAX_GROUPS || live->intent == UINT64_MAX) return NT_CAPACITY;
    if (!proof->revision || proof->revision == UINT64_MAX ||
        !reconcile_before(now_ns,proof->closing.observed_ns,RECONCILE_RESULT_AGE_NS)) return NT_STALE;
    struct nt_group end = {.id=proof->group,.sid=proof->scope.sid,.revision=proof->revision+1};
    enum nt_result check = nt_change((struct nt_snapshot){groups,*count,true},*live,proof->scope,
                                     proof->revision,&end,NT_CONFIRMED_END);
    if (check != NT_END) return check;
    unsigned index = 0;
    while (index < *count && !nt_same_group(groups[index].id,proof->group)) ++index;
    if (index == *count) return NT_STALE;
    struct nt_group *old = &groups[index];
    if (old->count != 1 || !nt_same_member(old->selected,proof->closing.member)) return NT_STALE;
    struct view *view;
    check = nt_managed_context(wm,sm,live,old,&proof->closing,NULL,&view);
    if (check != NT_UNCHANGED) return check;
    uint32_t wid = old->selected.wid;
    struct window_node *slot;
    check = nt_managed_slot(wm,sm,view,wid,&end,&proof->closing,&slot);
    if (check != NT_UNCHANGED) return check;
    // With a surviving stack and no feedback, removal only compacts both
    // arrays and updates insertion. Refuse the separate tree collapse path.
    if (slot->window_count < 2) return NT_CONFLICT;
    view_remove_window_id(view,wid);
    window_manager_remove_managed_window(wm,wid);
    view_set_flag(view,VIEW_IS_DIRTY);
    memmove(old,old+1,(*count-index-1)*sizeof(*old));
    groups[--*count] = (struct nt_group){0};
    ++live->intent;
    return NT_END;
}
