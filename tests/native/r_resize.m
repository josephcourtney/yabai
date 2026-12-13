#include <assert.h>
#include <stdint.h>
#include <string.h>
static uint64_t clock_ns, locations[4], source_sid = 23;
static int apply_refresh;
static int height_shift, drift, unsafe_writes, multi;
static uint32_t display = 1;
static int unreadable, reads, writes, animations, renders, waits, grabbed, visible, overlay_available, reject_position;
unsigned char __src_osax_payload[1], __src_osax_loader[1];
unsigned int __src_osax_payload_len, __src_osax_loader_len;
#include "manifest.m"

static struct window windows[4];
static struct application app = {.name = "resize"};
static struct window_node root, left, upper, lower, right;
static struct view view;

static void leaf(struct window_node *node, struct window_node *parent, int id)
{
    *node = (struct window_node){.parent = parent, .window_count = 1,
        .window_list = {id}, .window_order = {id}};
    windows[id] = (struct window){.id = id, .id_ptr = &windows[id].id, .application = &app,
                                  .flags = WINDOW_RESIZABLE | WINDOW_MOVABLE, .event_token = (UINT64_C(1) << 32) | id};
    table_add(&g_window_manager.window, &windows[id].id, &windows[id]);
    table_add(&g_window_manager.managed_window, &windows[id].id, &view);
}

static void setup(void)
{
    height_shift = 0;
    ts_reset();
    g_mouse_state = (struct mouse_state){0};
    mouse_state_init(&g_mouse_state);
    g_mission_control_mode = MISSION_CONTROL_MODE_INACTIVE;
    visible = overlay_available = grabbed = 1;
    unreadable = reads = writes = animations = renders = waits = reject_position = 0;
    root = (struct window_node){.left=&left, .right=&right, .ratio=0.5f, .split=SPLIT_Y};
    left = (struct window_node){.parent=&root, .left=&upper, .right=&lower, .ratio=0.5f, .split=SPLIT_X};
    leaf(&upper, &left, 1);
    leaf(&lower, &left, 2);
    leaf(&right, &root, 3);
    view = (struct view){.sid=23, .layout=VIEW_BSP, .root=&root, .flags=VIEW_ENABLE_PADDING | VIEW_ENABLE_GAP,
                        .left_padding=10, .right_padding=10, .top_padding=10, .bottom_padding=10, .window_gap=10};
    view_update(&view);
    view_clear_flag(&view, VIEW_IS_DIRTY);
    struct window_node *nodes[] = {NULL, &upper, &lower, &right};
    for (int i=1; i<=3; ++i) {
        locations[i] = source_sid;
        struct area a = nodes[i]->area;
        actual[i] = windows[i].frame = CGRectMake(a.x, a.y, a.w, a.h);
    }
    clock_ns = UINT64_C(1) << 50;
}

static void send_sample(void (*handler)(void *, int), CGFloat x, CGFloat y)
{
    sample = CGPointMake(x,y);
    handler((void *)CFDataCreate(NULL, NULL, 0), MOUSE_MOD_FN);
}
#define down(x,y) send_sample(EVENT_HANDLER_MOUSE_DOWN,x,y)
#define drag(x,y) send_sample(EVENT_HANDLER_MOUSE_DRAGGED,x,y)
#define up(x,y) send_sample(EVENT_HANDLER_MOUSE_UP,x,y)

static void cadence(void)
{
    setup();
    down(500,400);
    drag(510,410);
    assert(writes && root.ratio > 0.5f && left.ratio > 0.5f);
    int first = writes;
    uint64_t start = clock_ns;
    clock_ns = start - 1;
    drag(520,420);
    assert(writes == first);
    clock_ns = start + 32999999;
    drag(520,420);
    assert(writes == first);
    ++clock_ns;
    drag(520,420);
    assert(writes > first);
    assert(!animations && !reads && windows[1].live_resize_has_request);
    assert(CGRectGetMaxX(actual[3]) == 1010 && CGRectGetMaxY(actual[2]) == 810);
    up(520,420);
    assert(!windows[1].live_resize_has_request && !g_mouse_state.window);
    setup();
    g_mouse_state.bsp_live_resize = false;
    down(500,400);
    drag(515,410);
    first = writes;
    assert(first && root.ratio == 0.5f && left.ratio == 0.5f);
    clock_ns += 15999999;
    drag(530,420);
    assert(writes == first);
    ++clock_ns;
    drag(530,420);
    assert(writes > first);
    windows[1].frame = actual[1]; // emulate notification before the release
    up(500,400);
    assert(animations && root.ratio > 0.5f);
}

