extern struct event_loop g_event_loop;
extern volatile bool __pending_window_focus;

static void application_post_window_event(enum event_type type, AXObserverRef observer, AXUIElementRef element)
{
    if (!observer || !element) return;
    // Creation resolves identity off-owner in its existing worker.
    uint32_t wid = type == WINDOW_AX_CREATED ? 0 : ax_window_id(element);
    if (!wid && type != WINDOW_AX_CREATED) return;
    struct application_window_event *event = malloc(sizeof *event);
    if (!event) _exit(EVENT_QUEUE_OVERLOAD_EXIT);
    event->wid = wid;
    event->observer = (AXObserverRef)CFRetain(observer);
    event->element = (AXUIElementRef)CFRetain(element);
    if (type == WINDOW_FOCUSED) __atomic_store_n(&__pending_window_focus,true,__ATOMIC_RELEASE);
    event_loop_post(&g_event_loop,type,event,type == WINDOW_TITLE_CHANGED ? (int)wid : 0);
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-parameter"
static OBSERVER_CALLBACK(application_notification_handler)
{
    if (CFEqual(notification, kAXCreatedNotification)) {
        application_post_window_event(WINDOW_AX_CREATED,observer,element);
    } else if (CFEqual(notification, kAXFocusedWindowChangedNotification)) {
        application_post_window_event(WINDOW_FOCUSED,observer,element);
    } else if (CFEqual(notification, kAXWindowMovedNotification)) {
        application_post_window_event(WINDOW_MOVED,observer,element);
    } else if (CFEqual(notification, kAXWindowResizedNotification)) {
        application_post_window_event(WINDOW_RESIZED,observer,element);
    } else if (CFEqual(notification, kAXTitleChangedNotification)) {
        application_post_window_event(WINDOW_TITLE_CHANGED,observer,element);
    } else if (CFEqual(notification, kAXMenuOpenedNotification)) {
        event_loop_post(&g_event_loop, MENU_OPENED, (void *)CFRetain(observer), 0);
    } else if (CFEqual(notification, kAXMenuClosedNotification)) {
        // The closing menu element may already be invalid. The retained
        // observer identifies the application generation for both events.
        event_loop_post(&g_event_loop, MENU_CLOSED, (void *)CFRetain(observer), 0);
    } else if (CFEqual(notification, kAXWindowMiniaturizedNotification)) {
        event_loop_post(&g_event_loop, WINDOW_MINIMIZED, context, 0);
    } else if (CFEqual(notification, kAXWindowDeminiaturizedNotification)) {
        event_loop_post(&g_event_loop, WINDOW_DEMINIMIZED, context, 0);
    } else if (CFEqual(notification, kAXUIElementDestroyedNotification)) {
        event_loop_post(&g_event_loop, WINDOW_DESTROYED, context, 0);
    }
}
#pragma clang diagnostic pop

bool application_prepare_observer(struct application *application)
{
    application->observer_create_status=AXObserverCreate(application->pid, application_notification_handler, &application->observer_ref);
    if(application->observer_create_status==kAXErrorCannotComplete) application->ax_retry=true;
    if (application->observer_create_status == kAXErrorSuccess) {
        for (int i = 0; i < array_count(ax_application_notification); ++i) {
            AXError result = AXObserverAddNotification(application->observer_ref, application->ref, ax_application_notification[i], NULL);
            application->observer_attempted_mask |= 1 << i;
            application->observer_notification_status[i]=result;
            if (result == kAXErrorSuccess || result == kAXErrorNotificationAlreadyRegistered) {
                application->notification |= 1 << i;
                application->observer_success_mask |= 1 << i;
            } else {
                if (result == kAXErrorCannotComplete) application->ax_retry = true;
                debug("%s: AX status %d for application '%s' and notification '%s'\n", __FUNCTION__, (int)result, application->name, ax_application_notification_str[i]);
            }
        }

    }

    return (application->notification & AX_APPLICATION_ALL) == AX_APPLICATION_ALL;
}

void application_attach_observer(struct application *application)
{
    assert(application->observer_ref && !application->is_observing);
    application->is_observing=true;
    CFRunLoopAddSource(CFRunLoopGetMain(),AXObserverGetRunLoopSource(application->observer_ref),kCFRunLoopDefaultMode);
}

void application_detach_observer(struct application *application)
{
    if (application->is_observing) {
        application->is_observing=false;
        CFRunLoopSourceInvalidate(AXObserverGetRunLoopSource(application->observer_ref));
    }
}

// The observer is detached and exclusively owned by the caller. No callback
// context refers to application memory (per-window contexts are tokens).
void application_dispose_observer(struct application *application)
{
    assert(!application->is_observing);
    if (application->observer_ref) {
        for (int i = 0; i < array_count(ax_application_notification); ++i) {
            if (!(application->notification & (1 << i))) continue;

            AXObserverRemoveNotification(application->observer_ref, application->ref, ax_application_notification[i]);
            application->notification &= ~(1 << i);
        }

        CFRelease(application->observer_ref);
        application->observer_ref=NULL;
    }
}

// Startup discovery retains the original synchronous contract.
bool application_observe(struct application *application)
{
    bool ok=application_prepare_observer(application);
    if (ok) application_attach_observer(application);
    return ok;
}

void application_unobserve(struct application *application)
{
    application_detach_observer(application);
    application_dispose_observer(application);
}

static uint32_t application_window_for_attribute(struct application *application, CFStringRef attribute)
{
    CFTypeRef ref = NULL;
    AXError status = diag_ax_copy(application->ref, attribute, &ref);
    if (!ref) return 0;

    uint32_t wid = 0;
    bool valid = status == kAXErrorSuccess && CFGetTypeID(ref) == AXUIElementGetTypeID() &&
                 diag_ax_id(ref, &wid) == kAXErrorSuccess;
    CFRelease(ref);
    return valid ? wid : 0;
}

uint32_t application_main_window(struct application *application)
{
    return application_window_for_attribute(application, kAXMainWindowAttribute);
}

uint32_t application_focused_window(struct application *application)
{
    return application_window_for_attribute(application, kAXFocusedWindowAttribute);
}

bool application_is_frontmost(struct application *application)
{
    ProcessSerialNumber psn = {0};
    _SLPSGetFrontProcess(&psn);
    return psn_equals(&psn, &application->psn);
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
bool application_is_hidden(struct application *application)
{
    return IsProcessVisible(&application->psn) == 0;
}
#pragma clang diagnostic pop

CFArrayRef application_window_list(struct application *application)
{
    CFTypeRef window_list_ref = NULL;
    AXError status = diag_ax_copy(application->ref, kAXWindowsAttribute, &window_list_ref);
    if (!window_list_ref) return NULL;
    // Failed reads cannot establish a complete inventory or consume a refresh hint.
    if (status != kAXErrorSuccess || CFGetTypeID(window_list_ref) != CFArrayGetTypeID() ||
        CFArrayGetCount(window_list_ref) > INT_MAX) {
        CFRelease(window_list_ref);
        return NULL;
    }
    return window_list_ref;
}

// A usable list row can still be Finder's desktop element (no window ID).
// Return false for incomplete evidence, including errors with nonzero outputs.
bool application_read_window_id(struct application *application, AXUIElementRef ref, uint32_t *wid)
{
    *wid = 0;
    if (!ref || CFGetTypeID(ref) != AXUIElementGetTypeID()) return false;

    uint32_t id = 0;
    AXError status = diag_ax_id(ref, &id);
    if (!id) return status == kAXErrorSuccess || status == kAXErrorNoValue;
    if (status != kAXErrorSuccess) return false;

    pid_t pid = 0;
    if (diag_ax_pid(ref, &pid) != kAXErrorSuccess || pid != application->pid) return false;
    *wid = id;
    return true;
}

struct application *application_create(struct process *process)
{
    struct application *application = malloc(sizeof(struct application));
    memset(application, 0, sizeof(struct application));

    static uint64_t next_reconcile_generation;
    application->reconcile_generation = __atomic_add_fetch(&next_reconcile_generation,1,__ATOMIC_RELAXED);
    if (!application->reconcile_generation) abort();
    application->ref = AXUIElementCreateApplication(process->pid);
    application->psn = process->psn;
    application->pid = process->pid;
    application->name = process->name;
    application->is_hidden = application_is_hidden(application);
    SLSGetConnectionIDForPSN(g_connection, &application->psn, &application->connection);

    return application;
}

void application_destroy(struct application *application)
{
    CFRelease(application->ref);
    free(application);
}
