extern struct window_manager g_window_manager;
extern int g_layer_normal_window_level;
extern int g_layer_below_window_level;
extern int g_layer_above_window_level;
extern int g_connection;

bool window_observe(struct window *window)
{
    for (int i = 0; i < array_count(ax_window_notification); ++i) {
        AXError result = AXObserverAddNotification(window->application->observer_ref, window->ref, ax_window_notification[i], (void *)window->event_token);
        if (result == kAXErrorSuccess || result == kAXErrorNotificationAlreadyRegistered) {
            window->notification |= 1 << i;
        } else {
            r1_note(&registration_recovery,(struct r1_key){window->application->pid,window->id,
                window->application->reconcile_generation},0,diag_now(),R1_NOTIFY_ERROR,result,(unsigned)i);
            debug("%s: %s failed with AX status %d\n", __FUNCTION__, ax_window_notification_str[i], (int)result);
        }
    }

    return (window->notification & AX_WINDOW_ALL) == AX_WINDOW_ALL;
}

void window_unobserve(struct window *window)
{
    for (int i = 0; i < array_count(ax_window_notification); ++i) {
        if (!(window->notification & (1 << i))) continue;

        AXObserverRemoveNotification(window->application->observer_ref, window->ref, ax_window_notification[i]);
        window->notification &= ~(1 << i);
    }
}

static bool window_display_uuid_valid(CFStringRef uuid)
{
    if (!uuid || CFGetTypeID(uuid) != CFStringGetTypeID() || CFStringGetLength(uuid) != 36) return false;
    // CFUUIDCreateFromString can accept noncanonical input. Check the
    // separators and all 32 ASCII hex digits before resolving a display.
    UniChar text[36];
    CFStringGetCharacters(uuid, CFRangeMake(0, 36), text);
    for (int i = 0; i < 36; ++i) {
        UniChar c = text[i];
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (c != '-') return false;
        } else if (!(('0' <= c && c <= '9') || ('a' <= c && c <= 'f') || ('A' <= c && c <= 'F'))) {
            return false;
        }
    }
    return true;
}

CFStringRef window_display_uuid(uint32_t wid)
{
    if (!wid) return NULL;
    CFStringRef uuid = SLSCopyManagedDisplayForWindow(g_connection, wid);
    if (!uuid) {
        CGRect frame = CGRectZero;
        if (SLSGetWindowBounds(g_connection, wid, &frame) != kCGErrorSuccess ||
            !(frame.size.width > 0) || !(frame.size.height > 0) || CGRectIsInfinite(frame) ||
            !isfinite(frame.origin.x + frame.size.width) ||
            !isfinite(frame.origin.y + frame.size.height)) return NULL;
        uuid = SLSCopyBestManagedDisplayForRect(g_connection, frame);
    }
    if (window_display_uuid_valid(uuid)) return uuid;
    if (uuid) CFRelease(uuid);
    return NULL;
}

uint32_t window_display_id(uint32_t wid)
{
    CFStringRef uuid = window_display_uuid(wid);
    if (!uuid) return 0;
    uint32_t did = display_id(uuid);
    CFRelease(uuid);
    return did;
}

static uint64_t window_display_space(uint32_t wid)
{
    CFStringRef uuid = window_display_uuid(wid);
    if (!uuid) return 0;

    uint64_t sid = SLSManagedDisplayGetCurrentSpace(g_connection, uuid);
    CFRelease(uuid);
    return sid <= INT64_MAX ? sid : 0;
}

static int window_read_spaces(uint32_t wid, uint64_t *first, uint64_t **all);

// Only a confirmed empty inventory has count zero. In particular, a failed
// SLS read must not authorize the qualification fixture's pending exception.
uint64_t *window_space_list(uint32_t wid, int *count)
{
    if (!count) return NULL;
    uint64_t *result = NULL;
    *count = window_read_spaces(wid, NULL, &result);
    return result;
}

static int window_decode_spaces(CFArrayRef spaces, uint64_t *first, uint64_t **all)
{
    if (CFGetTypeID(spaces) != CFArrayGetTypeID()) return -1;
    CFIndex n = CFArrayGetCount(spaces);
    if (n < 0 || n > 4096) return -1;
    if (!n) return 0;

    // The scalar and sticky readers may run outside the owner. Validate
    // locally (at most 32 KiB) and use owner scratch only for list callers.
    uint64_t space_list[n];
    CFMutableSetRef seen = n > 1 ? CFSetCreateMutable(NULL, n, &kCFTypeSetCallBacks) : NULL;
    if (n > 1 && !seen) return -1;
    for (CFIndex i = 0; i < n; ++i) {
        CFNumberRef id_ref = CFArrayGetValueAtIndex(spaces, i);
        int64_t value;
        if (!id_ref || CFGetTypeID(id_ref) != CFNumberGetTypeID() || CFNumberIsFloatType(id_ref) ||
            !CFNumberGetValue(id_ref,kCFNumberSInt64Type,&value) || value <= 0 ||
            (seen && CFSetContainsValue(seen, id_ref))) {
            if (seen) CFRelease(seen);
            return -1;
        }
        if (seen) CFSetAddValue(seen, id_ref);
        space_list[i]=(uint64_t)value;
    }
    if (seen) CFRelease(seen);
    if (all) {
        if (!g_temp_storage.memory || g_temp_storage.memory == MAP_FAILED) return -1;
        uint64_t used = ts_align(g_temp_storage.used, __alignof__(uint64_t));
        if (used > g_temp_storage.size || sizeof space_list > g_temp_storage.size - used) return -1;
        *all = ts_alloc_list(uint64_t, n);
        memcpy(*all, space_list, sizeof space_list);
    }
    if (first) *first = space_list[0];
    return (int)n;
}

