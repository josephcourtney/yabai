// The two WindowServer moves cannot be atomic. Keep the local tree and labels
// unchanged unless both final inventories agree with the intended permutation.
struct space_swap_side {
    uint32_t did;
    uint64_t sid, start;
    struct view *view;
    uint32_t *ids;
    int count, observed;
    uintptr_t tokens[SPACE_TRANSFER_MAX_WINDOWS];
};

static bool space_swap_in_time(uint64_t start)
{
    uint64_t now = diag_now();
    return start && now >= start && now-start < UINT64_C(3000000000);
}

static bool space_swap_current(struct space_swap_side *s, uint64_t start)
{
    return space_swap_in_time(start) &&
           s->did && s->sid && !mission_control_is_active() && !mission_control_space_known(s->sid) &&
           space_is_user(s->sid) && space_display_id(s->sid) == s->did &&
           !display_manager_display_is_animating(s->did) &&
           table_find(&g_space_manager.view,&s->sid) == s->view;
}

static int space_swap_index(struct space_swap_side *s, uint32_t wid)
{
    for (int i=0; i<s->count; ++i) if (s->ids[i] == wid) return i;
    return -1;
}

static bool space_swap_read(uint64_t sid, uint32_t **ids, int *count)
{
    bool complete;
    *ids = space_read_windows(&sid,1,0,count,true,&complete);
    return complete && *count >= 0 && *count <= SPACE_TRANSFER_MAX_WINDOWS && (!*count || *ids);
}

static bool space_swap_prepare(struct space_swap_side *s, uint64_t start)
{
    s->start = start;
    if (!space_swap_current(s,start) || !space_swap_read(s->sid,&s->ids,&s->count)) return false;
    for (int i=0; i<s->count; ++i) {
        uint32_t wid = s->ids[i];
        if (!wid || space_swap_index(s,wid) != i) return false;
        struct window *w = window_manager_find_window(&g_window_manager,wid);
        if (!space_swap_in_time(start) || !w || !w->application || !creation_server_owner(wid,w->application->pid) ||
            !w->event_token || window_check_flag(w,WINDOW_STICKY) ||
            __atomic_load_n(&w->id_ptr,__ATOMIC_ACQUIRE) != &w->id ||
            !space_manager_confirm_window_on_space(s->sid,wid)) return false;
        s->tokens[i] = w->event_token;
        struct view *mapped = window_manager_find_managed_window(&g_window_manager,w);
        if (mapped && (mapped != s->view || !view_find_window_node(mapped,wid))) return false;
    }
    if (!s->view) return true;
    table_for (struct view *mapped, g_window_manager.managed_window, {
        if (mapped == s->view && space_swap_index(s,*(uint32_t *)bucket->key) < 0) return false;
    })
    if (!s->view->root || s->view->sid != s->sid) return false;
    bool seen[SPACE_TRANSFER_MAX_WINDOWS] = {0};
    for (struct window_node *node=window_node_find_first_leaf(s->view->root); node;
         node=window_node_find_next_leaf(node)) {
        if (node->window_count < 0 || node->window_count > NODE_MAX_WINDOW_COUNT) return false;
        for (int j=0; j<node->window_count; ++j) {
            uint32_t wid = node->window_list[j];
            int index = space_swap_index(s,wid);
            if (index < 0 || seen[index] ||
                table_find(&g_window_manager.managed_window,&wid) != s->view) return false;
            seen[index] = true;
        }
    }
    return true;
}

static bool space_swap_matches(struct space_swap_side *s, uint64_t destination, bool exact)
{
    s->observed = 0;
    for (int i=0; i<s->count; ++i) {
        if (!space_swap_in_time(s->start)) return false;
        struct window *w = window_manager_find_window(&g_window_manager,s->ids[i]);
        if (w && w->application && w->event_token == s->tokens[i] &&
            __atomic_load_n(&w->id_ptr,__ATOMIC_ACQUIRE) == &w->id &&
            creation_server_owner(w->id,w->application->pid) &&
            space_manager_confirm_window_on_space(destination,w->id)) ++s->observed;
    }
    if (s->observed != s->count) return false;
    if (exact) {
        uint32_t *ids;
        int count;
        if (!space_swap_read(destination,&ids,&count) || count != s->count) return false;
        bool seen[SPACE_TRANSFER_MAX_WINDOWS] = {0};
        for (int i=0; i<count; ++i) {
            int index = space_swap_index(s,ids[i]);
            if (index < 0 || seen[index]) return false;
            seen[index] = true;
        }
    }
    return true;
}

