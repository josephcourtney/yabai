// Owner-only transition for a verified selection change in a managed group.
// Offline until exact native bindings, effect settlement and toggle gates pass.
#include "misc/native_tab_observation.h"

static enum nt_result nt_switch_managed(struct window_manager *wm, struct space_manager *sm,
                                        struct nt_scope *live, struct nt_group *groups, unsigned count, bool complete,
                                        const struct nt_observation *out, uint64_t now_ns)
{
    if (!live->enabled) return NT_OFF;
    if (!complete || !out || out->status != NT_SELECTED || !groups || !count) return NT_UNKNOWN;
    if (count > NT_MAX_GROUPS || live->intent == UINT64_MAX) return NT_CAPACITY;
    const struct nt_group *next = &out->candidate;
    if (next->count > NT_MAX_MEMBERS || next->count != out->tabs || out->ax_error) return NT_UNKNOWN;
    struct nt_group *old = NULL;
    for (unsigned i=0; i<count; ++i)
        if (nt_same_group(groups[i].id,next->id)) old = &groups[i];
    if (!old || old->count != next->count) return NT_STALE;

    struct application *app = window_manager_find_application(wm,next->id.app.pid);
    if (!app || app->pid != next->id.app.pid || app->is_hidden ||
        app->reconcile_generation != next->id.app.incarnation) return NT_STALE;
    struct view *view = table_find(&sm->view,&live->sid);
    if (!view || view->sid != live->sid || !view->root ||
        (view->layout != VIEW_BSP && view->layout != VIEW_STACK)) return NT_UNKNOWN;

    struct nt_member registered[NT_MAX_MEMBERS];
    for (unsigned i=0; i<next->count; ++i) {
        struct nt_member m = next->members[i];
        struct window *w = window_manager_find_window(wm,m.wid);
        if (!w || w->application != app || w->id != m.wid ||
            __atomic_load_n(&w->id_ptr,__ATOMIC_ACQUIRE) != &w->id) return NT_STALE;
        registered[i] = (struct nt_member){{app->pid,app->reconcile_generation},w->id,w->event_token};
        bool retained = false;
        for (unsigned j=0; j<old->count; ++j)
            if (nt_same_member(old->members[j],m)) retained = true;
        if (!retained) return NT_STALE;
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
    if (decision != NT_SWITCH) return decision;
    uint32_t before = old->selected.wid, after = next->selected.wid;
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
            for (unsigned j=0; j<old->count; ++j)
                if (v->insertion_point == old->members[j].wid &&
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
