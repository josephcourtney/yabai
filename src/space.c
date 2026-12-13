extern int g_connection;

inline uint32_t space_display_id(uint64_t sid)
{
    CFStringRef uuid_string = SLSCopyManagedDisplayForSpace(g_connection, sid);
    if (!uuid_string) return 0;

    CFUUIDRef uuid = CFGetTypeID(uuid_string)==CFStringGetTypeID() ?
        CFUUIDCreateFromString(NULL,uuid_string) : NULL;
    CFRelease(uuid_string);
    if (!uuid) return 0;
    uint32_t id = CGDisplayGetDisplayIDFromUUID(uuid);
    CFRelease(uuid);

    return id;
}

// One matching iterator row per requested ID, independent of return order.
// Check all rows before treating a filtered inventory as evidence of absence.
struct space_requested_id { uint32_t id; bool seen; };

static int space_requested_compare(const void *a, const void *b)
{
    uint32_t x = ((const struct space_requested_id *)a)->id;
    uint32_t y = ((const struct space_requested_id *)b)->id;
    return (x > y) - (x < y);
}

static uint32_t *space_read_windows(uint64_t *space_list, int space_count, int cid,
                                    int *count, bool include_minimized, bool *complete)
{
    *count = 0;
    *complete = false;
    uint32_t *window_list = NULL;
    uint64_t set_tags = 0;
    uint64_t clear_tags = 0;
    uint32_t options = include_minimized ? 0x7 : 0x2;

    CFArrayRef space_list_ref = cfarray_of_cfnumbers(space_list, sizeof(uint64_t), space_count, kCFNumberSInt64Type);
    if (!space_list_ref) return NULL;
    struct diag_span diagnostic_span=diag_span_begin();
    CFArrayRef window_list_ref = SLSCopyWindowsWithOptionsAndTags(g_connection, cid, space_list_ref, options, &set_tags, &clear_tags);
    diag_span_end(diagnostic_span,DIAG_SLS_WINDOW_LIST,window_list_ref?0:-1);
    if (!window_list_ref) goto err;

    struct space_requested_id local[128], *requested = local;
    if (CFGetTypeID(window_list_ref)!=CFArrayGetTypeID()) goto out;
    CFIndex capacity = CFArrayGetCount(window_list_ref);
    if (!capacity) { *complete = true; goto out; }
    if (capacity < 0 || capacity > 65536) goto out;
    if (!g_temp_storage.memory || g_temp_storage.memory == MAP_FAILED) goto out;
    uint64_t used = ts_align(g_temp_storage.used, __alignof__(uint32_t));
    if (used > g_temp_storage.size ||
        (size_t)capacity * sizeof(uint32_t) > g_temp_storage.size - used) goto out;
    if (capacity > 128) {
        requested = malloc((size_t)capacity * sizeof *requested);
        if (!requested) goto out;
    }
    for (CFIndex i=0; i<capacity; ++i) {
        CFNumberRef number = CFArrayGetValueAtIndex(window_list_ref,i);
        int64_t raw = 0;
        if (!number || CFGetTypeID(number)!=CFNumberGetTypeID() || CFNumberIsFloatType(number) ||
            !CFNumberGetValue(number,kCFNumberSInt64Type,&raw) ||
            raw < INT32_MIN || raw > UINT32_MAX || !raw) goto out;
        requested[i] = (struct space_requested_id){ .id=(uint32_t)raw };
    }
    qsort(requested,(size_t)capacity,sizeof *requested,space_requested_compare);
    for (CFIndex i=1; i<capacity; ++i)
        if (requested[i-1].id == requested[i].id) goto out;

    diagnostic_span=diag_span_begin();
    CFTypeRef query = SLSWindowQueryWindows(g_connection, window_list_ref, (int)capacity);
    diag_span_end(diagnostic_span,DIAG_SLS_WINDOW_QUERY,query?0:-1);
    if (!query) goto out;
    diagnostic_span=diag_span_begin();
    CFTypeRef iterator = SLSWindowQueryResultCopyWindows(query);
    diag_span_end(diagnostic_span,DIAG_SLS_WINDOW_ITERATOR,iterator?0:-1);

    if (!iterator) { CFRelease(query); goto out; }
    int window_count = 0;
    CFIndex visited = 0;
    window_list = ts_alloc_list(uint32_t, capacity);

    while (SLSWindowIteratorAdvance(iterator)) {
        if (++visited > capacity) break;
        uint32_t wid = SLSWindowIteratorGetWindowID(iterator);
        struct space_requested_id key = { .id=wid };
        struct space_requested_id *match = bsearch(&key,requested,(size_t)capacity,
                                                    sizeof *requested,space_requested_compare);
        if (!match || match->seen) {
            visited = -1;
            break;
        }
        match->seen = true;
        uint64_t tags = SLSWindowIteratorGetTags(iterator);
        uint64_t attributes = SLSWindowIteratorGetAttributes(iterator);
        uint32_t parent_wid = SLSWindowIteratorGetParentID(iterator);
        int level = SLSWindowIteratorGetLevel(iterator);

        if (include_minimized) {
            struct window *window = window_manager_find_window(&g_window_manager, wid);
            if (window) {
                window_list[window_count++] = wid;
            } else if (parent_wid == 0) {
                if (level == 0 || level == 3 || level == 8) {
                    if (((attributes & 0x2) || (tags & 0x400000000000000)) && (((tags & 0x1)) || ((tags & 0x2) && (tags & 0x80000000)))) {
                        window_list[window_count++] = wid;
                    } else if ((attributes == 0x0 || attributes == 0x1) && ((tags & 0x1000000000000000) || (tags & 0x300000000000000)) && (((tags & 0x1)) || ((tags & 0x2) && (tags & 0x80000000)))) {
                        window_list[window_count++] = wid;
                    }
                }
            }
        } else {
            struct window *window = window_manager_find_window(&g_window_manager, wid);
            if (window && !window_check_flag(window, WINDOW_MINIMIZE)) {
                window_list[window_count++] = wid;
            } else if (parent_wid == 0) {
                if (level == 0 || level == 3 || level == 8) {
                    if (((attributes & 0x2) || (tags & 0x400000000000000)) && (((tags & 0x1)) || ((tags & 0x2) && (tags & 0x80000000)))) {
                        window_list[window_count++] = wid;
                    }
                }
            }
        }
    }

    // A racing close can shorten the query. Read-only callers can use
    // positive rows, but destructive reconciliation requires a complete list.
    *complete = visited == capacity;
    if (visited < 0 || visited > capacity) window_count = 0;
    window_list = ts_resize(window_list, sizeof(uint32_t) * capacity, sizeof(uint32_t) * window_count);
    *count = window_count;

    CFRelease(query);
    CFRelease(iterator);
out:
    if (requested != local) free(requested);
    CFRelease(window_list_ref);
err:
    CFRelease(space_list_ref);
    return window_list;
}

uint32_t *space_window_list_for_connection(uint64_t *space_list, int space_count, int cid, int *count, bool include_minimized)
{
    bool complete;
    return space_read_windows(space_list, space_count, cid, count, include_minimized, &complete);
}

bool space_window_inventory(uint64_t sid, uint32_t **windows, int *count)
{
    bool complete;
    *windows = space_read_windows(&sid, 1, 0, count, false, &complete);
    if (!complete) { *windows = NULL; *count = 0; }
    return complete;
}

inline uint32_t *space_window_list(uint64_t sid, int *count, bool include_minimized)
{
    return space_window_list_for_connection(&sid, 1, 0, count, include_minimized);
}

inline  bool space_is_user(uint64_t sid)
{
    return SLSSpaceGetType(g_connection, sid) == 0;
}

inline bool space_is_fullscreen(uint64_t sid)
{
    return SLSSpaceGetType(g_connection, sid) == 4;
}

inline bool space_is_system(uint64_t sid)
{
    return SLSSpaceGetType(g_connection, sid) == 2;
}

inline bool space_is_visible(uint64_t sid)
{
    return sid == display_space_id(space_display_id(sid));
}
