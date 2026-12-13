#include <stdint.h>
#include <assert.h>
#include <CoreGraphics/CoreGraphics.h>
// No WindowServer calls. Fail each successive allocation before drawing.
static int stage, regions, released, contexts;
static CGError fixture_region(CFTypeRef *out)
{
    if (!stage) return kCGErrorFailure;
    *out = CFSTR("frame");
    ++regions;
    return kCGErrorSuccess;
}
static CFTypeRef fixture_empty(void)
{
    if (stage==1) return NULL;
    ++regions;
    return CFSTR("empty");
}
static void fixture_region_release(CFTypeRef ref)
{
    assert(ref && --regions>=0);
}
static CGError fixture_window(int cid,int type,CFTypeRef frame,CFTypeRef empty,int options,
                              uint64_t *tags,float x,float y,int size,uint32_t *wid,void *context)
{
    assert(frame && empty && regions==2);
    *wid = stage==3 ? 0 : 91;
    return stage==2 ? kCGErrorFailure : kCGErrorSuccess;
}
static CGContextRef fixture_context(uint32_t id)
{
    assert(id==91 && stage==4);
    ++contexts;
    return NULL;
}
static void fixture_release(uint32_t id)
{
    assert(id==91 && stage==4);
    ++released;
}
static uint64_t locations[128];
static int membership_count = 1;
static unsigned moves, probes, delayed, batches, partial;
unsigned char __src_osax_payload[1], __src_osax_loader[1];
unsigned int __src_osax_payload_len, __src_osax_loader_len;
#include "manifest.m"
#include "n_tab_switch.h"
#include "layout_capture.h"

static void register_member(struct window *w, struct application *app)
{
    w->id_ptr = &w->id;
    w->event_token = UINT64_C(0x100000000) | w->id;
    w->application = app;
}

static void check_tree(bool valid)
{
    diag_capture(&diag_snapshot);
    assert(!diag_snapshot.truncated);
    assert((diag_snapshot.violations == 0) == valid);
}

