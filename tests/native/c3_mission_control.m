#include <assert.h>
unsigned char __src_osax_payload[1], __src_osax_loader[1];
unsigned int __src_osax_payload_len, __src_osax_loader_len;
#include "manifest.m"

static struct event_queue_item take(enum event_type type)
{
    struct event_queue_item event;
    assert(event_queue_pop(&g_event_loop.queue, &event));
    assert(event.type == type);
    return event;
}

static void followups(uint32_t generation)
{
    for (int i = 1; i <= 3; ++i) {
        struct event_queue_item event = take(MISSION_CONTROL_RECONCILE);
        assert((uintptr_t)event.context == generation && event.param1 == i);
        EVENT_HANDLER_MISSION_CONTROL_RECONCILE(event.context, event.param1);
    }
}

int main(void)
{
    assert(event_queue_init(&g_event_loop.queue, g_event_loop.slots, EVENT_QUEUE_CAPACITY));
    g_event_loop.semaphore = dispatch_semaphore_create(0);
    g_window_manager.menubar_opacity = 1.0f;
    table_init(&g_space_manager.view, 8, hash_view, compare_view);
    void *a = (void *)UINT64_C(0x100000011);
    void *b = (void *)UINT64_C(0x200000011);
    void *ax = (void *)7;
    g_mission_control_observer.generation = (uintptr_t)ax;
    g_mission_control_observer.is_observing = true;

    test_space_type = 3;
    test_space_name = CFSTR("SpacesBarWindowController");
    EVENT_HANDLER_SLS_SPACE_CREATED(a, 0);
    assert(!test_names); // not Golden Gate
    _workspace_is_macos_version_goldengate = true;
    EVENT_HANDLER_SLS_SPACE_CREATED(a, 0);
    assert(!test_enter); // no exit subscription
    mission_control_destroy_subscribed = true;
    test_space_name = NULL;
    EVENT_HANDLER_SLS_SPACE_CREATED(a, 0);
    test_space_name = CFSTR("SpacesBarWindowControllerOther");
    EVENT_HANDLER_SLS_SPACE_CREATED(a, 0);
    EVENT_HANDLER_SLS_SPACE_DESTROYED(a, 0);
    assert(!test_enter && !test_creates && !test_destroys);

    // AX first, duplicate signal, two temporary Spaces sharing low bits.
    mission_control_notification_handler(NULL, NULL, kAXExposeShowAllWindows, ax);
    struct event_queue_item show = take(MISSION_CONTROL_SHOW_ALL_WINDOWS);
    assert(show.context == ax);
    EVENT_HANDLER_MISSION_CONTROL_SHOW_ALL_WINDOWS(show.context, 0);
    test_space_name = CFSTR("SpacesBarWindowController");
    EVENT_HANDLER_SLS_SPACE_CREATED(a, 0);
    EVENT_HANDLER_SLS_SPACE_CREATED(a, 0);
    EVENT_HANDLER_SLS_SPACE_CREATED(b, 0);
    EVENT_HANDLER_MISSION_CONTROL_EXIT(ax, 0);
    struct event_queue_item early = take(MISSION_CONTROL_CHECK_FOR_EXIT);
    EVENT_HANDLER_SLS_SPACE_DESTROYED(a, 0);
    EVENT_HANDLER_SLS_SPACE_DESTROYED(a, 0);
    assert(test_enter == 1 && !test_exit && g_mission_control_reconcile_generation == 1);
    EVENT_HANDLER_SLS_SPACE_DESTROYED(b, 0);
    EVENT_HANDLER_MISSION_CONTROL_EXIT(ax, 0);
    EVENT_HANDLER_SLS_SPACE_DESTROYED(b, 0);
    EVENT_HANDLER_MISSION_CONTROL_CHECK_FOR_EXIT(early.context, early.param1);
    assert(test_exit == 1 && test_immediate == 1 && g_mission_control_reconcile_generation == 2);
    assert(mission_control_space_known((uintptr_t)a) && mission_control_space_known((uintptr_t)b));
    assert(!test_creates && !test_destroys && !mission_control_is_active());

    // SLS first. Stale probes and stale observer exits cannot terminate it.
    EVENT_HANDLER_SLS_SPACE_CREATED(a, 0);
    EVENT_HANDLER_MISSION_CONTROL_SHOW_ALL_WINDOWS(ax, 0);
    EVENT_HANDLER_MISSION_CONTROL_EXIT((void *)6, 0);
    followups(2);
    assert(!test_followup && test_enter == 2 && mission_control_is_active());
    EVENT_HANDLER_SLS_SPACE_DESTROYED(a, 0);
    followups(4);
    assert(test_immediate == 2 && test_followup == 3 && test_exit == 2);

    // Ordinary reuse follows normal view lifetime, including destruction.
    test_space_type = 0;
    struct view *normal = calloc(1, sizeof(*normal));
    normal->sid = (uintptr_t)a;
    table_add(&g_space_manager.view, &normal->sid, normal);
    EVENT_HANDLER_SLS_SPACE_CREATED(a, 0);
    EVENT_HANDLER_SLS_SPACE_DESTROYED(a, 0);
    EVENT_HANDLER_SLS_SPACE_DESTROYED(a, 0);
    struct event_queue_item delayed = take(SPACE_RETIRE_CHECK);
    EVENT_HANDLER_SLS_SPACE_CREATED(a, 0);
    EVENT_HANDLER_SPACE_RETIRE_CHECK(delayed.context, delayed.param1);
    assert(!test_inventory_calls && !test_destroys && g_space_manager.view.count==1);
    @autoreleasepool {
        id other = @{@"id64": @((uintptr_t)b)};
        id survivor = @{@"Spaces": @[other], @"Display Identifier": @"primary"};
        test_display_failure = true;
        test_inventory = @[survivor];
        EVENT_HANDLER_SLS_SPACE_DESTROYED(a,0);
        delayed = take(SPACE_RETIRE_CHECK);
        EVENT_HANDLER_SPACE_RETIRE_CHECK(a,delayed.param1);
        assert(!test_inventory_calls && !test_destroys);
        test_display_failure = false;
        for (id snapshot in @[[NSNull null], @[], @[survivor,survivor],
                 @[@{@"Spaces": @[other], @"Display Identifier": @"other"}],
                 @[@{@"Spaces": @[], @"Display Identifier": @"primary"}],
                 @[@{@"Spaces": @[other,other], @"Display Identifier": @"primary"}],
                 @[@{@"Spaces": @[other,@{@"id64": @((uintptr_t)a)}], @"Display Identifier": @"primary"}]]) {
            test_inventory = snapshot == [NSNull null] ? nil : snapshot;
            EVENT_HANDLER_SLS_SPACE_DESTROYED(a,0);
            struct event_queue_item retry = take(SPACE_RETIRE_CHECK);
            EVENT_HANDLER_SPACE_RETIRE_CHECK(a,delayed.param1);
            assert(normal->retirement_token==(unsigned)retry.param1);
            EVENT_HANDLER_SPACE_RETIRE_CHECK(a,retry.param1);
            assert(!normal->retirement_token && !test_destroys && g_space_manager.view.count==1);
            delayed = retry;
        }
        test_inventory = @[survivor];
        EVENT_HANDLER_SLS_SPACE_DESTROYED(a,0);
        delayed = take(SPACE_RETIRE_CHECK);
        EVENT_HANDLER_SPACE_RETIRE_CHECK(a,delayed.param1);
        EVENT_HANDLER_SPACE_RETIRE_CHECK(a,delayed.param1);
        test_inventory = nil;
    }
    assert(test_creates == 2 && test_destroys == 1 && !g_space_manager.view.count);
    assert(!mission_control_space_known((uintptr_t)a));

    // AX-only desktop/front modes have no Space reconciliation.
    EVENT_HANDLER_MISSION_CONTROL_SHOW_DESKTOP((void *)6, 0);
    assert(!mission_control_is_active());
    EVENT_HANDLER_MISSION_CONTROL_SHOW_FRONT_WINDOWS(ax, 0);
    EVENT_HANDLER_MISSION_CONTROL_EXIT((void *)6, 0);
    assert(mission_control_is_active());
    EVENT_HANDLER_MISSION_CONTROL_EXIT(ax, 0);
    assert(test_enter == 3 && test_exit == 3 && test_immediate == 2);

    // Legacy fallback. A failed CG observation must not imply an exit.
    EVENT_HANDLER_MISSION_CONTROL_ENTER(NULL, 0);
    EVENT_HANDLER_MISSION_CONTROL_ENTER(NULL, 0);
    struct event_queue_item poll = take(MISSION_CONTROL_CHECK_FOR_EXIT);
    test_cg_failure = true;
    EVENT_HANDLER_MISSION_CONTROL_CHECK_FOR_EXIT(poll.context, poll.param1);
    assert(test_overlay_reads == 1 && mission_control_is_active());
    poll = take(MISSION_CONTROL_CHECK_FOR_EXIT);
    test_cg_failure = false;
    test_cg_visible = true;
    EVENT_HANDLER_MISSION_CONTROL_CHECK_FOR_EXIT(poll.context, poll.param1);
    assert(test_overlay_reads == 2 && mission_control_is_active());
    poll = take(MISSION_CONTROL_CHECK_FOR_EXIT);
    test_cg_visible = false;
    EVENT_HANDLER_MISSION_CONTROL_CHECK_FOR_EXIT(poll.context, poll.param1);
    assert(test_exit == 4 && test_overlay_reads == 3);
    followups(8);
    EVENT_HANDLER_MISSION_CONTROL_SHOW_DESKTOP(ax, 0);
    EVENT_HANDLER_MISSION_CONTROL_CHECK_FOR_EXIT(poll.context, poll.param1);
    assert(test_overlay_reads == 3 && mission_control_is_active());
    EVENT_HANDLER_MISSION_CONTROL_EXIT(ax, 0);
    assert(test_enter == 5 && test_exit == 5 && test_immediate == 3 && test_followup == 6);
    // AX reports exit but the named destruction is lost. Positive marker
    // metadata and unavailable CG both interrupt clear-sample accumulation.
    test_space_type = 3;
    EVENT_HANDLER_SLS_SPACE_CREATED(a, 0);
    EVENT_HANDLER_MISSION_CONTROL_EXIT(ax, 0);
    EVENT_HANDLER_MISSION_CONTROL_EXIT(ax, 0);
    for (int i=0; i<5; ++i) {
        poll = take(MISSION_CONTROL_CHECK_FOR_EXIT);
        test_space_type = i == 0 ? 3 : 0;
        test_cg_failure = i == 2;
        EVENT_HANDLER_MISSION_CONTROL_CHECK_FOR_EXIT(poll.context, poll.param1);
        assert(mission_control_is_active() == (i != 4));
    }
    EVENT_HANDLER_SLS_SPACE_DESTROYED(a, 0);
    assert(mc_recovered_exits == 1 && test_exit == 6);
    followups(12);
    test_space_type = 3;
    EVENT_HANDLER_SLS_SPACE_CREATED(b, 0);
    EVENT_HANDLER_MISSION_CONTROL_EXIT(ax, 0);
    for (int i=0;i<11;++i) {
        poll = take(MISSION_CONTROL_CHECK_FOR_EXIT);
        EVENT_HANDLER_MISSION_CONTROL_CHECK_FOR_EXIT(poll.context, poll.param1);
    }
    assert(mc_exit_unconfirmed == 1 && mission_control_is_active());
    EVENT_HANDLER_SLS_SPACE_DESTROYED(b, 0);
    followups(14);
    struct event_queue_item extra;
    assert(!event_queue_pop(&g_event_loop.queue, &extra));
    @autoreleasepool {
        assert(!setenv("YABAI_QUAL_REGISTRATION","1",1));
        qualification_recovery.pid=51;
        qualification_recovery.generation=8;
        qualification_recovery.suppressed_id=12;
        qualification_recovery.armed_ns=100;
        NSDictionary *valid=@{(id)kCGWindowNumber:@3,(id)kCGWindowOwnerPID:@51,(id)kCGWindowLayer:@1};
        test_cg_override=@[valid];
        r1_scan(110);
        assert(registration_recovery.complete && registration_recovery.seq==1);
        assert(registration_recovery.events[0].reason==R1_QUAL_SCAN_ABSENT);
        test_cg_override=@[valid,@"malformed"];
        r1_scan(120);
        assert(!registration_recovery.complete);
        assert(registration_recovery.seq==2 && registration_recovery.events[1].reason==R1_QUAL_SCAN_INCOMPLETE);
        test_cg_override=@[@{(id)kCGWindowLayer:@18,(id)kCGWindowOwnerName:@"Dock",(id)kCGWindowName:@42}];
        assert(space_membership_probe_dock_overlay());
        test_cg_override=@[@{(id)kCGWindowLayer:@18,(id)kCGWindowOwnerName:@"Dock",(id)kCGWindowName:@""}];
        assert(space_membership_probe_dock_overlay());
        test_cg_override=@[@{(id)kCGWindowLayer:@18,(id)kCGWindowOwnerName:@42}];
        assert(space_membership_probe_dock_overlay());
        test_cg_override=@[@{(id)kCGWindowLayer:@18,(id)kCGWindowOwnerName:@"Fixture"}];
        assert(!space_membership_probe_dock_overlay());
        test_cg_override=@"not a list";
        assert(space_membership_probe_dock_overlay());
        r1_scan(130);
        assert(!registration_recovery.complete && registration_recovery.events[2].reason==R1_QUAL_SCAN_INCOMPLETE);
        test_cg_override=nil;
        test_cg_failure=true;
        r1_scan(140);
        assert(!registration_recovery.complete && registration_recovery.events[3].reason==R1_QUAL_SCAN_INCOMPLETE);
        test_cg_failure=false;
        NSMutableArray *many=[NSMutableArray array];
        for(int i=0;i<4097;i++) [many addObject:valid];
        test_cg_override=many;
        r1_scan(150);
        assert(!registration_recovery.complete && registration_recovery.events[4].reason==R1_QUAL_SCAN_INCOMPLETE);
        test_cg_override=@[@{(id)kCGWindowNumber:@12,(id)kCGWindowOwnerPID:@51,(id)kCGWindowLayer:@1},@"bad"];
        r1_scan(160);
        assert(!registration_recovery.complete && registration_recovery.seq==6);
        assert(registration_recovery.events[5].reason==R1_QUAL_SCAN_REJECTED);
        table_init(&g_window_manager.window,8,hash_wm,compare_wm);
        test_cg_override=@[@{(id)kCGWindowNumber:@2,(id)kCGWindowOwnerPID:@51,(id)kCGWindowLayer:@0}];
        r1_scan(170);
        assert(!registration_recovery.complete && registration_recovery.events[6].reason==R1_QUAL_SCAN_INCOMPLETE);
        test_cg_override=@[@{(id)kCGWindowNumber:@0,(id)kCGWindowOwnerPID:@51,(id)kCGWindowLayer:@0}];
        r1_scan(180);
        assert(!registration_recovery.complete && registration_recovery.events[7].reason==R1_QUAL_SCAN_INCOMPLETE);
        table_free(&g_window_manager.window);
        test_cg_override=nil;
    }
    table_free(&g_space_manager.view);
    dispatch_release(g_event_loop.semaphore);
    return 0;
}