static void restart(void)
{
    setup();
    down(500,400);
    drag(520,400);
    up(520,400);
    int first = writes;
    assert(first);
    ++clock_ns;
    down(500,400);
    drag(520,400);
    assert(writes > first && g_mouse_state.resize_applied);
    up(520,400);
}

static void mission(void)
{
    setup();
    down(500,400);
    drag(515,425);
    assert(windows[1].live_resize_has_request);
    int before = writes;
    assert(mission_control_begin(MISSION_CONTROL_MODE_SHOW_ALL_WINDOWS));
    assert(!g_mouse_state.window && !windows[1].live_resize_has_request);
    up(515,425);
    assert(!g_mouse_state.window && g_mouse_state.current_action == MOUSE_MODE_NONE);
    assert(!windows[1].live_resize_has_request && !g_mouse_state.resize_applied);
    assert(writes == before && !animations);
    g_mission_control_mode = MISSION_CONTROL_MODE_INACTIVE;
    down(500,400);
    assert(g_mouse_state.current_action == MOUSE_MODE_RESIZE);
    up(500,400);
    setup();
    g_mouse_state.action2 = MOUSE_MODE_MOVE;
    down(500,400);
    assert(mouse_is_active_move(&g_mouse_state, &windows[1]));
    g_mission_control_mode = MISSION_CONTROL_MODE_SHOW;
    up(600,450);
    assert(!g_mouse_state.window && g_mouse_state.current_action == MOUSE_MODE_NONE);
    assert(!writes && !animations && !reads);
}

static void resize(void)
{
    setup();
    down(500,400);
    up(500,400);
    assert(!reads && !writes && !animations);
    down(15,15);
    drag(5,5); // no split above or left
    assert(!writes && !g_mouse_state.resize_applied);
    up(5,5);
    assert(!animations && root.ratio == 0.5f && left.ratio == 0.5f);
    setup();
    windows[3].live_resize_minimum.width = 455;
    down(500,400);
    drag(850,400);
    assert(right.area.w >= 455 && right.area.x + right.area.w == 1010);
    assert(left.ratio == 0.5f && !animations);
    up(850,400);
    setup();
    window_clear_flag(&windows[3], WINDOW_RESIZABLE);
    down(500,400);
    drag(850,400);
    assert(right.area.w == 495 && !writes);
    up(850,400);
    setup();
    visible = false;
    down(500,400);
    drag(510,410);
    assert(view_is_dirty(&view) && !writes);
    up(510,410);
}

static void preview(void)
{
    for (int which = 0; which < 7; ++which) {
        setup();
        g_mouse_state.bsp_resize_preview = true;
        if (which == 0) overlay_available = false;
        if (which == 1) upper.zoom = &root;
        if (which == 2) visible = false;
        down(500,400);
        drag(530,420);
        assert(!writes && !reads && !animations && root.ratio == 0.5f && left.ratio == 0.5f);
        if (which <= 2) {
            assert(!g_mouse_state.window && !renders);
        } else {
            assert(g_mouse_state.preview_resize_active && renders == 1);
            assert(g_bsp_resize_preview.shadow.root->ratio > 0.5f);
        }
        if (which == 3) view.window_gap++;
        if (which == 4) assert(mission_control_begin(MISSION_CONTROL_MODE_SHOW));
        if (which == 5) reject_position = 1;
        up(530,420);
        assert(!g_mouse_state.window && !g_bsp_resize_preview.active && !animations);
        if (which < 5) assert(!writes && !reads && root.ratio == 0.5f);
        if (which == 5) {
            assert(writes && reads && waits && root.ratio == 0.5f && left.ratio == 0.5f);
            assert(CGRectGetWidth(actual[3]) == 495 && CGRectGetHeight(actual[2]) == 395);
        }
        if (which == 6) {
            assert(writes && reads && waits && root.ratio > 0.5f && left.ratio > 0.5f);
            assert(CGRectGetMaxX(actual[3]) == 1010 && CGRectGetMaxY(actual[2]) == 810);
        }
    }
}

