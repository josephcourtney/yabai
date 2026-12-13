#include <assert.h>
unsigned char __src_osax_payload[1], __src_osax_loader[1];
unsigned int __src_osax_payload_len, __src_osax_loader_len;
#include "manifest.m"

static void enqueue(int replay)
{
    event_loop_post(&g_event_loop, APPLICATION_FRONT_SWITCHED, &proc, replay);
    if (replay) event_loop_post(&g_event_loop, WINDOW_FOCUSED, (void *)win.event_token, replay);
    else {
        application_notification_handler(test_application.observer_ref,win.ref,kAXFocusedWindowChangedNotification,NULL);
        assert(__pending_window_focus);
        __pending_window_focus = false; // explicit pending case set separately
    }
}

static void dispatch_pair(int expected)
{
    gestures = assignments = notifications = warps = 0;
    struct event_queue_item item;
    assert(event_queue_pop(&g_event_loop.queue, &item) && item.type == APPLICATION_FRONT_SWITCHED);
    bool pending = __pending_window_focus;
    EVENT_HANDLER_APPLICATION_FRONT_SWITCHED(item.context, item.param1);
    assert(assignments == (pending ? 0 : expected));
    process_destroy(item.context);
    // Simulate a visible destination by the second notification. Also test
    // WINDOW_FOCUSED separately when activation had a pending AX notification.
    uint64_t before = visible_space;
    if (gestures) visible_space = membership;
    assert(event_queue_pop(&g_event_loop.queue, &item) && item.type == WINDOW_FOCUSED);
    EVENT_HANDLER_WINDOW_FOCUSED(item.context, item.param1);
    if (gestures) {
        assert(space_gesture.sid == membership);
        visible_space = membership;
        assert(!space_manager_gesture_busy());
    }
    visible_space = before;
    assert(!event_queue_pop(&g_event_loop.queue, &item));
    assert(notifications == 2 && proc.references == 1);
    assert(assignments == expected && warps == expected && gestures == 2 * expected);
}

static void command(bool display, char *tokens, bool success)
{
    int generation = space_manager_focus_generation();
    FILE *output = tmpfile();
    assert(output);
    if (display) handle_domain_display(output, (struct token){0}, tokens);
    else handle_domain_space(output, (struct token){0}, tokens);
    assert((ftell(output) == 0) == success);
    fclose(output);
    assert((generation != space_manager_focus_generation()) == success);
}

