extern struct event_loop g_event_loop;
extern volatile bool __pending_gesture;
extern volatile uint64_t __last_gesture_time;

#include <os/log.h>

// A successful exit leaves the local SuccessfulExit=false service stopped.
// Do not await the owner (it may be in an AX call), execute exit handlers,
// synthesize a click, or permit any queued effect to run after loss of AX.
static void mouse_require_accessibility(CFMachPortRef disabled_handle)
{
    if (AXIsProcessTrusted()) return;
    if (disabled_handle) CGEventTapEnable(disabled_handle, false);
    os_log_error(OS_LOG_DEFAULT, "yabai: Accessibility revoked, stopping input and window management");
    _exit(EXIT_SUCCESS);
}

// Tap thread only, or owner after join.
static void mouse_forget_input(struct mouse_state *state)
{
    if (state->consumed_event) CFRelease(state->consumed_event);
    state->consumed_event = NULL;
    state->consume_mouse_click = false;
    state->drag_detected = false;
    __atomic_store_n(&horizontal_swipe_ns, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&__pending_gesture, false, __ATOMIC_RELEASE);
}

static inline uint8_t mouse_mod_from_cgflags(uint32_t cgflags)
{
    uint8_t flags = 0;

    if ((cgflags & kCGEventFlagMaskAlternate)   == kCGEventFlagMaskAlternate)   flags |= MOUSE_MOD_ALT;
    if ((cgflags & kCGEventFlagMaskShift)       == kCGEventFlagMaskShift)       flags |= MOUSE_MOD_SHIFT;
    if ((cgflags & kCGEventFlagMaskCommand)     == kCGEventFlagMaskCommand)     flags |= MOUSE_MOD_CMD;
    if ((cgflags & kCGEventFlagMaskControl)     == kCGEventFlagMaskControl)     flags |= MOUSE_MOD_CTRL;
    if ((cgflags & kCGEventFlagMaskSecondaryFn) == kCGEventFlagMaskSecondaryFn) flags |= MOUSE_MOD_FN;

    return flags;
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wswitch"
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
static MOUSE_HANDLER(mouse_handler)
{
    struct mouse_state *mouse_state = context;

    if (__atomic_load_n(&mouse_state->stop_requested, __ATOMIC_ACQUIRE)) return event;
    int tag = (int)(mouse_state->generation << 8);
    switch (type) {
    case kCGEventTapDisabledByTimeout:
    case kCGEventTapDisabledByUserInput: {
        mouse_require_accessibility(mouse_state->handle);
        mouse_forget_input(mouse_state);
        // Order cancellation before any new clicks. Leave re-enable to the
        // owner so a concurrent teardown can never revive this handle.
        event_loop_post(&g_event_loop, MOUSE_TAP_DISABLED, NULL, mouse_state->generation);
    } break;
    case kCGEventLeftMouseDown:
    case kCGEventRightMouseDown: {
        uint8_t mod = mouse_mod_from_cgflags(CGEventGetFlags(event));
        event_loop_post(&g_event_loop, MOUSE_DOWN, (void *) CFRetain(event), tag | mod);

        if (mod == __atomic_load_n(&mouse_state->modifier, __ATOMIC_RELAXED)) {
            if (mouse_state->consumed_event) CFRelease(mouse_state->consumed_event);
            mouse_state->drag_detected = false;
            mouse_state->consume_mouse_click = true;
            mouse_state->consumed_event = (CGEventRef) CFRetain(event);
            return NULL;
        }
    } break;
    case kCGEventLeftMouseUp:
    case kCGEventRightMouseUp: {
        event_loop_post(&g_event_loop, MOUSE_UP, (void *) CFRetain(event), tag);

        if (mouse_state->consume_mouse_click && mouse_state->consumed_event &&
            CGEventGetType(mouse_state->consumed_event) + 1 == type) {
            if (!mouse_state->drag_detected) {
                CGEventTapPostEvent(proxy, mouse_state->consumed_event);
                CGEventTapPostEvent(proxy, event);
            }

            mouse_state->drag_detected = false;
            mouse_state->consume_mouse_click = false;
            CFRelease(mouse_state->consumed_event);
            mouse_state->consumed_event = NULL;
            return NULL;
        }
    } break;
    case kCGEventLeftMouseDragged:
    case kCGEventRightMouseDragged: {
        mouse_state->drag_detected = true;
        event_loop_post(&g_event_loop, MOUSE_DRAGGED, (void *) CFRetain(event), tag);
    } break;
    case kCGEventMouseMoved: {
        uint8_t mod = mouse_mod_from_cgflags(CGEventGetFlags(event));
        if (mod == __atomic_load_n(&mouse_state->modifier, __ATOMIC_RELAXED)) return event;

        event_loop_post(&g_event_loop, MOUSE_MOVED, (void *) CFRetain(event), tag | mod);
    } break;
    case /* kCGSEventDockControl */ 30: {
        int type = CGEventGetIntegerValueField(event, /* kCGEventGestureHIDType */ 110);
        if (type == /* kIOHIDEventTypeDockSwipe */ 23) {
            int motion = CGEventGetIntegerValueField(event, /* kCGEventGestureSwipeMotion */ 123);
            if (motion == /* kCGGestureMotionHorizontal */ 1) {
                int phase = CGEventGetIntegerValueField(event, /* kCGEventGesturePhase */ 132);
                if (phase == 1 || phase == 2)
                    __atomic_store_n(&horizontal_swipe_ns, diag_now(), __ATOMIC_RELEASE);
                else if (phase == 4 || phase == 8)
                    __atomic_store_n(&horizontal_swipe_ns, 0, __ATOMIC_RELEASE);
                if (phase == /* kCGSGesturePhaseBegan */ 1) {
                    __atomic_store_n(&__pending_gesture, true, __ATOMIC_RELEASE);
                } else if (phase == /* kCGSGesturePhaseEnded */ 4 || phase == /* kCGSGesturePhaseCancelled */ 8) {
                    __atomic_store_n(&__pending_gesture, false, __ATOMIC_RELEASE);
                    __atomic_store_n(&__last_gesture_time, read_os_timer(), __ATOMIC_RELEASE);
                }
            }
        }
    } break;
    }

    return event;
}
#pragma clang diagnostic pop

void mouse_window_info_populate(struct mouse_state *ms, struct mouse_window_info *info)
{
    CGRect frame = ms->window->frame;

    info->dx = frame.origin.x    - ms->window_frame.origin.x;
    info->dy = frame.origin.y    - ms->window_frame.origin.y;
    info->dw = frame.size.width  - ms->window_frame.size.width;
    info->dh = frame.size.height - ms->window_frame.size.height;

    info->changed_x = info->dx != 0.0f;
    info->changed_y = info->dy != 0.0f;
    info->changed_w = info->dw != 0.0f;
    info->changed_h = info->dh != 0.0f;

    info->changed_position = info->changed_x || info->changed_y;
    info->changed_size     = info->changed_w || info->changed_h;
}

bool mouse_gesture_moved(struct mouse_state *ms, CGPoint point)
{
    // down_location tracks the last accepted resize step, not the mouse-down point.
    if (ms->resize_applied) return true;

    double dx = fabs(point.x - ms->origin_location.x);
    double dy = fabs(point.y - ms->origin_location.y);
    return dx >= 3.0f || dy >= 3.0f;
}

bool mouse_is_active_move(struct mouse_state *ms, struct window *window)
{
    return window && ms->current_action == MOUSE_MODE_MOVE && ms->window == window;
}

enum mouse_drop_action mouse_determine_drop_action(struct mouse_state *ms, struct window_node *src_node, struct window *dst_window, CGPoint point)
{
    CGRect  f    = dst_window->frame;
    CGPoint wp   = { point.x - f.origin.x, point.y - f.origin.y };
    CGRect  c    = {{ 0.25f * f.size.width, 0.25f * f.size.height }, { 0.50f * f.size.width, 0.50f * f.size.height }};
    CGPoint t[3] = {{ 0.0f, 0.0f}, { 0.5f * f.size.width, 0.5f * f.size.height }, { f.size.width, 0.0f }};
    CGPoint r[3] = {{ f.size.width, 0.0f }, { 0.5f * f.size.width, 0.5f * f.size.height }, { f.size.width, f.size.height }};
    CGPoint b[3] = {{ f.size.width, f.size.height }, { 0.5f * f.size.width, 0.5f * f.size.height }, { 0.0f, f.size.height }};
    CGPoint l[3] = {{ 0.0f, f.size.height }, { 0.5f * f.size.width, 0.5f * f.size.height }, { 0.0f, 0.0f }};

    if ((CGRectContainsPoint(c, wp)) && (src_node->window_count == 1)) {
        return ms->drop_action == MOUSE_MODE_STACK ? MOUSE_DROP_ACTION_STACK : MOUSE_DROP_ACTION_SWAP;
    } else if (triangle_contains_point(t, wp)) {
        return MOUSE_DROP_ACTION_WARP_TOP;
    } else if (triangle_contains_point(r, wp)) {
        return MOUSE_DROP_ACTION_WARP_RIGHT;
    } else if (triangle_contains_point(b, wp)) {
        return MOUSE_DROP_ACTION_WARP_BOTTOM;
    } else if (triangle_contains_point(l, wp)) {
        return MOUSE_DROP_ACTION_WARP_LEFT;
    }

    return MOUSE_DROP_ACTION_NONE;
}

void mouse_drop_action_stack(struct window_manager *wm, struct view *src_view, struct window *src_window, struct view *dst_view, struct window *dst_window)
{
    struct window_node *dst_node = view_find_window_node(dst_view, dst_window->id);
    if (!view_stack_has_room(dst_node, src_window->id)) {
        struct window_node *src_node = view_find_window_node(src_view, src_window->id);
        if (src_node) window_node_flush(src_node);
        return;
    }
    space_manager_untile_window(src_view, src_window);
    window_manager_remove_managed_window(wm, src_window->id);

    dst_node = view_find_window_node(dst_view, dst_window->id);
    if (dst_node && view_stack_window_node(dst_node, src_window)) {
        window_manager_add_managed_window(wm, src_window, dst_view);
        window_manager_adjust_layer(src_window, LAYER_BELOW);
        scripting_addition_order_window(src_window->id, 1, dst_node->window_order[1]);

        if (dst_node->zoom) {
            window_manager_animate_window((struct window_capture) { src_window, dst_node->zoom->area.x, dst_node->zoom->area.y, dst_node->zoom->area.w, dst_node->zoom->area.h });
        } else {
            window_manager_animate_window((struct window_capture) { src_window, dst_node->area.x, dst_node->area.y, dst_node->area.w, dst_node->area.h });
        }
    }
}

void mouse_drop_action_swap(struct window_manager *wm, struct view *src_view, struct window_node *src_node, struct window *src_window, struct view *dst_view, struct window_node *dst_node, struct window *dst_window)
{
    if (!managed_stack_valid(wm, src_view, src_node) || !managed_stack_valid(wm, dst_view, dst_node)) return;
    managed_stack_swap(wm, src_view, src_node, src_window->id, dst_view, dst_node, dst_window->id);

    struct window_capture *window_list = NULL;
    window_node_capture_windows(src_node, &window_list);
    window_node_capture_windows(dst_node, &window_list);
    window_manager_animate_window_list(window_list, ts_buf_len(window_list));
}

void mouse_drop_action_warp(struct window_manager *wm, struct view *src_view, struct window_node *src_node, struct window *src_window, struct view *dst_view, struct window_node *dst_node, struct window *dst_window, enum window_node_split split, enum window_node_child child)
{
    if (!managed_stack_valid(wm, src_view, src_node) || !managed_stack_valid(wm, dst_view, dst_node)) return;
    if ((dst_view->layout == VIEW_STACK || dst_node->insert_dir == STACK) &&
        !view_stack_has_room(dst_node, src_window->id)) {
        window_node_flush(src_node);
        return;
    }
    if ((src_node->parent && dst_node->parent) &&
        (src_node->parent == dst_node->parent) &&
        (src_node->window_count == 1)) {
        if (dst_node->parent->split == split) {
            mouse_drop_action_swap(wm, src_view, src_node, src_window, dst_view, dst_node, dst_window);
            return;
        } else {
            dst_node->parent->split = split;
            dst_node->parent->child = child;
        }
    } else {
        dst_node->split = split;
        dst_node->child = child;
    }

    struct window_node *src_node_rm = view_remove_window_node(src_view, src_window);
    window_manager_remove_managed_window(wm, src_window->id);
    window_manager_purify_window(wm, src_window);

    struct window_node *src_node_add = view_add_window_node_with_insertion_point(dst_view, src_window, dst_window->id);
    window_manager_add_managed_window(wm, src_window, dst_view);

    struct window_capture *window_list = NULL;

    if (src_node_rm) {
        window_node_capture_windows(src_node_rm, &window_list);
    }

    if (src_node_add && src_node_rm != src_node_add && src_node_rm != src_node_add->parent) {
        window_node_capture_windows(src_node_add, &window_list);
    }

    window_manager_animate_window_list(window_list, ts_buf_len(window_list));
}

void mouse_drop_no_target(struct space_manager *sm, struct window_manager *wm, struct view *src_view, struct view *dst_view, struct window *window, struct window_node *node)
{
    if (src_view->sid == dst_view->sid || !dst_view->sid ||
        (dst_view->layout == VIEW_STACK && !view_stack_has_room(dst_view->root, window->id))) {
        window_node_flush(node);
    } else {
        space_manager_untile_window(src_view, window);
        window_manager_remove_managed_window(wm, window->id);
        window_manager_purify_window(wm, window);

        struct view *view = space_manager_tile_window_on_space(sm, window, dst_view->sid);
        window_manager_add_managed_window(wm, window, view);
    }
}

void mouse_drop_try_adjust_bsp_grid(struct window_manager *wm, struct view *view, struct window *window, struct mouse_window_info *info)
{
    bool success = true;

    if (view->layout != VIEW_BSP) {
        success = false;
        goto end;
    }

    if (info->changed_position) {
        uint8_t direction = 0;
        if (info->changed_x) direction |= HANDLE_LEFT;
        if (info->changed_y) direction |= HANDLE_TOP;
        if (window_manager_resize_window_relative(wm, window, direction, info->dx, info->dy, RESIZE_CLASSIC) == WINDOW_OP_ERROR_INVALID_DST_NODE) {
            success = false;
        }
    }

    if (info->changed_size) {
        uint8_t direction = 0;
        if (info->changed_w && !info->changed_x) direction |= HANDLE_RIGHT;
        if (info->changed_h && !info->changed_y) direction |= HANDLE_BOTTOM;
        if (window_manager_resize_window_relative(wm, window, direction, info->dw, info->dh, RESIZE_CLASSIC) == WINDOW_OP_ERROR_INVALID_DST_NODE) {
            success = false;
        }
    }

end:
    if (!success) {
        struct window_node *node = view_find_window_node(view, window->id);
        if (node) window_node_flush(node);
    }
}

void mouse_state_init(struct mouse_state *state)
{
    state->modifier    = MOUSE_MOD_FN;
    state->action1     = MOUSE_MODE_MOVE;
    state->action2     = MOUSE_MODE_RESIZE;
    state->drop_action = MOUSE_MODE_SWAP;
    state->bsp_live_resize = true;
    state->bsp_resize_preview = false;
}

static void *mouse_handler_thread(void *context)
{
    struct mouse_state *mouse_state = context;

    // Own the runloop through the complete thread lifecycle, including teardown.
    mouse_state->runloop = (CFRunLoopRef) CFRetain(CFRunLoopGetCurrent());
    CFRunLoopAddSource(mouse_state->runloop, mouse_state->runloop_source, kCFRunLoopCommonModes);
    dispatch_semaphore_signal(mouse_state->ready);

    // A bounded runloop iteration also handles shutdown requested immediately
    // after the ready handshake, before the first CFRunLoopRunInMode starts.
    while (!__atomic_load_n(&mouse_state->stop_requested, __ATOMIC_ACQUIRE)) {
        SInt32 result = CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.25, false);
        if (result == kCFRunLoopRunFinished &&
            !__atomic_load_n(&mouse_state->stop_requested, __ATOMIC_ACQUIRE)) {
            // An invalidated source may disappear without a disabled event.
            __atomic_store_n(&mouse_state->thread_failed, true, __ATOMIC_RELEASE);
            event_loop_post(&g_event_loop, MOUSE_TAP_DISABLED, NULL, mouse_state->generation);
            break;
        }
    }
    CFRunLoopRemoveSource(mouse_state->runloop, mouse_state->runloop_source, kCFRunLoopCommonModes);
    return NULL;
}