static enum space_op_error space_manager_swap_space_with_space_on_display(uint32_t a_did, uint64_t a_sid,
                                                                         uint32_t b_did, uint64_t b_sid)
{
    if (!a_did || !b_did || a_did == b_did || !a_sid || !b_sid || a_sid == b_sid)
        return SPACE_OP_ERROR_TRANSFER_REFUSED;
    if (display_manager_display_is_animating(a_did) || display_manager_display_is_animating(b_did))
        return SPACE_OP_ERROR_DISPLAY_IS_ANIMATING;
    if (space_manager_gesture_busy()) return SPACE_OP_ERROR_GESTURE_PENDING;
    uint64_t start = diag_now();
    struct space_swap_side a = {.did=a_did,.sid=a_sid,.view=table_find(&g_space_manager.view,&a_sid)};
    struct space_swap_side b = {.did=b_did,.sid=b_sid,.view=table_find(&g_space_manager.view,&b_sid)};
    if (!space_swap_prepare(&a,start) || !space_swap_prepare(&b,start)) return SPACE_OP_ERROR_TRANSFER_REFUSED;
    for (int i=0; i<a.count; ++i)
        if (space_swap_index(&b,a.ids[i]) >= 0) return SPACE_OP_ERROR_TRANSFER_REFUSED;
    if (!space_swap_current(&a,start) || !space_swap_current(&b,start)) return SPACE_OP_ERROR_TRANSFER_REFUSED;

    enum space_op_error failure = SPACE_OP_ERROR_TRANSFER_PENDING;
    if (a.count) {
        enum space_transfer_result result = space_manager_move_window_list_to_space(b_sid,a.ids,a.count);
        if (result == SPACE_TRANSFER_REFUSED) return SPACE_OP_ERROR_TRANSFER_REFUSED;
        if (result == SPACE_TRANSFER_PARTIAL) goto partial;
        if (!space_swap_matches(&a,b_sid,false)) {
            if (a.observed) goto partial;
            goto uncertain;
        }
    }
    if (b.count) {
        if (!space_swap_current(&a,start) || !space_swap_current(&b,start) ||
            !space_swap_matches(&b,b_sid,false)) {
            if (!a.count) return SPACE_OP_ERROR_TRANSFER_REFUSED;
            goto partial;
        }
        enum space_transfer_result result = space_manager_move_window_list_to_space(a_sid,b.ids,b.count);
        if (result == SPACE_TRANSFER_REFUSED && !a.count) return SPACE_OP_ERROR_TRANSFER_REFUSED;
        if (result == SPACE_TRANSFER_REFUSED || result == SPACE_TRANSFER_PARTIAL) goto partial;
    }
    if (!space_swap_matches(&a,b_sid,true) || !space_swap_matches(&b,a_sid,true) ||
        !space_swap_current(&a,start) || !space_swap_current(&b,start)) {
        if (!a.count && !b.count) return SPACE_OP_ERROR_TRANSFER_REFUSED;
        if (a.observed || b.observed || (a.count && b.count)) goto partial;
        goto uncertain;
    }

    struct view *av = space_manager_find_view(&g_space_manager,a_sid);
    struct view *bv = space_manager_find_view(&g_space_manager,b_sid);
    struct bucket *ak = *table_get_bucket(&g_space_manager.view,&a_sid);
    struct bucket *bk = *table_get_bucket(&g_space_manager.view,&b_sid);
    ak->value = bv;
    bk->value = av;
    av->sid = b_sid;
    bv->sid = a_sid;
    CFStringRef uuid = av->uuid;
    av->uuid = bv->uuid;
    bv->uuid = uuid;
    for (int i=0; i<buf_len(g_space_manager.labels); ++i) {
        struct space_label *label = &g_space_manager.labels[i];
        if (label->sid == a_sid) label->sid = b_sid;
        else if (label->sid == b_sid) label->sid = a_sid;
    }
    float duration = g_window_manager.window_animation_duration;
    g_window_manager.window_animation_duration = 0;
    view_update(av);
    view_update(bv);
    if (space_is_visible(b_sid)) view_flush(av);
    if (space_is_visible(a_sid)) view_flush(bv);
    g_window_manager.window_animation_duration = duration;
    return SPACE_OP_ERROR_SUCCESS;

partial:
    failure = SPACE_OP_ERROR_TRANSFER_PARTIAL;
uncertain:
    space_membership_probe_schedule();
    return failure;
}