static int window_read_spaces(uint32_t wid, uint64_t *first, uint64_t **all)
{
    if (!wid) return -1;
    CFNumberRef id_ref = CFNumberCreate(NULL, kCFNumberSInt32Type, &wid);
    if (!id_ref) return -1;
    const void *values[] = {id_ref};
    CFArrayRef windows = CFArrayCreate(NULL, values, 1, &kCFTypeArrayCallBacks);
    CFRelease(id_ref);
    if (!windows) return -1;
    CFArrayRef spaces = SLSCopySpacesForWindows(g_connection, 0x7, windows);
    CFRelease(windows);
    if (!spaces) return -1;
    int count = window_decode_spaces(spaces, first, all);
    CFRelease(spaces);
    return count;
}

uint64_t window_space(uint32_t wid)
{
    uint64_t first = 0;
    int count = window_read_spaces(wid, &first, NULL);
    return count == 0 ? window_display_space(wid) : first;
}

// window_space() can fall back to a display's current Space. Existing
// windows require positive membership, including when another Space is active.
uint64_t window_single_space(uint32_t id)
{
    uint64_t first = 0;
    return window_read_spaces(id, &first, NULL) == 1 ? first : 0;
}

static inline const char *window_layer(int level)
{
    if (level == g_layer_below_window_level)  return layer_str[LAYER_BELOW];
    if (level == g_layer_normal_window_level) return layer_str[LAYER_NORMAL];
    if (level == g_layer_above_window_level)  return layer_str[LAYER_ABOVE];
    return "unknown";
}

// Queries can legitimately report a zero-sized frame. Reject invalid
// observations before they can turn into non-JSON numeric tokens.
static bool window_query_frame_valid(CGRect frame)
{
    return isfinite(frame.origin.x) && isfinite(frame.origin.y) &&
           isfinite(frame.size.width) && isfinite(frame.size.height) &&
           frame.size.width >= 0 && frame.size.height >= 0 && !CGRectIsInfinite(frame);
}