static void mouse_handler_disconnect(struct mouse_state *state, bool ready);
static bool mouse_handler_create(struct mouse_state *mouse_state, uint32_t mask)
{
    mouse_state->handle = CGEventTapCreate(kCGHIDEventTap, kCGHeadInsertEventTap, kCGEventTapOptionDefault, mask, mouse_handler, mouse_state);
    if (!mouse_state->handle) return false;

    if (!CGEventTapIsEnabled(mouse_state->handle)) {
        CFMachPortInvalidate(mouse_state->handle);
        CFRelease(mouse_state->handle);
        mouse_state->handle = NULL;
        return false;
    }

    mouse_state->runloop_source = CFMachPortCreateRunLoopSource(NULL, mouse_state->handle, 0);
    if (!mouse_state->runloop_source) {
        CFMachPortInvalidate(mouse_state->handle);
        CFRelease(mouse_state->handle);
        mouse_state->handle = NULL;
        return false;
    }

    mouse_state->ready = dispatch_semaphore_create(0);
    if (!mouse_state->ready) {
        CFRelease(mouse_state->runloop_source);
        CFMachPortInvalidate(mouse_state->handle);
        CFRelease(mouse_state->handle);
        mouse_state->runloop_source = NULL;
        mouse_state->handle = NULL;
        return false;
    }

    __atomic_store_n(&mouse_state->thread_failed, false, __ATOMIC_RELEASE);
    __atomic_store_n(&mouse_state->stop_requested, false, __ATOMIC_RELEASE);
    int err = pthread_create(&mouse_state->thread, NULL, mouse_handler_thread, mouse_state);
    if (err != 0) {
        dispatch_release(mouse_state->ready);
        CFRelease(mouse_state->runloop_source);
        CFMachPortInvalidate(mouse_state->handle);
        CFRelease(mouse_state->handle);
        mouse_state->ready = NULL;
        mouse_state->runloop_source = NULL;
        mouse_state->handle = NULL;
        return false;
    }

    bool ready = dispatch_semaphore_wait(mouse_state->ready,
                                        dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC)) == 0;
    if (!ready) mouse_handler_disconnect(mouse_state, false);
    dispatch_release(mouse_state->ready);
    mouse_state->ready = NULL;
    return ready;
}