static void release_sample(bool previewing, bool classic, bool floating)
{
    setup();
    if (floating) table_remove(&g_window_manager.managed_window, &windows[1].id);
    g_mouse_state.bsp_resize_preview = previewing;
    g_mouse_state.bsp_live_resize = !classic;
    down(500,400);
    drag(510,410);
    int first = writes;
    assert(previewing ? !first && renders == 1 : first > 0);
    ++clock_ns;
    drag(520,415);
    drag(525,418);
    assert(writes == first); // coalesced or multiple throttled samples
    up(530,420); // release is authoritative for the withheld displacement
    if (floating || classic) {
        // The synthetic client never posts a frame notification.
        assert(actual[1].size.width == 525 && actual[1].size.height == 415);
        assert(writes == first + 2);
        if (floating) assert(!animations && !reads && root.ratio == 0.5f);
        else assert(animations && reads && root.ratio > 0.52f);
    } else {
        assert(fabsf(root.ratio - 0.53f) < 0.0001f);
        assert(fabsf(left.ratio - 0.525f) < 0.0001f);
        assert(writes > first && !animations);
        assert(CGRectGetMaxX(actual[3]) == 1010 && CGRectGetMaxY(actual[2]) == 810);
    }
    first = writes;
    up(550,440);
    assert(writes == first && !g_mouse_state.window);
}

static void release_guards(void)
{
    for (int which = 0; which < 14; ++which) {
        setup();
        down(500,400);
        drag(510,410);
        ++clock_ns;
        drag(525,420);
        int x = 525, y = 420;
        switch (which) {
        case 0: x = 510; y = 410; break;  // no remaining delta
        case 1: x = 511; y = 411; break;  // threshold
        case 2: ++diag_epoch; break;
        case 3: ++windows[1].event_token; break;
        case 4: view.sid++; break;
        case 5: view.layout = VIEW_STACK; break;
        case 6: g_mouse_state.bsp_live_resize = false; break;
        case 7: table_remove(&g_window_manager.managed_window, &windows[1].id); break;
        case 8: visible = false; break;
        case 9: assert(mission_control_begin(MISSION_CONTROL_MODE_SHOW)); break;
        case 10: clock_ns += 33000000; drag(525,420); break; // later accepted sample consumed it
        case 11: locations[1] += UINT64_C(1) << 32; break;
        case 12: view_clear_flag(&view, VIEW_IS_VALID); break;
        case 13: windows[1].id_ptr = NULL; break;
        }
        int first = writes;
        float ratio = root.ratio;
        up(x,y);
        assert(!g_mouse_state.window && writes == first && !animations && root.ratio == ratio);
    }
    setup();
    down(500,400);
    drag(530,420);
    ++clock_ns;
    drag(500,400);
    up(500,400);
    assert(fabsf(root.ratio - 0.5f) < 0.0001f && fabsf(left.ratio - 0.5f) < 0.0001f);
    assert(!animations);
}

static void release_classic_guards(void)
{
    setup();
    g_mouse_state.bsp_live_resize = false;
    down(500,400);
    drag(510,410);
    windows[1].frame = actual[1];
    ++clock_ns;
    drag(530,420);
    unreadable = 1;
    up(530,420);
    assert(reads && !animations && root.ratio == 0.5f && left.ratio == 0.5f);
    setup();
    g_mouse_state.bsp_live_resize = false;
    down(500,400);
    drag(510,410);
    windows[1].frame = actual[1];
    int first = writes;
    ++clock_ns;
    drag(530,420);
    up(510,410);
    assert(writes == first && !reads && animations == 1);
}