void window_nonax_serialize(FILE *rsp, uint32_t wid, uint64_t flags)
{
    TIME_FUNCTION;

    if (flags == 0x0) flags |= ~flags;

    int connection = 0;
    pid_t pid = 0;
    CGRect frame = CGRectMake(NAN, NAN, NAN, NAN);
    uint64_t sid;
    int level;
    int sub_level;

    if (ts_json_failed) return;
    if ((flags & (WINDOW_PROPERTY_PID | WINDOW_PROPERTY_APP)) &&
        (SLSGetWindowOwner(g_connection, wid, &connection) != kCGErrorSuccess || !connection ||
         SLSConnectionGetPID(connection, &pid) != kCGErrorSuccess || pid <= 0)) {
        ts_json_failed = true;
        return;
    }
    if ((flags & WINDOW_PROPERTY_FRAME) &&
        (SLSGetWindowBounds(g_connection, wid, &frame) != kCGErrorSuccess || !window_query_frame_valid(frame))) {
        ts_json_failed = true;
        return;
    }

    if ((flags & WINDOW_PROPERTY_DISPLAY) ||
        (flags & WINDOW_PROPERTY_SPACE) ||
        (flags & WINDOW_PROPERTY_IS_FULLSCREEN)) {
        sid = window_space(wid);
    }

    uint32_t parent_wid = 0;
    bool need_parent = flags & WINDOW_PROPERTY_ROOT_WINDOW;
    bool need_level = flags & (WINDOW_PROPERTY_LEVEL | WINDOW_PROPERTY_LAYER);
    if ((need_parent || need_level) &&
        !window_read_properties(wid, need_parent ? &parent_wid : NULL, need_level ? &level : NULL)) {
        ts_json_failed = true;
        return;
    }

    if ((flags & WINDOW_PROPERTY_SUB_LEVEL) ||
        (flags & WINDOW_PROPERTY_SUB_LAYER)) {
        sub_level = window_sub_level(wid);
    }

    bool did_output = false;
    fprintf(rsp, "{\n");

    if (flags & WINDOW_PROPERTY_ID) {
        fprintf(rsp, "\t\"id\":%d", wid);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_PID) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"pid\":%d", pid);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_APP) {
        if (did_output) fprintf(rsp, ",\n");

        char process_name[PROC_PIDPATHINFO_MAXSIZE] = {0};
        int length = proc_name(pid, process_name, sizeof process_name);
        if (length <= 0 || (size_t)length >= sizeof process_name || !process_name[0]) {
            ts_json_failed = true;
            return;
        }
        process_name[length] = 0;
        fprintf(rsp, "\t\"app\":\"%s\"", ts_json_text(process_name));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_TITLE) {
        if (did_output) fprintf(rsp, ",\n");

        char *title = window_property_title_ts(wid);
        char *escaped_title = ts_string_escape(title);

        fprintf(rsp, "\t\"title\":\"%s\"", escaped_title ? escaped_title : title);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_SCRATCHPAD) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"scratchpad\":\"%s\"", "");
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_FRAME) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"frame\":{\n\t\t\"x\":%.4f,\n\t\t\"y\":%.4f,\n\t\t\"w\":%.4f,\n\t\t\"h\":%.4f\n\t}", frame.origin.x, frame.origin.y, frame.size.width, frame.size.height);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_ROLE) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"role\":\"%s\"", "");
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_SUBROLE) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"subrole\":\"%s\"", "");
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_ROOT_WINDOW) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"root-window\":%s", json_bool(parent_wid == 0));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_DISPLAY) {
        if (did_output) fprintf(rsp, ",\n");

        int display = display_manager_display_id_arrangement(space_display_id(sid));
        fprintf(rsp, "\t\"display\":%d", display);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_SPACE) {
        if (did_output) fprintf(rsp, ",\n");

        int space = space_manager_mission_control_index(sid);
        fprintf(rsp, "\t\"space\":%d", space);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_LEVEL) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"level\":%d", level);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_SUB_LEVEL) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"sub-level\":%d", sub_level);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_LAYER) {
        if (did_output) fprintf(rsp, ",\n");

        const char *layer = window_layer(level);
        fprintf(rsp, "\t\"layer\":\"%s\"", layer);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_SUB_LAYER) {
        if (did_output) fprintf(rsp, ",\n");

        const char *sub_layer = window_layer(sub_level);
        fprintf(rsp, "\t\"sub-layer\":\"%s\"", sub_layer);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_OPACITY) {
        if (did_output) fprintf(rsp, ",\n");

        float opacity = window_opacity(wid);
        if (!isfinite(opacity)) { ts_json_failed = true; return; }
        fprintf(rsp, "\t\"opacity\":%.4f", opacity);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_SPLIT_TYPE) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"split-type\":\"%s\"", window_node_split_str[0]);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_SPLIT_CHILD) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"split-child\":\"%s\"", window_node_child_str[CHILD_NONE]);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_STACK_INDEX) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"stack-index\":%d", 0);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_CAN_MOVE) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"can-move\":%s", json_bool(false));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_CAN_RESIZE) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"can-resize\":%s", json_bool(false));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_HAS_FOCUS) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"has-focus\":%s", json_bool(false));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_HAS_SHADOW) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"has-shadow\":%s", json_bool(window_shadow(wid)));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_HAS_PARENT_ZOOM) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"has-parent-zoom\":%s", json_bool(false));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_HAS_FULLSCREEN_ZOOM) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"has-fullscreen-zoom\":%s", json_bool(false));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_HAS_AX_REFERENCE) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"has-ax-reference\":%s", json_bool(false));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_IS_FULLSCREEN) {
        if (did_output) fprintf(rsp, ",\n");

        bool is_fullscreen = space_is_fullscreen(sid);
        fprintf(rsp, "\t\"is-native-fullscreen\":%s", json_bool(is_fullscreen));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_IS_VISIBLE) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"is-visible\":%s", json_bool(false));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_IS_MINIMIZED) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"is-minimized\":%s", json_bool(false));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_IS_HIDDEN) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"is-hidden\":%s", json_bool(false));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_IS_FLOATING) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"is-floating\":%s", json_bool(false));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_IS_STICKY) {
        if (did_output) fprintf(rsp, ",\n");

        bool is_sticky = window_is_sticky(wid);
        fprintf(rsp, "\t\"is-sticky\":%s", json_bool(is_sticky));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_IS_GRABBED) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"is-grabbed\":%s", json_bool(false));
    }

    fprintf(rsp, "\n}");
}