// Owner only. Abandon provisional state without simulating mouse-up (which
// would commit a drop or a preview). Preserve the configured mouse policy.
static void mouse_cancel_gesture(struct mouse_state *state)
{
    if (state->live_resized && state->window)
        view_clear_live_resize_requests(window_manager_find_managed_window(&g_window_manager, state->window));
    if (state->feedback_node) {
        insert_feedback_destroy(state->feedback_node);
        state->feedback_node = NULL;
        state->feedback_dir = 0;
    }
    mouse_abort_bsp_preview_gesture(state);
    state->window = NULL;
    state->ffm_window_id = 0;
    state->current_action = MOUSE_MODE_NONE;
    state->live_resized = state->resize_applied = false;
    ++float_recovery_gesture_revision;
}

static void mouse_handler_disconnect(struct mouse_state *state, bool ready)
{
    __atomic_store_n(&state->stop_requested, true, __ATOMIC_RELEASE);
    CGEventTapEnable(state->handle, false);
    // On readiness timeout the worker may still be publishing the runloop.
    // Join before reading that reference or releasing its ready semaphore.
    if (ready) {
        CFRunLoopStop(state->runloop);
        CFRunLoopWakeUp(state->runloop);
    }
    pthread_join(state->thread, NULL);
    CFMachPortInvalidate(state->handle);
    mouse_forget_input(state);
    mouse_cancel_gesture(state);

    CFRelease(state->runloop);
    CFRelease(state->runloop_source);
    CFRelease(state->handle);
    state->runloop = NULL;
    state->runloop_source = NULL;
    state->handle = NULL;
    // Low eight bits of mouse sample param1 carry the modifiers.
    state->generation = (state->generation + 1) & 0x7fffff;
}

