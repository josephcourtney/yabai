extern struct event_loop g_event_loop;
extern int g_connection;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-parameter"
static DISPLAY_EVENT_HANDLER(display_handler)
{
    if (flags & kCGDisplayAddFlag) {
        event_loop_post(&g_event_loop, DISPLAY_ADDED, (void *)(intptr_t) did, 0);
    } else if (flags & kCGDisplayRemoveFlag) {
        event_loop_post(&g_event_loop, DISPLAY_REMOVED, (void *)(intptr_t) did, 0);
    } else if (flags & kCGDisplayMovedFlag) {
        event_loop_post(&g_event_loop, DISPLAY_MOVED, (void *)(intptr_t) did, 0);
    } else if (flags & kCGDisplayDesktopShapeChangedFlag) {
        event_loop_post(&g_event_loop, DISPLAY_RESIZED, (void *)(intptr_t) did, 0);
    }
}
#pragma clang diagnostic pop

void display_serialize(FILE *rsp, uint32_t did, uint64_t flags)
{
    TIME_FUNCTION;

    if (flags == 0x0) flags |= ~flags;

    bool did_output = false;
    fprintf(rsp, "{\n");

    if (flags & DISPLAY_PROPERTY_ID) {
        fprintf(rsp, "\t\"id\":%d", did);
        did_output = true;
    }

    if (flags & DISPLAY_PROPERTY_UUID) {
        if (did_output) fprintf(rsp, ",\n");

        char *uuid = NULL;
        CFStringRef uuid_ref = display_uuid(did);
        if (uuid_ref) {
            uuid = ts_cfstring_copy(uuid_ref);
            CFRelease(uuid_ref);
        }

        fprintf(rsp, "\t\"uuid\":\"%s\"", uuid ? uuid : "<unknown>");
        did_output = true;
    }

    if (flags & DISPLAY_PROPERTY_INDEX) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"index\":%d", display_manager_display_id_arrangement(did));
        did_output = true;
    }

    if (flags & DISPLAY_PROPERTY_LABEL) {
        if (did_output) fprintf(rsp, ",\n");

        struct display_label *display_label = display_manager_get_label_for_display(&g_display_manager, did);
        fprintf(rsp, "\t\"label\":\"%s\"", ts_json_text(display_label ? display_label->label : NULL));
        did_output = true;
    }

    if (flags & DISPLAY_PROPERTY_FRAME) {
        if (did_output) fprintf(rsp, ",\n");

        CGRect frame = CGDisplayBounds(did);
        fprintf(rsp, "\t\"frame\":{\n\t\t\"x\":%.4f,\n\t\t\"y\":%.4f,\n\t\t\"w\":%.4f,\n\t\t\"h\":%.4f\n\t}", frame.origin.x, frame.origin.y, frame.size.width, frame.size.height);
        did_output = true;
    }

    if (flags & DISPLAY_PROPERTY_SPACES) {
        if (did_output) fprintf(rsp, ",\n");

        int count;
        uint64_t *space_list = display_space_list(did, &count);

        fprintf(rsp, "\t\"spaces\":[");
        if (space_list) {
            int first_mci = space_manager_mission_control_index(space_list[0]);
            for (int i = 0; i < count; ++i) {
                if (i < count - 1) {
                    fprintf(rsp, "%d, ", first_mci + i);
                } else {
                    fprintf(rsp, "%d", first_mci + i);
                }
            }
        }
        fprintf(rsp, "]");
        did_output = true;
    }

    if (flags & DISPLAY_PROPERTY_HAS_FOCUS) {
        if (did_output) fprintf(rsp, ",\n");

        fprintf(rsp, "\t\"has-focus\":%s", json_bool(did == g_display_manager.current_display_id));
    }

    fprintf(rsp, "\n}");
}

inline CFStringRef display_uuid(uint32_t did)
{
    CFUUIDRef uuid_ref = CGDisplayCreateUUIDFromDisplayID(did);
    if (!uuid_ref) return NULL;

    CFStringRef uuid_str = CFUUIDCreateString(NULL, uuid_ref);
    CFRelease(uuid_ref);

    return uuid_str;
}