int main(void)
{
    @autoreleasepool {
        assert(event_queue_init(&g_event_loop.queue, g_event_loop.slots, EVENT_QUEUE_CAPACITY));
        g_event_loop.semaphore = dispatch_semaphore_create(0);
        win.id_ptr = &win.id;
        win.event_token = ((uintptr_t)2<<32) | win.id;
        test_application.is_observing = true;
        test_application.observer_ref = (AXObserverRef)CFArrayCreateMutable(NULL,0,NULL);
        win.ref = (AXUIElementRef)CFStringCreateMutableCopy(NULL,0,CFSTR("current"));
        AXObserverRef old = (AXObserverRef)CFArrayCreateMutable(NULL,0,NULL);
        AXUIElementRef stale = (AXUIElementRef)CFStringCreateMutableCopy(NULL,0,CFSTR("retired"));
        diag_owner = true;
        CFStringRef kinds[] = {kAXFocusedWindowChangedNotification,kAXWindowMovedNotification,
                               kAXWindowResizedNotification,kAXTitleChangedNotification};
        for (int i=0; i<4; ++i) for (int swapped=0; swapped<2; ++swapped) {
            AXObserverRef observer = swapped ? test_application.observer_ref : old;
            AXUIElementRef element = swapped ? stale : win.ref;
            CFIndex observer_refs = CFGetRetainCount(observer), element_refs = CFGetRetainCount(element);
            application_notification_handler(observer,element,kinds[i],NULL);
            struct event_queue_item item;
            assert(event_queue_pop(&g_event_loop.queue,&item));
            assert(CFGetRetainCount(observer)==observer_refs+1 && CFGetRetainCount(element)==element_refs+1);
            switch (item.type) {
                case WINDOW_FOCUSED: EVENT_HANDLER_WINDOW_FOCUSED(item.context,item.param1); break;
                case WINDOW_MOVED: EVENT_HANDLER_WINDOW_MOVED(item.context,item.param1); break;
                case WINDOW_RESIZED: EVENT_HANDLER_WINDOW_RESIZED(item.context,item.param1); break;
                case WINDOW_TITLE_CHANGED: EVENT_HANDLER_WINDOW_TITLE_CHANGED(item.context,item.param1); break;
                default: abort();
            }
            assert(!notifications && !win.title_request && !__pending_window_focus);
            assert(CFGetRetainCount(observer)==observer_refs && CFGetRetainCount(element)==element_refs);
        }
        CFRelease(old);
        CFRelease(stale);
        EVENT_HANDLER_WINDOW_FOCUSED((void *)(win.event_token-(UINT64_C(1)<<32)),SPACE_FOCUS_REPLAY);
        focused_id = 72;
        EVENT_HANDLER_WINDOW_FOCUSED((void *)win.event_token,SPACE_FOCUS_REPLAY);
        focused_id = win.id;
        assert(!notifications);
        enqueue(0);
        command(false, "--focus\0" "2\0", true);
        g_space_manager.skip_window_focus_animation = true;
        dispatch_pair(0);
        enqueue(0);
        dispatch_pair(1);
        enqueue(0);
        __pending_window_focus = true;
        dispatch_pair(1);
        enqueue(SPACE_FOCUS_REPLAY);
        dispatch_pair(0);
        enqueue(0);
        command(false, "--focus\0" "2\0", false);
        sa_ok = false;
        command(false, "--focus\0" "1\0", false);
        assert(!gestures);
        sa_ok = true;
        dispatch_pair(1);
        enqueue(0);
        command(false, "--switch\0" "1\0", true);
        dispatch_pair(0);
        enqueue(0);
        command(true, "--space\0" "2\0", true);
        dispatch_pair(0);
        enqueue(0);
        command(true, "--focus\0" "2\0", true);
        dispatch_pair(0);
        display_ok = false;
        command(true, "--focus\0" "2\0", false);
        command(true, "--space\0" "2\0", false);
        display_ok = true;
        enqueue(0);
        assert(space_manager_focus_space(2) == SPACE_OP_ERROR_SUCCESS); // internal
        dispatch_pair(1);
        int stamp = space_manager_focus_generation();
        gestures = assignments = warps = 0;
#define BLOCKED(field, bad, good) do { field = (bad); space_manager_follow_focus(&win, stamp); field = (good); } while (0)
        BLOCKED(win.flags, WINDOW_STICKY, 0);
        BLOCKED(win.flags, WINDOW_MINIMIZE, 0);
        BLOCKED(win.is_eligible, false, true);
        BLOCKED(win.id_ptr, NULL, &win.id);
        BLOCKED(test_application.is_hidden, true, false);
        BLOCKED(normal_level, false, true);
        BLOCKED(membership, 0, 3);
        BLOCKED(membership, 2, 3);
        BLOCKED(membership, 4, 3);
        BLOCKED(membership, 5, 3);
        BLOCKED(visible_space, 0, 2);
        BLOCKED(animating, true, false);
        BLOCKED(allocation_failed, true, false);
        BLOCKED(front, false, true);
        BLOCKED(focused_id, 90, 71);
        BLOCKED(g_mission_control_mode, MISSION_CONTROL_MODE_SHOW, MISSION_CONTROL_MODE_INACTIVE);
        BLOCKED(g_space_manager.skip_window_focus_animation, false, true);
        assert(!assignments && !warps && !gestures);
        BLOCKED(assignment_failed, true, false);
        assert(assignments == 1 && !warps && !gestures);
        assert(!space_gesture.sid);
        gestures = assignments = warps = 0;
        uint64_t confirmed = space_gesture.confirmed;
        space_manager_follow_focus(&win,stamp);
        assert(gestures == 2 && assignments == 1 && space_gesture.sid == 3);
        space_manager_follow_focus(&win,stamp);
        assert(gestures == 2 && assignments == 1);
        space_manager_gesture_observe(1,2);
        space_manager_gesture_observe(2,3);
        assert(space_manager_gesture_busy());
        command(false, "--focus\0" "1\0", false);
        command(false, "--switch\0" "1\0", false);
        command(true, "--focus\0" "2\0", false);
        command(true, "--space\0" "2\0", false);
        assert(visible_space == 2);
        visible_space = 3;
        animating = true;
        assert(space_manager_gesture_busy());
        animating = false;
        space_manager_gesture_observe(1,3);
        assert(space_gesture.confirmed == confirmed+1 && !space_manager_gesture_busy());
        visible_space = 2;
        space_manager_follow_focus(&win,stamp);
        fake_ns += SPACE_GESTURE_NS-1;
        assert(space_manager_gesture_busy());
        ++fake_ns;
        assert(!space_manager_gesture_busy() && space_gesture.expired == 1);
        assert(space_gesture.confirmed == confirmed+1);
        horizontal_swipe_ns = fake_ns;
        space_manager_follow_focus(&win,stamp);
        assert(gestures == 4);
        fake_ns += SPACE_GESTURE_NS;
        space_manager_follow_focus(&win,stamp);
        assert(gestures == 6);
        visible_space = 3;
        assert(!space_manager_gesture_busy() && space_gesture.confirmed == confirmed+2);
        CFRelease(test_application.observer_ref);
        CFRelease(win.ref);
        dispatch_release(g_event_loop.semaphore);
    }
}