void mouse_handler_end(struct mouse_state *state)
{
    state->requested_mask = 0;
    state->failures = 0;
    __atomic_store_n(&state->retry_at, 0, __ATOMIC_RELEASE);
    if (state->handle) mouse_handler_disconnect(state, true);
}

static const char *mouse_handler_status(struct mouse_state *state)
{
    if (!state->requested_mask) return "stopped";
    if (!state->handle) return "unavailable";
    if (__atomic_load_n(&state->thread_failed, __ATOMIC_ACQUIRE) ||
        !CFMachPortIsValid(state->handle) || !CGEventTapIsEnabled(state->handle)) return "disabled";
    return "enabled";
}

static void mouse_handler_failure(struct mouse_state *state)
{
    static const unsigned delays[] = {5, 10, 20, 40, 60, 60, 60, 60};
    if (!state->failures++)
        warn("yabai: mouse event tap unavailable, continuing without mouse features and retrying\n");
    if (state->failures > array_count(delays)) {
        warn("yabai: mouse event tap still unavailable, set focus_follows_mouse to retry\n");
        return;
    }
    uint64_t deadline = diag_now() + delays[state->failures - 1] * NSEC_PER_SEC;
    __atomic_store_n(&state->retry_at, deadline, __ATOMIC_RELEASE);
}