static void window_serialize_row(FILE *rsp, struct window *window, uint64_t flags)
{
    if (flags == 0x0) flags |= ~flags;

    if (ts_json_failed) return;
    if ((flags & WINDOW_PROPERTY_FRAME) && !window_query_frame_valid(window->frame)) {
        ts_json_failed = true;
        return;
    }

    uint64_t sid;
    int level;
    int sub_level;
    struct view *view;
    struct window_node *node;
    bool is_minimized;
    bool is_sticky;

    if ((flags & WINDOW_PROPERTY_DISPLAY) ||
        (flags & WINDOW_PROPERTY_SPACE) ||
        (flags & WINDOW_PROPERTY_IS_VISIBLE)) {
        sid = window_space(window->id);
    }

    if ((flags & (WINDOW_PROPERTY_LEVEL | WINDOW_PROPERTY_LAYER)) &&
        !window_read_properties(window->id, NULL, &level)) {
        ts_json_failed = true;
        return;
    }

    if ((flags & WINDOW_PROPERTY_SUB_LEVEL) ||
        (flags & WINDOW_PROPERTY_SUB_LAYER)) {
        sub_level = window_sub_level(window->id);
    }

    if ((flags & WINDOW_PROPERTY_SPLIT_TYPE) ||
        (flags & WINDOW_PROPERTY_SPLIT_CHILD) ||
        (flags & WINDOW_PROPERTY_STACK_INDEX) ||
        (flags & WINDOW_PROPERTY_HAS_PARENT_ZOOM) ||
        (flags & WINDOW_PROPERTY_HAS_FULLSCREEN_ZOOM)) {
        view = window_manager_find_managed_window(&g_window_manager, window);
        node = view ? view_find_window_node(view, window->id) : NULL;
    }

    if ((flags & WINDOW_PROPERTY_IS_VISIBLE) ||
        (flags & WINDOW_PROPERTY_IS_MINIMIZED)) {
        is_minimized = window_check_flag(window, WINDOW_MINIMIZE);
    }

    if ((flags & WINDOW_PROPERTY_IS_VISIBLE) ||
        (flags & WINDOW_PROPERTY_IS_STICKY)) {
        is_sticky = window_check_flag(window, WINDOW_STICKY) || window_is_sticky(window->id);
    }

    bool did_output = false;
    fprintf(rsp, "{\n");

    if (flags & WINDOW_PROPERTY_ID) {
        fprintf(rsp, "\t\"id\":%d", window->id);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_PID) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"pid\":%d", window->application->pid);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_APP) {
        if (did_output) fprintf(rsp, ",\n");

        char *app = window->application->name;
        char *escaped_app = ts_string_escape(app);

        fprintf(rsp, "\t\"app\":\"%s\"", escaped_app ? escaped_app : app);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_TITLE) {
        if (did_output) fprintf(rsp, ",\n");

        char *title = window_title_ts(window);
        char *escaped_title = ts_string_escape(title);

        fprintf(rsp, "\t\"title\":\"%s\"", escaped_title ? escaped_title : title);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_SCRATCHPAD) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"scratchpad\":\"%s\"", ts_json_text(window->scratchpad));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_FRAME) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"frame\":{\n\t\t\"x\":%.4f,\n\t\t\"y\":%.4f,\n\t\t\"w\":%.4f,\n\t\t\"h\":%.4f\n\t}", window->frame.origin.x, window->frame.origin.y, window->frame.size.width, window->frame.size.height);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_ROLE) {
        if (did_output) fprintf(rsp, ",\n");

        char *role = window_role_ts(window);
        fprintf(rsp, "\t\"role\":\"%s\"", ts_json_text(role));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_SUBROLE) {
        if (did_output) fprintf(rsp, ",\n");

        char *subrole = window_subrole_ts(window);
        fprintf(rsp, "\t\"subrole\":\"%s\"", ts_json_text(subrole));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_ROOT_WINDOW) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"root-window\":%s", json_bool(window->is_root));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_DISPLAY) {
        if (did_output) fprintf(rsp, ",\n");

        int display = display_manager_display_id_arrangement(space_display_id(sid));
        fprintf(rsp, "\t\"display\":%d", display);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_SPACE) {
        if (did_output) fprintf(rsp, ",\n");

        int space = space_manager_mission_control_index(sid);
        fprintf(rsp, "\t\"space\":%d", space);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_LEVEL) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"level\":%d", level);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_SUB_LEVEL) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"sub-level\":%d", sub_level);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_LAYER) {
        if (did_output) fprintf(rsp, ",\n");

        const char *layer = window_layer(level);
        fprintf(rsp, "\t\"layer\":\"%s\"", layer);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_SUB_LAYER) {
        if (did_output) fprintf(rsp, ",\n");

        const char *sub_layer = window_layer(sub_level);
        fprintf(rsp, "\t\"sub-layer\":\"%s\"", sub_layer);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_OPACITY) {
        if (did_output) fprintf(rsp, ",\n");

        float opacity = window_opacity(window->id);
        if (!isfinite(opacity)) { ts_json_failed = true; return; }
        fprintf(rsp, "\t\"opacity\":%.4f", opacity);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_SPLIT_TYPE) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"split-type\":\"%s\"", window_node_split_str[node && node->parent ? node->parent->split : 0]);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_SPLIT_CHILD) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"split-child\":\"%s\"", window_node_child_str[node ? window_node_is_left_child(node) ? CHILD_FIRST : CHILD_SECOND : CHILD_NONE]);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_STACK_INDEX) {
        if (did_output) fprintf(rsp, ",\n");

        int stack_index = node && node->window_count > 1 ? window_node_index_of_window(node, window->id)+1 : 0;
        fprintf(rsp, "\t\"stack-index\":%d", stack_index);
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_CAN_MOVE) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"can-move\":%s", json_bool(window_can_move(window)));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_CAN_RESIZE) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"can-resize\":%s", json_bool(window_can_resize(window)));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_HAS_FOCUS) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"has-focus\":%s", json_bool(window->id == g_window_manager.focused_window_id));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_HAS_SHADOW) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"has-shadow\":%s", json_bool(window_shadow(window->id)));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_HAS_PARENT_ZOOM) {
        if (did_output) fprintf(rsp, ",\n");

        bool zoom_parent = node && node->zoom && node->zoom == node->parent;
        fprintf(rsp, "\t\"has-parent-zoom\":%s", json_bool(zoom_parent));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_HAS_FULLSCREEN_ZOOM) {
        if (did_output) fprintf(rsp, ",\n");

        bool zoom_fullscreen = node && node->zoom && node->zoom == view->root;
        fprintf(rsp, "\t\"has-fullscreen-zoom\":%s", json_bool(zoom_fullscreen));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_HAS_AX_REFERENCE) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"has-ax-reference\":%s", json_bool(true));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_IS_FULLSCREEN) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"is-native-fullscreen\":%s", json_bool(window_check_flag(window, WINDOW_FULLSCREEN)));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_IS_VISIBLE) {
        if (did_output) fprintf(rsp, ",\n");

        uint8_t ordered_in = 0;
        SLSWindowIsOrderedIn(g_connection, window->id, &ordered_in);

        bool visible = ordered_in && !is_minimized && !window->application->is_hidden && (is_sticky || space_is_visible(sid));
        fprintf(rsp, "\t\"is-visible\":%s", json_bool(visible));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_IS_MINIMIZED) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"is-minimized\":%s", json_bool(is_minimized));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_IS_HIDDEN) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"is-hidden\":%s", json_bool(window->application->is_hidden));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_IS_FLOATING) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"is-floating\":%s", json_bool(window_check_flag(window, WINDOW_FLOAT)));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_IS_STICKY) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"is-sticky\":%s", json_bool(is_sticky));
        did_output = true;
    }

    if (flags & WINDOW_PROPERTY_IS_GRABBED) {
        if (did_output) fprintf(rsp, ",\n");

        bool grabbed = window == g_mouse_state.window;
        fprintf(rsp, "\t\"is-grabbed\":%s", json_bool(grabbed));
    }

    fprintf(rsp, "\n}");
}

