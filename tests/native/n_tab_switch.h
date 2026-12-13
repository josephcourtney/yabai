#include "native_tab_switch.c"

static void tab_slot(struct window_manager *wm, struct space_manager *sm, struct view *v,
                     struct window *first, struct window *second, struct window_node *other)
{
    struct application app = {.pid=44,.reconcile_generation=88};
    table_init(&wm->application,8,hash_wm,compare_wm);
    table_add(&wm->application,&app.pid,&app);
    struct window_node *node = view_find_window_node(v,first->id);
    struct window_node saved = *node;
    struct view saved_view = *v;
    bool manage = wm->manage;
    wm->manage = true;
    struct window saved_first = *first;
    struct window peers[NODE_MAX_WINDOW_COUNT] = {0};
    for (int i=0;i<NODE_MAX_WINDOW_COUNT;++i) {
        struct window *peer = &peers[i];
        peer->id = i == 0 ? 65 : i+3;
        table_add(&wm->window,&peer->id,peer);
        if (!i) continue;
        node->window_list[i] = peer->id;
        node->window_order[NODE_MAX_WINDOW_COUNT-i-1] = peer->id;
        table_add(&wm->managed_window,&peer->id,v);
    }
    node->window_count = NODE_MAX_WINDOW_COUNT;
    node->window_order[NODE_MAX_WINDOW_COUNT-1] = first->id;
    node->zoom = v->root;
    v->insertion_point = first->id;
    struct nt_scope live = {v->sid,2,3,4,5,true,true,false};
    struct nt_group old = {.id={{44,88},6},.sid=v->sid,.revision=1,.count=2};
    for (unsigned i=0;i<2;++i) {
        struct window *w = i ? peers : first;
        w->id_ptr = &w->id;
        w->event_token = UINT64_C(0x100000000) + w->id;
        w->application = &app;
        w->is_root = w->is_eligible = true;
        w->admission_cause = i ? ADMISSION_MISSED : ADMISSION_AX_CREATED;
        w->frame = CGRectMake(0,0,50,50);
        w->float_revision = 11+i;
        old.members[i] = (struct nt_member){{44,88},w->id,w->event_token};
    }
    old.selected = old.members[0];
    struct nt_observation out = {.scope=live,.started_ns=1,.finished_ns=2,.status=NT_SELECTED,
                                 .tabs=2,.candidate=old};
    out.candidate.selected = old.members[1];
    ++out.candidate.revision;
    struct window_node full = *node;
    int entries = wm->managed_window.count;
    #define SWITCH() nt_switch_managed(wm,sm,&live,&old,1,true,&out,3)
    live.enabled = false;
    assert(SWITCH() == NT_OFF);
    live.enabled = true;
    peers->flags |= WINDOW_FLOAT;
    assert(SWITCH() == NT_CONFLICT);
    peers->flags &= ~WINDOW_FLOAT;
    peers->event_token += UINT64_C(1)<<32;
    assert(SWITCH() == NT_STALE);
    peers->event_token -= UINT64_C(1)<<32;
    first->layout_effect.state = LAYOUT_EFFECT_PENDING;
    assert(SWITCH() == NT_CONFLICT);
    first->layout_effect.state = LAYOUT_EFFECT_NONE;
    node->feedback_window.id = 7;
    assert(SWITCH() == NT_CONFLICT);
    node->feedback_window.id = 0;
    node->window_order[1] = first->id;
    assert(SWITCH() == NT_CONFLICT);
    *node = full;
    table_add(&wm->managed_window,&peers->id,v);
    assert(SWITCH() == NT_CONFLICT);
    table_remove(&wm->managed_window,&peers->id);
    assert(nt_switch_managed(wm,sm,&live,&old,1,false,&out,3) == NT_UNKNOWN);
    uint32_t saved_id = other->window_list[0];
    other->window_list[0] = other->window_order[0] = peers->id;
    assert(SWITCH() == NT_CONFLICT);
    other->window_list[0] = other->window_order[0] = saved_id;
    struct window_node *saved_parent = other->parent;
    other->parent = node;
    assert(SWITCH() == NT_CONFLICT);
    other->parent = saved_parent;
    out.scope.sid ^= UINT64_C(1)<<32;
    assert(SWITCH() == NT_STALE);
    out.scope = live;
    peers->id_ptr = NULL;
    assert(SWITCH() == NT_STALE);
    peers->id_ptr = &peers->id;
    ++app.reconcile_generation;
    assert(SWITCH() == NT_STALE);
    --app.reconcile_generation;
    peers->frame.size.width = 0;
    assert(SWITCH() == NT_CONFLICT);
    peers->frame.size.width = 50;
    assert(live.intent == 5 && old.revision == 1 && v->insertion_point == first->id);
    assert(wm->managed_window.count == entries && !memcmp(node,&full,sizeof(full)));
    assert(first->id % wm->managed_window.capacity == peers->id % wm->managed_window.capacity);
    assert(SWITCH() == NT_SWITCH);
    assert(SWITCH() == NT_STALE);
    assert(live.intent == 6 && old.revision == 2 && old.selected.wid == peers->id);
    assert(wm->managed_window.count == entries && view_is_dirty(v));
    assert(window_manager_find_managed_window(wm,first)==NULL);
    assert(window_manager_find_managed_window(wm,peers)==v);
    assert(window_manager_find_managed_window(wm,second)==v);
    assert(v->insertion_point == peers->id);
    full.window_list[0] = full.window_order[NODE_MAX_WINDOW_COUNT-1] = peers->id;
    assert(!memcmp(node,&full,sizeof(full)));
    assert(first->float_revision == 11 && peers->float_revision == 12);
    assert(first->admission_cause == ADMISSION_AX_CREATED && peers->admission_cause == ADMISSION_MISSED);
    out.scope = live;
    out.candidate = old;
    out.candidate.selected = old.members[0];
    ++out.candidate.revision;
    assert(SWITCH() == NT_SWITCH);
    assert(window_manager_find_managed_window(wm,first)==v);
    assert(!window_manager_find_managed_window(wm,peers));
    for (int i=0; i<100; ++i) {
        out.scope = live;
        out.candidate = old;
        out.candidate.selected = old.members[!(i%2)];
        ++out.candidate.revision;
        assert(SWITCH() == NT_SWITCH);
        assert(wm->managed_window.count == entries);
        assert(managed_stack_valid(wm,v,node));
        assert(v->insertion_point == old.selected.wid);
        assert(node->window_list[0] == old.selected.wid);
        assert(node->window_order[NODE_MAX_WINDOW_COUNT-1] == old.selected.wid);
    }
    #undef SWITCH
    for (int i=0;i<NODE_MAX_WINDOW_COUNT;++i) {
        table_remove(&wm->managed_window,&peers[i].id);
        table_remove(&wm->window,&peers[i].id);
    }
    *first = saved_first;
    wm->manage = manage;
    *node = saved;
    *v = saved_view;
    table_remove(&wm->application,&app.pid);
}
