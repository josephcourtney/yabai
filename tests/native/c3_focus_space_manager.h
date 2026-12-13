static int gestures, assignments, warps;
static uint64_t membership = 3;
static bool animating, allocation_failed, assignment_failed, sa_ok = true, normal_level = true;
static CFArrayRef fixture_display_inventory(void)
{
    return CFRetain((CFArrayRef)@[@{@"Spaces": @[@{@"id64": @1}, @{@"id64": @2}, @{@"id64": @3}]},
                                  @{@"Spaces": @[@{@"id64": @4}]}]);
}

static bool sa_focus(uint64_t sid)
{
    if (sa_ok) visible_space = sid;
    return sa_ok;
}

#define SLSCopyManagedDisplaySpaces(cid) fixture_display_inventory()
#define display_manager_display_is_animating(did) animating
#define display_manager_active_display_id() 1
#define display_manager_cursor_display_id() 2
#define display_manager_set_active_display_id(did) ((void)0)
#define display_manager_focus_display(did, sid) display_ok
#define display_center(did) CGPointZero
#define display_space_id(did) visible_space
#define space_display_id(sid) 1
#define space_is_visible(sid) ((sid) == visible_space)
#define space_is_user(sid) true
#define space_is_fullscreen(sid) false
#define window_manager_focused_window(wm) NULL
#define window_single_space(wid) membership
#define window_level_is_standard(w) normal_level
#define application_is_frontmost(a) front
#define application_focused_window(a) focused_id
#define scripting_addition_focus_space(sid) sa_focus(sid)
#define scripting_addition_last_result() SA_RESULT_UNCONFIRMED
#define SLSSpaceSetFrontPSN(cid, sid, psn) (++assignments, assignment_failed ? kCGErrorFailure : kCGErrorSuccess)
#define CGEventCreate(source) (allocation_failed ? NULL : (CGEventRef)CFRetain(CFSTR("synthetic")))
#define CGEventSetIntegerValueField(...) ((void)0)
#define CGEventSetDoubleValueField(...) ((void)0)
#define CGEventPost(...) (++gestures)
#define CGWarpMouseCursorPosition(point) (++warps)
static uint64_t fake_ns = 100;
#define diag_now() fake_ns
#include "space_manager.c"
#undef diag_now
#undef CGWarpMouseCursorPosition
#undef CGEventPost
#undef CGEventSetDoubleValueField
#undef CGEventSetIntegerValueField
#undef CGEventCreate
#undef SLSSpaceSetFrontPSN
#undef scripting_addition_last_result
#undef scripting_addition_focus_space
#undef application_focused_window
#undef application_is_frontmost
#undef window_level_is_standard
#undef window_single_space
#undef window_manager_focused_window
#undef space_is_fullscreen
#undef space_is_user
#undef space_is_visible
#undef space_display_id
#undef display_space_id
#undef display_center
#undef display_manager_focus_display
#undef display_manager_set_active_display_id
#undef display_manager_cursor_display_id
#undef display_manager_active_display_id
#undef display_manager_display_is_animating
#undef SLSCopyManagedDisplaySpaces
