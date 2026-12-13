static struct application test_application = { .pid = 42, .name = "fixture" };
static struct process proc = { .references = 1, .pid = 42, .name = "fixture" };
static struct window win = { .id = 71, .application = &test_application, .is_eligible = true };
static bool front = true;
static uint32_t focused_id = 71;
static int notifications;
#define window_manager_find_window(wm, wid) ((wid) == 71 ? &win : NULL)
#define window_manager_find_application(wm, pid) ((pid) == 42 ? &test_application : NULL)
#define application_is_frontmost(a) front
#define application_focused_window(a) focused_id
#pragma push_macro("AXUIElementCopyAttributeValue")
#undef AXUIElementCopyAttributeValue
#define AXUIElementCopyAttributeValue(a, b, c) kAXErrorFailure
#define window_manager_set_window_opacity(...) ((void)0)
#define window_manager_center_mouse(...) ((void)0)
#define window_manager_find_managed_window(...) ((struct view *)NULL)
#define window_display_id(wid) 0
#define event_signal_push(type, data) ((void)(notifications += ((type) == SIGNAL_WINDOW_FOCUSED)))
#include "event_loop.c"
#undef event_signal_push
#undef window_display_id
#undef window_manager_find_managed_window
#undef window_manager_center_mouse
#undef window_manager_set_window_opacity
#pragma pop_macro("AXUIElementCopyAttributeValue")
#undef application_focused_window
#undef application_is_frontmost
#undef window_manager_find_application
#undef window_manager_find_window