void window_serialize(FILE *rsp, struct window *window, uint64_t flags)
{
    TIME_FUNCTION;

    // Verbose registration logs share the owner thread, but their observations
    // are independent of any in-progress command reply.
    if (rsp == stdout) {
        bool previous = ts_json_failed;
        ts_json_failed = false;
        window_serialize_row(rsp, window, flags);
        ts_json_failed = previous;
    } else {
        window_serialize_row(rsp, window, flags);
    }
}

char *window_property_title_ts(uint32_t wid)
{
    CFTypeRef value = NULL;
    SLSCopyWindowProperty(g_connection, wid, CFSTR("kCGSWindowTitle"), &value);
    if (!value) return ts_string_copy("");

    char *result = ts_cfstring_copy(value);
    CFRelease(value);
    return result;
}

char *window_title_ts(struct window *window)
{
    return window->title ? ts_cfstring_copy(window->title) : ts_string_copy("");
}

CFStringRef window_title(struct window *window)
{
    CFTypeRef value = NULL;
    diag_ax_copy(window->ref, kAXTitleAttribute, &value);
    return value;
}

CGPoint window_ax_origin(struct window *window)
{
    CGPoint origin = {0};
    CFTypeRef position_ref = NULL;

    diag_ax_copy(window->ref, kAXPositionAttribute, &position_ref);

    if (position_ref) {
        AXValueGetValue(position_ref, kAXValueTypeCGPoint, &origin);
        CFRelease(position_ref);
    }

    return origin;
}

CGRect window_ax_frame(struct window *window)
{
    CGRect frame = {0};
    CFTypeRef position_ref = NULL;
    CFTypeRef size_ref = NULL;

    diag_ax_copy(window->ref, kAXPositionAttribute, &position_ref);
    diag_ax_copy(window->ref, kAXSizeAttribute, &size_ref);

    if (position_ref) {
        AXValueGetValue(position_ref, kAXValueTypeCGPoint, &frame.origin);
        CFRelease(position_ref);
    }

    if (size_ref) {
        AXValueGetValue(size_ref, kAXValueTypeCGSize, &frame.size);
        CFRelease(size_ref);
    }

    return frame;
}

bool window_ax_can_move(struct window *window)
{
    Boolean result;
    if (AXUIElementIsAttributeSettable(window->ref, kAXPositionAttribute, &result) != kAXErrorSuccess) {
        result = 0;
    }
    return result;
}

bool window_can_move(struct window *window)
{
    return window_check_flag(window, WINDOW_MOVABLE);
}

bool window_ax_can_resize(struct window *window)
{
    Boolean result;
    if (AXUIElementIsAttributeSettable(window->ref, kAXSizeAttribute, &result) != kAXErrorSuccess) {
        result = 0;
    }
    return result;
}

bool window_can_resize(struct window *window)
{
    return window_check_flag(window, WINDOW_RESIZABLE);
}

bool window_can_minimize(struct window *window)
{
    Boolean result;
    if (AXUIElementIsAttributeSettable(window->ref, kAXMinimizedAttribute, &result) != kAXErrorSuccess) {
        result = 0;
    }
    return result;
}

bool window_is_undersized(struct window *window)
{
    if (window->frame.size.width  <= 500.0f) return true;
    if (window->frame.size.height <= 500.0f) return true;
    return false;
}

static bool window_is_minimized(struct window *window)
{
    Boolean result = 0;
    CFTypeRef value;

    if (diag_ax_copy(window->ref, kAXMinimizedAttribute, &value) == kAXErrorSuccess) {
        result = CFBooleanGetValue(value);
        CFRelease(value);
    }

    return result;
}

bool window_is_fullscreen(struct window *window)
{
    Boolean result = 0;
    CFTypeRef value;

    if (diag_ax_copy(window->ref, kAXFullscreenAttribute, &value) == kAXErrorSuccess) {
        result = CFBooleanGetValue(value);
        CFRelease(value);
    }

    return result;
}