int main(void)
{
    captured_geometry();
    struct window_manager *wm = &g_window_manager;
    struct space_manager *sm = &g_space_manager;
    assert(ts_init(1024 * 1024));
    table_init(&sm->view, 8, hash_view, compare_view);
    table_init(&wm->window, 8, hash_wm, compare_wm);
    table_init(&wm->managed_window, 8, hash_wm, compare_wm);
    sm->split_ratio = 0.5f;
    sm->split_type = SPLIT_AUTO;
    struct view left = {.sid = 0x100000001ULL, .layout = VIEW_BSP, .root = calloc(1, sizeof(struct window_node))};
    struct view right = {.sid = 0x200000001ULL, .layout = VIEW_BSP, .root = calloc(1, sizeof(struct window_node))};
    left.root->area = right.root->area = (struct area){0,0,1000,800};
    table_add(&sm->view, &left.sid, &left);
    table_add(&sm->view, &right.sid, &right);
    struct window a = {.id=1}, b = {.id=2}, c = {.id=3};
    table_add(&wm->window, &a.id, &a);
    table_add(&wm->window, &b.id, &b);
    table_add(&wm->window, &c.id, &c);
    locations[1] = locations[2] = left.sid;
    locations[3] = right.sid;
    assert(!window_manager_add_managed_window(wm, &a, &left));
    assert(!window_manager_find_managed_window(wm, &a));
    assert(view_add_window_node(&left, &a));
    assert(window_manager_add_managed_window(wm, &a, &left));
    assert(view_add_window_node(&left, &b));
    assert(window_manager_add_managed_window(wm, &b, &left));
    assert(view_add_window_node(&right, &c));
    assert(window_manager_add_managed_window(wm, &c, &right));
    check_tree(true);
    tab_slot(wm,sm,&left,&a,&b,right.root);
    check_tree(true);

    // A stale leaf cannot revoke a later owner. An orphan map entry must
    // not retain a pointer to a view after retirement, even without a leaf.
    struct view stale_view = {.sid=91, .root=calloc(1,sizeof(struct window_node))};
    stale_view.root->window_count = 1;
    stale_view.root->window_list[0] = a.id;
    stale_view.root->window_order[0] = a.id;
    stale_view.layout = VIEW_BSP;
    window_manager_validate_windows_on_space(wm,&stale_view,NULL,0);
    assert(!stale_view.root->window_count);
    assert(window_manager_find_managed_window(wm,&a)==&left);
    check_tree(true);
    stale_view.root->window_count = 1;
    stale_view.root->window_list[0] = a.id;
    uint32_t retired_orphan = 9;
    table_add(&wm->managed_window,&retired_orphan,&stale_view);
    stale_view.root->window_list[0] = stale_view.root->window_order[0] = retired_orphan;
    window_manager_validate_windows_on_space(wm,&stale_view,NULL,0);
    assert(!stale_view.root->window_count && !table_find(&wm->managed_window,&retired_orphan));
    assert(view_is_dirty(&stale_view));
    stale_view.root->window_count = 1;
    stale_view.root->window_list[0] = stale_view.root->window_order[0] = a.id;
    table_add(&wm->managed_window,&retired_orphan,&stale_view);
    view_destroy(&stale_view);
    assert(window_manager_find_managed_window(wm,&a)==&left);
    assert(!table_find(&wm->managed_window,&retired_orphan));
    check_tree(true);

    @autoreleasepool {
        left.uuid = CFSTR("left");
        right.uuid = CFSTR("right");
        uint64_t first = left.sid, second = right.sid;
        buf_push(sm->labels, ((struct space_label){first,"a"}));
        buf_push(sm->labels, ((struct space_label){second,"b"}));
        struct topology_identity swap[] = {{second,left.uuid,false},{first,right.uuid,false}};
        struct topology_identity conflict[] = {{second,left.uuid,false},{first,left.uuid,false}};
        struct topology_identity stale[] = {{first,CFSTR("new owner"),false}};
        assert(!space_manager_reconnect(sm,conflict,2));
        assert(!space_manager_reconnect(sm,stale,1));
        assert(left.sid==first && right.sid==second && sm->labels[0].sid==first);
        assert(space_manager_reconnect(sm,swap,2));
        assert(table_find(&sm->view,&first)==&right && table_find(&sm->view,&second)==&left);
        assert(sm->labels[0].sid==second && sm->labels[1].sid==first && sm->view.count==2);
        assert(view_check_flag(&right,VIEW_IS_DIRTY) && !view_check_flag(&right,VIEW_IS_VALID));
        assert(window_manager_find_managed_window(wm,&a)==&left);
        check_tree(true);
        struct topology_identity restore[] = {{first,left.uuid,false},{second,right.uuid,false}};
        assert(space_manager_reconnect(sm,restore,2));
        assert(left.sid==first && right.sid==second && sm->labels[0].sid==first);
        buf_free(sm->labels);
        sm->labels=NULL;
        int count = -1;
        NSArray *display = @[@{@"Display Identifier":@"D", @"Spaces":@[@{@"ManagedSpaceID":@(first)},@{@"id64":@2}]}];
        uint64_t *list = display_spaces_matching_uuid((CFArrayRef)display,CFSTR("D"),&count);
        assert(list && count==2 && list[0]==first && list[1]==2);
        uint64_t used=g_temp_storage.used;
        for (id bad in @[@{}, @"invalid", @{@"Display Identifier":@"D",@"Spaces":@[@{@"id64":@1},@{}]}]) {
            assert(!display_spaces_matching_uuid((CFArrayRef)@[bad],CFSTR("D"),&count));
            assert(!count && used==g_temp_storage.used);
        }
        assert(!display_spaces_matching_uuid((CFArrayRef)@[display[0],display[0]],CFSTR("D"),&count));
    }

    left.insertion_point = b.id;
    struct window_node *marked = view_find_window_node(&left, b.id);
    marked->insert_dir = STACK;
    // Snapshot must only copy this synthetic ID. Never release it via SLS.
    marked->feedback_window.id = UINT32_MAX;
    check_tree(true);
    marked->feedback_window.id = 0;
    char *payload = NULL;
    size_t length = 0;
    FILE *stream = open_memstream(&payload, &length);
    assert(stream);
    diag_print_snapshot(stream, &diag_snapshot);
    assert(!fclose(stream));
    NSDictionary *captured = [NSJSONSerialization JSONObjectWithData:
        [NSData dataWithBytes:payload length:length] options:0 error:NULL];
    free(payload);
    unsigned points = 0, markers = 0;
    for (NSDictionary *view in captured[@"views"]) {
        assert(view[@"insertion_point"]);
        if ([view[@"insertion_point"] unsignedIntValue] == b.id) ++points;
    }
    for (NSDictionary *node in captured[@"nodes"]) {
        assert(node[@"insert_dir"] && node[@"feedback_id"]);
        if ([node[@"feedback_id"] unsignedIntValue] != UINT32_MAX) continue;
        assert([node[@"insert_dir"] intValue] == STACK);
        assert([node[@"windows"] isEqual:@[@(b.id)]]);
        ++markers;
    }
    assert(points == 1 && markers == 1);
    assert(window_manager_warp_window(sm, wm, &a, &b) == WINDOW_OP_ERROR_SUCCESS);
    assert(left.insertion_point == 0 && left.root->window_count == 2);
    check_tree(true);
    struct window_node prior = *left.root;
    struct window *back = window_manager_find_window(wm, prior.window_order[1]);
    assert(back && back->id != prior.window_order[0]);
    assert(window_manager_set_window_insertion(sm, back, STACK) == WINDOW_OP_ERROR_SUCCESS);
    assert(left.insertion_point == prior.window_order[0] && left.root->insert_dir == STACK);
    g_mouse_state.feedback_node = left.root;
    assert(window_manager_set_window_insertion(sm, back, STACK) == WINDOW_OP_ERROR_SUCCESS);
    assert(!left.insertion_point && !left.root->insert_dir && !g_mouse_state.feedback_node);
    assert(left.root->window_count == 2);
    assert(!memcmp(left.root->window_order, prior.window_order, sizeof prior.window_order));
    assert(!memcmp(left.root->window_list, prior.window_list, sizeof prior.window_list));
    check_tree(true);
    for (unsigned i=0; i<diag_snapshot.views; ++i) assert(!diag_snapshot.v[i].insertion_point);
    for (unsigned i=0; i<diag_snapshot.nodes; ++i)
        assert(!diag_snapshot.n[i].feedback_id && !diag_snapshot.n[i].insert_dir);
    // Temporary drag feedback must not be consumed as an explicit command.
    insert_feedback_preview(left.root, STACK);
    assert(g_mouse_state.feedback_node == left.root);
    assert(window_manager_set_window_insertion(sm, back, STACK) == WINDOW_OP_ERROR_SUCCESS);
    assert(left.insertion_point == prior.window_order[0] && left.root->insert_dir == STACK);
    assert(!g_mouse_state.feedback_node);
    insert_feedback_preview(left.root, DIR_EAST);
    assert(!g_mouse_state.feedback_node && left.root->insert_dir == STACK);
    insert_feedback_preview(right.root, DIR_EAST);
    assert(g_mouse_state.feedback_node == right.root && g_mouse_state.feedback_dir == DIR_EAST);
    mouse_cancel_gesture(&g_mouse_state);
    assert(!g_mouse_state.feedback_node && !g_mouse_state.feedback_dir);
    assert(left.insertion_point == prior.window_order[0] && left.root->insert_dir == STACK);
    assert(window_manager_set_window_insertion(sm, back, STACK) == WINDOW_OP_ERROR_SUCCESS);
    assert(!left.insertion_point && !left.root->insert_dir);
    insert_feedback_preview(left.root, STACK);
    assert(!left.root->insert_dir && !left.insertion_point);
    insert_feedback_preview(right.root, DIR_WEST);
    assert(g_mouse_state.feedback_node == right.root && !left.root->insert_dir);
    insert_feedback_preview(right.root, 0);
    assert(!g_mouse_state.feedback_node && !right.root->insert_dir);
    for (stage=0; stage<=4; ++stage) {
        insert_feedback_preview(left.root, DIR_WEST);
        assert(!regions && !left.root->feedback_window.id && !left.root->feedback_window.context);
        assert(released==(stage==4) && contexts==released);
        insert_feedback_preview(NULL, 0);
        assert(!g_mouse_state.feedback_node && !g_mouse_state.feedback_dir);
    }
    stage=0;
    check_tree(true);
    uint32_t list[] = {a.id,b.id};
    window_manager_check_for_windows_on_space(wm, &left, list, 2);
    assert(window_node_is_leaf(left.root) && left.root->window_count == 2);
    window_manager_remove_managed_window(wm, a.id);
    check_tree(false);
    window_manager_check_for_windows_on_space(wm, &left, list, 2);
    assert(window_node_is_leaf(left.root) && left.root->window_count == 2);
    check_tree(true);

    left.insertion_point = b.id;
    right.insertion_point = c.id;
    table_remove(&wm->window, &b.id);
    assert(window_manager_swap_window(sm, wm, &a, &c) == WINDOW_OP_ERROR_INVALID_SRC_NODE);
    assert(!moves);
    table_add(&wm->window, &b.id, &b);
    // Same-stack swaps do not require any cross-Space registration.
    assert(window_manager_swap_window(sm, wm, &a, &b) == WINDOW_OP_ERROR_SUCCESS);
    assert(window_manager_swap_window(sm, wm, &a, &b) == WINDOW_OP_ERROR_SUCCESS);
    assert(!moves && !probes);
    check_tree(true);

    struct application app = {.pid=901,.reconcile_generation=12};
    table_add(&wm->application,&app.pid,&app);
    register_member(&a,&app);
    register_member(&b,&app);
    register_member(&c,&app);
    b.id_ptr = NULL;
    assert(window_manager_swap_window(sm, wm, &a, &c) == WINDOW_OP_ERROR_SPACE_UNCONFIRMED);
    assert(!moves && !probes && left.insertion_point==b.id && right.insertion_point==c.id);
    b.id_ptr = &b.id;
    check_tree(true);
    delayed = a.id;
    assert(window_manager_swap_window(sm, wm, &a, &c) == WINDOW_OP_ERROR_SPACE_UNCONFIRMED);
    assert(batches==1 && moves==2 && probes==1 && locations[c.id]==right.sid);
    assert(left.insertion_point==b.id && right.insertion_point==c.id);
    check_tree(true);
    locations[b.id] = left.sid;
    delayed = moves = batches = probes = 0;
    assert(window_manager_swap_window(sm, wm, &a, &c) == WINDOW_OP_ERROR_SUCCESS);
    assert(moves == 3 && batches == 2 && !probes);
    assert(left.insertion_point == c.id && right.insertion_point == a.id);
    assert(window_manager_find_managed_window(wm, &b) == &right);
    check_tree(true);

    membership_count = 2;
    assert(window_manager_warp_window(sm, wm, &c, &a) == WINDOW_OP_ERROR_SPACE_UNCONFIRMED);
    assert(moves == 3);
    membership_count = 1;
    partial = 1;
    assert(window_manager_warp_window(sm, wm, &c, &a) == WINDOW_OP_ERROR_SPACE_UNCONFIRMED);
    assert(moves == 4 && probes == 1 && locations[c.id] == right.sid && left.root->window_count == 1);
    check_tree(true);
    locations[c.id] = left.sid;
    partial = probes = 0;
    moves = 3;
    delayed = c.id;
    assert(window_manager_warp_window(sm, wm, &c, &a) == WINDOW_OP_ERROR_SPACE_UNCONFIRMED);
    assert(moves == 4 && probes == 1 && left.root->window_count == 1);
    check_tree(true);
    delayed = 0;
    assert(window_manager_warp_window(sm, wm, &c, &a) == WINDOW_OP_ERROR_SUCCESS);
    assert(moves == 5 && !left.root->window_count);
    assert(window_manager_find_managed_window(wm, &c) == &right);
    check_tree(true);

    // A duplicate leaf and a map-only entry must both be detected.
    left.root->window_list[0] = left.root->window_order[0] = a.id;
    left.root->window_count = 1;
    check_tree(false);
    left.root->window_count = 0;
    struct window_node *leaf = view_find_window_node(&right,c.id);
    leaf->window_count = 0;
    check_tree(false);
    leaf->window_count = 1;
    check_tree(true);

    uint32_t orphan = 120;
    table_add(&wm->managed_window, &orphan, &left);
    check_tree(false);
    table_remove(&wm->managed_window, &orphan);
    check_tree(true);

    struct window more[NODE_MAX_WINDOW_COUNT] = {0};
    left.layout = VIEW_STACK;
    for (unsigned i = 0; i < NODE_MAX_WINDOW_COUNT; ++i) {
        more[i].id = 10+i;
        register_member(&more[i],&app);
        locations[10+i] = left.sid;
        table_add(&wm->window, &more[i].id, &more[i]);
        assert(view_add_window_node(&left, &more[i]));
        assert(window_manager_add_managed_window(wm, &more[i], &left));
    }
    assert(!view_add_window_node(&left, &a));
    assert(window_manager_send_window_to_space(sm, wm, &a, left.sid, false) == WINDOW_OP_ERROR_MAX_STACK);
    assert(moves == 5 && window_manager_find_managed_window(wm, &a) == &right);
    check_tree(true);
    locations[a.id] = left.sid;
    window_manager_check_for_windows_on_space(wm, &left, &a.id, 1);
    assert(window_manager_find_managed_window(wm, &a) == &right);
    locations[a.id] = right.sid;
    left.layout = VIEW_BSP;
    left.insertion_point = more[0].id;
    left.root->insert_dir = STACK;
    assert(window_manager_warp_window(sm, wm, &a, &more[0]) == WINDOW_OP_ERROR_MAX_STACK);
    assert(moves == 5 && left.insertion_point == more[0].id);
    check_tree(true);
    more[NODE_MAX_WINDOW_COUNT-1].event_token = 0;
    assert(window_manager_swap_window(sm, wm, &a, &more[0]) == WINDOW_OP_ERROR_SPACE_UNCONFIRMED);
    assert(moves == 5 && probes == 1 && left.insertion_point == more[0].id);
    register_member(&more[NODE_MAX_WINDOW_COUNT-1],&app);
    check_tree(true);
    delayed = more[0].id;
    assert(window_manager_swap_window(sm, wm, &a, &more[0]) == WINDOW_OP_ERROR_SPACE_UNCONFIRMED);
    assert(moves == 5 + NODE_MAX_WINDOW_COUNT + 2 && probes == 2);
    assert(left.insertion_point == more[0].id && left.root->window_count == NODE_MAX_WINDOW_COUNT);
    check_tree(true);
    view_destroy(&left);
    view_destroy(&right);
    table_free(&wm->application);
    table_free(&wm->managed_window);
    table_free(&wm->window);
    table_free(&sm->view);
    return 0;
}
