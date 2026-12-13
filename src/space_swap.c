// The two WindowServer moves cannot be atomic. Keep the local tree and labels
// unchanged unless both final inventories agree with the intended permutation.
struct space_swap_identity {
    uintptr_t token;
    uint64_t generation;
    pid_t pid;
};

struct space_swap_side {
    uint32_t did;
    uint64_t sid, start;
    struct view *view;
    uint32_t *ids;
    int count, observed;
    struct space_swap_identity identities[SPACE_TRANSFER_MAX_WINDOWS];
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
           table_find(&g_space_manager.view,&s->sid) == s->view && space_swap_in_time(start);
}

static bool space_swap_member_current(struct space_swap_side *s, int i)
{
    struct space_swap_identity identity = s->identities[i];
    struct window *w = window_manager_find_window(&g_window_manager,s->ids[i]);
    struct application *app = window_manager_find_application(&g_window_manager,identity.pid);
    return w && w->id == s->ids[i] && identity.token && w->event_token == identity.token &&
           identity.pid > 0 && app && app == w->application && app->pid == identity.pid &&
           identity.generation && app->reconcile_generation == identity.generation &&
           !window_check_flag(w,WINDOW_STICKY) &&
           __atomic_load_n(&w->id_ptr,__ATOMIC_ACQUIRE) == &w->id;
}

// AX destruction can invalidate an earlier member during a later native
// observation. Finish each authorization with local checks and the clock.
static bool space_swap_ready(struct space_swap_side *a, struct space_swap_side *b)
{
    if (!space_swap_current(a,a->start) || !space_swap_current(b,b->start)) return false;
    for (int i=0; i<a->count; ++i) if (!space_swap_member_current(a,i)) return false;
    for (int i=0; i<b->count; ++i) if (!space_swap_member_current(b,i)) return false;
    return space_swap_in_time(a->start);
}

// A missing view needs native geometry and a Space name. Keep its empty
// root detached until those calls have returned and both sides still agree.
static bool space_swap_resolve_views(struct space_swap_side *a, struct space_swap_side *b)
{
    if (!space_swap_ready(a,b)) return false;
    if (a->view && b->view) return true;

    struct view *av = a->view ? a->view : view_create(a->sid);
    struct view *bv = b->view;
    if (!bv && space_swap_in_time(a->start)) bv = view_create(b->sid);
    if (!av || !bv || !space_swap_ready(a,b)) {
        // Neither fresh view has been published or acquired any occupants.
        // Normal view_destroy would cancel live preview state for this SID.
        struct view *detached[] = {a->view ? NULL : av, b->view ? NULL : bv};
        for (int i=0; i<2; ++i) {
            if (!detached[i]) continue;
            if (detached[i]->uuid) CFRelease(detached[i]->uuid);
            free(detached[i]->root);
            free(detached[i]);
        }
        return false;
    }
    if (!a->view) table_add(&g_space_manager.view,&a->sid,av);
    if (!b->view) table_add(&g_space_manager.view,&b->sid,bv);
    a->view = av;
    b->view = bv;
    return true;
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
        if (!space_swap_in_time(start) || !w || !w->application) return false;
        s->identities[i] = (struct space_swap_identity){
            .token=w->event_token, .generation=w->application->reconcile_generation, .pid=w->application->pid
        };
        if (!space_swap_member_current(s,i)) return false;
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
        if (space_swap_member_current(s,i) && creation_server_owner(s->ids[i],s->identities[i].pid) &&
            space_swap_in_time(s->start) &&
            space_manager_confirm_window_on_space(destination,s->ids[i])) ++s->observed;
    }
    if (s->observed != s->count || !space_swap_in_time(s->start)) return false;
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
    uint64_t start = diag_now();
    if (display_manager_display_is_animating(a_did) || display_manager_display_is_animating(b_did))
        return SPACE_OP_ERROR_DISPLAY_IS_ANIMATING;
    if (space_manager_gesture_busy()) return SPACE_OP_ERROR_GESTURE_PENDING;
    struct space_swap_side a = {.did=a_did,.sid=a_sid,.view=table_find(&g_space_manager.view,&a_sid)};
    struct space_swap_side b = {.did=b_did,.sid=b_sid,.view=table_find(&g_space_manager.view,&b_sid)};
    if (!space_swap_prepare(&a,start) || !space_swap_prepare(&b,start)) return SPACE_OP_ERROR_TRANSFER_REFUSED;
    for (int i=0; i<a.count; ++i)
        if (space_swap_index(&b,a.ids[i]) >= 0) return SPACE_OP_ERROR_TRANSFER_REFUSED;
    // Validate direct source membership after collecting both inventories.
    // A window can leave the first Space while reading the second one.
    if (!space_swap_matches(&b,b_sid,false) || !space_swap_matches(&a,a_sid,false) ||
        !space_swap_ready(&a,&b)) return SPACE_OP_ERROR_TRANSFER_REFUSED;
    a.observed = b.observed = 0;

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
        if (a.count && (!space_swap_matches(&b,b_sid,false) || !space_swap_ready(&a,&b)))
            goto partial;
        enum space_transfer_result result = space_manager_move_window_list_to_space(a_sid,b.ids,b.count);
        if (result == SPACE_TRANSFER_REFUSED && !a.count) return SPACE_OP_ERROR_TRANSFER_REFUSED;
        if (result == SPACE_TRANSFER_REFUSED || result == SPACE_TRANSFER_PARTIAL) goto partial;
    }
    if (!space_swap_matches(&a,b_sid,true) || !space_swap_matches(&b,a_sid,true) ||
        !space_swap_resolve_views(&a,&b)) {
        if (!a.count && !b.count) return SPACE_OP_ERROR_TRANSFER_REFUSED;
        if (a.observed || b.observed || (a.count && b.count)) goto partial;
        goto uncertain;
    }

    struct view *av = a.view;
    struct view *bv = b.view;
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