inline uint32_t display_id(CFStringRef uuid)
{
    CFUUIDRef uuid_ref = CFUUIDCreateFromString(NULL, uuid);
    if (!uuid_ref) return 0;

    uint32_t did = CGDisplayGetDisplayIDFromUUID(uuid_ref);
    CFRelease(uuid_ref);

    return did;
}

CGRect display_bounds_constrained(uint32_t did, bool ignore_external_bar)
{
    CGRect frame = CGDisplayBounds(did);
    int effective_ext_top_padding = 0;

    if (!ignore_external_bar) {
        if ((g_display_manager.mode == EXTERNAL_BAR_MAIN &&
             did == display_manager_main_display_id()) ||
            (g_display_manager.mode == EXTERNAL_BAR_ALL)) {
            effective_ext_top_padding = g_display_manager.top_padding;

            frame.origin.y    += effective_ext_top_padding;
            frame.size.height -= effective_ext_top_padding;
            frame.size.height -= g_display_manager.bottom_padding;
        }
    }

    if (display_manager_menu_bar_hidden()) {
        int notch_height = workspace_display_notch_height(did);
        if (notch_height > effective_ext_top_padding) {
             frame.origin.y    += ((double)notch_height - effective_ext_top_padding);
             frame.size.height -= ((double)notch_height - effective_ext_top_padding);
        }
    } else {
        CGRect menu = display_manager_menu_bar_rect(did);
        frame.origin.y    += menu.size.height;
        frame.size.height -= menu.size.height;
    }

    if (!display_manager_dock_hidden()) {
        if (did == display_manager_dock_display_id()) {
            CGRect dock = display_manager_dock_rect();
            switch (display_manager_dock_orientation()) {
            case DOCK_ORIENTATION_LEFT: {
                frame.origin.x   += dock.size.width;
                frame.size.width -= dock.size.width;
            } break;
            case DOCK_ORIENTATION_RIGHT: {
                frame.size.width -= dock.size.width;
            } break;
            case DOCK_ORIENTATION_BOTTOM: {
                frame.size.height -= dock.size.height;
            } break;
            }
        }
    }

    return frame;
}

CGPoint display_center(uint32_t did)
{
    CGRect bounds = CGDisplayBounds(did);
    return (CGPoint) { bounds.origin.x + bounds.size.width/2, bounds.origin.y + bounds.size.height/2 };
}

inline uint64_t display_space_id(uint32_t did)
{
    CFStringRef uuid = display_uuid(did);
    if (!uuid) return 0;

    uint64_t sid = SLSManagedDisplayGetCurrentSpace(g_connection, uuid);
    CFRelease(uuid);

    return sid;
}

int display_space_count(uint32_t did)
{
    int space_count = 0;

    CFStringRef uuid = display_uuid(did);
    if (!uuid) goto out;

    struct diag_span diagnostic_span=diag_span_begin();
    CFArrayRef display_spaces_ref = SLSCopyManagedDisplaySpaces(g_connection);
    diag_span_end(diagnostic_span,DIAG_SLS_DISPLAY_SPACES,display_spaces_ref?0:-1);
    if (!display_spaces_ref) goto err;

    int display_spaces_count = CFArrayGetCount(display_spaces_ref);
    for (int i = 0; i < display_spaces_count; ++i) {
        CFDictionaryRef display_ref = CFArrayGetValueAtIndex(display_spaces_ref, i);
        CFStringRef identifier = CFDictionaryGetValue(display_ref, CFSTR("Display Identifier"));
        if (!CFEqual(uuid, identifier)) continue;

        CFArrayRef spaces_ref = CFDictionaryGetValue(display_ref, CFSTR("Spaces"));
        space_count = CFArrayGetCount(spaces_ref);
        break;
    }

    CFRelease(display_spaces_ref);
err:
    CFRelease(uuid);
out:
    return space_count;
}

static uint64_t space_manager_space_ref_id(CFDictionaryRef space)
{
    if (!space || CFGetTypeID(space) != CFDictionaryGetTypeID()) return 0;
    CFNumberRef number = CFDictionaryGetValue(space, CFSTR("ManagedSpaceID"));
    if (!number) number = CFDictionaryGetValue(space, CFSTR("id64"));
    int64_t sid;
    if (!number || CFGetTypeID(number) != CFNumberGetTypeID() || CFNumberIsFloatType(number) ||
        !CFNumberGetValue(number, kCFNumberSInt64Type, &sid) || sid <= 0) return 0;
    return (uint64_t)sid;
}

