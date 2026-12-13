// This header replaces the single event_loop.c include in the test manifest.
static CFStringRef test_space_name;
static int test_space_type, test_creates, test_destroys, test_enter, test_exit;
static int test_immediate, test_followup, test_overlay_reads, test_names;
static bool test_cg_failure, test_cg_visible;
static struct view *test_find_view(struct space_manager *sm, uint64_t sid)
{
    assert(!mission_control_space_known(sid));
    return table_find(&sm->view, &sid);
}
static CFStringRef test_copy_name(void)
{
    ++test_names;
    return test_space_name ? CFRetain(test_space_name) : NULL;
}

static id test_cg_override;
static CFArrayRef test_windows(void)
{
    ++test_overlay_reads;
    if (test_cg_override) return (CFArrayRef)CFRetain((CFTypeRef)test_cg_override);
    if (test_cg_failure) return NULL;
    if (test_cg_visible) {
        @autoreleasepool {
            return CFRetain((CFArrayRef)@[@{(id)kCGWindowOwnerName: @"Dock", (id)kCGWindowLayer: @18}]);
        }
    }
    @autoreleasepool {
        return CFRetain((CFArrayRef)@[@{(id)kCGWindowOwnerName: @"Fixture", (id)kCGWindowLayer: @0}]);
    }
}

static void test_signal(enum signal_type signal)
{
    if (signal == SIGNAL_MISSION_CONTROL_ENTER) ++test_enter;
    if (signal == SIGNAL_MISSION_CONTROL_EXIT) ++test_exit;
    if (signal == SIGNAL_SPACE_CREATED) ++test_creates;
    if (signal == SIGNAL_SPACE_DESTROYED) ++test_destroys;
}

// Execute timer callbacks immediately. They post to the real event queue.
// The fixture advances the owner explicitly, including stale callbacks.
#define dispatch_after(when, queue, work) (work)()
#define display_manager_active_display_id() 1
#define display_space_id(did) 1234
#define space_is_user(sid) true
#define space_is_visible(sid) true
#define SLSSpaceGetType(cid, sid) test_space_type
#define SLSSpaceCopyName(cid, sid) test_copy_name()
#define CGWindowListCopyWindowInfo(options, wid) test_windows()
#define space_manager_find_view(sm, sid) test_find_view(sm, sid)
#define event_signal_push(type, context) test_signal(type)
#define window_manager_correct_for_mission_control_changes(sm, wm) (++test_immediate)
#define window_manager_reconcile_visible_spaces_after_mission_control(sm, wm) (++test_followup)
static NSArray *test_inventory;
static bool test_display_failure;
static int test_inventory_calls;
static CFArrayRef test_copy_inventory(void)
{
    ++test_inventory_calls;
    return test_inventory ? CFRetain((CFArrayRef)test_inventory) : NULL;
}
#define CGGetActiveDisplayList(limit,ids,n) ((ids)[0]=42,*(n)=1,test_display_failure?kCGErrorFailure:kCGErrorSuccess)
#define display_uuid(did) ((CFStringRef)CFRetain(CFSTR("primary")))
#define SLSCopyManagedDisplaySpaces(cid) test_copy_inventory()
#include "event_loop.c"
#undef SLSCopyManagedDisplaySpaces
#undef display_uuid
#undef CGGetActiveDisplayList
#undef window_manager_reconcile_visible_spaces_after_mission_control
#undef window_manager_correct_for_mission_control_changes
#undef event_signal_push
#undef space_manager_find_view
#undef CGWindowListCopyWindowInfo
#undef SLSSpaceCopyName
#undef display_manager_active_display_id
#undef display_space_id
#undef space_is_user
#undef space_is_visible
#undef SLSSpaceGetType
#undef dispatch_after