static void transfer(void)
{
    setup();
    struct window_manager *wm = &g_window_manager;
    struct space_manager *sm = &g_space_manager;
    table_init(&sm->view, 8, hash_view, compare_view);
    table_add(&sm->view, &view.sid, &view);
    wm->window_animation_duration = 0.5f;
    actual[1].size.width -= 8;
    window_manager_reconcile_stale_bsp_geometry(sm, wm);
    assert(!animations && reads == 3);
    actual[1].size.width -= 100;
    g_mouse_state.window = &windows[1];
    g_mouse_state.current_action = MOUSE_MODE_MOVE;
    window_manager_reconcile_stale_bsp_geometry(sm, wm);
    assert(!animations);
    g_mouse_state.current_action = MOUSE_MODE_NONE;
    // The first undersized leaf cannot authorize writes to another leaf
    // that moved, disappeared, or is under an active gesture.
    locations[3] += UINT64_C(1)<<32;
    window_manager_reconcile_stale_bsp_geometry(sm, wm);
    assert(!animations);
    locations[3] = 0;
    window_manager_reconcile_stale_bsp_geometry(sm, wm);
    assert(!animations);
    locations[3] = source_sid;
    windows[3].id_ptr = NULL;
    window_manager_reconcile_stale_bsp_geometry(sm, wm);
    assert(!animations);
    windows[3].id_ptr = &windows[3].id;
    g_mouse_state.window = &windows[3];
    g_mouse_state.current_action = MOUSE_MODE_RESIZE;
    window_manager_reconcile_stale_bsp_geometry(sm, wm);
    assert(!animations);
    g_mouse_state.current_action = MOUSE_MODE_NONE;
    visible = 0;
    window_manager_reconcile_stale_bsp_geometry(sm, wm);
    assert(!animations && view_is_dirty(&view));
    visible = 1;
    window_manager_reconcile_stale_bsp_geometry(sm, wm);
    assert(!view_is_dirty(&view));
    assert(animations == 1 && wm->window_animation_duration == 0.5f);
    actual[1].size.width += 300;
    window_manager_reconcile_stale_bsp_geometry(sm, wm);
    assert(animations == 1);

    for (int shown = 0; shown < 2; ++shown) {
        setup();
        visible = shown;
        struct window_node src = {.window_count=2, .window_list={1,2}, .window_order={1,2}};
        struct window_node dst = {0};
        view.root = &src;
        view.layout = VIEW_STACK;
        struct view target = {.layout=VIEW_STACK, .root=&dst, .sid=UINT64_C(0x100000017)};
        table_remove(&wm->managed_window, &windows[3].id);
        table_remove(&wm->managed_window, &windows[1].id);
        table_add(&wm->managed_window, &windows[1].id, &view);
        g_mouse_state.current_action = MOUSE_MODE_MOVE;
        g_mouse_state.window = &windows[1];
        locations[1] = target.sid;
        window_manager_validate_windows_on_space(wm, &view, &windows[2].id, 1);
        window_manager_check_for_windows_on_space(wm, &target, &windows[1].id, 1);
        assert(window_manager_find_managed_window(wm, &windows[1]) == &view);
        assert(!animations && src.window_count == 2 && !dst.window_count);
        g_mouse_state.current_action = MOUSE_MODE_NONE;
        locations[1] = source_sid;
        window_manager_check_for_windows_on_space(wm, &target, &windows[1].id, 1);
        assert(!animations && src.window_count == 2 && !dst.window_count);
        locations[1] = target.sid;
        window_manager_check_for_windows_on_space(wm, &target, &windows[1].id, 1);
        assert(animations == shown && view_is_dirty(&view) == !shown);
        assert(src.window_count == 1 && dst.window_count == 1 && view_is_dirty(&target));
        assert(window_manager_find_managed_window(wm, &windows[1]) == &target);
        table_remove(&wm->managed_window, &windows[1].id);
    }
}

