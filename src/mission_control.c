extern int g_connection;
extern struct event_loop g_event_loop;
extern enum mission_control_mode g_mission_control_mode;
extern volatile uint64_t __last_cmd_tab_time;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-parameter"
static CONNECTION_CALLBACK(connection_handler)
{
    if (type == 1204) {
        debug("MC_TRACE SLS received event=1204\n");
        // Probe only on modern macOS until the private event is verified.
        if (!(workspace_is_macos_monterey() || workspace_is_macos_ventura() ||
              workspace_is_macos_sonoma() || workspace_is_macos_sequoia() ||
              workspace_is_macos_tahoe() || workspace_is_macos_goldengate())) {
            event_loop_post(&g_event_loop, MISSION_CONTROL_ENTER, NULL, 0);
        }
    } else if (type == 1327) {
        if (!data || data_length < sizeof(uint64_t)) return;
        uint64_t sid; memcpy(&sid, data, sizeof(uint64_t));
        if (!sid) return;
        event_loop_post(&g_event_loop, SLS_SPACE_CREATED, (void *) (intptr_t) sid , 0);
    } else if (type == 1328) {
        if (!data || data_length < sizeof(uint64_t)) return;
        uint64_t sid; memcpy(&sid, data, sizeof(uint64_t));
        if (!sid) return;
        event_loop_post(&g_event_loop, SLS_SPACE_DESTROYED, (void *) (intptr_t) sid, 0);
    } else if (type == 808) {
        if (!data || data_length < sizeof(uint32_t)) return;
        uint32_t wid; memcpy(&wid, data, sizeof(uint32_t));
        if (!wid) return;
        event_loop_post(&g_event_loop, SLS_WINDOW_ORDERED, (void *) (intptr_t) wid, 0);
    } else if (type == 804) {
        if (!data || data_length < sizeof(uint32_t)) return;
        uint32_t wid; memcpy(&wid, data, sizeof(uint32_t));
        if (!wid) return;
        event_loop_post(&g_event_loop, SLS_WINDOW_DESTROYED, (void *) (intptr_t) wid, 0);
    } else if (type == 1202) {
        __atomic_store_n(&__last_cmd_tab_time, read_os_timer(), __ATOMIC_RELEASE);
    }
}
#pragma clang diagnostic pop

static bool mission_control_destroy_subscribed;

// Startup owns registration. Only mark a successful registration, so
// another attempted registration after failure may retry.
static CGError connection_register_notification(uint32_t type)
{
    static bool registered[2048];
    if (type >= sizeof(registered)/sizeof(registered[0])) return kCGErrorIllegalArgument;
    if (registered[type]) return kCGErrorSuccess;
    CGError err = SLSRegisterConnectionNotifyProc(g_connection, connection_handler, type, NULL);
    if (err == kCGErrorSuccess) {
        registered[type] = true;
        if (type == 1328) mission_control_destroy_subscribed = true;
    } else fprintf(stderr, "yabai: SLS notification %u registration failed (%d)\n", type, err);
    return err;
}

enum mission_control_mode
{
    MISSION_CONTROL_MODE_INACTIVE           = 0,
    MISSION_CONTROL_MODE_SHOW               = 1,
    MISSION_CONTROL_MODE_SHOW_ALL_WINDOWS   = 2,
    MISSION_CONTROL_MODE_SHOW_FRONT_WINDOWS = 3,
    MISSION_CONTROL_MODE_SHOW_DESKTOP       = 4
};

static const char *mission_control_mode_str[] = {
    [MISSION_CONTROL_MODE_INACTIVE]           = "inactive",
    [MISSION_CONTROL_MODE_SHOW]               = "show",
    [MISSION_CONTROL_MODE_SHOW_ALL_WINDOWS]   = "show-all-windows",
    [MISSION_CONTROL_MODE_SHOW_FRONT_WINDOWS] = "show-front-windows",
    [MISSION_CONTROL_MODE_SHOW_DESKTOP]       = "show-desktop"
};

static struct {
    AXUIElementRef ref;
    AXObserverRef observer_ref;
    bool is_observing;
    uintptr_t generation;
} g_mission_control_observer;

// Owner only. Concurrent display markers share the same lifecycle. Keep
// recently retired IDs until reuse so duplicate destroys never touch a view.
static struct {
    uint64_t sid;
    bool active;
} mission_control_spaces[32];

static bool mission_control_space_known(uint64_t sid)
{
    if (!sid) return false;
    for (int i = 0; i < array_count(mission_control_spaces); ++i)
        if (mission_control_spaces[i].sid == sid) return true;
    return false;
}

static bool mission_control_has_marker(void)
{
    for (int i = 0; i < array_count(mission_control_spaces); ++i)
        if (mission_control_spaces[i].active) return true;
    return false;
}

static bool mission_control_track_space(uint64_t sid)
{
    static unsigned next;
    for (int i = 0; i < array_count(mission_control_spaces); ++i) {
        if (mission_control_spaces[i].sid == sid) {
            mission_control_spaces[i].active = true;
            return true;
        }
    }
    for (int i = 0; i < array_count(mission_control_spaces); ++i) {
        unsigned slot = next++ % array_count(mission_control_spaces);
        if (mission_control_spaces[slot].active) continue;
        mission_control_spaces[slot].sid = sid;
        mission_control_spaces[slot].active = true;
        return true;
    }
    debug("MC_TRACE temporary Space capacity exhausted\n");
    return false;
}

static bool mission_control_marker_name(CFStringRef name)
{
    return name && CFGetTypeID(name) == CFStringGetTypeID() &&
           CFEqual(name, CFSTR("SpacesBarWindowController"));
}

