#include <Carbon/Carbon.h>
#include <dispatch/dispatch.h>
#include <assert.h>
#include <unistd.h>
#define array_count(a) (int)(sizeof(a)/sizeof(*(a)))
#define HASHTABLE_IMPLEMENTATION
#include "misc/hashtable.h"
#include "event_loop.h"
struct process { ProcessSerialNumber psn; pid_t pid; };
#include "application.h"

struct event_loop g_event_loop;
volatile bool __pending_window_focus;
static struct manager { struct table application; } g_window_manager;
static unsigned long hash_pid(void *p) { return *(pid_t *)p; }
static int same_pid(void *a, void *b) { return *(pid_t *)a == *(pid_t *)b; }
static struct application *window_manager_find_application(struct manager *wm, pid_t pid)
{
    return table_find(&wm->application, &pid);
}
static void window_manager_remove_application(struct manager *wm, pid_t pid)
{
    table_remove(&wm->application, &pid);
}
#define psn_equals(a,b) ((a)->lowLongOfPSN == (b)->lowLongOfPSN)
#define event_signal_push(type,app) ((void)0)
#define debug(...) ((void)0)
#define ax_window_id(element) 0
static AXError close_status;
#define AXObserverCreate(pid,callback,ref) (*(ref) = (AXObserverRef)CFArrayCreateMutable(NULL, 0, NULL), kAXErrorSuccess)
#define AXObserverAddNotification(obs,ref,key,ctx) (CFEqual(key,kAXMenuClosedNotification) ? close_status : kAXErrorSuccess)
#define AXObserverRemoveNotification(obs,ref,key) ((void)0)
#define AXUIElementGetPid(element,pid) ((element) ? (*(pid)=(pid_t)(intptr_t)(element), kAXErrorSuccess) : kAXErrorInvalidUIElement)
void application_detach_observer(struct application *app) { app->is_observing = false; }
void event_loop_post(struct event_loop *loop, enum event_type type, void *context, int param)
{
    assert(type == MENU_OPENED || type == MENU_CLOSED);
    assert(event_queue_push(&loop->queue, EVENT_QUEUE_CAPACITY, (struct event_queue_item){type,param,context,0}));
}
#include "menu.inc"

static struct application *admit(pid_t pid, unsigned generation)
{
    struct application *app = calloc(1, sizeof(*app));
    app->pid = pid;
    app->psn.lowLongOfPSN = generation;
    assert(application_prepare_observer(app));
    app->is_observing = true;
    table_add(&g_window_manager.application, &pid, app);
    return app;
}
static void retire(struct application *app)
{
    struct process proc = {app->psn, app->pid};
    EVENT_HANDLER_APPLICATION_TERMINATED(&proc, 0);
    assert(!app->is_observing && !app->open_menus);
    application_dispose_observer(app);
    free(app);
}
static void post(struct application *app, bool open, bool invalid)
{
    application_notification_handler(app->observer_ref, invalid ? NULL : (AXUIElementRef)(intptr_t)app->pid,
                                     open ? kAXMenuOpenedNotification : kAXMenuClosedNotification, NULL);
}
static void drain(void)
{
    struct event_queue_item item;
    while (event_queue_pop(&g_event_loop.queue, &item)) {
        if (item.type == MENU_OPENED) EVENT_HANDLER_MENU_OPENED(item.context, item.param1);
        else EVENT_HANDLER_MENU_CLOSED(item.context, item.param1);
    }
}
int main(int argc, char **argv)
{
    assert(argc == 2);
    assert(event_queue_init(&g_event_loop.queue, g_event_loop.slots, EVENT_QUEUE_CAPACITY));
    table_init(&g_window_manager.application, 4, hash_pid, same_pid);
    if (!strcmp(argv[1], "unpaired")) close_status = kAXErrorNotificationUnsupported;
    if (!strcmp(argv[1], "already")) close_status = kAXErrorNotificationAlreadyRegistered;
    struct application *a = admit(71, 1);
    post(a, true, false);
    if (!strcmp(argv[1], "detached")) application_detach_observer(a);
    drain();
    assert(CFGetRetainCount(a->observer_ref) == 1);
    if (!a->is_observing || close_status == kAXErrorNotificationUnsupported) {
        assert(!open_menu_count && !a->open_menus);
    } else if (!strcmp(argv[1], "invalid") || !strcmp(argv[1], "already")) {
        assert(open_menu_count == 1);
        post(a, false, true);
        drain();
        assert(!open_menu_count && !a->open_menus);
    } else {
        struct application *b = admit(72, 2);
        post(b, false, false);
        post(b, true, false);
        post(b, true, false);
        post(a, true, false);
        post(a, false, false);
        drain();
        assert(open_menu_count == 3 && a->open_menus == 1 && b->open_menus == 2);
        CFTypeRef observer = CFRetain(a->observer_ref);
        post(a, false, false);
        post(a, true, false);
        struct process old = {a->psn, a->pid};
        retire(a);
        assert(open_menu_count == 2 && CFGetRetainCount(observer) == 3);
        a = admit(71, 3);
        drain();
        assert(open_menu_count == 2 && !a->open_menus && CFGetRetainCount(observer) == 1);
        CFRelease(observer);
        post(a, true, false);
        drain();
        EVENT_HANDLER_APPLICATION_TERMINATED(&old, 0);
        assert(open_menu_count == 3 && a->open_menus == 1);
        retire(b);
        assert(open_menu_count == 1);
        post(a, false, false);
        post(a, false, false);
        drain();
        assert(!open_menu_count && !a->open_menus);
    }
    retire(a);
    table_free(&g_window_manager.application);
}