static void fractional_drag(bool preview, bool floating)
{
    for (int sign = -1; sign <= 1; sign += 2) {
        for (int vertical = 0; vertical <= 1; ++vertical) {
            setup();
            if (floating) table_remove(&g_window_manager.managed_window, &windows[1].id);
            g_mouse_state.bsp_resize_preview = preview;
            int dx = vertical ? 0 : sign * 80;
            int dy = vertical ? sign * 80 : 0;
            down(500,400);
            for (int i = 1; i <= 20; ++i) {
                clock_ns += 40 * NSEC_PER_MSEC;
                double t = i / 20.0;
                double fraction = t * t * (3 - 2*t);
                if (floating) windows[1].frame = actual[1];
                drag(500 + dx * fraction, 400 + dy * fraction);
            }
            if (preview) assert(!writes && renders && root.ratio == .5f && left.ratio == .5f);
            up(500 + dx,400 + dy);
            if (floating) {
                assert(actual[1].size.width == 495 + dx && actual[1].size.height == 395 + dy);
            } else {
                assert(fabsf(root.ratio - (.5f + dx/1000.f)) < .0001f);
                assert(fabsf(left.ratio - (.5f + dy/800.f)) < .0001f);
            }
        }
    }
}

static void bounds_shift(bool preview)
{
    setup();
    g_mouse_state.bsp_resize_preview = preview;
    down(500,400);
    height_shift = 2;
    drag(530,400);
    up(530,400);
    assert(fabsf(root.ratio - .53f) < .0001f);
    assert(root.area.h == 800 && CGRectGetMaxY(actual[2]) == 810);
    view_update(&view);
    assert(root.area.h == 802);
}

static void resize_controls(void)
{
    setup();
    down(500,400);
    drag(501.9,398.1);
    drag(NAN,400);
    drag(1e100,400);
    assert(!writes && !g_mouse_state.resize_applied);
    view_clear_flag(&view, VIEW_IS_VALID);
    drag(530,400);
    assert(!writes && !g_mouse_state.window && view_is_invalid(&view));
    up(530,400);

    setup();
    g_mouse_state.bsp_live_resize = false;
    down(500,400);
    height_shift = 2;
    drag(530,400);
    windows[1].frame = actual[1];
    up(530,400);
    assert(animations && root.area.h == 800 && fabsf(root.ratio - .53f) < .0001f);
    assert(window_manager_resize_window_relative(&g_window_manager, &windows[1],
               HANDLE_RIGHT, 10, 0, RESIZE_COMMAND) == WINDOW_OP_ERROR_SUCCESS);
    assert(root.area.h == 802 && fabsf(root.ratio - .54f) < .0001f);
}

static void native_resize_invalidated(void)
{
    setup();
    // An unmodified client resize bypasses the modifier resize session.
    sample = CGPointMake(505,400);
    EVENT_HANDLER_MOUSE_DOWN((void *)CFDataCreate(NULL,NULL,0), 0);
    assert(g_mouse_state.window == &windows[1] && g_mouse_state.current_action == MOUSE_MODE_NONE);
    actual[1].size.width += 30;
    windows[1].frame = actual[1];
    view_clear_flag(&view, VIEW_IS_VALID);
    height_shift = 2;
    sample.x += 30;
    EVENT_HANDLER_MOUSE_UP((void *)CFDataCreate(NULL,NULL,0), 0);
    assert(!g_mouse_state.window && view_is_invalid(&view));
    assert(!animations && !writes && root.ratio == .5f && actual[1].size.width == 525);

    // Reproduce the next visible refresh with a synchronous frame sink.
    apply_refresh = 1;
    view_update(&view);
    assert(view_is_dirty(&view) && root.area.h == 802);
    view_flush(&view);
    assert(!view_is_dirty(&view) && !view_is_invalid(&view) && animations == 1);
    assert(actual[1].size.width == 495 && CGRectGetMaxY(actual[2]) == 812);
    assert(CGRectGetMaxY(actual[3]) == 812 && CGRectGetMaxX(actual[3]) == 1010);
}

