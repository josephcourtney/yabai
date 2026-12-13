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
    struct nt_close_witness *closing = NULL;
    #define SWITCH() nt_switch_managed(wm,sm,&live,&old,1,true,&out,3,closing)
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
    assert(nt_switch_managed(wm,sm,&live,&old,1,false,&out,3,closing) == NT_UNKNOWN);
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
    // A full stack consumes one slot per group even when new tabs arrive.
    struct window incoming = *peers;
    incoming.id = 129;
    incoming.id_ptr = &incoming.id;
    incoming.event_token = (UINT64_C(3)<<32) + incoming.id;
    table_add(&wm->window,&incoming.id,&incoming);
    out.scope = live;
    out.candidate = old;
    ++out.candidate.revision;
    v->retirement_token = 1;
    out.candidate.selected = old.members[1];
    assert(SWITCH() == NT_UNKNOWN);
    v->retirement_token = 0;
    out.candidate.selected = old.selected;
    out.candidate.members[2] = (struct nt_member){{44,88},incoming.id,incoming.event_token};
    out.tabs = out.candidate.count = 3;
    struct window_node before_join = *node;
    struct nt_group prior = old;
    struct nt_scope prior_scope = live;
    table_add(&wm->managed_window,&incoming.id,v);
    assert(SWITCH() == NT_CONFLICT);
    table_remove(&wm->managed_window,&incoming.id);
    v->insertion_point = incoming.id;
    assert(SWITCH() == NT_CONFLICT);
    v->insertion_point = first->id;
    out.candidate.members[1].event_token ^= UINT64_C(4)<<32;
    assert(SWITCH() == NT_STALE);
    out.candidate.members[1] = old.members[1];
    assert(SWITCH() == NT_UPDATE);
    assert(!memcmp(node,&before_join,sizeof before_join));
    assert(old.count == 3 && old.selected.wid == first->id && live.intent == prior_scope.intent+1);
    assert(!window_manager_find_managed_window(wm,&incoming));
    assert(SWITCH() == NT_STALE);
    // A removal cannot be inferred from missing bindings.
    out.scope = live;
    out.candidate = prior;
    out.candidate.revision = old.revision + 1;
    out.tabs = 2;
    assert(SWITCH() == NT_STALE);
    // Repeat from the original fixture with selection on arrival.
    old = prior;
    live = prior_scope;
    out.scope = live;
    out.candidate = old;
    ++out.candidate.revision;
    out.tabs = out.candidate.count = 3;
    out.candidate.selected = out.candidate.members[2] =
        (struct nt_member){{44,88},incoming.id,incoming.event_token};
    assert(SWITCH() == NT_SWITCH);
    assert(node->window_list[0] == incoming.id && v->insertion_point == incoming.id);
    assert(wm->managed_window.count == entries && managed_stack_valid(wm,v,node));
    assert(window_manager_find_managed_window(wm,&incoming)==v);
    out.scope = live;
    out.candidate = old;
    ++out.candidate.revision;
    out.candidate.selected = old.members[0];
    assert(SWITCH() == NT_SWITCH);
    assert(!memcmp(node,&before_join,sizeof before_join));
    assert(!window_manager_find_managed_window(wm,&incoming));
    // Remove exactly one hidden member only after the destruction handler
    // has invalidated the matching registration and before final cleanup.
    out.scope = live;
    out.candidate = old;
    ++out.candidate.revision;
    out.tabs = out.candidate.count = 2;
    struct nt_close_witness proof = {old.members[2],1};
    closing = &proof;
    assert(SWITCH() == NT_STALE);
    incoming.id_ptr = NULL;
    proof.observed_ns = 2;
    assert(SWITCH() == NT_STALE);
    proof.observed_ns = 1;
    proof.member.event_token ^= UINT64_C(1)<<32;
    assert(SWITCH() == NT_STALE);
    proof.member = old.members[2];
    assert(SWITCH() == NT_UPDATE);
    assert(old.count == 2 && !memcmp(node,&before_join,sizeof before_join));
    table_remove(&wm->window,&incoming.id);

    // A confirmed active close hands the same placement to the survivor.
    out.scope = live;
    out.candidate = old;
    ++out.candidate.revision;
    out.tabs = out.candidate.count = 1;
    out.candidate.selected = out.candidate.members[0] = old.members[1];
    first->id_ptr = NULL;
    assert(SWITCH() == NT_STALE);
    proof.member = old.selected;
    ++first->event_token;
    assert(SWITCH() == NT_STALE);
    --first->event_token;
    first->layout_effect.state = LAYOUT_EFFECT_PENDING;
    assert(SWITCH() == NT_CONFLICT);
    first->layout_effect.state = LAYOUT_EFFECT_NONE;
    assert(SWITCH() == NT_SWITCH);
    assert(old.count == 1 && old.selected.wid == peers->id);
    assert(v->insertion_point == peers->id && !memcmp(node,&full,sizeof full));
    assert(!window_manager_find_managed_window(wm,first));
    assert(window_manager_find_managed_window(wm,peers)==v && wm->managed_window.count == entries);
    assert(SWITCH() == NT_STALE);
    // An explicit destruction of the last survivor may release just its
    // own stack entry. The original registration stays with the caller.
    struct window saved_second = *second;
    second->application = &app;
    second->id_ptr = &second->id;
    second->event_token = (UINT64_C(9)<<32) + second->id;
    struct nt_member unrelated = {{44,88},second->id,second->event_token};
    struct nt_group groups[2] = {old, {.id={{44,88},7},.sid=v->sid,.revision=9,.count=1,
                                     .selected=unrelated,.members={unrelated}}};
    struct nt_group untouched = groups[1];
    unsigned count = 2;
    struct nt_final_close final = {live,old.id,old.revision,{old.selected,10}};
    uint64_t now = 11;
    bool complete = true;
    const struct nt_final_close *witness = &final;
    view_clear_flag(v,VIEW_IS_DIRTY);
    #define END() nt_end_managed(wm,sm,&live,groups,&count,complete,witness,now)
    #define REFUSE(code) do { \
        struct window_node prior_node = *node; \
        struct view prior_view = *v; \
        struct nt_scope scope = live; \
        struct nt_group inventory[2]; memcpy(inventory,groups,sizeof groups); \
        int mapped_count = wm->managed_window.count; \
        struct view *mapped = window_manager_find_managed_window(wm,peers); \
        struct window *registration = window_manager_find_window(wm,peers->id); \
        assert(END() == (code)); \
        assert(count == 2 && !memcmp(groups,inventory,sizeof groups) && !memcmp(&scope,&live,sizeof live)); \
        assert(!memcmp(node,&prior_node,sizeof *node) && !memcmp(v,&prior_view,sizeof *v)); \
        assert(wm->managed_window.count == mapped_count && window_manager_find_managed_window(wm,peers) == mapped); \
        assert(window_manager_find_window(wm,peers->id) == registration); \
    } while (0)
    REFUSE(NT_STALE); // still live
    peers->id_ptr = NULL;
    witness = NULL;
    REFUSE(NT_UNKNOWN);
    witness = &final;
    complete = false;
    REFUSE(NT_UNKNOWN);
    complete = true;
    live.enabled = false;
    REFUSE(NT_OFF);
    live.enabled = true;
    live.transition = true;
    REFUSE(NT_UNKNOWN);
    live.transition = false;
    live.visible_user_space = false;
    REFUSE(NT_UNKNOWN);
    live.visible_user_space = true;
    ++final.scope.intent;
    REFUSE(NT_STALE);
    final.scope = live;
    final.scope.sid ^= UINT64_C(1)<<32;
    REFUSE(NT_STALE);
    final.scope = live;
    ++final.scope.topology;
    REFUSE(NT_STALE);
    final.scope = live;
    ++final.scope.mission;
    REFUSE(NT_STALE);
    final.scope = live;
    ++final.scope.configuration;
    REFUSE(NT_STALE);
    final.scope = live;
    live.intent = UINT64_MAX;
    REFUSE(NT_CAPACITY);
    live = final.scope;
    ++final.revision;
    REFUSE(NT_STALE);
    --final.revision;
    final.group.serial = 8;
    REFUSE(NT_STALE);
    final.group = old.id;
    now = 9;
    REFUSE(NT_STALE);
    now = 10 + RECONCILE_RESULT_AGE_NS;
    REFUSE(NT_STALE);
    --now; // the final accepted nanosecond
    ++app.reconcile_generation;
    REFUSE(NT_STALE);
    --app.reconcile_generation;
    peers->event_token ^= UINT64_C(1)<<34;
    REFUSE(NT_STALE);
    peers->event_token = final.closing.member.event_token;
    final.closing.member = unrelated;
    REFUSE(NT_STALE);
    final.closing.member = old.selected;
    groups[0].members[1] = prior.members[0];
    groups[0].count = 2;
    REFUSE(NT_STALE);
    groups[0] = old;
    app.is_hidden = true;
    REFUSE(NT_STALE);
    app.is_hidden = false;
    table_remove(&wm->window,&peers->id);
    REFUSE(NT_STALE);
    table_add(&wm->window,&peers->id,peers);
    v->retirement_token = 2;
    REFUSE(NT_UNKNOWN);
    v->retirement_token = 0;
    peers->live_resize_has_request = true;
    REFUSE(NT_CONFLICT);
    peers->live_resize_has_request = false;
    peers->layout_effect.state = LAYOUT_EFFECT_PENDING;
    REFUSE(NT_CONFLICT);
    peers->layout_effect.state = LAYOUT_EFFECT_NONE;
    peers->scratchpad = "reserved";
    REFUSE(NT_CONFLICT);
    peers->scratchpad = NULL;
    peers->float_origin = FLOAT_USER;
    REFUSE(NT_CONFLICT);
    peers->float_origin = FLOAT_NONE;
    const uint8_t blocked[] = {WINDOW_FLOAT,WINDOW_STICKY,WINDOW_MINIMIZE,WINDOW_FULLSCREEN};
    for (unsigned i=0; i<array_count(blocked); ++i) {
        peers->flags |= blocked[i];
        REFUSE(NT_CONFLICT);
        peers->flags &= ~blocked[i];
    }
    node->feedback_window.id = 123;
    REFUSE(NT_CONFLICT);
    node->feedback_window.id = 0;
    node->window_order[0] = peers->id;
    REFUSE(NT_CONFLICT);
    *node = full;
    node->window_count = 1;
    node->window_order[0] = peers->id;
    REFUSE(NT_CONFLICT);
    *node = full;
    saved_id = other->window_list[0];
    other->window_list[0] = other->window_order[0] = peers->id;
    REFUSE(NT_CONFLICT);
    other->window_list[0] = other->window_order[0] = saved_id;
    table_remove(&wm->managed_window,&peers->id);
    REFUSE(NT_CONFLICT);
    table_add(&wm->managed_window,&peers->id,v);
    #undef REFUSE

    diag_capture(&diag_snapshot);
    assert(!diag_snapshot.truncated && !diag_snapshot.violations);
    assert(END() == NT_END);
    assert(count == 1 && !memcmp(groups,&untouched,sizeof untouched) && groups[1].count == 0);
    assert(live.intent == final.scope.intent+1 && view_is_dirty(v));
    assert(v->insertion_point == full.window_order[0] && node->zoom == full.zoom);
    assert(node->window_count == NODE_MAX_WINDOW_COUNT-1 && managed_stack_valid(wm,v,node));
    for (int i=0; i<node->window_count; ++i) {
        assert(node->window_list[i] == full.window_list[i+1]);
        assert(node->window_order[i] == full.window_order[i]);
    }
    assert(window_manager_find_window(wm,peers->id)==peers && !peers->id_ptr);
    assert(!window_manager_find_managed_window(wm,peers) && wm->managed_window.count == entries-1);
    assert(window_manager_find_managed_window(wm,second)==v);
    assert(END() == NT_STALE);
    final.scope = live;
    assert(END() == NT_STALE);
    assert(count == 1 && live.intent == final.scope.intent && wm->managed_window.count == entries-1);
    diag_capture(&diag_snapshot);
    assert(!diag_snapshot.truncated && !diag_snapshot.violations);
    #undef END
    *second = saved_second;
    table_add(&wm->managed_window,&first->id,v);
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