static uint64_t *display_spaces_matching_uuid(CFArrayRef displays, CFStringRef uuid, int *count)
{
    *count = 0;
    if (!uuid || !displays || CFGetTypeID(displays) != CFArrayGetTypeID()) return NULL;
    CFArrayRef spaces = NULL;
    for (CFIndex i=0; i<CFArrayGetCount(displays); ++i) {
        CFDictionaryRef entry = CFArrayGetValueAtIndex(displays,i);
        if (!entry || CFGetTypeID(entry) != CFDictionaryGetTypeID()) return NULL;
        CFStringRef identifier = CFDictionaryGetValue(entry, CFSTR("Display Identifier"));
        if (!identifier || CFGetTypeID(identifier) != CFStringGetTypeID()) return NULL;
        if (!CFEqual(uuid,identifier)) continue;
        if (spaces) return NULL;
        spaces = CFDictionaryGetValue(entry,CFSTR("Spaces"));
        if (!spaces || CFGetTypeID(spaces) != CFArrayGetTypeID()) return NULL;
    }
    if (!spaces) return NULL;
    CFIndex n = CFArrayGetCount(spaces);
    if (!n || n > 4096) return NULL;
    // Some callers concatenate consecutive temporary lists. A refused
    // inventory must not leave a hole in the linear allocation.
    uint64_t checked[n]; // bounded above by 32 KiB
    for (CFIndex j=0; j<n; ++j) {
        checked[j] = space_manager_space_ref_id(CFArrayGetValueAtIndex(spaces,j));
        if (!checked[j]) return NULL;
    }
    uint64_t *list = ts_alloc_list(uint64_t,n);
    memcpy(list,checked,sizeof checked);
    *count = (int)n;
    return list;
}

uint64_t *display_space_list(uint32_t did, int *count)
{
    *count = 0;
    CFStringRef uuid = display_uuid(did);
    if (!uuid) return NULL;
    struct diag_span diagnostic_span=diag_span_begin();
    CFArrayRef displays = SLSCopyManagedDisplaySpaces(g_connection);
    diag_span_end(diagnostic_span,DIAG_SLS_DISPLAY_SPACES,displays?0:-1);
    uint64_t *list = display_spaces_matching_uuid(displays,uuid,count);
    if (displays) CFRelease(displays);
    CFRelease(uuid);
    return list;
}

// A destroy notification carries only a numeric ID. Require a complete,
// nonempty snapshot matching every active display before retiring its view.
static bool display_inventory_excludes(CFArrayRef displays, CFStringRef *active, unsigned count, uint64_t sid)
{
    if (!sid || !count || count > 32 || !displays || CFGetTypeID(displays)!=CFArrayGetTypeID() ||
        CFArrayGetCount(displays)!=count) return false;
    uint64_t ids[256];
    unsigned used = 0;
    bool matched[32] = {0};
    for (unsigned i=0; i<count; ++i) {
        CFDictionaryRef d = CFArrayGetValueAtIndex(displays,i);
        if (!d || CFGetTypeID(d)!=CFDictionaryGetTypeID()) return false;
        CFStringRef uuid = CFDictionaryGetValue(d,CFSTR("Display Identifier"));
        CFArrayRef spaces = CFDictionaryGetValue(d,CFSTR("Spaces"));
        if (!uuid || CFGetTypeID(uuid)!=CFStringGetTypeID() || !CFStringGetLength(uuid) ||
            !spaces || CFGetTypeID(spaces)!=CFArrayGetTypeID() || !CFArrayGetCount(spaces)) return false;
        unsigned index = 0;
        while (index<count && active[index] && !CFEqual(active[index],uuid)) ++index;
        if (index==count || !active[index] || matched[index]) return false;
        matched[index] = true;
        for (CFIndex j=0; j<CFArrayGetCount(spaces); ++j) {
            if (used==sizeof(ids)/sizeof(*ids)) return false;
            uint64_t id64 = space_manager_space_ref_id(CFArrayGetValueAtIndex(spaces,j));
            if (!id64 || id64==sid) return false;
            for (unsigned k=0; k<used; ++k) if (ids[k]==id64) return false;
            ids[used++] = id64;
        }
    }
    return true;
}