bool window_is_sticky(uint32_t wid)
{
    return window_read_spaces(wid, NULL, NULL) > 1;
}

bool window_shadow(uint32_t wid)
{
    uint64_t tags = window_tags(wid);
    return !(tags & 0x8);
}

float window_opacity(uint32_t wid)
{
    float alpha = NAN;
    if (SLSGetWindowAlpha(g_connection, wid, &alpha) != kCGErrorSuccess) return NAN;
    return alpha;
}

// Unknown must not count as an observed normal root. Publish only after
// proving that the entire iterator contains the single requested window.
static bool window_read_row(uint32_t wid, uint32_t *parent, int *level)
{
    CFArrayRef ids = cfarray_of_cfnumbers(&wid, sizeof(wid), 1, kCFNumberSInt32Type);
    if (!ids) return false;
    bool valid = false;
    CFTypeRef query = SLSWindowQueryWindows(g_connection, ids, 1);
    CFTypeRef iterator = query ? SLSWindowQueryResultCopyWindows(query) : NULL;
    if (iterator && SLSWindowIteratorGetCount(iterator) == 1 &&
        SLSWindowIteratorAdvance(iterator) && SLSWindowIteratorGetWindowID(iterator) == wid) {
        uint32_t p = parent ? SLSWindowIteratorGetParentID(iterator) : 0;
        int l = level ? SLSWindowIteratorGetLevel(iterator) : 0;
        if (!SLSWindowIteratorAdvance(iterator)) {
            if (parent) *parent = p;
            if (level) *level = l;
            valid = true;
        }
    }
    if (iterator) CFRelease(iterator);
    if (query) CFRelease(query);
    CFRelease(ids);
    return valid;
}

static bool window_read_properties(uint32_t wid, uint32_t *parent, int *level)
{
    if (!level || workspace_is_macos_ventura() || workspace_is_macos_sonoma() ||
        workspace_is_macos_sequoia() || workspace_is_macos_tahoe() || workspace_is_macos_goldengate())
        return window_read_row(wid, parent, level);

    int value = INT_MIN;
    if (SLSGetWindowLevel(g_connection, wid, &value) != kCGErrorSuccess || value == INT_MIN)
        return false;
    if (parent && !window_read_row(wid, parent, NULL)) return false;
    *level = value;
    return true;
}

uint32_t window_parent(uint32_t wid)
{
    uint32_t parent = 0;
    window_read_row(wid, &parent, NULL);
    return parent;
}

int window_level(uint32_t wid)
{
    int level = 0;
    window_read_properties(wid, NULL, &level);
    return level;
}

static int SLSGetWindowSubLevel__Internal(int cid, uint32_t wid)
{
    #pragma pack(push,4)
    struct {
        mach_msg_header_t header;
        NDR_record_t NDR_record;
        uint32_t window_id;
        int32_t sub_level;
        int32_t padding1;
        int32_t padding2;
    } msg = {0};
    #pragma pack(pop)

    msg.NDR_record = NDR_record;
    msg.window_id = wid;
    msg.header.msgh_bits = 0x1513;
    msg.header.msgh_remote_port = CGSGetConnectionPortById(cid);
    msg.header.msgh_local_port = mig_get_special_reply_port();
    msg.header.msgh_id = (workspace_is_macos_tahoe() || workspace_is_macos_goldengate()) ? 0x76E3 : 0x73C3;
    mach_msg(&msg.header, MACH_SEND_MSG|MACH_RCV_MSG, 0x24, 0x30, msg.header.msgh_local_port, 0, 0);

    return msg.sub_level;
}

int window_sub_level(uint32_t wid)
{
    if (CGSGetConnectionPortById) {
        return SLSGetWindowSubLevel__Internal(g_connection, wid);
    } else {
        return SLSGetWindowSubLevel(g_connection, wid);
    }
}

uint64_t window_tags(uint32_t wid)
{
    uint64_t tags = 0;
    CFArrayRef window_ref = cfarray_of_cfnumbers(&wid, sizeof(uint32_t), 1, kCFNumberSInt32Type);
    if (!window_ref) return 0;

    CFTypeRef query = SLSWindowQueryWindows(g_connection, window_ref, 1);
    if (!query) goto err2;

    CFTypeRef iterator = SLSWindowQueryResultCopyWindows(query);
    if (!iterator) goto err1;

    if (SLSWindowIteratorGetCount(iterator) == 1) {
        if (SLSWindowIteratorAdvance(iterator)) {
            tags = SLSWindowIteratorGetTags(iterator);
        }
    }

    CFRelease(iterator);
err1:
    CFRelease(query);
err2:
    CFRelease(window_ref);

    return tags;
}

CFStringRef window_ax_role(struct window *window)
{
    const void *role = NULL;
    diag_ax_copy(window->ref, kAXRoleAttribute, &role);
    return role;
}

CFStringRef window_role(struct window *window)
{
    return window->role;
}

char *window_role_ts(struct window *window)
{
    CFStringRef role = window_role(window);
    if (!role) return ts_string_copy("");

    char *result = ts_cfstring_copy(role);
    return result;
}

CFStringRef window_ax_subrole(struct window *window)
{
    const void *srole = NULL;
    diag_ax_copy(window->ref, kAXSubroleAttribute, &srole);
    return srole;
}