bool mouse_handler_begin(struct mouse_state *state, uint32_t mask)
{
    if (state->handle && state->requested_mask == mask) return true;
    if (state->handle) mouse_handler_end(state);
    state->requested_mask = mask;
    // A configuration change while waiting updates the request in place.
    if (__atomic_load_n(&state->retry_at, __ATOMIC_ACQUIRE)) return false;
    state->failures = 0;
    if (mouse_handler_create(state, mask)) return true;
    mouse_handler_failure(state);
    return false;
}

static void mouse_handler_disabled(struct mouse_state *state, unsigned generation)
{
    if (!state->handle || generation != state->generation) return;
    mouse_require_accessibility(state->handle);
    if (!__atomic_load_n(&state->thread_failed, __ATOMIC_ACQUIRE) && CFMachPortIsValid(state->handle)) {
        CGEventTapEnable(state->handle, true);
        if (CGEventTapIsEnabled(state->handle)) {
            mouse_cancel_gesture(state);
            return;
        }
    }
    mouse_handler_disconnect(state, true);
    mouse_handler_failure(state);
}

static void mouse_handler_retry(struct mouse_state *state)
{
    uint64_t deadline = __atomic_load_n(&state->retry_at, __ATOMIC_ACQUIRE);
    if (deadline && diag_now() >= deadline && !state->handle && state->requested_mask) {
        __atomic_store_n(&state->retry_at, 0, __ATOMIC_RELEASE);
        mouse_require_accessibility(NULL);
        if (mouse_handler_create(state, state->requested_mask)) {
            state->failures = 0;
            warn("yabai: mouse event tap restored\n");
        } else {
            mouse_handler_failure(state);
        }
    }
    __atomic_store_n(&state->retry_pending, false, __ATOMIC_RELEASE);
}

static void mouse_watch_tick(struct mouse_state *state)
{
    mouse_require_accessibility(NULL);
    uint64_t deadline = __atomic_load_n(&state->retry_at, __ATOMIC_ACQUIRE);
    if (deadline && diag_now() >= deadline &&
        !__atomic_exchange_n(&state->retry_pending, true, __ATOMIC_ACQ_REL))
        event_loop_post(&g_event_loop, MOUSE_TAP_RETRY, NULL, 0);
}

#ifndef TESTS
// Process lifetime, independent of diagnostics and the tap runloop. The
// watchdog never reads a tap reference or captures a per-attempt pointer.
static void mouse_watch_accessibility(void)
{
    static dispatch_source_t watch;
    watch = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0,
                                   dispatch_get_global_queue(QOS_CLASS_UTILITY, 0));
    if (!watch) require("yabai: unable to monitor Accessibility access, stopping\n");
    dispatch_source_set_timer(watch, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC),
                              5 * NSEC_PER_SEC, 100 * NSEC_PER_MSEC);
    dispatch_source_set_event_handler(watch, ^{ mouse_watch_tick(&g_mouse_state); });
    dispatch_resume(watch);
}
#endif