static bool mission_control_current_observer(void *token)
{
    return g_mission_control_observer.is_observing &&
           (uintptr_t)token == g_mission_control_observer.generation;
}

static CFStringRef kAXExposeShowAllWindows   = CFSTR("AXExposeShowAllWindows");
static CFStringRef kAXExposeShowFrontWindows = CFSTR("AXExposeShowFrontWindows");
static CFStringRef kAXExposeShowDesktop      = CFSTR("AXExposeShowDesktop");
static CFStringRef kAXExposeExit             = CFSTR("AXExposeExit");

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-parameter"
static OBSERVER_CALLBACK(mission_control_notification_handler)
{
    debug("MC_TRACE AX callback show_all=%d front=%d desktop=%d exit=%d\n",
          CFEqual(notification, kAXExposeShowAllWindows),
          CFEqual(notification, kAXExposeShowFrontWindows),
          CFEqual(notification, kAXExposeShowDesktop), CFEqual(notification, kAXExposeExit));
    if (CFEqual(notification, kAXExposeShowAllWindows)) {
        event_loop_post(&g_event_loop, MISSION_CONTROL_SHOW_ALL_WINDOWS, context, 0);
    } else if (CFEqual(notification, kAXExposeShowFrontWindows)) {
        event_loop_post(&g_event_loop, MISSION_CONTROL_SHOW_FRONT_WINDOWS, context, 0);
    } else if (CFEqual(notification, kAXExposeShowDesktop)) {
        event_loop_post(&g_event_loop, MISSION_CONTROL_SHOW_DESKTOP, context, 0);
    } else if (CFEqual(notification, kAXExposeExit)) {
        event_loop_post(&g_event_loop, MISSION_CONTROL_EXIT, context, 0);
    }
}
#pragma clang diagnostic pop

void mission_control_observe(void)
{
    if (g_mission_control_observer.is_observing) {
        debug("MC_TRACE observer already_registered\n");
        return;
    }

    uint32_t pid = workspace_get_dock_pid();
    debug("MC_TRACE observer dock_pid=%u\n", pid);
    if (!pid) return;

    g_mission_control_observer.ref = AXUIElementCreateApplication(pid);
    if (!g_mission_control_observer.ref) {
        debug("MC_TRACE observer create_application_failed\n");
        return;
    }

    AXError created = AXObserverCreate(pid, mission_control_notification_handler,
                                       &g_mission_control_observer.observer_ref);
    debug("MC_TRACE observer create_status=%d\n", created);
    if (created != kAXErrorSuccess) {
        CFRelease(g_mission_control_observer.ref);
        g_mission_control_observer.ref = NULL;
        return;
    }

    // AX delivers the registration token verbatim. Queued notifications from
    // the previous Dock must not affect a new observer or session.
    if (!++g_mission_control_observer.generation) abort();
    void *token = (void *)g_mission_control_observer.generation;
    AXError show_all = AXObserverAddNotification(g_mission_control_observer.observer_ref,
                                                g_mission_control_observer.ref, kAXExposeShowAllWindows, token);
    AXError front = AXObserverAddNotification(g_mission_control_observer.observer_ref,
                                             g_mission_control_observer.ref, kAXExposeShowFrontWindows, token);
    AXError desktop = AXObserverAddNotification(g_mission_control_observer.observer_ref,
                                               g_mission_control_observer.ref, kAXExposeShowDesktop, token);
    AXError exit_status = AXObserverAddNotification(g_mission_control_observer.observer_ref,
                                                   g_mission_control_observer.ref, kAXExposeExit, token);
    debug("MC_TRACE observer notifications all=%d front=%d desktop=%d exit=%d\n",
          show_all, front, desktop, exit_status);

    if (exit_status != kAXErrorSuccess ||
        (show_all != kAXErrorSuccess && front != kAXErrorSuccess && desktop != kAXErrorSuccess)) {
        // Do not activate enter-only notifications with no way to exit.
        CFRelease(g_mission_control_observer.observer_ref);
        CFRelease(g_mission_control_observer.ref);
        g_mission_control_observer.observer_ref = NULL;
        g_mission_control_observer.ref = NULL;
        return;
    }
    g_mission_control_observer.is_observing = true;
    CFRunLoopAddSource(CFRunLoopGetMain(),
                       AXObserverGetRunLoopSource(g_mission_control_observer.observer_ref),
                       kCFRunLoopDefaultMode);
    debug("MC_TRACE observer runloop_added\n");
}

void mission_control_unobserve(void)
{
    if (g_mission_control_observer.is_observing) {
        AXObserverRemoveNotification(g_mission_control_observer.observer_ref, g_mission_control_observer.ref, kAXExposeShowAllWindows);
        AXObserverRemoveNotification(g_mission_control_observer.observer_ref, g_mission_control_observer.ref, kAXExposeShowFrontWindows);
        AXObserverRemoveNotification(g_mission_control_observer.observer_ref, g_mission_control_observer.ref, kAXExposeShowDesktop);
        AXObserverRemoveNotification(g_mission_control_observer.observer_ref, g_mission_control_observer.ref, kAXExposeExit);

        g_mission_control_observer.is_observing = false;
        CFRunLoopSourceInvalidate(AXObserverGetRunLoopSource(g_mission_control_observer.observer_ref));
        CFRelease(g_mission_control_observer.observer_ref);
        CFRelease(g_mission_control_observer.ref);
        g_mission_control_observer.observer_ref = NULL;
        g_mission_control_observer.ref = NULL;
    }
}

static inline bool mission_control_is_active(void)
{
    return g_mission_control_mode != MISSION_CONTROL_MODE_INACTIVE;
}