CFStringRef window_subrole(struct window *window)
{
    return window->subrole;
}

char *window_subrole_ts(struct window *window)
{
    CFStringRef subrole = window_subrole(window);
    if (!subrole) return ts_string_copy("");

    char *result = ts_cfstring_copy(subrole);
    return result;
}

static bool window_is_root(struct window *window)
{
    bool result = false;
    CFTypeRef value = NULL;

    if (diag_ax_copy(window->ref, kAXParentAttribute, &value) == kAXErrorSuccess) {
        result = !(value && !CFEqual(value, window->application->ref));
    }

    if (value) CFRelease(value);
    return result;
}

bool window_is_real(struct window *window)
{
    bool win = false;
    CFStringRef role  = NULL;
    CFStringRef srole = NULL;

    if (!(role  = window_role(window)))    goto out;
    if (!(srole = window_subrole(window))) goto out;

    win = CFEqual(role, kAXWindowRole) &&
          (CFEqual(srole, kAXStandardWindowSubrole) ||
           CFEqual(srole, kAXFloatingWindowSubrole) ||
           CFEqual(srole, kAXDialogSubrole));

out:
    return win;
}

bool window_is_standard(struct window *window)
{
    bool standard_win = false;
    CFStringRef role  = NULL;
    CFStringRef srole = NULL;

    if (!(role  = window_role(window)))    goto out;
    if (!(srole = window_subrole(window))) goto out;

    standard_win = CFEqual(role, kAXWindowRole) &&
                   CFEqual(srole, kAXStandardWindowSubrole);

out:
    return standard_win;
}

bool window_level_is_standard(struct window *window)
{
    int level = window_level(window->id);
    return level == g_layer_normal_window_level;
}

bool window_is_unknown(struct window *window)
{
    CFStringRef subrole = window_subrole(window);
    if (!subrole) return false;

    bool result = CFEqual(subrole, kAXUnknownSubrole);
    return result;
}

// AX-only read phase. No global model, temporary-storage allocator, SLS
// connection, observer registration, rule evaluation or effect is touched.
#include "misc/reconcile_observation.h"
void window_ax_observation_dispose(struct window_ax_observation *out)
{
    if (out->role) CFRelease(out->role);
    if (out->subrole) CFRelease(out->subrole);
    if (out->title) CFRelease(out->title);
    memset(out,0,sizeof(*out));
}

// Explicit dependency boundary for deterministic native tests; production
// always uses the real AX functions and monotonic clock below.
struct window_observation_api {
    uint64_t (*now)(void);
    AXError (*copy)(AXUIElementRef,CFStringRef,CFTypeRef *);
    AXError (*settable)(AXUIElementRef,CFStringRef,Boolean *);
    AXError (*id)(AXUIElementRef,uint32_t *);
    AXError (*pid)(AXUIElementRef,pid_t *);
};
static const struct window_observation_api window_observation_real_api={
    diag_now,diag_ax_copy,diag_ax_settable,diag_ax_id,diag_ax_pid
};

static bool observation_copy(const struct window_observation_api *api,AXUIElementRef ref, CFStringRef attr, CFTypeID type,
    uint64_t started, bool optional, CFTypeRef *out)
{
    *out=NULL;
    if (!reconcile_before(api->now(),started,RECONCILE_BUDGET_NS)) return false;
    CFTypeRef value=NULL;
    AXError error=api->copy(ref,attr,&value);
    bool success=error==kAXErrorSuccess && value && CFGetTypeID(value)==type;
    bool absent=optional && !value && (error==kAXErrorNoValue ||
        error==kAXErrorAttributeUnsupported || error==kAXErrorSuccess);
    if (success) *out=value;
    else if (value) CFRelease(value);
    return success || absent;
}

static bool observation_settable(const struct window_observation_api *api,AXUIElementRef ref,CFStringRef attr,uint64_t started,bool *out)
{
    if (!reconcile_before(api->now(),started,RECONCILE_BUDGET_NS)) return false;
    Boolean value=false;
    AXError error=api->settable(ref,attr,&value);
    *out=error==kAXErrorSuccess && value;
    return error==kAXErrorSuccess || error==kAXErrorAttributeUnsupported || error==kAXErrorNoValue;
}