int main(int argc, char **argv)
{
    assert(argc == 2 && ts_init(1024 * 1024));
    table_init(&g_window_manager.window, 8, hash_wm, compare_wm);
    table_init(&g_window_manager.managed_window, 8, hash_wm, compare_wm);
    if (!strcmp(argv[1], "fractional")) fractional_drag(false, false);
    else if (!strcmp(argv[1], "fractional-preview")) fractional_drag(true, false);
    else if (!strcmp(argv[1], "fractional-floating")) fractional_drag(false, true);
    else if (!strcmp(argv[1], "native-invalidated")) native_resize_invalidated();
    else if (!strcmp(argv[1], "resize-controls")) resize_controls();
    else if (!strcmp(argv[1], "bounds")) bounds_shift(false);
    else if (!strcmp(argv[1], "bounds-preview")) bounds_shift(true);
    else if (!strcmp(argv[1], "spacing")) {
        setup();
        struct space_manager *sm = &g_space_manager;
        table_init(&sm->view,8,hash_view,compare_view);
        table_add(&sm->view,&view.sid,&view);
        assert(!space_manager_set_padding_for_space(sm,view.sid,TYPE_REL,1,2,3,INT_MAX));
        assert(view.top_padding==10 && view.bottom_padding==10 && view.left_padding==10 && view.right_padding==10);
        assert(!space_manager_set_gap_for_space(sm,view.sid,TYPE_REL,INT_MAX));
        assert(view.window_gap==10 && !writes && !animations);
        assert(space_manager_set_gap_for_space(sm,view.sid,TYPE_REL,INT_MIN));
        assert(view.window_gap==0);
        assert(space_manager_set_padding_for_space(sm,view.sid,TYPE_REL,INT_MIN,2,3,-1));
        assert(view.top_padding==0 && view.bottom_padding==12 && view.left_padding==13 && view.right_padding==9);
        view.left_padding = view.right_padding = INT_MAX;
        view.top_padding = view.bottom_padding = INT_MIN;
        view_update(&view);
        assert(isfinite(root.area.h) && (double)root.area.h>INT32_MAX && left.area.w==0);
        assert(area_distance_in_direction(&upper.area,area_max_point(upper.area),
                                          &right.area,CGPointMake(0,1e20),DIR_NORTH)==INT_MAX);
        table_free(&sm->view);
    } else if (!strcmp(argv[1], "cadence")) cadence();
    else if (!strcmp(argv[1], "restart")) restart();
    else if (!strcmp(argv[1], "mission")) mission();
    else if (!strcmp(argv[1], "resize")) resize();
    else if (!strcmp(argv[1], "preview")) preview();
    else if (!strncmp(argv[1], "preview-", 8)) {
        setup();
        g_mouse_state.bsp_resize_preview = true;
        down(500,400);
        drag(530,420);
        assert(g_mouse_state.preview_resize_active && renders==1 && !writes);
        if (!strcmp(argv[1],"preview-source")) locations[1] += UINT64_C(1)<<32;
        else if (!strcmp(argv[1],"preview-peer")) locations[3] += UINT64_C(1)<<32;
        else if (!strcmp(argv[1],"preview-token")) windows[3].event_token += UINT64_C(1)<<32;
        else if (!strcmp(argv[1],"preview-multi")) multi=3;
        else if (!strcmp(argv[1],"preview-retired")) ++view.retirement_token;
        else if (!strcmp(argv[1],"preview-invalid")) windows[3].id_ptr=NULL;
        else if (!strcmp(argv[1],"preview-nan")) actual[3].origin.x=NAN;
        else if (!strcmp(argv[1],"preview-ax")) drift=1;
        else if (!strcmp(argv[1],"preview-wait")) drift=2;
        else if (!strcmp(argv[1],"preview-final")) drift=3;
        else if (!strcmp(argv[1],"preview-expired")) drift=4;
        else assert(false);
        up(530,420);
        assert(!g_mouse_state.window && !g_bsp_resize_preview.active && !animations);
        assert(!unsafe_writes && root.ratio==0.5f && left.ratio==0.5f);
        if (drift==2 || drift==3) {
            assert(writes && waits >= (drift==2 ? 1 : 4) && view_is_dirty(&view));
            assert(locations[3]==0 && CGRectGetHeight(actual[2])==395);
        }
        else assert(!writes);
    }
    else if (!strcmp(argv[1], "transfer")) transfer();
    else if (!strcmp(argv[1], "release-live")) release_sample(false, false, false);
    else if (!strcmp(argv[1], "release-classic")) release_sample(false, true, false);
    else if (!strcmp(argv[1], "release-preview")) release_sample(true, false, false);
    else if (!strcmp(argv[1], "release-floating")) release_sample(false, false, true);
    else if (!strcmp(argv[1], "release-guards")) release_guards();
    else if (!strcmp(argv[1], "release-classic-guards")) release_classic_guards();
    else assert(false);
    return 0;
}