static bool window_ax_observation_collect_with_api(const struct window_observation_api *api,AXUIElementRef ref, AXUIElementRef app,
    uint32_t id,pid_t pid,uint64_t started,struct window_ax_observation *out)
{
    CFTypeRef value=NULL;
    uint32_t actual_id=0;
    pid_t actual_pid=0;
    if (!observation_copy(api,ref,kAXPositionAttribute,AXValueGetTypeID(),started,false,&value)) goto failed;
    bool position=AXValueGetValue(value,kAXValueTypeCGPoint,&out->frame.origin);
    CFRelease(value); value=NULL;
    if (!position || !observation_copy(api,ref,kAXSizeAttribute,AXValueGetTypeID(),started,false,&value)) goto failed;
    bool size=AXValueGetValue(value,kAXValueTypeCGSize,&out->frame.size);
    CFRelease(value); value=NULL;
    if (!size || !isfinite(out->frame.origin.x) || !isfinite(out->frame.origin.y) ||
        !isfinite(out->frame.size.width) || !isfinite(out->frame.size.height) ||
        out->frame.size.width<0 || out->frame.size.height<0) goto failed;
    if (!observation_copy(api,ref,kAXRoleAttribute,CFStringGetTypeID(),started,false,&value)) goto failed;
    out->role=(CFStringRef)value; value=NULL;
    if (!observation_copy(api,ref,kAXSubroleAttribute,CFStringGetTypeID(),started,true,&value)) goto failed;
    out->subrole=(CFStringRef)value; value=NULL;
    if (!observation_copy(api,ref,kAXTitleAttribute,CFStringGetTypeID(),started,true,&value)) goto failed;
    out->title=(CFStringRef)value; value=NULL;
    if (!observation_copy(api,ref,kAXParentAttribute,AXUIElementGetTypeID(),started,true,&value)) goto failed;
    out->parent_is_application=value && CFEqual(value,app);
    if (value) CFRelease(value); value=NULL;
    if (!observation_copy(api,ref,kAXMinimizedAttribute,CFBooleanGetTypeID(),started,true,&value)) goto failed;
    out->minimized_known=value!=NULL;
    out->minimized=value && CFBooleanGetValue(value);
    if (value) CFRelease(value); value=NULL;
    if (!observation_copy(api,ref,kAXFullscreenAttribute,CFBooleanGetTypeID(),started,true,&value)) goto failed;
    out->fullscreen_known=value!=NULL;
    out->fullscreen=value && CFBooleanGetValue(value);
    if (value) CFRelease(value); value=NULL;
    if (!observation_settable(api,ref,kAXPositionAttribute,started,&out->movable) ||
        !observation_settable(api,ref,kAXSizeAttribute,started,&out->resizable)) goto failed;
    if (!reconcile_before(api->now(),started,RECONCILE_BUDGET_NS) ||
        api->id(ref,&actual_id)!=kAXErrorSuccess || actual_id!=id ||
        !reconcile_before(api->now(),started,RECONCILE_BUDGET_NS) ||
        api->pid(ref,&actual_pid)!=kAXErrorSuccess || actual_pid!=pid ||
        !reconcile_before(api->now(),started,RECONCILE_BUDGET_NS)) goto failed;
    return true;
failed:
    if (value) CFRelease(value);
    window_ax_observation_dispose(out);
    return false;
}

bool window_ax_observation_collect(AXUIElementRef ref,AXUIElementRef app,
    uint32_t id,pid_t pid,uint64_t started,struct window_ax_observation *out)
{
    return window_ax_observation_collect_with_api(&window_observation_real_api,
        ref,app,id,pid,started,out);
}

struct window *window_create_with_observation(struct application *application, AXUIElementRef window_ref,
    uint32_t window_id, const struct window_ax_observation *observation)
{
    struct window *window = malloc(sizeof(struct window));
    memset(window, 0, sizeof(struct window));

    window->application = application;
    window->ref = window_ref;
    window->id = window_id;
    static uint32_t next_generation;
    uint32_t generation = __atomic_add_fetch(&next_generation, 1, __ATOMIC_RELAXED);
    if (!generation) abort(); // Never alias a previous observer registration.
    window->event_token = (uintptr_t)(((uint64_t)generation << 32) | window_id);
    window->id_ptr = &window->id;
    if (observation) {
        window->frame=observation->frame;
        window->role=observation->role?(CFStringRef)CFRetain(observation->role):NULL;
        window->subrole=observation->subrole?(CFStringRef)CFRetain(observation->subrole):NULL;
        window->title=observation->title?(CFStringRef)CFRetain(observation->title):NULL;
    } else {
        window->frame = window_ax_frame(window);
        window->role = window_ax_role(window);
        window->subrole = window_ax_subrole(window);
        window->title = window_title(window);
    }
    window->is_root = !window_parent(window->id) ||
        (observation?observation->parent_is_application:window_is_root(window));

    if (window_shadow(window->id)) {
        window_set_flag(window, WINDOW_SHADOW);
    }

    if (observation?observation->minimized:window_is_minimized(window)) {
        window_set_flag(window, WINDOW_MINIMIZE);
    }

    if (observation?observation->movable:window_ax_can_move(window)) {
        window_set_flag(window, WINDOW_MOVABLE);
    }

    if (observation?observation->resizable:window_ax_can_resize(window)) {
        window_set_flag(window, WINDOW_RESIZABLE);
    }

    if ((observation?observation->fullscreen:window_is_fullscreen(window)) ||
        (space_is_fullscreen(window_space(window->id)))) {
        window_set_flag(window, WINDOW_FULLSCREEN);
    }

    if (window_is_sticky(window->id)) {
        window_set_flag(window, WINDOW_STICKY);
    }

    return window;
}

struct window *window_create(struct application *application, AXUIElementRef window_ref, uint32_t window_id)
{
    return window_create_with_observation(application,window_ref,window_id,NULL);
}

void window_destroy(struct window *window)
{
    window->id = 0;
    if (window->role) CFRelease(window->role);
    if (window->subrole) CFRelease(window->subrole);
    if (window->title) CFRelease(window->title);
    // Role-only windows can have no AX reference (e.g. a desktop window).
    if (window->ref) CFRelease(window->ref);
    free(window);
}
