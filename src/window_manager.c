extern mach_port_t g_bs_port;
extern uint8_t *g_event_bytes;
extern struct event_loop g_event_loop;
extern void *g_workspace_context;
extern struct process_manager g_process_manager;
extern struct mouse_state g_mouse_state;
extern double g_cv_host_clock_frequency;

static TABLE_HASH_FUNC(hash_wm)
{
    return *(uint32_t *) key;
}

static TABLE_COMPARE_FUNC(compare_wm)
{
    return *(uint32_t *) key_a == *(uint32_t *) key_b;
}

bool window_manager_is_window_eligible(struct window *window)
{
    bool result = window->is_root && (window_is_real(window) || window_check_rule_flag(window, WINDOW_RULE_MANAGED));
    return result;
}

// All effective floating transitions pass through this owner-side boundary.
void window_manager_set_float_state(struct window *window, enum float_origin origin,
                                    unsigned reasons, enum float_origin source)
{
    enum float_origin old = window->float_origin;
    unsigned old_reasons = window->float_reasons;
    bool was_floating = window_check_flag(window, WINDOW_FLOAT);
    if (origin == FLOAT_NONE) window_clear_flag(window, WINDOW_FLOAT);
    else window_set_flag(window, WINDOW_FLOAT);
    if (old == origin && old_reasons == reasons &&
        was_floating == (origin != FLOAT_NONE)) return;
    window->float_origin = origin;
    window->float_reasons = reasons;
    if (source == FLOAT_AUTO && !window->float_initial_reasons)
        window->float_initial_reasons = reasons;
    ++window->float_revision;
    window->float_changed_ns = diag_now();
    window->float_probe_after_ns = window->float_changed_ns + UINT64_C(250000000);
    debug("management_transition wid=%u pid=%d token=%llu old=%s new=%s old_reasons=0x%x reasons=0x%x source=%s\n",
        window->id, window->application->pid, (unsigned long long)window->event_token,
        float_origin_name(old), float_origin_name(origin), old_reasons, reasons, float_origin_name(source));
    diag_record_management(window->id, window->event_token, old, origin, old_reasons, reasons, source);
}

void window_manager_query_window_rules(FILE *rsp)
{
    TIME_FUNCTION;

    fprintf(rsp, "[");
    for (int i = 0; i < buf_len(g_window_manager.rules); ++i) {
        struct rule *rule = &g_window_manager.rules[i];
        rule_serialize(rsp, rule, i);
        if (i < buf_len(g_window_manager.rules) - 1) fprintf(rsp, ",");
    }
    fprintf(rsp, "]\n");
}

static struct query_ids *query_ids_capture(enum query_id_kind kind, uint64_t deadline)
{
    if ((kind != QUERY_IDS_WINDOWS && kind != QUERY_IDS_SPACES && kind != QUERY_IDS_DISPLAYS) ||
        ipc_now_ms() >= deadline) return NULL;

    uint32_t displays[QUERY_IDS_MAX_DISPLAYS + 1];
    unsigned count = display_manager_query_ids(displays);
    if (!count || ipc_now_ms() >= deadline) return NULL;
    uint32_t *narrow = displays;
    uint64_t *spaces = NULL;
    if (kind != QUERY_IDS_DISPLAYS) {
        // Scratch allocator exhaustion is fatal. Reserve headroom for the
        // flat list, per-display lists (including one refused overflow),
        // duplicate check, aligned window inventory and allocator padding.
        size_t required = 4 * QUERY_IDS_MAX_SPACES * sizeof(uint64_t)
                        + QUERY_IDS_MAX_WINDOWS * sizeof(uint32_t) + 16;
        if (g_temp_storage.used + required > g_temp_storage.size) return NULL;
        spaces = ts_alloc_list(uint64_t, QUERY_IDS_MAX_SPACES);
        count = space_manager_query_ids(displays, count, spaces, deadline);
        if (!count || ipc_now_ms() >= deadline) return NULL;
    }
    if (kind == QUERY_IDS_WINDOWS) {
        bool complete;
        int n;
        narrow = space_read_windows(spaces, (int)count, 0, &n, true, &complete);
        if (!complete || n < 0 || n > QUERY_IDS_MAX_WINDOWS || (n && !narrow) ||
            ipc_now_ms() >= deadline) return NULL;
        count = (unsigned)n;
    }

    struct query_ids *result = malloc(sizeof(*result) + count * sizeof(*result->values));
    if (!result) return NULL;
    result->kind = kind;
    result->count = count;
    for (unsigned i = 0; i < count; ++i) {
        result->values[i] = kind == QUERY_IDS_SPACES ? spaces[i] : narrow[i];
        if (!result->values[i]) { free(result); return NULL; }
    }
    if (ipc_now_ms() >= deadline) { free(result); return NULL; }
    return result;
}

// Selector resolution stays in the ordinary command parser. An empty list
// requires positive inventory evidence, including filtered queries.
static struct window_query *window_manager_capture_windows(enum query_scope scope, uint64_t id,
                                                            uint64_t flags, uint64_t deadline)
{
    if (ipc_now_ms()>=deadline || (scope!=QUERY_SCOPE_ALL && !id)) return NULL;
    struct query_ids *all = NULL;
    uint32_t single = (uint32_t)id, *ids = NULL;
    int count = 0;
    if (scope==QUERY_SCOPE_ALL) {
        all = query_ids_capture(QUERY_IDS_WINDOWS,deadline);
        if (!all) return NULL;
        count = (int)all->count;
    } else if (scope==QUERY_SCOPE_WINDOW) {
        ids = &single;
        count = 1;
    } else {
        int n = 1;
        uint64_t *spaces = &id;
        if (scope==QUERY_SCOPE_DISPLAY) {
            spaces = query_display_spaces((uint32_t)id,&n);
            if (!spaces || ipc_now_ms()>=deadline) return NULL;
        } else if (scope!=QUERY_SCOPE_SPACE) return NULL;
        bool complete = false;
        ids = space_read_windows(spaces,n,0,&count,true,&complete);
        if (!complete || count<0 || (count && !ids)) return NULL;
    }

    struct window_query *q = window_query_create(count,flags,scope==QUERY_SCOPE_WINDOW);
    if (!q) goto fail;
    for (int i=0; i<count; ++i) {
        if (ipc_now_ms()>=deadline) goto fail;
        uint32_t wid = all ? (uint32_t)all->values[i] : ids[i];
        struct window *w = window_manager_find_window(&g_window_manager,wid);
        if (!wid || (!w && scope==QUERY_SCOPE_WINDOW) ||
            (w && (w->id!=wid || __atomic_load_n(&w->id_ptr,__ATOMIC_ACQUIRE)!=&w->id)) ||
            !window_query_collect(q,i,w,wid) ||
            (w && __atomic_load_n(&w->id_ptr,__ATOMIC_ACQUIRE)!=&w->id)) goto fail;
    }
    if (ipc_now_ms()>=deadline) goto fail;
    free(all);
    return q;
fail:
    free(all);
    window_query_free(q);
    return NULL;
}

bool window_manager_rule_matches_window(struct rule *rule, struct window *window, char *window_title, char *window_role, char *window_subrole)
{
    int regex_match_app = rule_check_flag(rule, RULE_APP_EXCLUDE) ? REGEX_MATCH_YES : REGEX_MATCH_NO;
    if (regex_match(rule_check_flag(rule, RULE_APP_VALID), &rule->app_regex, window->application->name) == regex_match_app) return false;

    int regex_match_title = rule_check_flag(rule, RULE_TITLE_EXCLUDE) ? REGEX_MATCH_YES : REGEX_MATCH_NO;
    if (regex_match(rule_check_flag(rule, RULE_TITLE_VALID), &rule->title_regex, window_title) == regex_match_title) return false;

    int regex_match_role = rule_check_flag(rule, RULE_ROLE_EXCLUDE) ? REGEX_MATCH_YES : REGEX_MATCH_NO;
    if (regex_match(rule_check_flag(rule, RULE_ROLE_VALID), &rule->role_regex, window_role) == regex_match_role) return false;

    int regex_match_subrole = rule_check_flag(rule, RULE_SUBROLE_EXCLUDE) ? REGEX_MATCH_YES : REGEX_MATCH_NO;
    if (regex_match(rule_check_flag(rule, RULE_SUBROLE_VALID), &rule->subrole_regex, window_subrole) == regex_match_subrole) return false;

    return true;
}

void window_manager_apply_manage_rule_effects_to_window(struct space_manager *sm, struct window_manager *wm, struct window *window, struct rule_effects *effects)
{
    if (effects->manage == RULE_PROP_ON) {
        window_set_rule_flag(window, WINDOW_RULE_MANAGED);
        window_manager_make_window_floating(sm, wm, window, false, true, FLOAT_RULE);
    } else if (effects->manage == RULE_PROP_OFF) {
        window_clear_rule_flag(window, WINDOW_RULE_MANAGED);
        window_manager_make_window_floating(sm, wm, window, true, true, FLOAT_RULE);
    }
}

void window_manager_apply_manage_rules_to_window(struct space_manager *sm, struct window_manager *wm, struct window *window, char *window_title, char *window_role, char *window_subrole, bool one_shot_rules)
{
    bool match = false;
    struct rule_effects effects = {0};

    for (int i = 0; i < buf_len(wm->rules); ++i) {
        if (one_shot_rules || !rule_check_flag(&wm->rules[i], RULE_ONE_SHOT)) {
            if (window_manager_rule_matches_window(&wm->rules[i], window, window_title, window_role, window_subrole)) {
                if (wm->rules[i].effects.manage == RULE_PROP_ON) {
                    if (!rule_check_flag(&wm->rules[i], RULE_ROLE_VALID)    && !string_equals(window_role   , "AXWindow"))         continue;
                    if (!rule_check_flag(&wm->rules[i], RULE_SUBROLE_VALID) && !string_equals(window_subrole, "AXStandardWindow")) continue;
                }

                match = true;
                rule_combine_effects(&wm->rules[i].effects, &effects);

                if (rule_check_flag(&wm->rules[i], RULE_ONE_SHOT)) rule_set_flag(&wm->rules[i], RULE_ONE_SHOT_REMOVE);
            }
        }
    }

    if (match) window_manager_apply_manage_rule_effects_to_window(sm, wm, window, &effects);
    free(effects.scratchpad);
}

void window_manager_apply_rules_to_window(struct space_manager *sm, struct window_manager *wm, struct window *window, char *window_title, char *window_role, char *window_subrole, bool one_shot_rules)
{
    bool match = false;
    struct rule_effects effects = {0};

    for (int i = 0; i < buf_len(wm->rules); ++i) {
        if (one_shot_rules || !rule_check_flag(&wm->rules[i], RULE_ONE_SHOT)) {
            if (window_manager_rule_matches_window(&wm->rules[i], window, window_title, window_role, window_subrole)) {
                if (!window_check_rule_flag(window, WINDOW_RULE_MANAGED)) {
                    if (!rule_check_flag(&wm->rules[i], RULE_ROLE_VALID)    && !string_equals(window_role   , "AXWindow"))         continue;
                    if (!rule_check_flag(&wm->rules[i], RULE_SUBROLE_VALID) && !string_equals(window_subrole, "AXStandardWindow")) continue;
                }

                match = true;
                rule_combine_effects(&wm->rules[i].effects, &effects);

                if (rule_check_flag(&wm->rules[i], RULE_ONE_SHOT)) rule_set_flag(&wm->rules[i], RULE_ONE_SHOT_REMOVE);
            }
        }
    }

    if (match) window_manager_apply_rule_effects_to_window(sm, wm, window, &effects);
    free(effects.scratchpad);
}

void window_manager_set_focus_follows_mouse(struct window_manager *wm, enum ffm_mode mode)
{
    if (mode == FFM_DISABLED) {
        mouse_handler_begin(&g_mouse_state, MOUSE_EVENT_MASK);
    } else {
        mouse_handler_begin(&g_mouse_state, MOUSE_EVENT_MASK_FFM);
    }

    wm->ffm_mode = mode;
}

void window_manager_set_window_sublayer_auto_enabled(struct window_manager *wm, bool enabled)
{
    wm->enable_window_sublayer_auto = enabled;
    table_for (struct window *window, wm->window, {
        if (window->layer == LAYER_AUTO) {
            window_manager_set_window_layer(window, LAYER_AUTO);
        }
    })
}

void window_manager_set_manage_enabled(struct space_manager *sm, struct window_manager *wm, bool enabled)
{
    wm->manage = enabled;
    // Rule-managed windows, including explicitly tiled windows, keep their
    // intentional state across global management changes.
    table_for (struct window *window, wm->window, {
        if (!window_manager_is_window_eligible(window))         continue;
        if (window_check_rule_flag(window, WINDOW_RULE_MANAGED) || window->scratchpad) continue;
        // Never turn an explicit floating decision into a global exclusion.
        // When reenabled, only automatically/global-excluded windows may retry.
        if (!enabled && !window_check_flag(window, WINDOW_FLOAT))
            window_manager_make_window_floating(sm, wm, window, true, true, FLOAT_GLOBAL);
        else if (enabled && float_policy_recoverable(window->float_origin))
            window->float_probe_after_ns = 0;
    })
}

void window_manager_set_window_opacity_enabled(struct window_manager *wm, bool enabled)
{
    wm->enable_window_opacity = enabled;
    table_for (struct window *window, wm->window, {
        if (window_manager_is_window_eligible(window)) {
            window_manager_set_opacity(wm, window, enabled ? window->opacity : 1.0f);
        }
    })
}

void window_manager_center_mouse(struct window_manager *wm, struct window *window)
{
    if (window_check_rule_flag(window, WINDOW_RULE_MFF)) {
        if (!window_check_rule_flag(window, WINDOW_RULE_MFF_VALUE)) {
            return;
        }
    } else {
        if (!wm->enable_mff) {
            return;
        }
    }

    CGPoint cursor;
    SLSGetCurrentCursorLocation(g_connection, &cursor);
    if (CGRectContainsPoint(window->frame, cursor)) return;

    uint32_t did = window_display_id(window->id);
    if (!did) return;

    CGPoint center = {
        window->frame.origin.x + window->frame.size.width / 2,
        window->frame.origin.y + window->frame.size.height / 2
    };

    CGRect bounds = CGDisplayBounds(did);
    if (!CGRectContainsPoint(bounds, center)) return;

    CGWarpMouseCursorPosition(center);
}

bool window_manager_should_manage_window(struct window *window)
{
    if (!window->is_root)                           return false;
    if (window_check_flag(window, WINDOW_FLOAT))    return false;
    if (window->sticky_requested || window_is_sticky(window->id)) return false;
    if (window_check_flag(window, WINDOW_MINIMIZE)) return false;
    if (window->application->is_hidden)             return false;

    //
    // NOTE(yabai-plus): never manage zero-area windows. Some apps (e.g. zoom.us)
    // keep an invisible 0x0 AXStandardWindow alive; tiling it reserves a phantom
    // BSP slot -- an empty gap in the layout -- while the real window is left
    // floating and untouched. A window that legitimately starts at 0x0 is still
    // tiled once it has a real frame, since this gate reads the live cached frame
    // on every (re-)evaluation.
    //
    if (window->frame.size.width <= 0.0f || window->frame.size.height <= 0.0f) return false;

    if (!g_window_manager.manage && !window_check_rule_flag(window, WINDOW_RULE_MANAGED)) return false;

    return (window_is_standard(window) && window_level_is_standard(window) && window_can_move(window)) || window_check_rule_flag(window, WINDOW_RULE_MANAGED);
}

struct view *window_manager_find_managed_window(struct window_manager *wm, struct window *window)
{
    return table_find(&wm->managed_window, &window->id);
}

void window_manager_remove_managed_window(struct window_manager *wm, uint32_t wid)
{
    table_remove(&wm->managed_window, &wid);
}

bool window_manager_add_managed_window(struct window_manager *wm, struct window *window, struct view *view)
{
    if (!window || !view || view->layout == VIEW_FLOAT) return false;
    struct view *previous = window_manager_find_managed_window(wm, window);
    if (previous && previous != view) return false;
    if (!view_find_window_node(view, window->id)) {
        if (previous == view) window_manager_remove_managed_window(wm, window->id);
        window_manager_adjust_layer(window, LAYER_NORMAL);
        return false;
    }
    table_add(&wm->managed_window, &window->id, view);
    window_manager_purify_window(wm, window);
    return true;
}

enum window_op_error window_manager_adjust_window_ratio(struct window_manager *wm, struct window *window, int type, float ratio)
{
    TIME_FUNCTION;

    struct view *view = window_manager_find_managed_window(wm, window);
    if (!view) return WINDOW_OP_ERROR_INVALID_SRC_VIEW;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node || !node->parent) return WINDOW_OP_ERROR_INVALID_SRC_NODE;

    switch (type) {
    case TYPE_REL: {
        node->parent->ratio = clampf_range(node->parent->ratio + ratio, 0.1f, 0.9f);
    } break;
    case TYPE_ABS: {
        node->parent->ratio = clampf_range(ratio, 0.1f, 0.9f);
    } break;
    }

    window_node_update(view, node->parent);

    if (space_is_visible(view->sid)) {
        window_node_flush(node->parent);
    } else {
        view_set_flag(view, VIEW_IS_DIRTY);
    }

    return WINDOW_OP_ERROR_SUCCESS;
}

enum window_op_error window_manager_move_window_relative(struct window_manager *wm, struct window *window, int type, float dx, float dy)
{
    TIME_FUNCTION;

    struct view *view = window_manager_find_managed_window(wm, window);
    if (view) return WINDOW_OP_ERROR_INVALID_SRC_VIEW;

    if (type == TYPE_REL) {
        dx += window->frame.origin.x;
        dy += window->frame.origin.y;
    }

    window_manager_animate_window((struct window_capture) { .window = window, .x = dx, .y = dy, .w = window->frame.size.width, .h = window->frame.size.height });
    return WINDOW_OP_ERROR_SUCCESS;
}

void window_manager_resize_window_relative_internal(struct window *window, CGRect frame, int direction, float dx, float dy, bool animate)
{
    TIME_FUNCTION;

    int x_mod = (direction & HANDLE_LEFT) ? -1 : (direction & HANDLE_RIGHT)  ? 1 : 0;
    int y_mod = (direction & HANDLE_TOP)  ? -1 : (direction & HANDLE_BOTTOM) ? 1 : 0;

    float fw = max(1, frame.size.width  + dx * x_mod);
    float fh = max(1, frame.size.height + dy * y_mod);
    float fx = (direction & HANDLE_LEFT) ? frame.origin.x + frame.size.width  - fw : frame.origin.x;
    float fy = (direction & HANDLE_TOP)  ? frame.origin.y + frame.size.height - fh : frame.origin.y;

    if (animate) {
        window_manager_animate_window((struct window_capture) { .window = window, .x = fx, .y = fy, .w = fw, .h = fh });
    } else {
        AX_ENHANCED_UI_WORKAROUND(window->application->ref, {
            window_manager_move_window(window, fx, fy);
            window_manager_resize_window(window, fw, fh);
        });
    }
}

enum window_op_error window_manager_resize_window_relative(struct window_manager *wm, struct window *window, int direction, float dx, float dy, enum resize_mode mode)
{
    TIME_FUNCTION;

    bool animate = mode != RESIZE_LIVE;
    struct view *view = window_manager_find_managed_window(wm, window);
    if (view) {
        if (direction == HANDLE_ABS) return WINDOW_OP_ERROR_INVALID_OPERATION;
        if (mode != RESIZE_COMMAND && view_is_invalid(view)) return WINDOW_OP_ERROR_INVALID_SRC_VIEW;

        struct window_node *node = view_find_window_node(view, window->id);
        if (!node) return WINDOW_OP_ERROR_INVALID_SRC_NODE;

        struct window_node *x_fence = NULL;
        struct window_node *y_fence = NULL;

        if (direction & HANDLE_TOP)    x_fence = window_node_fence(node, DIR_NORTH);
        if (direction & HANDLE_BOTTOM) x_fence = window_node_fence(node, DIR_SOUTH);
        if (direction & HANDLE_LEFT)   y_fence = window_node_fence(node, DIR_WEST);
        if (direction & HANDLE_RIGHT)  y_fence = window_node_fence(node, DIR_EAST);
        if (!x_fence && !y_fence)      return WINDOW_OP_ERROR_INVALID_DST_NODE;

        if (y_fence) {
            float sr = y_fence->ratio + (float) dx / (float) y_fence->area.w;
            y_fence->ratio = animate ? clampf_range(sr, 0.1f, 0.9f)
                                    : view_clamp_split_ratio(view, y_fence, sr);
        }

        if (x_fence) {
            float sr = x_fence->ratio + (float) dy / (float) x_fence->area.h;
            x_fence->ratio = animate ? clampf_range(sr, 0.1f, 0.9f)
                                    : view_clamp_split_ratio(view, x_fence, sr);
        }

        if (mode == RESIZE_COMMAND) view_update(view);
        else view_reflow(view);
        if (animate) {
            view_flush(view);
        } else if (view_flush_direct(view)) {
            // A stable, delayed AX observation established a new client
            // minimum. Clamp the current split without snapping back to the
            // gesture's previous or initial ratio.
            if (y_fence) {
                y_fence->ratio = view_clamp_split_ratio(view, y_fence, y_fence->ratio);
            }
            if (x_fence) {
                x_fence->ratio = view_clamp_split_ratio(view, x_fence, x_fence->ratio);
            }
            view_reflow(view);
            view_flush_direct(view);
        }
    } else {
        if (direction == HANDLE_ABS) {
            if (animate) {
                window_manager_animate_window((struct window_capture) { .window = window, .x = window->frame.origin.x, .y = window->frame.origin.y, .w = dx, .h = dy });
            } else {
                AX_ENHANCED_UI_WORKAROUND(window->application->ref, { window_manager_resize_window(window, dx, dy); });
            }
        } else {
            window_manager_resize_window_relative_internal(window, window_ax_frame(window), direction, dx, dy, animate);
        }
    }

    return WINDOW_OP_ERROR_SUCCESS;
}

void window_manager_move_window(struct window *window, float x, float y)
{
    layout_effect_invalidate(window);
    CGPoint position = CGPointMake(x, y);
    CFTypeRef position_ref = AXValueCreate(kAXValueTypeCGPoint, (void *) &position);
    if (!position_ref) return;

    diag_ax_set(window->ref, kAXPositionAttribute, position_ref);
    CFRelease(position_ref);
}

void window_manager_resize_window(struct window *window, float width, float height)
{
    layout_effect_invalidate(window);
    CGSize size = CGSizeMake(width, height);
    CFTypeRef size_ref = AXValueCreate(kAXValueTypeCGSize, (void *) &size);
    if (!size_ref) return;

    diag_ax_set(window->ref, kAXSizeAttribute, size_ref);
    CFRelease(size_ref);
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wmissing-field-initializers"
static inline void window_manager_notify_jankyborders(struct window_animation *animation_list, int animation_count, uint32_t event, bool skip, bool wait)
{
    mach_port_t port;
    if (g_bs_port && bootstrap_look_up(g_bs_port, "git.felix.jbevent", &port) == KERN_SUCCESS) {
        struct {
            uint32_t event;
            uint32_t count;
            uint32_t proxy_wid[512];
            uint32_t real_wid[512];
        } data = { event, 0 };

        for (int i = 0; i < animation_count; ++i) {
            if (skip && __atomic_load_n(&animation_list[i].skip, __ATOMIC_RELAXED)) continue;

            if (data.count == 512) {
                mach_send(port, &data, sizeof(data));
                data.count = 0;
            }
            data.proxy_wid[data.count] = animation_list[i].proxy.id;
            data.real_wid[data.count]  = animation_list[i].wid;

            ++data.count;
        }

        mach_send(port, &data, sizeof(data));
        mach_port_deallocate(mach_task_self(), port);
        if (wait) usleep(20000);
    }
}
#pragma clang diagnostic pop

static void window_manager_create_window_proxy(int animation_connection, float alpha, struct window_proxy *proxy)
{
    if (!proxy->image) return;

    CFTypeRef frame_region;
    CGSNewRegionWithRect(&proxy->frame, &frame_region);
    CFTypeRef empty_region = CGRegionCreateEmptyRegion();

    uint64_t tags = 1ULL << 46;
    SLSNewWindowWithOpaqueShapeAndContext(animation_connection, 2, frame_region, empty_region, 13|(1 << 18), &tags, 0, 0, 64, &proxy->id, NULL);
    sls_window_disable_shadow(proxy->id);
    SLSSetWindowOpacity(animation_connection, proxy->id, 0);
    SLSSetWindowResolution(animation_connection, proxy->id, 2.0f);
    SLSSetWindowAlpha(animation_connection, proxy->id, alpha);
    SLSSetWindowLevel(animation_connection, proxy->id, proxy->level);
    SLSSetWindowSubLevel(animation_connection, proxy->id, proxy->sub_level);
    proxy->context = SLWindowContextCreate(animation_connection, proxy->id, 0);

    CGRect frame = { {0, 0}, proxy->frame.size };
    CGContextClearRect(proxy->context, frame);
    CGContextDrawImage(proxy->context, frame, proxy->image);
    CGContextFlush(proxy->context);
    CFRelease(frame_region);
    CFRelease(empty_region);
}

static void window_manager_destroy_window_proxy(int animation_connection, struct window_proxy *proxy)
{
    if (proxy->image) {
        CFRelease(proxy->image);
        proxy->image = NULL;
    }

    if (proxy->context) {
        CGContextRelease(proxy->context);
        proxy->context = NULL;
    }

    if (proxy->id) {
        SLSReleaseWindow(animation_connection, proxy->id);
        proxy->id = 0;
    }
}

static void *window_manager_build_window_proxy_thread_proc(void *data)
{
    struct window_animation *animation = data;

    float alpha = 1.0f;
    SLSGetWindowAlpha(animation->cid, animation->wid, &alpha);
    animation->proxy.level = window_level(animation->wid);
    animation->proxy.sub_level = window_sub_level(animation->wid);
    SLSGetWindowBounds(animation->cid, animation->wid, &animation->proxy.frame);
    animation->proxy.tx = animation->proxy.frame.origin.x;
    animation->proxy.ty = animation->proxy.frame.origin.y;
    animation->proxy.tw = animation->proxy.frame.size.width;
    animation->proxy.th = animation->proxy.frame.size.height;

    CFArrayRef image_array = SLSHWCaptureWindowList(animation->cid, &animation->wid, 1, (1 << 11) | (1 << 8));
    if (image_array) {
        animation->proxy.image = alpha == 1.0f
                               ? (CGImageRef) CFRetain(CFArrayGetValueAtIndex(image_array, 0))
                               : cgimage_restore_alpha((CGImageRef) CFArrayGetValueAtIndex(image_array, 0));
        CFRelease(image_array);
    } else {
        animation->proxy.image = NULL;
    }

    window_manager_create_window_proxy(animation->cid, alpha, &animation->proxy);
    return NULL;
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-parameter"
static CVReturn window_manager_animate_window_list_thread_proc(CVDisplayLinkRef link, const CVTimeStamp *now, const CVTimeStamp *output_time, CVOptionFlags flags, CVOptionFlags *flags_out, void *data)
{
    struct window_animation_context *context = data;
    int animation_count = context->animation_count;

    uint64_t current_clock = output_time->hostTime;
    if (!context->animation_clock) context->animation_clock = now->hostTime;

    double t = (double)(current_clock - context->animation_clock) / (double)(context->animation_duration * g_cv_host_clock_frequency);
    if (t <= 0.0) t = 0.0f;
    if (t >= 1.0) t = 1.0f;

    float mt;
    switch (context->animation_easing) {
#define ANIMATION_EASING_TYPE_ENTRY(value) case value##_type: mt = value(t); break;
        ANIMATION_EASING_TYPE_LIST
#undef ANIMATION_EASING_TYPE_ENTRY
    }

    CFTypeRef transaction = SLSTransactionCreate(context->animation_connection);
    for (int i = 0; i < animation_count; ++i) {
        if (__atomic_load_n(&context->animation_list[i].skip, __ATOMIC_RELAXED)) continue;

        context->animation_list[i].proxy.tx = lerp(context->animation_list[i].proxy.frame.origin.x,    mt, context->animation_list[i].x);
        context->animation_list[i].proxy.ty = lerp(context->animation_list[i].proxy.frame.origin.y,    mt, context->animation_list[i].y);
        context->animation_list[i].proxy.tw = lerp(context->animation_list[i].proxy.frame.size.width,  mt, context->animation_list[i].w);
        context->animation_list[i].proxy.th = lerp(context->animation_list[i].proxy.frame.size.height, mt, context->animation_list[i].h);

        CGAffineTransform transform = CGAffineTransformMakeTranslation(-context->animation_list[i].proxy.tx, -context->animation_list[i].proxy.ty);
        CGAffineTransform scale = CGAffineTransformMakeScale(context->animation_list[i].proxy.frame.size.width / context->animation_list[i].proxy.tw, context->animation_list[i].proxy.frame.size.height / context->animation_list[i].proxy.th);
        SLSTransactionSetWindowTransform(transaction, context->animation_list[i].proxy.id, 0, 0, CGAffineTransformConcat(transform, scale));

        float alpha = 0.0f;
        SLSGetWindowAlpha(context->animation_connection, context->animation_list[i].wid, &alpha);
        if (alpha != 0.0f) SLSTransactionSetWindowAlpha(transaction, context->animation_list[i].proxy.id, alpha);
    }
    SLSTransactionCommit(transaction, 0);
    CFRelease(transaction);
    if (t != 1.0f) goto out;

    pthread_mutex_lock(&g_window_manager.window_animations_lock);
    SLSDisableUpdate(context->animation_connection);
    window_manager_notify_jankyborders(context->animation_list, context->animation_count, 1326, true, true);
    scripting_addition_swap_window_proxy_out(context->animation_list, context->animation_count);
    for (int i = 0; i < animation_count; ++i) {
        if (__atomic_load_n(&context->animation_list[i].skip, __ATOMIC_RELAXED)) continue;

        table_remove(&g_window_manager.window_animations_table, &context->animation_list[i].wid);
        window_manager_destroy_window_proxy(context->animation_connection, &context->animation_list[i].proxy);

    }
    SLSReenableUpdate(context->animation_connection);
    pthread_mutex_unlock(&g_window_manager.window_animations_lock);

    SLSReleaseConnection(context->animation_connection);
    free(context->animation_list);
    free(context);

    CVDisplayLinkStop(link);
    CVDisplayLinkRelease(link);

out:
    return kCVReturnSuccess;
}
#pragma clang diagnostic pop

void window_manager_animate_window_list_async(struct window_capture *window_list, int window_count)
{
    struct window_animation_context *context = malloc(sizeof(struct window_animation_context));

    SLSNewConnection(0, &context->animation_connection);
    context->animation_count    = window_count;
    context->animation_list     = malloc(window_count * sizeof(struct window_animation));
    context->animation_duration = g_window_manager.window_animation_duration;
    context->animation_easing   = g_window_manager.window_animation_easing;
    context->animation_clock    = 0;

    int thread_count = 0;
    pthread_t *threads = ts_alloc_list(pthread_t, window_count);

    TIME_BODY(window_manager_animate_window_list_async___prep_proxies, {
    SLSDisableUpdate(context->animation_connection);
    pthread_mutex_lock(&g_window_manager.window_animations_lock);
    for (int i = 0; i < window_count; ++i) {
        context->animation_list[i].window = window_list[i].window;
        context->animation_list[i].wid    = window_list[i].window->id;
        context->animation_list[i].x      = window_list[i].x;
        context->animation_list[i].y      = window_list[i].y;
        context->animation_list[i].w      = window_list[i].w;
        context->animation_list[i].h      = window_list[i].h;
        context->animation_list[i].cid    = context->animation_connection;
        context->animation_list[i].skip   = false;
        memset(&context->animation_list[i].proxy, 0, sizeof(struct window_proxy));

        struct window_animation *existing_animation = table_find(&g_window_manager.window_animations_table, &context->animation_list[i].wid);
        if (existing_animation) {
            __atomic_store_n(&existing_animation->skip, true, __ATOMIC_RELEASE);

            context->animation_list[i].proxy.frame.origin.x    = (int)(existing_animation->proxy.tx);
            context->animation_list[i].proxy.frame.origin.y    = (int)(existing_animation->proxy.ty);
            context->animation_list[i].proxy.frame.size.width  = (int)(existing_animation->proxy.tw);
            context->animation_list[i].proxy.frame.size.height = (int)(existing_animation->proxy.th);
            context->animation_list[i].proxy.tx                = (int)(existing_animation->proxy.tx);
            context->animation_list[i].proxy.ty                = (int)(existing_animation->proxy.ty);
            context->animation_list[i].proxy.tw                = (int)(existing_animation->proxy.tw);
            context->animation_list[i].proxy.th                = (int)(existing_animation->proxy.th);
            context->animation_list[i].proxy.level             = existing_animation->proxy.level;
            context->animation_list[i].proxy.sub_level         = existing_animation->proxy.sub_level;
            context->animation_list[i].proxy.image             = existing_animation->proxy.image
                                                               ? (CGImageRef) CFRetain(existing_animation->proxy.image)
                                                               : NULL;
            __asm__ __volatile__ ("" ::: "memory");

            float alpha = 1.0f;
            SLSGetWindowAlpha(context->animation_connection, context->animation_list[i].wid, &alpha);
            window_manager_create_window_proxy(context->animation_connection, alpha, &context->animation_list[i].proxy);
            window_manager_notify_jankyborders(&context->animation_list[i], 1, 1325, true, false);
            window_manager_notify_jankyborders(existing_animation, 1, 1326, false, false);

            CFTypeRef transaction = SLSTransactionCreate(context->animation_connection);
            SLSTransactionOrderWindowGroup(transaction, context->animation_list[i].proxy.id, 1, context->animation_list[i].wid);
            SLSTransactionSetWindowSystemAlpha(transaction, existing_animation->proxy.id, 0);
            SLSTransactionCommit(transaction, 0);
            CFRelease(transaction);

            table_remove(&g_window_manager.window_animations_table, &context->animation_list[i].wid);
            window_manager_destroy_window_proxy(existing_animation->cid, &existing_animation->proxy);
        } else {
            pthread_t thread;
            if (pthread_create(&thread, NULL, &window_manager_build_window_proxy_thread_proc, &context->animation_list[i]) == 0) {
                threads[thread_count++] = thread;
            } else {
                window_manager_build_window_proxy_thread_proc(&context->animation_list[i]);
            }
        }

        table_add(&g_window_manager.window_animations_table, &context->animation_list[i].wid, &context->animation_list[i]);
    }
    pthread_mutex_unlock(&g_window_manager.window_animations_lock);
    });

    TIME_BODY(window_manager_animate_window_list_async___wait_for_threads, {
    for (int i = 0; i < thread_count; ++i) {
        pthread_join(threads[i], NULL);
    }
    });

    TIME_BODY(window_manager_animate_window_list_async___swap_proxy_in, {
    scripting_addition_swap_window_proxy_in(context->animation_list, context->animation_count);
    });

    TIME_BODY(window_manager_animate_window_list_async___notify_jb, {
    window_manager_notify_jankyborders(context->animation_list, context->animation_count, 1325, true, false);
    });

    TIME_BODY(window_manager_animate_window_list_async___set_frame, {
    for (int i = 0; i < window_count; ++i) {
        window_manager_set_window_frame(context->animation_list[i].window, context->animation_list[i].x, context->animation_list[i].y, context->animation_list[i].w, context->animation_list[i].h);
    }
    });

    CVDisplayLinkRef link;
    SLSReenableUpdate(context->animation_connection);
    CVDisplayLinkCreateWithActiveCGDisplays(&link);
    CVDisplayLinkSetOutputCallback(link, window_manager_animate_window_list_thread_proc, context);
    CVDisplayLinkStart(link);
}

void window_manager_animate_window_list(struct window_capture *window_list, int window_count)
{
    TIME_FUNCTION;

    if (g_window_manager.window_animation_duration) {
        window_manager_animate_window_list_async(window_list, window_count);
    } else {
        for (int i = 0; i < window_count; ++i) {
            window_manager_set_window_frame(window_list[i].window, window_list[i].x, window_list[i].y, window_list[i].w, window_list[i].h);
        }
    }
}

void window_manager_animate_window(struct window_capture capture)
{
    TIME_FUNCTION;

    if (g_window_manager.window_animation_duration) {
        window_manager_animate_window_list_async(&capture, 1);
    } else {
        window_manager_set_window_frame(capture.window, capture.x, capture.y, capture.w, capture.h);
    }
}

void window_manager_set_window_frame(struct window *window, float x, float y, float width, float height)
{
    //
    // NOTE(asmvik): Attempting to check the window frame cache to prevent unnecessary movement and resize calls to the AX API
    // is not reliable because it is possible to perform operations that should be applied, at a higher rate than the AX API events
    // are received, causing our cache to become out of date and incorrectly guard against some changes that **should** be applied.
    // This causes the window layout to **not** be modified the way we expect.
    //
    // A possible solution is to use the faster CG window notifications, as they are **a lot** more responsive, and can be used to
    // track changes to the window frame in real-time without delay.
    //

    // Same legacy size-position-size sequence and enhanced-UI restoration,
    // with explicit per-call status rather than treating submission as success.
    layout_effect_begin(window,CGRectMake(x,y,width,height));
    bool eui=ax_enhanced_userinterface(window->application->ref);
    if(eui) layout_effect_write(window,0,diag_ax_set(window->application->ref,kAXEnhancedUserInterface,kCFBooleanFalse));
    CGPoint position=CGPointMake(x,y);
    CGSize size=CGSizeMake(width,height);
    CFTypeRef position_ref=AXValueCreate(kAXValueTypeCGPoint,&position);
    CFTypeRef size_ref=AXValueCreate(kAXValueTypeCGSize,&size);
    layout_effect_write(window,1,size_ref?diag_ax_set(window->ref,kAXSizeAttribute,size_ref):kAXErrorFailure);
    layout_effect_write(window,2,position_ref?diag_ax_set(window->ref,kAXPositionAttribute,position_ref):kAXErrorFailure);
    layout_effect_write(window,3,size_ref?diag_ax_set(window->ref,kAXSizeAttribute,size_ref):kAXErrorFailure);
    if(position_ref) CFRelease(position_ref);
    if(size_ref) CFRelease(size_ref);
    if(eui) layout_effect_write(window,4,diag_ax_set(window->application->ref,kAXEnhancedUserInterface,kCFBooleanTrue));
    layout_effect_end(window);
}

// A live resize must not expose the three separate AX writes used by the
// generic setter. Size/position changes are not atomic in Accessibility, but
// two writes are preferable to three, and an unchanged axis needs no write.
// For top/left-edge resizing, grow by moving first and shrink by sizing first
// to avoid a transient expansion beyond the stationary opposite edge.
struct bsp_live_frame_plan {
    bool move;
    bool resize;
    bool move_first;
};

static struct bsp_live_frame_plan bsp_plan_live_frame_write(CGRect previous, CGRect target)
{
    bool move = !CGPointEqualToPoint(previous.origin, target.origin);
    bool resize = !CGSizeEqualToSize(previous.size, target.size);
    bool move_first = resize &&
        (target.size.width > previous.size.width ||
         target.size.height > previous.size.height);
    return (struct bsp_live_frame_plan) { move, resize, move_first };
}

void window_manager_set_window_frame_live(struct window *window, CGRect previous, CGRect target)
{
    struct bsp_live_frame_plan plan = bsp_plan_live_frame_write(previous, target);
    if (!plan.move && !plan.resize) return;

    uint64_t start = read_os_timer();
    if (!window->live_resize_eui_known) {
        window->live_resize_eui_enabled = ax_enhanced_userinterface(window->application->ref);
        window->live_resize_eui_known = true;
    }
    if (window->live_resize_eui_enabled) {
        diag_ax_set(window->application->ref, kAXEnhancedUserInterface, kCFBooleanFalse);
    }

    if (plan.move_first) {
        if (plan.move) window_manager_move_window(window, target.origin.x, target.origin.y);
        if (plan.resize) window_manager_resize_window(window, target.size.width, target.size.height);
    } else {
        if (plan.resize) window_manager_resize_window(window, target.size.width, target.size.height);
        if (plan.move) window_manager_move_window(window, target.origin.x, target.origin.y);
    }

    if (window->live_resize_eui_enabled) {
        diag_ax_set(window->application->ref, kAXEnhancedUserInterface, kCFBooleanTrue);
    }

    uint64_t elapsed = read_os_timer() - start;
    if (elapsed >= 20000000ULL) {
        debug("live_bsp_resize: slow AX write app=%s wid=%u elapsed=%.1fms move=%d resize=%d\n",
              window->application->name, window->id, (double) elapsed / 1000000.0,
              plan.move, plan.resize);
    }
}

void window_manager_set_purify_mode(struct window_manager *wm, enum purify_mode mode)
{
    wm->purify_mode = mode;
    table_for (struct window *window, wm->window, {
        if (window_manager_is_window_eligible(window)) {
            window_manager_purify_window(wm, window);
        }
    })
}

bool window_manager_set_opacity(struct window_manager *wm, struct window *window, float opacity)
{
    if (opacity == 0.0f) {
        if (wm->enable_window_opacity) {
            opacity = window->id == wm->focused_window_id ? wm->active_window_opacity : wm->normal_window_opacity;
        } else {
            opacity = 1.0f;
        }
    }

    return scripting_addition_set_opacity(window->id, opacity, wm->window_opacity_duration);
}

void window_manager_set_window_opacity(struct window_manager *wm, struct window *window, float opacity)
{
    if (!wm->enable_window_opacity)                 return;
    if (!window_manager_is_window_eligible(window)) return;
    if (window->opacity != 0.0f)                    return;

    window_manager_set_opacity(wm, window, opacity);
}

void window_manager_set_menubar_opacity(struct window_manager *wm, float opacity)
{
    wm->menubar_opacity = opacity;
    SLSSetMenuBarInsetAndAlpha(g_connection, 0, 1, opacity);
}

void window_manager_set_active_window_opacity(struct window_manager *wm, float opacity)
{
    wm->active_window_opacity = opacity;
    struct window *window = window_manager_focused_window(wm);
    if (window) window_manager_set_window_opacity(wm, window, wm->active_window_opacity);
}

void window_manager_set_normal_window_opacity(struct window_manager *wm, float opacity)
{
    wm->normal_window_opacity = opacity;
    table_for (struct window *window, wm->window, {
        if (window->id == wm->focused_window_id) continue;
        if (window_manager_is_window_eligible(window)) {
            window_manager_set_window_opacity(wm, window, wm->normal_window_opacity);
        }
    })
}

void window_manager_adjust_layer(struct window *window, int layer)
{
    if (window->layer != LAYER_AUTO) return;

    if (!g_window_manager.enable_window_sublayer_auto && layer == LAYER_BELOW) {
        layer = LAYER_NORMAL;
    }
    scripting_addition_set_layer(window->id, layer);
}

bool window_manager_set_window_layer(struct window *window, int layer)
{
    int parent_layer = layer;
    int child_layer = layer;

    if (layer == LAYER_AUTO) {
        bool below = g_window_manager.enable_window_sublayer_auto &&
                     window_manager_find_managed_window(&g_window_manager, window);
        parent_layer = below ? LAYER_BELOW : LAYER_NORMAL;
        child_layer = LAYER_NORMAL;
    }

    window->layer = layer;
    bool result = scripting_addition_set_layer(window->id, parent_layer);
    if (!result) return false;

    CFArrayRef window_list = SLSCopyAssociatedWindows(g_connection, window->id);
    if (!window_list) return result;

    int window_count = CFArrayGetCount(window_list);
    CFTypeRef query = SLSWindowQueryWindows(g_connection, window_list, window_count);
    CFTypeRef iterator = SLSWindowQueryResultCopyWindows(query);

    int relation_count = 0;
    uint32_t parent_list[window_count];
    uint32_t child_list[window_count];

    while (SLSWindowIteratorAdvance(iterator)) {
        parent_list[relation_count] = SLSWindowIteratorGetParentID(iterator);
        child_list[relation_count] = SLSWindowIteratorGetWindowID(iterator);
        ++relation_count;
    }

    int check_count = 1;
    uint32_t check_list[window_count];
    check_list[0] = window->id;

    for (int i = 0; i < check_count; ++i) {
        for (int j = 0; j < window_count; ++j) {
            if (parent_list[j] != check_list[i]) continue;
            scripting_addition_set_layer(child_list[j], child_layer);
            check_list[check_count++] = child_list[j];
        }
    }

    CFRelease(query);
    CFRelease(iterator);
    CFRelease(window_list);

    return result;
}

void window_manager_purify_window(struct window_manager *wm, struct window *window)
{
    int value;

    if (wm->purify_mode == PURIFY_DISABLED) {
        value = 1;
    } else if (wm->purify_mode == PURIFY_MANAGED) {
        value = window_manager_find_managed_window(wm, window) ? 0 : 1;
    } else /*if (wm->purify_mode == PURIFY_ALWAYS) */ {
        value = 0;
    }

    if (scripting_addition_set_shadow(window->id, value)) {
        if (value) {
            window_set_flag(window, WINDOW_SHADOW);
        } else {
            window_clear_flag(window, WINDOW_SHADOW);
        }
    }
}

int window_manager_find_rank_of_window_in_list(uint32_t wid, uint32_t *window_list, int window_count)
{
    for (int i = 0, rank = 0; i < window_count; ++i) {
        if (window_list[i] == wid) {
            return rank;
        } else {
            ++rank;
        }
    }

    return INT_MAX;
}

struct window *window_manager_find_window_on_space_by_rank_filtering_window(struct window_manager *wm, uint64_t sid, int rank, uint32_t filter_wid)
{
    int count;
    uint32_t *window_list = space_window_list(sid, &count, false);
    if (!window_list) return NULL;

    struct window *result = NULL;
    for (int i = 0, j = 0; i < count; ++i) {
        if (window_list[i] == filter_wid) continue;

        struct window *window = window_manager_find_window(wm, window_list[i]);
        if (!window) continue;

        if (++j == rank) {
            result = window;
            break;
        }
    }

    return result;
}

static inline bool window_manager_window_connection_is_jankyborders(int window_cid)
{
    static char process_name[PROC_PIDPATHINFO_MAXSIZE];

    pid_t window_pid = 0;
    SLSConnectionGetPID(window_cid, &window_pid);
    proc_name(window_pid, process_name, sizeof(process_name));

    return strcmp(process_name, "borders") == 0;
}

struct window *window_manager_find_window_at_point_filtering_window(struct window_manager *wm, CGPoint point, uint32_t filter_wid)
{
    CGPoint window_point;
    uint32_t window_id;
    int window_cid;

    SLSFindWindowAndOwner(g_connection, filter_wid, -1, 0, &point, &window_point, &window_id, &window_cid);
    if (g_connection == window_cid) SLSFindWindowAndOwner(g_connection, window_id, -1, 0, &point, &window_point, &window_id, &window_cid);

    if (window_manager_window_connection_is_jankyborders(window_cid)) {
        SLSFindWindowAndOwner(g_connection, window_id, -1, 0, &point, &window_point, &window_id, &window_cid);
        if (g_connection == window_cid) SLSFindWindowAndOwner(g_connection, window_id, -1, 0, &point, &window_point, &window_id, &window_cid);
    }

    return window_manager_find_window(wm, window_id);
}

struct window *window_manager_find_window_at_point(struct window_manager *wm, CGPoint point)
{
    CGPoint window_point;
    uint32_t window_id;
    int window_cid;

    SLSFindWindowAndOwner(g_connection, 0, 1, 0, &point, &window_point, &window_id, &window_cid);
    if (g_connection == window_cid) SLSFindWindowAndOwner(g_connection, window_id, -1, 0, &point, &window_point, &window_id, &window_cid);

    if (window_manager_window_connection_is_jankyborders(window_cid)) {
        SLSFindWindowAndOwner(g_connection, window_id, -1, 0, &point, &window_point, &window_id, &window_cid);
        if (g_connection == window_cid) SLSFindWindowAndOwner(g_connection, window_id, -1, 0, &point, &window_point, &window_id, &window_cid);
    }

    return window_manager_find_window(wm, window_id);
}

struct window *window_manager_find_window_below_cursor(struct window_manager *wm)
{
    CGPoint cursor;
    SLSGetCurrentCursorLocation(g_connection, &cursor);
    return window_manager_find_window_at_point(wm, cursor);
}

struct window *window_manager_find_closest_managed_window_in_direction(struct window_manager *wm, struct window *window, int direction)
{
    struct view *view = window_manager_find_managed_window(wm, window);
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node) return NULL;

    struct window_node *closest = view_find_window_node_in_direction(view, node, direction);
    if (!closest) return NULL;

    return window_manager_find_window(wm, closest->window_order[0]);
}

struct window *window_manager_find_prev_managed_window(struct space_manager *sm, struct window_manager *wm, struct window *window)
{
    struct view *view = space_manager_find_view(sm, space_manager_active_space());
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node) return NULL;

    struct window_node *prev = window_node_find_prev_leaf(node);
    if (!prev) return NULL;

    return window_manager_find_window(wm, prev->window_order[0]);
}

struct window *window_manager_find_next_managed_window(struct space_manager *sm, struct window_manager *wm, struct window *window)
{
    struct view *view = space_manager_find_view(sm, space_manager_active_space());
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node) return NULL;

    struct window_node *next = window_node_find_next_leaf(node);
    if (!next) return NULL;

    return window_manager_find_window(wm, next->window_order[0]);
}

struct window *window_manager_find_first_managed_window(struct space_manager *sm, struct window_manager *wm)
{
    struct view *view = space_manager_find_view(sm, space_manager_active_space());
    if (!view) return NULL;

    struct window_node *first = window_node_find_first_leaf(view->root);
    if (!first) return NULL;

    return window_manager_find_window(wm, first->window_order[0]);
}

struct window *window_manager_find_last_managed_window(struct space_manager *sm, struct window_manager *wm)
{
    struct view *view = space_manager_find_view(sm, space_manager_active_space());
    if (!view) return NULL;

    struct window_node *last = window_node_find_last_leaf(view->root);
    if (!last) return NULL;

    return window_manager_find_window(wm, last->window_order[0]);
}

struct window *window_manager_find_recent_managed_window(struct window_manager *wm)
{
    struct window *window = window_manager_find_window(wm, wm->last_window_id);
    if (!window) return NULL;

    struct view *view = window_manager_find_managed_window(wm, window);
    if (!view) return NULL;

    return window;
}

struct window *window_manager_find_prev_window_in_stack(struct space_manager *sm, struct window_manager *wm, struct window *window)
{
    struct view *view = space_manager_find_view(sm, space_manager_active_space());
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node) return NULL;

    for (int i = 1; i < node->window_count; ++i) {
        if (node->window_list[i] == window->id) {
            return window_manager_find_window(wm, node->window_list[i-1]);
        }
    }

    return NULL;
}

struct window *window_manager_find_next_window_in_stack(struct space_manager *sm, struct window_manager *wm, struct window *window)
{
    struct view *view = space_manager_find_view(sm, space_manager_active_space());
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node) return NULL;

    for (int i = 0; i < node->window_count - 1; ++i) {
        if (node->window_list[i] == window->id) {
            return window_manager_find_window(wm, node->window_list[i+1]);
        }
    }

    return NULL;
}

struct window *window_manager_find_first_window_in_stack(struct space_manager *sm, struct window_manager *wm, struct window *window)
{
    struct view *view = space_manager_find_view(sm, space_manager_active_space());
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node) return NULL;

    return node->window_count > 1 ? window_manager_find_window(wm, node->window_list[0]) : NULL;
}

struct window *window_manager_find_last_window_in_stack(struct space_manager *sm, struct window_manager *wm, struct window *window)
{
    struct view *view = space_manager_find_view(sm, space_manager_active_space());
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node) return NULL;

    return node->window_count > 1 ? window_manager_find_window(wm, node->window_list[node->window_count-1]) : NULL;
}

struct window *window_manager_find_recent_window_in_stack(struct space_manager *sm, struct window_manager *wm, struct window *window)
{
    struct view *view = space_manager_find_view(sm, space_manager_active_space());
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node) return NULL;

    return node->window_count > 1 ? window_manager_find_window(wm, node->window_order[1]) : NULL;
}

struct window *window_manager_find_window_in_stack(struct space_manager *sm, struct window_manager *wm, struct window *window, int index)
{
    struct view *view = space_manager_find_view(sm, space_manager_active_space());
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node) return NULL;

    return node->window_count > 1 && in_range_ii(index, 1, node->window_count) ? window_manager_find_window(wm, node->window_list[index-1]) : NULL;
}

struct window *window_manager_find_largest_managed_window(struct space_manager *sm, struct window_manager *wm)
{
    struct view *view = space_manager_find_view(sm, space_manager_active_space());
    if (!view) return NULL;

    uint32_t best_id   = 0;
    uint32_t best_area = 0;

    for (struct window_node *node = window_node_find_first_leaf(view->root); node != NULL; node = window_node_find_next_leaf(node)) {
        uint32_t area = node->area.w * node->area.h;
        if (area > best_area) {
            best_id   = node->window_order[0];
            best_area = area;
        }
    }

    return best_id ? window_manager_find_window(wm, best_id) : NULL;
}

struct window *window_manager_find_smallest_managed_window(struct space_manager *sm, struct window_manager *wm)
{
    struct view *view = space_manager_find_view(sm, space_manager_active_space());
    if (!view) return NULL;

    uint32_t best_id   = 0;
    uint32_t best_area = UINT32_MAX;

    for (struct window_node *node = window_node_find_first_leaf(view->root); node != NULL; node = window_node_find_next_leaf(node)) {
        uint32_t area = node->area.w * node->area.h;
        if (area <= best_area) {
            best_id   = node->window_order[0];
            best_area = area;
        }
    }

    return best_id ? window_manager_find_window(wm, best_id) : NULL;
}

struct window *window_manager_find_sibling_for_managed_window(struct window_manager *wm, struct window *window)
{
    struct view *view = window_manager_find_managed_window(wm, window);
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node || !node->parent) return NULL;

    struct window_node *sibling_node = window_node_is_left_child(node) ? node->parent->right : node->parent->left;
    if (!window_node_is_leaf(sibling_node)) return NULL;

    return window_manager_find_window(wm, sibling_node->window_order[0]);
}

struct window *window_manager_find_first_nephew_for_managed_window(struct window_manager *wm, struct window *window)
{
    struct view *view = window_manager_find_managed_window(wm, window);
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node || !node->parent) return NULL;

    struct window_node *sibling_node = window_node_is_left_child(node) ? node->parent->right : node->parent->left;
    if (window_node_is_leaf(sibling_node) || !window_node_is_leaf(sibling_node->left)) return NULL;

    return window_manager_find_window(wm, sibling_node->left->window_order[0]);
}

struct window *window_manager_find_second_nephew_for_managed_window(struct window_manager *wm, struct window *window)
{
    struct view *view = window_manager_find_managed_window(wm, window);
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node || !node->parent) return NULL;

    struct window_node *sibling_node = window_node_is_left_child(node) ? node->parent->right : node->parent->left;
    if (window_node_is_leaf(sibling_node) || !window_node_is_leaf(sibling_node->right)) return NULL;

    return window_manager_find_window(wm, sibling_node->right->window_order[0]);
}

struct window *window_manager_find_uncle_for_managed_window(struct window_manager *wm, struct window *window)
{
    struct view *view = window_manager_find_managed_window(wm, window);
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node || !node->parent) return NULL;

    struct window_node *grandparent = node->parent->parent;
    if (!grandparent) return NULL;

    struct window_node *uncle_node = window_node_is_left_child(node->parent) ? grandparent->right : grandparent->left;
    if (!window_node_is_leaf(uncle_node)) return NULL;

    return window_manager_find_window(wm, uncle_node->window_order[0]);
}

struct window *window_manager_find_first_cousin_for_managed_window(struct window_manager *wm, struct window *window)
{
    struct view *view = window_manager_find_managed_window(wm, window);
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node || !node->parent) return NULL;

    struct window_node *grandparent = node->parent->parent;
    if (!grandparent) return NULL;

    struct window_node *uncle_node = window_node_is_left_child(node->parent) ? grandparent->right : grandparent->left;
    if (window_node_is_leaf(uncle_node) || !window_node_is_leaf(uncle_node->left)) return NULL;

    return window_manager_find_window(wm, uncle_node->left->window_order[0]);
}

struct window *window_manager_find_second_cousin_for_managed_window(struct window_manager *wm, struct window *window)
{
    struct view *view = window_manager_find_managed_window(wm, window);
    if (!view) return NULL;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node || !node->parent) return NULL;

    struct window_node *grandparent = node->parent->parent;
    if (!grandparent) return NULL;

    struct window_node *uncle_node = window_node_is_left_child(node->parent) ? grandparent->right : grandparent->left;
    if (window_node_is_leaf(uncle_node) || !window_node_is_leaf(uncle_node->right)) return NULL;

    return window_manager_find_window(wm, uncle_node->right->window_order[0]);
}

static void window_manager_make_key_window(ProcessSerialNumber *window_psn, uint32_t window_id)
{
    //
    // :SynthesizedEvent
    //
    // NOTE(asmvik): These events will be picked up by an event-tap
    // registered at the "Annotated Session" location; specifying that an
    // event-tap is placed at the point where session events have been
    // annotated to flow to an application.
    //

    memset(g_event_bytes, 0, 0xf8);
    g_event_bytes[0x04] = 0xf8;
    g_event_bytes[0x3a] = 0x10;
    memcpy(g_event_bytes + 0x3c, &window_id, sizeof(uint32_t));
    memcpy(g_event_bytes + 0x14, "\x80\x84\x2e\xc1", 4);
    memcpy(g_event_bytes + 0x1c, "\x80\x84\x2e\xc1", 4);
    memcpy(g_event_bytes + 0x24, "\x80\x84\x2e\xc1", 4);
    memcpy(g_event_bytes + 0x2c, "\x80\x84\x2e\xc1", 4);

    g_event_bytes[0x08] = 0x01;
    SLPSPostEventRecordTo(window_psn, g_event_bytes);

    g_event_bytes[0x08] = 0x02;
    SLPSPostEventRecordTo(window_psn, g_event_bytes);
}

void window_manager_focus_window_without_raise(ProcessSerialNumber *window_psn, uint32_t window_id)
{
    TIME_FUNCTION;

    if (psn_equals(window_psn, &g_window_manager.focused_window_psn)) {
        memset(g_event_bytes, 0, 0xf8);
        g_event_bytes[0x04] = 0xf8;
        g_event_bytes[0x08] = 0x0d;

        g_event_bytes[0x8a] = 0x02;
        memcpy(g_event_bytes + 0x3c, &g_window_manager.focused_window_id, sizeof(uint32_t));
        SLPSPostEventRecordTo(&g_window_manager.focused_window_psn, g_event_bytes);

        //
        // @hack
        // Artificially delay the activation by 40ms. This is necessary
        // because some applications appear to be confused if both of
        // the events appear instantaneously.
        //

        usleep(40000);

        g_event_bytes[0x8a] = 0x01;
        memcpy(g_event_bytes + 0x3c, &window_id, sizeof(uint32_t));
        SLPSPostEventRecordTo(window_psn, g_event_bytes);
    }

    _SLPSSetFrontProcessWithOptions(window_psn, window_id, kCPSUserGenerated);
    window_manager_make_key_window(window_psn, window_id);
}

void window_manager_focus_window_with_raise(ProcessSerialNumber *window_psn, uint32_t window_id, AXUIElementRef window_ref)
{
    TIME_FUNCTION;

#if 1
    _SLPSSetFrontProcessWithOptions(window_psn, window_id, kCPSUserGenerated);
    window_manager_make_key_window(window_psn, window_id);
    AXUIElementPerformAction(window_ref, kAXRaiseAction);
#else
    scripting_addition_focus_window(window_id);
#endif
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
struct application *window_manager_focused_application(struct window_manager *wm)
{
    TIME_FUNCTION;

    ProcessSerialNumber psn = {0};
    _SLPSGetFrontProcess(&psn);

    pid_t pid=0;
    if(GetProcessPID(&psn,&pid)!=noErr || pid<=0) return NULL;
    struct application *application=window_manager_find_application(wm,pid);
    return application && psn_equals(&application->psn,&psn)?application:NULL;
}

struct window *window_manager_focused_window(struct window_manager *wm)
{
    TIME_FUNCTION;

    struct application *application = window_manager_focused_application(wm);
    if (!application) return NULL;

    uint32_t window_id = application_focused_window(application);
    return window_manager_find_window(wm, window_id);
}
#pragma clang diagnostic pop

bool window_manager_find_lost_front_switched_event(struct window_manager *wm, pid_t pid)
{
    return table_find(&wm->application_lost_front_switched_event, &pid) != NULL;
}

void window_manager_remove_lost_front_switched_event(struct window_manager *wm, pid_t pid)
{
    table_remove(&wm->application_lost_front_switched_event, &pid);
}

void window_manager_add_lost_front_switched_event(struct window_manager *wm, pid_t pid)
{
    table_add(&wm->application_lost_front_switched_event, &pid, (void *)(intptr_t) 1);
}

bool window_manager_find_lost_focused_event(struct window_manager *wm, uint32_t window_id)
{
    return table_find(&wm->window_lost_focused_event, &window_id) != NULL;
}

void window_manager_remove_lost_focused_event(struct window_manager *wm, uint32_t window_id)
{
    table_remove(&wm->window_lost_focused_event, &window_id);
}

void window_manager_add_lost_focused_event(struct window_manager *wm, uint32_t window_id)
{
    table_add(&wm->window_lost_focused_event, &window_id, (void *)(intptr_t) 1);
}

struct window *window_manager_find_window(struct window_manager *wm, uint32_t window_id)
{
    return table_find(&wm->window, &window_id);
}

void window_manager_remove_window(struct window_manager *wm, uint32_t window_id)
{
    table_remove(&wm->window, &window_id);
}

void window_manager_add_window(struct window_manager *wm, struct window *window)
{
    table_add(&wm->window, &window->id, window);
}

struct application *window_manager_find_application(struct window_manager *wm, pid_t pid)
{
    return table_find(&wm->application, &pid);
}

void window_manager_remove_application(struct window_manager *wm, pid_t pid)
{
    table_remove(&wm->application, &pid);
}

void window_manager_add_application(struct window_manager *wm, struct application *application)
{
    table_add(&wm->application, &application->pid, application);
}

struct window **window_manager_find_application_windows(struct window_manager *wm, struct application *application, int *window_count)
{
    *window_count = 0;
    struct window **window_list = ts_alloc_list(struct window *, wm->window.count);

    table_for (struct window *window, wm->window, {
        if (window->application == application) {
            window_list[(*window_count)++] = window;
        }
    })

    return window_list;
}

struct window *window_manager_create_and_add_window(struct space_manager *sm, struct window_manager *wm, struct application *application, AXUIElementRef window_ref, uint32_t window_id, enum admission_cause cause)
{
    return window_manager_register_window(sm,wm,window_create(application,window_ref,window_id),cause);
}

struct window *window_manager_register_window(struct space_manager *sm, struct window_manager *wm,
    struct window *window, enum admission_cause cause)
{
    window->admission_cause = cause;
    bool one_shot_rules = admission_is_creation(cause);
    struct application *application=window->application;
    char *window_title = window_title_ts(window);
    char *window_role = window_role_ts(window);
    char *window_subrole = window_subrole_ts(window);
    debug("%s:%d %s - %s (%s:%s:%d)\n", __FUNCTION__, window->id, window->application->name, window_title, window_role, window_subrole, window->is_root);

    struct r1_key registration_key={application->pid,window->id,application->reconcile_generation};
    if (window_is_unknown(window)) {
        struct r1_candidate *c=r1_find(&registration_recovery,registration_key);
        if(c) c->reason=R1_UNKNOWN;
        r1_note(&registration_recovery,registration_key,0,diag_now(),R1_UNKNOWN,0,0);
        debug("%s: ignoring AXUnknown window %s %d\n", __FUNCTION__, window->application->name, window->id);
        window_manager_remove_lost_focused_event(wm, window->id);
        window_destroy(window);
        return NULL;
    }

    //
    // NOTE(asmvik): Attempt to track **all** windows.
    //

    if (!window_observe(window)) {
        struct r1_candidate *c=r1_find(&registration_recovery,registration_key);
        if(c) c->reason=R1_OBSERVER_REJECTED;
        r1_note(&registration_recovery,registration_key,0,diag_now(),R1_OBSERVER_REJECTED,0,window->notification);
        debug("%s: could not observe %s %d\n", __FUNCTION__, window->application->name, window->id);
        window_manager_remove_lost_focused_event(wm, window->id);
        window_unobserve(window);
        window_destroy(window);
        return NULL;
    }

    if (window_manager_find_lost_focused_event(wm, window->id)) {
        event_loop_post(&g_event_loop, WINDOW_FOCUSED, (void *)window->event_token, SPACE_FOCUS_REPLAY);
        window_manager_remove_lost_focused_event(wm, window->id);
    }

    window_manager_add_window(wm, window);
    if(window->creation_path!=WINDOW_CREATION_RECONCILED)
        r1_finish(&registration_recovery,registration_key,0,diag_now(),R1_REGISTERED,0,0);

    //
    // NOTE(asmvik): However, only **root windows** are eligible for management.
    //

    if (window->is_root) {

        //
        // NOTE(asmvik): A lot of windows misreport their accessibility role, so we allow the user
        // to specify rules to make sure that we do in fact manage these windows properly.
        //
        // This part of the rule must be applied at this stage (prior to other rule properties), and if
        // no such rule matches this window, it will be ignored if it does not have a role of kAXWindowRole.
        //

        // manage=on and sticky=off normally tile on the active Space. During
        // recapture defer that implicit placement until membership is known.
        // Explicit Space/display rules still perform their own checked move.
        window->defer_active_space_tiling = !admission_is_creation(cause);
        window_manager_apply_manage_rules_to_window(sm, wm, window, window_title, window_role, window_subrole, one_shot_rules);

        if (window_manager_is_window_eligible(window)) {
            window->is_eligible = true;
            window_manager_apply_rules_to_window(sm, wm, window, window_title, window_role, window_subrole, one_shot_rules);
            window_manager_purify_window(wm, window);
            window_manager_set_window_opacity(wm, window, wm->normal_window_opacity);

            if (application->is_hidden)                              goto out;
            if (window_check_flag(window, WINDOW_MINIMIZE))          goto out;
            if (window_check_flag(window, WINDOW_FULLSCREEN))        goto out;
            if (window_check_rule_flag(window, WINDOW_RULE_MANAGED)) goto out;

            if (window_check_rule_flag(window, WINDOW_RULE_FULLSCREEN)) {
                window_clear_rule_flag(window, WINDOW_RULE_FULLSCREEN);
                goto out;
            }

            // A rule or scratchpad may already have supplied explicit intent.
            if (window->float_origin != FLOAT_NONE) goto out;
            unsigned reasons = float_policy_reasons(wm->manage,
                window->sticky_requested || window_is_sticky(window->id), window_can_move(window),
                window_is_standard(window), window_level_is_standard(window),
                window_can_resize(window), window_is_undersized(window),
                window->frame.size.width > 0 && window->frame.size.height > 0);
            if (reasons)
                window_manager_set_float_state(window, FLOAT_AUTO, reasons, FLOAT_AUTO);
        } else {
            debug("%s ignoring incorrectly marked window %s %d\n", __FUNCTION__, window->application->name, window->id);
            if (window->float_origin == FLOAT_NONE)
                window_manager_set_float_state(window, FLOAT_STRUCTURAL, FLOAT_REASON_INELIGIBLE, FLOAT_STRUCTURAL);

            //
            // NOTE(asmvik): Print window information when debug_output is enabled.
            // Useful for identifying and creating rules if this window should in fact be managed.
            //

            if (g_verbose) {
                fprintf(stdout, "window info: \n");
                window_serialize(stdout, window, 0);
                fprintf(stdout, "\n");
            }
        }
    } else {
        debug("%s ignoring child window %s %d\n", __FUNCTION__, window->application->name, window->id);
        window_manager_set_float_state(window, FLOAT_STRUCTURAL, FLOAT_REASON_NONROOT, FLOAT_STRUCTURAL);

        //
        // NOTE(asmvik): Print window information when debug_output is enabled.
        //

        if (g_verbose) {
            fprintf(stdout, "window info: \n");
            window_serialize(stdout, window, 0);
            fprintf(stdout, "\n");
        }
    }

out:
    window->defer_active_space_tiling = false;
    return window;
}

static void window_manager_remove_consumed_rules(struct window_manager *wm)
{
    int rule_len = buf_len(wm->rules);
    for (int i = 0; i < rule_len; ++i) {
        if (rule_check_flag(&wm->rules[i], RULE_ONE_SHOT_REMOVE)) {
            rule_destroy(&wm->rules[i]);
            if (buf_del_ordered(wm->rules, i)) {
                --i;
                --rule_len;
            }
        }
    }
}

struct window **window_manager_add_application_windows(struct space_manager *sm, struct window_manager *wm, struct application *application, int *count, enum admission_cause cause)
{
    *count = 0;
    CFArrayRef window_list = application_window_list(application);
    bool delayed = cause == ADMISSION_DELAYED_STARTUP;
    if (!window_list) {
        if (delayed) application->startup_refresh_on_activation = true;
        return NULL;
    }

    int window_count = CFArrayGetCount(window_list);
    struct window **list = ts_alloc_list(struct window *, window_count);

    for (int i = 0; i < window_count; ++i) {
        AXUIElementRef window_ref = CFArrayGetValueAtIndex(window_list, i);

        uint32_t window_id;
        if (!application_read_window_id(application, window_ref, &window_id)) {
            if (delayed) application->startup_refresh_on_activation = true;
            continue;
        }
        if (!window_id || window_manager_find_window(wm, window_id)) continue;

        struct window *window = window_manager_create_and_add_window(sm, wm, application, CFRetain(window_ref), window_id, cause);
        if (window) list[(*count)++] = window;
        else if (delayed) application->startup_refresh_on_activation = true;
    }

    if (admission_is_creation(cause)) window_manager_remove_consumed_rules(wm);

    CFRelease(window_list);
    return list;
}

static uint32_t *window_manager_existing_application_inventory(struct application *application, int *window_count, bool *complete)
{
    *window_count = 0;
    *complete = false;
    bool all_displays = true;
    int display_count;
    uint32_t *display_list = display_manager_active_display_list(&display_count);
    if (!display_list) return NULL;

    int space_count = 0;
    uint64_t *space_list = NULL;

    for (int i = 0; i < display_count; ++i) {
        int count;
        uint64_t *list = display_space_list(display_list[i], &count);
        if (!list) { all_displays = false; continue; }

        //
        // NOTE(asmvik): display_space_list(..) uses a linear allocator,
        // and so we only need to track the beginning of the first list along
        // with the total number of windows that have been allocated.
        //

        if (!space_list) space_list = list;
        space_count += count;
    }

    if (!space_list) return NULL;
    uint32_t *ids = space_read_windows(space_list, space_count, application ? application->connection : 0,
                                       window_count, true, complete);
    if (!all_displays) *complete = false;
    return ids;
}

static uint32_t *window_manager_existing_application_window_list(struct application *application, int *window_count)
{
    bool complete;
    uint32_t *ids = window_manager_existing_application_inventory(application, window_count, &complete);
    return application && !complete ? NULL : ids;
}

void window_manager_request_application_refresh(struct window_manager *wm, struct application *application)
{
    for (int i = 0; i < buf_len(wm->applications_to_refresh); ++i)
        if (wm->applications_to_refresh[i] == application) return;
    buf_push(wm->applications_to_refresh, application);
}

bool window_manager_add_existing_application_windows(struct space_manager *sm, struct window_manager *wm, struct application *application, int refresh_index)
{
    bool refresh = refresh_index != -1;
    if (refresh && (refresh_index < 0 || refresh_index >= buf_len(wm->applications_to_refresh) ||
                    wm->applications_to_refresh[refresh_index] != application ||
                    window_manager_find_application(wm, application->pid) != application ||
                    !application->is_observing || mission_control_is_active() ||
                    g_mouse_state.current_action != MOUSE_MODE_NONE || g_mouse_state.preview_resize_active)) return false;

    int global_window_count;
    bool complete;
    uint32_t *global_window_list = window_manager_existing_application_inventory(application, &global_window_count, &complete);
    if (!global_window_list) {
        // A global display failure at startup must not schedule a synchronous
        // scan of every application on the next Space switch.
        if (!refresh && !complete) application->startup_refresh_on_activation = true;
        if (!refresh || !complete || global_window_count) return false;
        CFArrayRef list = application_window_list(application);
        bool empty = list && CFArrayGetCount(list)==0;
        if (list) CFRelease(list);
        if (empty) buf_del(wm->applications_to_refresh, refresh_index);
        return empty;
    }

    CFArrayRef window_list_ref = application_window_list(application);
    bool valid = window_list_ref && CFGetTypeID(window_list_ref) == CFArrayGetTypeID() &&
                 CFArrayGetCount(window_list_ref) <= INT_MAX;
    int window_count = valid ? (int)CFArrayGetCount(window_list_ref) : 0;
    // Match the server inventory ceiling before growing the confirmation set.
    if (refresh && window_count > 65536) {
        CFRelease(window_list_ref);
        return false;
    }
    if (!valid) complete = false;

    // Only the owner accesses these registrations during this pass. Pointer
    // equality avoids retaining elements or hashing AX objects. The initial
    // remote-token workaround below has its own evidence and never clears a hint.
    CFMutableSetRef confirmed = NULL;
    if (refresh && complete && global_window_count) {
        confirmed = CFSetCreateMutable(NULL, 0, NULL);
        if (!confirmed) complete = false;
    }
    struct view **dirty = NULL;
    bool added = false;
    int empty_count = 0;
    for (int i = 0; i < window_count; ++i) {
        AXUIElementRef window_ref = CFArrayGetValueAtIndex(window_list_ref, i);
        if (!window_ref || CFGetTypeID(window_ref) != AXUIElementGetTypeID()) {
            complete = false;
            continue;
        }
        uint32_t window_id = 0;
        AXError error = diag_ax_id(window_ref, &window_id);
        // Finder can include a desktop element without a window ID.
        if (!window_id || error != kAXErrorSuccess) {
            if (error != kAXErrorSuccess && error != kAXErrorNoValue) complete = false;
            ++empty_count;
            continue;
        }
        struct window *known = window_manager_find_window(wm, window_id);
        if (known) {
            // A replacement can reuse the WID before the old destruction
            // callback is dispatched. Keep the hint until identity agrees.
            if (known->application != application || !known->ref ||
                !CFEqual(known->ref, window_ref) ||
                __atomic_load_n(&known->id_ptr, __ATOMIC_ACQUIRE) != &known->id) complete = false;
            else if (confirmed) CFSetAddValue(confirmed, known);
            continue;
        }

        pid_t pid = 0;
        if (refresh && (diag_ax_pid(window_ref, &pid) != kAXErrorSuccess || pid != application->pid ||
                        !creation_server_owner(window_id, pid) || window_creation_claims(application, window_ref))) {
            complete = false;
            continue;
        }
        struct window *window = window_manager_create_and_add_window(sm, wm, application, CFRetain(window_ref), window_id,
            refresh_index == -1 ? ADMISSION_INITIAL : ADMISSION_DELAYED_STARTUP);
        if (!window) {
            if (refresh) complete = false;
            continue;
        }
        if (refresh) {
            if (confirmed) CFSetAddValue(confirmed, window);
            added = true;
            struct view *view = admission_place(window, 0, 0, true);
            if (view) buf_push(dirty, view);
        }
    }
    if (window_list_ref) CFRelease(window_list_ref);

    // Validate and settle the affected views even when another display is
    // active. Leave hidden views dirty for the usual Space-change path.
    for (int i = 0; i < buf_len(dirty); ++i)
        if (view_is_dirty(dirty[i]) && space_is_visible(dirty[i]->sid)) view_flush(dirty[i]);
    buf_free(dirty);
    if (added && (workspace_is_macos_sequoia() || workspace_is_macos_tahoe() || workspace_is_macos_goldengate()))
        update_window_notifications();

    // Preserve the startup workaround's original count-mismatch gate. A
    // failed observer with equal counts must not trigger another token scan.
    if (!refresh && global_window_count != window_count-empty_count) {
        bool missing_window = false;
        uint32_t *app_window_list = NULL;

        for (int i = 0; i < global_window_count; ++i) {
            struct window *window = window_manager_find_window(wm, global_window_list[i]);
            if (!window) {
                missing_window = true;
                ts_buf_push(app_window_list, global_window_list[i]);
            }
        }

        if (missing_window) {
            debug("%s: %s has %d windows that are not yet resolved, attempting workaround\n", __FUNCTION__, application->name, ts_buf_len(app_window_list));

            //
            // NOTE(asmvik): MacOS API does not return AXUIElementRef of windows on inactive spaces.
            // However, we can just brute-force the element_id and create the AXUIElementRef ourselves.
            //
            // :Attribution
            // https://github.com/decodism
            // https://github.com/lwouis/alt-tab-macos/issues/1324#issuecomment-2631035482
            //

            CFMutableDataRef data_ref = CFDataCreateMutable(NULL, 0x14);
            CFDataIncreaseLength(data_ref, 0x14);

            uint8_t *data = CFDataGetMutableBytePtr(data_ref);
            *(uint32_t *) (data + 0x0) = application->pid;
            *(uint32_t *) (data + 0x8) = 0x636f636f;

            for (uint64_t element_id = 0; element_id < 0x7fff; ++element_id) {
                int app_window_list_len = ts_buf_len(app_window_list);
                if (app_window_list_len == 0) break;

                memcpy(data+0xc, &element_id, sizeof(uint64_t));
                AXUIElementRef element_ref = _AXUIElementCreateWithRemoteToken(data_ref);
                if (!element_ref) continue;
                bool matched = false;

                const void *role = NULL;
                AXUIElementCopyAttributeValue(element_ref, kAXRoleAttribute, &role);

                if (role) {
                    if (CFEqual(role, kAXWindowRole)) {
                        uint32_t element_wid = ax_window_id(element_ref);
                        if (element_wid != 0) {
                            for (int i = 0; i < app_window_list_len; ++i) {
                                if (app_window_list[i] == element_wid) {
                                    matched = true;
                                    ts_buf_del(app_window_list, i);
                                    break;
                                }
                            }
                        }

                        if (matched) {
                            window_manager_create_and_add_window(sm, wm, application, element_ref, element_wid, ADMISSION_INITIAL);
                        }
                    }

                    CFRelease(role);
                }
                if (!matched) CFRelease(element_ref);
            }

            CFRelease(data_ref);
        }
    }

    // Counts can agree even after registration failed or an ID was reused.
    // Retire the hint only after a complete observation with matching owners.
    for (int i = 0; i < global_window_count; ++i) {
        struct window *window = window_manager_find_window(wm, global_window_list[i]);
        if (!window || window->application != application || !window->ref ||
            (refresh && (!confirmed || !CFSetContainsValue(confirmed, window))) ||
            __atomic_load_n(&window->id_ptr, __ATOMIC_ACQUIRE) != &window->id) {
            complete = false;
            break;
        }
    }
    if (confirmed) CFRelease(confirmed);
    if (refresh && complete) {
        buf_del(wm->applications_to_refresh, refresh_index);
        return true;
    }
    if (!refresh && !complete) window_manager_request_application_refresh(wm, application);
    return false;
}

enum window_op_error window_manager_set_window_insertion(struct space_manager *sm, struct window *window, int direction)
{
    TIME_FUNCTION;

    uint64_t sid = window_single_space(window->id);
    if (!sid) return WINDOW_OP_ERROR_INVALID_SRC_VIEW;
    struct view *view = space_manager_find_view(sm, sid);
    if (view->layout != VIEW_BSP) return WINDOW_OP_ERROR_INVALID_SRC_VIEW;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node) return WINDOW_OP_ERROR_INVALID_SRC_NODE;

    if (g_mouse_state.feedback_node == node) insert_feedback_preview(NULL, 0);
    // The marker belongs to the leaf. Its front ID may differ from the
    // selected member or change after a stack focus transition.
    if (view->insertion_point) {
        struct window_node *insert_node = view_find_window_node(view, view->insertion_point);
        if (insert_node && insert_node != node) {
            insert_feedback_destroy(insert_node);
            insert_node->split = SPLIT_NONE;
            insert_node->child = CHILD_NONE;
            insert_node->insert_dir = 0;
        }
    }

    if (direction == node->insert_dir) {
        insert_feedback_destroy(node);
        node->split = SPLIT_NONE;
        node->child = CHILD_NONE;
        node->insert_dir = 0;
        view->insertion_point = 0;
        return WINDOW_OP_ERROR_SUCCESS;
    }

    if (direction == DIR_NORTH) {
        node->split = SPLIT_X;
        node->child = CHILD_FIRST;
    } else if (direction == DIR_EAST) {
        node->split = SPLIT_Y;
        node->child = CHILD_SECOND;
    } else if (direction == DIR_SOUTH) {
        node->split = SPLIT_X;
        node->child = CHILD_SECOND;
    } else if (direction == DIR_WEST) {
        node->split = SPLIT_Y;
        node->child = CHILD_FIRST;
    }

    node->insert_dir = direction;
    view->insertion_point = node->window_order[0];
    insert_feedback_show(node);

    return WINDOW_OP_ERROR_SUCCESS;
}

// These checks run on the owner before removing a leaf, consuming an
// insertion point or dispatching a move. A swap transfers entire stacks.
static bool managed_stack_valid(struct window_manager *wm, struct view *view, struct window_node *node)
{
    if (!node || !window_node_is_leaf(node) ||
        node->window_count < 1 || node->window_count > NODE_MAX_WINDOW_COUNT) return false;
    for (int i = 0; i < node->window_count; ++i) {
        struct window *w = window_manager_find_window(wm, node->window_list[i]);
        if (!w || window_manager_find_managed_window(wm, w) != view) return false;
        int order_count = 0;
        for (int j = 0; j < node->window_count; ++j) {
            if (j != i && node->window_list[j] == w->id) return false;
            if (node->window_order[j] == w->id) ++order_count;
        }
        if (order_count != 1) return false;
    }
    return true;
}

static bool managed_swap_transfer(struct space_manager *sm, struct window_manager *wm,
                                  struct window *a, struct view *a_view, struct window_node *a_node, bool *a_visible,
                                  struct window *b, struct view *b_view, struct window_node *b_node, bool *b_visible);

static bool managed_batch_requested(uint64_t sid, uint32_t *ids, int count)
{
    enum space_transfer_result result = space_manager_move_window_list_to_space(sid,ids,count);
    return result == SPACE_TRANSFER_ACCEPTED || result == SPACE_TRANSFER_UNCONFIRMED;
}

static void managed_stack_remap(struct window_manager *wm, struct view *view, struct window_node *node)
{
    for (int i = 0; i < node->window_count; ++i) {
        struct window *w = window_manager_find_window(wm, node->window_list[i]);
        window_manager_remove_managed_window(wm, w->id);
        window_manager_add_managed_window(wm, w, view);
    }
}

static void managed_stack_swap(struct window_manager *wm,
                               struct view *a_view, struct window_node *a_node, uint32_t a,
                               struct view *b_view, struct window_node *b_node, uint32_t b)
{
    // Sample both before changing either: two Spaces can both have feedback.
    bool a_insert = window_node_contains_window(a_node, a_view->insertion_point);
    bool b_insert = window_node_contains_window(b_node, b_view->insertion_point);
    if (a_insert) a_view->insertion_point = b;
    if (b_insert) b_view->insertion_point = a;
    window_node_swap_window_list(a_node, b_node);
    if (a_view != b_view) {
        managed_stack_remap(wm, a_view, a_node);
        managed_stack_remap(wm, b_view, b_node);
    }
}

// Request just once. A delayed, conflicting or unavailable observation
// cannot authorize destination effects. Reuse the bounded membership
// probes for eventual convergence, never issue a compensating move here.
static bool managed_move_confirmed(struct window *window, uint64_t sid)
{
    if (managed_batch_requested(sid,&window->id,1) &&
        space_manager_confirm_window_on_space(sid,window->id) &&
        space_transfer_destination_valid(sid)) return true;
    space_membership_probe_schedule();
    return false;
}

static enum window_op_error managed_anchor_transfer(struct space_manager *sm, struct window_manager *wm,
                                                     struct window *moving, struct view *source,
                                                     struct window *anchor, struct view *target, bool warp);

enum window_op_error window_manager_stack_window(struct space_manager *sm, struct window_manager *wm, struct window *a, struct window *b)
{
    TIME_FUNCTION;

    if (a->id == b->id) return WINDOW_OP_ERROR_SAME_WINDOW;

    struct view *a_view = window_manager_find_managed_window(wm, a);
    if (!a_view) return WINDOW_OP_ERROR_INVALID_SRC_NODE;
    struct window_node *a_node = view_find_window_node(a_view, a->id);
    if (!managed_stack_valid(wm, a_view, a_node)) return WINDOW_OP_ERROR_INVALID_SRC_NODE;
    if (!view_stack_has_room(a_node, b->id)) return WINDOW_OP_ERROR_MAX_STACK;
    struct view *b_view = window_manager_find_managed_window(wm, b);
    if (b_view && !managed_stack_valid(wm, b_view, view_find_window_node(b_view, b->id)))
        return WINDOW_OP_ERROR_INVALID_DST_NODE;
    if (a_view != b_view && (b_view || window_check_flag(b, WINDOW_FLOAT))) {
        enum window_op_error result = managed_anchor_transfer(sm, wm, b, b_view, a, a_view, false);
        if (result != WINDOW_OP_ERROR_SUCCESS) return result;
    } else if (!space_manager_confirm_window_on_space(a_view->sid, a->id) ||
               !space_manager_confirm_window_on_space(a_view->sid, b->id)) {
        return WINDOW_OP_ERROR_SPACE_UNCONFIRMED;
    }
    if (b_view) {
        space_manager_untile_window(b_view, b);
        window_manager_remove_managed_window(wm, b->id);
        window_manager_purify_window(wm, b);
    } else if (window_check_flag(b, WINDOW_FLOAT)) {
        window_manager_set_float_state(b, FLOAT_NONE, 0, FLOAT_USER);
    }

    a_node = view_find_window_node(a_view, a->id);
    if (!a_node || !view_stack_window_node(a_node, b)) return WINDOW_OP_ERROR_INVALID_DST_NODE;
    if (!window_manager_add_managed_window(wm, b, a_view)) return WINDOW_OP_ERROR_INVALID_DST_NODE;
    window_manager_adjust_layer(b, LAYER_BELOW);
    scripting_addition_order_window(b->id, 1, a_node->window_order[1]);

    struct area area = a_node->zoom ? a_node->zoom->area : a_node->area;
    window_manager_animate_window((struct window_capture) { b, area.x, area.y, area.w, area.h });
    return WINDOW_OP_ERROR_SUCCESS;
}

enum window_op_error window_manager_warp_window(struct space_manager *sm, struct window_manager *wm, struct window *a, struct window *b)
{
    TIME_FUNCTION;

    if (a->id == b->id) return WINDOW_OP_ERROR_SAME_WINDOW;

    struct view *a_view = window_manager_find_managed_window(wm, a);
    struct view *b_view = window_manager_find_managed_window(wm, b);
    if (!a_view || !a_view->sid || a_view->layout != VIEW_BSP) return WINDOW_OP_ERROR_INVALID_SRC_VIEW;
    if (!b_view || !b_view->sid || b_view->layout != VIEW_BSP) return WINDOW_OP_ERROR_INVALID_DST_VIEW;
    if (table_find(&sm->view, &a_view->sid) != a_view) return WINDOW_OP_ERROR_INVALID_SRC_VIEW;
    if (table_find(&sm->view, &b_view->sid) != b_view) return WINDOW_OP_ERROR_INVALID_DST_VIEW;
    struct window_node *a_node = view_find_window_node(a_view, a->id);
    struct window_node *b_node = view_find_window_node(b_view, b->id);
    if (!managed_stack_valid(wm, a_view, a_node)) return WINDOW_OP_ERROR_INVALID_SRC_NODE;
    if (!managed_stack_valid(wm, b_view, b_node)) return WINDOW_OP_ERROR_INVALID_DST_NODE;
    if (a_view == b_view &&
        (!space_manager_confirm_window_on_space(a_view->sid, a->id) ||
         !space_manager_confirm_window_on_space(b_view->sid, b->id))) return WINDOW_OP_ERROR_SPACE_UNCONFIRMED;

    if (a_node == b_node) return WINDOW_OP_ERROR_SAME_STACK;
    if (b_node->insert_dir == STACK && !view_stack_has_room(b_node, a->id))
        return WINDOW_OP_ERROR_MAX_STACK;
    if (a_view != b_view && view_find_window_node(b_view, a->id)) return WINDOW_OP_ERROR_INVALID_DST_NODE;

    if (a_view == b_view && a_node->parent && b_node->parent &&
        a_node->parent == b_node->parent &&
        a_node->window_count == 1) {
        if (window_node_contains_window(b_node, b_view->insertion_point)) {
            b_node->parent->split = b_node->split;
            b_node->parent->child = b_node->child;

            view_remove_window_node(a_view, a);
            window_manager_remove_managed_window(wm, a->id);
            struct window_node *a_node_add = view_add_window_node_with_insertion_point(b_view, a, b->id);
            if (!a_node_add || !window_manager_add_managed_window(wm, a, b_view))
                return WINDOW_OP_ERROR_INVALID_DST_NODE;

            struct window_capture *window_list = NULL;
            if (a_node_add) window_node_capture_windows(a_node_add, &window_list);
            window_manager_animate_window_list(window_list, ts_buf_len(window_list));
        } else {
            if (window_node_contains_window(a_node, a_view->insertion_point)) {
                a_view->insertion_point = b->id;
            }

            window_node_swap_window_list(a_node, b_node);

            struct window_capture *window_list = NULL;
            window_node_capture_windows(a_node, &window_list);
            window_node_capture_windows(b_node, &window_list);
            window_manager_animate_window_list(window_list, ts_buf_len(window_list));
        }
    } else {
        if (a_view->sid == b_view->sid) {

            //
            // :NaturalWarp
            //
            // NOTE(asmvik): Precalculate both target areas and select the one that has the closest distance to the source area.
            // This allows the warp to feel more natural in terms of where the window is placed on screen, however, this is only utilized
            // for warp operations where both operands belong to the same space. There may be a better system to handle this if/when multiple
            // monitors should be supported.
            //

            struct area cf, cs;
            area_make_pair(window_node_get_split(b_view, b_node), window_node_get_gap(b_view), window_node_get_ratio(b_node), &b_node->area, &cf, &cs);

            CGPoint ca = { truncf(0.5f + a_node->area.x + a_node->area.w / 2.0f), truncf(0.5f + a_node->area.y + a_node->area.h / 2.0f) };
            float dcf = powf((ca.x - truncf(0.5f + cf.x + cf.w / 2.0f)), 2.0f) + powf((ca.y - truncf(0.5f + cf.y + cf.h / 2.0f)), 2.0f);
            float dcs = powf((ca.x - truncf(0.5f + cs.x + cs.w / 2.0f)), 2.0f) + powf((ca.y - truncf(0.5f + cs.y + cs.h / 2.0f)), 2.0f);

            if (dcf < dcs) {
                b_node->child = CHILD_FIRST;
            } else if (dcf > dcs) {
                b_node->child = CHILD_SECOND;
            } else {
                b_node->child = window_node_is_left_child(a_node) ? CHILD_FIRST : CHILD_SECOND;
            }

            struct window_node *a_node_rm = view_remove_window_node(a_view, a);
            struct window_node *a_node_add = view_add_window_node_with_insertion_point(b_view, a, b->id);

            struct window_capture *window_list = NULL;
            if (a_node_rm) {
                window_node_capture_windows(a_node_rm, &window_list);
            }

            if (a_node_add && a_node_rm != a_node_add && a_node_rm != a_node_add->parent) {
                if (a_node_add) window_node_capture_windows(a_node_add, &window_list);
            }

            window_manager_animate_window_list(window_list, ts_buf_len(window_list));
        } else {
            enum window_op_error result = managed_anchor_transfer(sm, wm, a, a_view, b, b_view, true);
            if (result != WINDOW_OP_ERROR_SUCCESS) return result;

            //
            // :NaturalWarp
            //
            // TODO(asmvik): Warp operations with operands that belong to different monitors does not yet implement a heuristic to select
            // the target area that feels the most natural in terms of where the window is placed on screen. Is it possible to do better when
            // warping between spaces that belong to the same monitor as well??
            //

            space_manager_untile_window(a_view, a);
            window_manager_remove_managed_window(wm, a->id);
            struct view *placed = space_manager_tile_window_on_space_with_insertion_point(sm, a, b_view->sid, b->id);
            if (!window_manager_add_managed_window(wm, a, placed)) return WINDOW_OP_ERROR_INVALID_DST_NODE;
        }
    }

    return WINDOW_OP_ERROR_SUCCESS;
}

enum window_op_error window_manager_swap_window(struct space_manager *sm, struct window_manager *wm, struct window *a, struct window *b)
{
    TIME_FUNCTION;

    if (a->id == b->id) return WINDOW_OP_ERROR_SAME_WINDOW;

    struct view *a_view = window_manager_find_managed_window(wm, a);
    struct view *b_view = window_manager_find_managed_window(wm, b);
    if (!a_view || !a_view->sid) return WINDOW_OP_ERROR_INVALID_SRC_VIEW;
    if (!b_view || !b_view->sid) return WINDOW_OP_ERROR_INVALID_DST_VIEW;
    if (table_find(&sm->view, &a_view->sid) != a_view) return WINDOW_OP_ERROR_INVALID_SRC_VIEW;
    if (table_find(&sm->view, &b_view->sid) != b_view) return WINDOW_OP_ERROR_INVALID_DST_VIEW;
    struct window_node *a_node = view_find_window_node(a_view, a->id);
    struct window_node *b_node = view_find_window_node(b_view, b->id);
    if (!managed_stack_valid(wm, a_view, a_node)) return WINDOW_OP_ERROR_INVALID_SRC_NODE;
    if (!managed_stack_valid(wm, b_view, b_node)) return WINDOW_OP_ERROR_INVALID_DST_NODE;
    if (a_view == b_view &&
        (!space_manager_confirm_window_on_space(a_view->sid, a->id) ||
         !space_manager_confirm_window_on_space(b_view->sid, b->id))) return WINDOW_OP_ERROR_SPACE_UNCONFIRMED;

    if (a_node == b_node) {
        int a_list_index = 0;
        int a_order_index = 0;

        int b_list_index = 0;
        int b_order_index = 0;

        for (int i = 0; i < a_node->window_count; ++i) {
            if (a_node->window_list[i] == a->id) {
                a_list_index = i;
            } else if (a_node->window_list[i] == b->id) {
                b_list_index = i;
            }

            if (a_node->window_order[i] == a->id) {
                a_order_index = i;
            } else if (a_node->window_order[i] == b->id) {
                b_order_index = i;
            }
        }

        a_node->window_list[a_list_index] = b->id;
        a_node->window_order[a_order_index] = b->id;

        a_node->window_list[b_list_index] = a->id;
        a_node->window_order[b_order_index] = a->id;
        insert_feedback_rekey(a_node);

        if (a->id == wm->focused_window_id) {
            window_manager_focus_window_with_raise(&b->application->psn, b->id, b->ref);
        } else if (b->id == wm->focused_window_id) {
            window_manager_focus_window_with_raise(&a->application->psn, a->id, a->ref);
        }

        return WINDOW_OP_ERROR_SUCCESS;
    }

    if (a_view->layout != VIEW_BSP) return WINDOW_OP_ERROR_INVALID_SRC_VIEW;
    if (b_view->layout != VIEW_BSP) return WINDOW_OP_ERROR_INVALID_DST_VIEW;

    bool a_visible, b_visible;
    if (a_view == b_view) {
        a_visible = space_is_visible(a_view->sid);
        b_visible = space_is_visible(b_view->sid);
    } else if (!managed_swap_transfer(sm, wm, a, a_view, a_node, &a_visible, b, b_view, b_node, &b_visible)) {
        return WINDOW_OP_ERROR_SPACE_UNCONFIRMED;
    }
    managed_stack_swap(wm, a_view, a_node, a->id, b_view, b_node, b->id);

    if (a_view != b_view) {
        if (a_visible && !b_visible && a->id == wm->focused_window_id) {
            window_manager_focus_window_with_raise(&b->application->psn, b->id, b->ref);
        } else if (b_visible && !a_visible && b->id == wm->focused_window_id) {
            window_manager_focus_window_with_raise(&a->application->psn, a->id, a->ref);
        }
    }

    struct window_capture *window_list = NULL;

    if (a_visible) {
        window_node_capture_windows(a_node, &window_list);
    } else {
        view_set_flag(a_view, VIEW_IS_DIRTY);
    }

    if (b_visible) {
        window_node_capture_windows(b_node, &window_list);
    } else {
        view_set_flag(b_view, VIEW_IS_DIRTY);
    }

    window_manager_animate_window_list(window_list, ts_buf_len(window_list));
    return WINDOW_OP_ERROR_SUCCESS;
}

enum window_op_error window_manager_minimize_window(struct window *window)
{
    TIME_FUNCTION;

    if (!window_can_minimize(window)) return WINDOW_OP_ERROR_CANT_MINIMIZE;
    if (window_check_flag(window, WINDOW_MINIMIZE)) return WINDOW_OP_ERROR_ALREADY_MINIMIZED;

    AXError result = diag_ax_set(window->ref, kAXMinimizedAttribute, kCFBooleanTrue);
    return result == kAXErrorSuccess ? WINDOW_OP_ERROR_SUCCESS : WINDOW_OP_ERROR_MINIMIZE_FAILED;
}

enum window_op_error window_manager_deminimize_window(struct window *window)
{
    TIME_FUNCTION;

    if (!window_check_flag(window, WINDOW_MINIMIZE)) return WINDOW_OP_ERROR_NOT_MINIMIZED;

    AXError result = diag_ax_set(window->ref, kAXMinimizedAttribute, kCFBooleanFalse);
    return result == kAXErrorSuccess ? WINDOW_OP_ERROR_SUCCESS : WINDOW_OP_ERROR_DEMINIMIZE_FAILED;
}

bool window_manager_close_window(struct window *window)
{
    TIME_FUNCTION;

    CFTypeRef button = NULL;
    AXUIElementCopyAttributeValue(window->ref, kAXCloseButtonAttribute, &button);
    if (!button) return false;

    AXUIElementPerformAction(button, kAXPressAction);
    CFRelease(button);

    return true;
}

// Owner-local witnesses only. A reconnect can reuse a numeric Space ID and
// a retired process can leave a window ID visible through a late reply.
struct window_send_endpoint {
    uint64_t sid;
    uint32_t did;
    struct view *view;
    CFStringRef uuid;
};

struct window_send_identity {
    struct window *window;
    uint32_t wid;
    uintptr_t token;
    pid_t pid;
    uint64_t generation;
};

struct window_send {
    uint64_t start, epoch;
    uint32_t mission;
    struct window_send_identity moving;
    struct view *mapped;
    struct window_send_endpoint src, dst;
};

static struct window_send_identity window_send_identify(struct window *w)
{
    struct window_send_identity id = {0};
    if (w) {
        id.window = w;
        id.wid = w->id;
        id.token = w->event_token;
        if (w->application) {
            id.pid = w->application->pid;
            id.generation = w->application->reconcile_generation;
        }
    }
    return id;
}

static bool window_send_registered(struct window_manager *wm, struct window_send_identity id)
{
    struct window *w = window_manager_find_window(wm,id.wid);
    if (!w || w != id.window || w->id != id.wid || !id.token ||
        w->event_token != id.token || !id.generation || id.pid <= 0 ||
        __atomic_load_n(&w->id_ptr,__ATOMIC_ACQUIRE) != &w->id) return false;
    struct application *app = window_manager_find_application(wm,id.pid);
    return app && w->application == app && app->pid == id.pid &&
           app->reconcile_generation == id.generation;
}

static bool window_send_endpoint_current(struct space_manager *sm, struct window_send_endpoint *end)
{
    struct view *v = table_find(&sm->view,&end->sid);
    return v == end->view && (!v || (v->sid == end->sid && v->uuid == end->uuid &&
                                   !v->retirement_token && v->root));
}

static bool window_send_in_time(struct window_send *send)
{
    return reconcile_before(diag_now(),send->start,UINT64_C(3000000000)) &&
           diag_epoch == send->epoch && g_mission_control_reconcile_generation == send->mission &&
           !mission_control_is_active();
}

static bool window_send_current(struct space_manager *sm, struct window_manager *wm, struct window_send *send)
{
    if (!window_send_in_time(send) || !window_send_endpoint_current(sm,&send->src) ||
        !window_send_endpoint_current(sm,&send->dst)) return false;
    return window_send_registered(wm,send->moving) &&
           window_manager_find_managed_window(wm,send->moving.window) == send->mapped;
}

static bool window_send_confirmed(struct space_manager *sm, struct window_manager *wm,
                                  struct window_send *send, uint64_t expected)
{
    return window_send_current(sm,wm,send) &&
           creation_server_owner(send->moving.wid,send->moving.pid) &&
           space_manager_confirm_window_on_space(expected,send->moving.wid) &&
           space_transfer_destination_valid(send->dst.sid) &&
           space_display_id(send->src.sid) == send->src.did &&
           space_display_id(send->dst.sid) == send->dst.did &&
           window_send_current(sm,wm,send);
}

// Warp and stack move one operand. The stationary window must still own
// the same leaf after every native operation, including a focus rank read.
struct managed_anchor {
    struct window_send_identity id;
    struct window_node *node;
    enum view_type layout;
    int insert_dir;
    bool warp;
};

static bool managed_anchor_current(struct space_manager *sm, struct window_manager *wm,
                                   struct window_send *send, struct managed_anchor *anchor)
{
    struct view *target = send->dst.view;
    if (send->mapped) {
        if (!window_send_endpoint_current(sm,&send->src) ||
            !managed_stack_valid(wm,send->mapped,view_find_window_node(send->mapped,send->moving.wid))) return false;
    } else if (!window_send_registered(wm,send->moving) ||
               !window_check_flag(send->moving.window,WINDOW_FLOAT)) return false;
    return window_send_in_time(send) && window_send_endpoint_current(sm,&send->dst) &&
           window_send_registered(wm,anchor->id) &&
           window_manager_find_managed_window(wm,anchor->id.window) == target &&
           target->layout == anchor->layout && view_find_window_node(target,anchor->id.wid) == anchor->node &&
           managed_stack_valid(wm,target,anchor->node) && anchor->node->insert_dir == anchor->insert_dir &&
           ((anchor->warp && anchor->insert_dir != STACK) || view_stack_has_room(anchor->node,send->moving.wid)) &&
           !view_find_window_node(target,send->moving.wid);
}

static bool managed_anchor_observe(struct space_manager *sm, struct window_manager *wm,
                                   struct window_send *send, struct managed_anchor *anchor)
{
    return managed_anchor_current(sm,wm,send,anchor) && creation_server_owner(anchor->id.wid,anchor->id.pid) &&
           space_manager_confirm_window_on_space(send->dst.sid,anchor->id.wid) &&
           space_transfer_destination_valid(send->dst.sid) && space_display_id(send->dst.sid) == send->dst.did;
}

static bool managed_anchor_confirmed(struct space_manager *sm, struct window_manager *wm,
                                     struct window_send *send, struct managed_anchor *anchor)
{
    return window_send_confirmed(sm,wm,send,send->dst.sid) && managed_anchor_observe(sm,wm,send,anchor) &&
           window_send_current(sm,wm,send) && managed_anchor_current(sm,wm,send,anchor);
}

static enum window_op_error managed_anchor_transfer(struct space_manager *sm, struct window_manager *wm,
                                                     struct window *moving, struct view *source,
                                                     struct window *anchor, struct view *target, bool warp)
{
    struct window_send send = {
        .start=diag_now(), .epoch=diag_epoch, .mission=g_mission_control_reconcile_generation,
        .moving=window_send_identify(moving), .mapped=source,
        .dst={.sid=target->sid,.view=target,.uuid=target->uuid}
    };
    struct managed_anchor fixed = {
        .id=window_send_identify(anchor), .node=view_find_window_node(target,anchor->id),
        .layout=target->layout, .warp=warp
    };
    bool requested = false;
    uint32_t focused = wm->focused_window_id;
    if (!fixed.node || !send.dst.sid || !window_send_registered(wm,send.moving)) goto uncertain;
    fixed.insert_dir = fixed.node->insert_dir;
    if (source) {
        send.src = (struct window_send_endpoint){.sid=source->sid,.view=source,.uuid=source->uuid};
    }
    send.dst.did = space_display_id(send.dst.sid);
    if (!send.dst.did) goto uncertain;
    if (!source) {
        if (!window_manager_is_window_eligible(moving)) return WINDOW_OP_ERROR_INVALID_SRC_NODE;
        if (window_check_flag(moving,WINDOW_STICKY)) {
            // A sticky window has no unique source. Validate the observation
            // and both registrations before requesting the unstick alone.
            if (window_read_spaces(send.moving.wid,NULL,NULL) <= 0 ||
                !managed_anchor_observe(sm,wm,&send,&fixed) ||
                !creation_server_owner(send.moving.wid,send.moving.pid) ||
                !managed_anchor_current(sm,wm,&send,&fixed) || !window_send_registered(wm,send.moving) ||
                window_manager_find_managed_window(wm,moving) || !window_check_flag(moving,WINDOW_FLOAT))
                goto uncertain;
            requested = true;
            if (!scripting_addition_set_sticky(send.moving.wid,false)) goto uncertain;
        }
        send.src.sid = window_single_space(send.moving.wid);
        if (!send.src.sid || !window_send_in_time(&send) ||
            !creation_server_owner(send.moving.wid,send.moving.pid) || !window_send_registered(wm,send.moving) ||
            !window_send_in_time(&send) || window_manager_find_managed_window(wm,moving) ||
            !window_check_flag(moving,WINDOW_FLOAT)) goto uncertain;
        // Record a confirmed unstick even if the subsequent move fails.
        // Leave FLOAT set until the final layout commit.
        if (requested) window_record_sticky_request(moving,false);
        send.src.view = table_find(&sm->view,&send.src.sid);
        send.src.uuid = send.src.view ? send.src.view->uuid : NULL;
    }
    if (!send.src.sid) goto uncertain;
    send.src.did = space_display_id(send.src.sid);
    if (!send.src.did ||
        !managed_anchor_observe(sm,wm,&send,&fixed) || !window_send_confirmed(sm,wm,&send,send.src.sid) ||
        !managed_anchor_current(sm,wm,&send,&fixed) || (warp && wm->focused_window_id != focused)) goto uncertain;
    if (send.src.sid == send.dst.sid) return WINDOW_OP_ERROR_SUCCESS;

    requested = true;
    if (!managed_batch_requested(send.dst.sid,&send.moving.wid,1) || !window_send_current(sm,wm,&send)) goto uncertain;
    bool refocus = warp && focused == send.moving.wid;
    struct window *next = refocus ?
        window_manager_find_window_on_space_by_rank_filtering_window(wm,send.src.sid,1,send.moving.wid) : NULL;
    if (!window_send_current(sm,wm,&send)) goto uncertain;
    struct window_send_identity candidate = window_send_identify(next);
    if (next && (!window_send_registered(wm,candidate) || !creation_server_owner(candidate.wid,candidate.pid) ||
                 !space_manager_confirm_window_on_space(send.src.sid,candidate.wid))) goto uncertain;
    if (!managed_anchor_confirmed(sm,wm,&send,&fixed) ||
        (warp && wm->focused_window_id != focused) || (next && !window_send_registered(wm,candidate))) goto uncertain;
    if (refocus) {
        if (next) window_manager_focus_window_with_raise(&next->application->psn,next->id,next->ref);
        else _SLPSSetFrontProcessWithOptions(&g_process_manager.finder_psn,0,kCPSNoWindows);
        // Raising can block on AX. Do not edit either tree on stale evidence.
        if (!managed_anchor_confirmed(sm,wm,&send,&fixed)) goto uncertain;
    }
    return WINDOW_OP_ERROR_SUCCESS;

uncertain:
    if (requested) space_membership_probe_schedule();
    return WINDOW_OP_ERROR_SPACE_UNCONFIRMED;
}

// Freeze both complete leaves before the first native observation. Dispatch
// the captured IDs only, never a list that a later read may have invalidated.
struct managed_swap_side {
    struct window_node *node;
    int count;
    uint32_t ids[NODE_MAX_WINDOW_COUNT], order[NODE_MAX_WINDOW_COUNT];
    struct window_send_identity members[NODE_MAX_WINDOW_COUNT];
};

static void managed_swap_capture(struct window_manager *wm, struct managed_swap_side *side, struct window_node *node)
{
    // managed_stack_valid has checked the count, list and order.
    side->node = node;
    side->count = node->window_count;
    for (int i=0; i<side->count; ++i) {
        side->ids[i] = node->window_list[i];
        side->order[i] = node->window_order[i];
        side->members[i] = window_send_identify(window_manager_find_window(wm,side->ids[i]));
    }
}

static bool managed_swap_current(struct window_manager *wm, struct managed_swap_side *side, struct view *view)
{
    struct window_node *node = view_find_window_node(view,side->ids[0]);
    if (view->layout != VIEW_BSP || node != side->node || !window_node_is_leaf(node) ||
        node->window_count != side->count) return false;
    for (int i=0; i<side->count; ++i) {
        if (node->window_list[i] != side->ids[i] || node->window_order[i] != side->order[i] ||
            !window_send_registered(wm,side->members[i]) ||
            window_manager_find_managed_window(wm,side->members[i].window) != view) return false;
    }
    return true;
}

static bool managed_swap_observe(struct window_send *send, struct managed_swap_side *side, uint64_t expected)
{
    for (int i=0; i<side->count; ++i) {
        if (!window_send_in_time(send) || !creation_server_owner(side->ids[i],side->members[i].pid) ||
            !window_send_in_time(send) || !space_manager_confirm_window_on_space(expected,side->ids[i])) return false;
    }
    return window_send_in_time(send);
}

static bool managed_swap_transfer(struct space_manager *sm, struct window_manager *wm,
                                  struct window *a, struct view *a_view, struct window_node *a_node, bool *a_visible,
                                  struct window *b, struct view *b_view, struct window_node *b_node, bool *b_visible)
{
    struct window_send send = {
        .start=diag_now(), .epoch=diag_epoch, .mission=g_mission_control_reconcile_generation,
        .moving=window_send_identify(a), .mapped=a_view,
        .src={.sid=a_view->sid,.view=a_view,.uuid=a_view->uuid},
        .dst={.sid=b_view->sid,.view=b_view,.uuid=b_view->uuid}
    };
    struct managed_swap_side left, right;
    managed_swap_capture(wm,&left,a_node);
    managed_swap_capture(wm,&right,b_node);
    if (window_manager_find_window(wm,b->id) != b || !window_send_current(sm,wm,&send) ||
        !managed_swap_current(wm,&left,a_view) || !managed_swap_current(wm,&right,b_view)) return false;
    send.src.did = space_display_id(send.src.sid);
    send.dst.did = space_display_id(send.dst.sid);
    if (!send.src.did || !send.dst.did) return false;
    *a_visible = space_is_visible(send.src.sid);
    *b_visible = space_is_visible(send.dst.sid);

    // Before the first leg the stacks are separate. Between requests both
    // belong on B. After the second request they must be fully exchanged.
    for (int leg=0; leg<=2; ++leg) {
        // Observe the pending batch last to minimize its stale-read interval.
        struct managed_swap_side *other = leg == 1 ? &left : &right;
        struct managed_swap_side *next = leg == 1 ? &right : &left;
        if (!managed_swap_observe(&send,other,leg == 2 ? send.src.sid : send.dst.sid) ||
            !managed_swap_observe(&send,next,leg == 0 ? send.src.sid : send.dst.sid) ||
            !space_transfer_destination_valid(send.src.sid) || !space_transfer_destination_valid(send.dst.sid) ||
            space_display_id(send.src.sid) != send.src.did || space_display_id(send.dst.sid) != send.dst.did ||
            !window_send_current(sm,wm,&send) || !managed_swap_current(wm,&left,a_view) ||
            !managed_swap_current(wm,&right,b_view) || !window_send_in_time(&send)) {
            if (!leg) return false;
            break;
        }
        if (leg == 2) return true;
        if (!managed_batch_requested(leg ? send.src.sid : send.dst.sid,next->ids,next->count)) break;
    }
    space_membership_probe_schedule();
    return false;
}

enum window_op_error window_manager_send_window_to_space(struct space_manager *sm, struct window_manager *wm, struct window *window, uint64_t dst_sid, bool moved_by_rule)
{
    TIME_FUNCTION;

    if (!dst_sid) return WINDOW_OP_ERROR_INVALID_DST_VIEW;
    if (!window || !window->id) return WINDOW_OP_ERROR_INVALID_SRC_NODE;
    struct window_send send = {
        .start=diag_now(), .epoch=diag_epoch, .mission=g_mission_control_reconcile_generation,
        .moving=window_send_identify(window), .mapped=window_manager_find_managed_window(wm,window)
    };
    uint64_t src_sid = window_single_space(send.moving.wid);
    if (!src_sid) return WINDOW_OP_ERROR_SPACE_UNCONFIRMED;
    struct view *source = table_find(&sm->view,&src_sid);
    struct view *destination = table_find(&sm->view,&dst_sid);
    send.src = (struct window_send_endpoint){.sid=src_sid,.view=source,.uuid=source ? source->uuid : NULL};
    send.dst = (struct window_send_endpoint){.sid=dst_sid,.view=destination,.uuid=destination ? destination->uuid : NULL};
    if (src_sid != dst_sid && destination && destination->layout == VIEW_STACK && destination->root &&
        !view_stack_has_room(destination->root,send.moving.wid) && window_manager_should_manage_window(window))
        return WINDOW_OP_ERROR_MAX_STACK;
    if (!window_send_current(sm,wm,&send) ||
        (send.mapped && (send.mapped != source || !view_find_window_node(source,send.moving.wid))) ||
        (src_sid != dst_sid && destination && view_find_window_node(destination,send.moving.wid)))
        return WINDOW_OP_ERROR_SPACE_UNCONFIRMED;
    send.src.did = space_display_id(src_sid);
    send.dst.did = space_display_id(dst_sid);
    if (!send.src.did || !send.dst.did) return WINDOW_OP_ERROR_SPACE_UNCONFIRMED;

    // A missing destination has no occupied stack. Leave creation to the
    // normal tiling path after confirmation, including for rule-origin sends.
    bool manage = src_sid != dst_sid &&
        (destination ? destination->layout != VIEW_FLOAT : sm->layout != VIEW_FLOAT && space_is_user(dst_sid)) &&
        window_manager_should_manage_window(window);
    if (!window_send_confirmed(sm,wm,&send,src_sid)) return WINDOW_OP_ERROR_SPACE_UNCONFIRMED;
    if (src_sid == dst_sid) return WINDOW_OP_ERROR_SUCCESS;

    if (!managed_batch_requested(dst_sid,&send.moving.wid,1) || !window_send_current(sm,wm,&send))
        goto uncertain;
    bool refocus = (moved_by_rule || wm->focused_window_id == send.moving.wid) && space_is_visible(src_sid);
    struct window *next = refocus ?
        window_manager_find_window_on_space_by_rank_filtering_window(wm,src_sid,1,send.moving.wid) : NULL;

    // Rank lookup also crosses the native boundary. Check the final
    // membership and all owner witnesses after it, before any effects.
    struct window_send_identity candidate = window_send_identify(next);
    if (next && (!window_send_registered(wm,candidate) ||
                 !creation_server_owner(candidate.wid,candidate.pid))) goto uncertain;
    if (!window_send_confirmed(sm,wm,&send,dst_sid) ||
        (next && !window_send_registered(wm,candidate))) goto uncertain;
    if (refocus) {
        if (next) {
            window_manager_focus_window_with_raise(&next->application->psn, next->id, next->ref);
        } else {
            _SLPSSetFrontProcessWithOptions(&g_process_manager.finder_psn, 0, kCPSNoWindows);
        }
    }

    if (send.mapped) {
        space_manager_untile_window(send.mapped, window);
        window_manager_remove_managed_window(wm, send.moving.wid);
        window_manager_purify_window(wm, window);
    }

    SLSSpaceSetFrontPSN(g_connection, dst_sid, window->application->psn);

    if (manage) {
        struct view *placed = space_manager_tile_window_on_space(sm, window, dst_sid);
        if (!window_manager_add_managed_window(wm, window, placed)) return WINDOW_OP_ERROR_INVALID_DST_VIEW;
    }
    return WINDOW_OP_ERROR_SUCCESS;

uncertain:
    space_membership_probe_schedule();
    return WINDOW_OP_ERROR_SPACE_UNCONFIRMED;
}

// A Space/display rule can have unrelated effects. Only follow, fullscreen
// and grid depend on confirmed placement. Never replay a one-shot rule.
static bool rule_destination_current(struct window_manager *wm, struct window_send *send)
{
    return send->dst.sid && send->dst.did && window_send_in_time(send) &&
           window_send_registered(wm,send->moving) &&
           creation_server_owner(send->moving.wid,send->moving.pid) &&
           space_transfer_destination_valid(send->dst.sid) &&
           space_display_id(send->dst.sid)==send->dst.did &&
           window_display_id(send->moving.wid)==send->dst.did &&
           space_manager_confirm_window_on_space(send->dst.sid,send->moving.wid) &&
           window_send_registered(wm,send->moving) && window_send_in_time(send);
}

static enum window_op_error window_apply_grid_checked(struct window_send *send, struct space_manager *sm, struct window_manager *wm, struct window *window, unsigned r, unsigned c, unsigned x, unsigned y, unsigned w, unsigned h)
{
    TIME_FUNCTION;

    struct view *view = window_manager_find_managed_window(wm, window);
    if (view) return WINDOW_OP_ERROR_INVALID_SRC_VIEW;

    uint32_t did = window_display_id(window->id);
    if (!did) return WINDOW_OP_ERROR_INVALID_SRC_VIEW;
    if (send && did != send->dst.did) return WINDOW_OP_ERROR_SPACE_UNCONFIRMED;

    if (x >=   c) x = c - 1;
    if (y >=   r) y = r - 1;
    if (w <=   0) w = 1;
    if (h <=   0) h = 1;
    if (w >  c-x) w = c - x;
    if (h >  r-y) h = r - y;

    CGRect bounds = display_bounds_constrained(did, false);
    struct view *dview = space_manager_find_view(sm, display_space_id(did));

    if (dview) {
        if (view_check_flag(dview, VIEW_ENABLE_PADDING)) {
            bounds.origin.x    += dview->left_padding;
            bounds.size.width  -= ((double)dview->left_padding + dview->right_padding);
            bounds.origin.y    += dview->top_padding;
            bounds.size.height -= ((double)dview->top_padding + dview->bottom_padding);
        }

        if (view_check_flag(dview, VIEW_ENABLE_GAP)) {
            int gap = window_node_get_gap(dview);

            if (x > 0) {
                bounds.origin.x   += gap;
                bounds.size.width -= gap;
            }

            if (y > 0) {
                bounds.origin.y    += gap;
                bounds.size.height -= gap;
            }

            if (c > x+w) bounds.size.width  -= gap;
            if (r > y+h) bounds.size.height -= gap;
        }
    }

    float cw = bounds.size.width / c;
    float ch = bounds.size.height / r;
    float fx = bounds.origin.x + bounds.size.width  - cw * (c - x);
    float fy = bounds.origin.y + bounds.size.height - ch * (r - y);
    float fw = cw * w;
    float fh = ch * h;

    if (send && !rule_destination_current(wm,send)) return WINDOW_OP_ERROR_SPACE_UNCONFIRMED;
    window_manager_animate_window((struct window_capture) { .window = window, .x = fx, .y = fy, .w = fw, .h = fh });
    return WINDOW_OP_ERROR_SUCCESS;
}

void window_manager_apply_rule_effects_to_window(struct space_manager *sm, struct window_manager *wm, struct window *window, struct rule_effects *effects)
{
    bool targeted = effects->sid || effects->did;
    bool moved = false, focused = false;
    struct window_send send = {0};
    if (targeted) {
        send.start = diag_now();
        send.epoch = diag_epoch;
        send.mission = g_mission_control_reconcile_generation;
        send.moving = window_send_identify(window);
        if (!window_is_fullscreen(window) && !space_is_fullscreen(window_space(window->id))) {
            send.dst.sid = effects->sid ? effects->sid : display_space_id(effects->did);
            if (send.dst.sid) send.dst.did = effects->sid ? space_display_id(send.dst.sid) : effects->did;
            moved = send.dst.did && (effects->sid || space_display_id(send.dst.sid)==send.dst.did) &&
                    window_send_in_time(&send) && window_send_registered(wm,send.moving) &&
                    window_manager_send_window_to_space(sm,wm,window,send.dst.sid,true)==WINDOW_OP_ERROR_SUCCESS;
            if (moved && (rule_effects_check_flag(effects,RULE_FOLLOW_SPACE) || effects->fullscreen==RULE_PROP_ON) &&
                rule_destination_current(wm,&send)) {
                enum space_op_error result = space_manager_focus_space(send.dst.sid);
                focused = result==SPACE_OP_ERROR_SUCCESS || result==SPACE_OP_ERROR_SAME_SPACE;
            }
        }
        if (rule_effects_check_flag(effects,RULE_FOLLOW_SPACE) && !focused)
            ++rule_placement_withheld;
        if (!window_send_registered(wm,send.moving)) {
            ++rule_placement_withheld;
            return;
        }
    }

    if (effects->sticky == RULE_PROP_ON) {
        window_manager_make_window_sticky(sm, wm, window, true);
    } else if (effects->sticky == RULE_PROP_OFF) {
        window_manager_make_window_sticky(sm, wm, window, false);
    }

    if (effects->mff == RULE_PROP_ON) {
        window_set_rule_flag(window, WINDOW_RULE_MFF);
        window_set_rule_flag(window, WINDOW_RULE_MFF_VALUE);
    } else if (effects->mff == RULE_PROP_OFF) {
        window_set_rule_flag(window, WINDOW_RULE_MFF);
        window_clear_rule_flag(window, WINDOW_RULE_MFF_VALUE);
    }

    if (effects->ffm == RULE_PROP_ON) {
        window_set_rule_flag(window, WINDOW_RULE_FFM);
        window_set_rule_flag(window, WINDOW_RULE_FFM_VALUE);
    } else if (effects->ffm == RULE_PROP_OFF) {
        window_set_rule_flag(window, WINDOW_RULE_FFM);
        window_clear_rule_flag(window, WINDOW_RULE_FFM_VALUE);
    }

    if (rule_effects_check_flag(effects, RULE_LAYER)) {
        window_manager_set_window_layer(window, effects->layer);
    }

    if (rule_effects_check_flag(effects, RULE_OPACITY) && in_range_ii(effects->opacity, 0.0f, 1.0f)) {
        window->opacity = effects->opacity;
        window_manager_set_opacity(wm, window, effects->opacity);
    }

    if (effects->fullscreen == RULE_PROP_ON) {
        if (!targeted || (focused && !space_manager_gesture_busy() &&
                          space_manager_active_space()==send.dst.sid && rule_destination_current(wm,&send))) {
            if (diag_ax_set(window->ref, kAXFullscreenAttribute, kCFBooleanTrue)==kAXErrorSuccess)
                window_set_rule_flag(window, WINDOW_RULE_FULLSCREEN);
            else ++rule_placement_withheld;
        } else ++rule_placement_withheld;
    }

    if (effects->scratchpad) {
        char *scratchpad = string_copy(effects->scratchpad);
        if (!window_manager_set_scratchpad_for_window(wm, window, scratchpad)) {
            free(scratchpad);
        }
    }

    if (effects->grid[0] != 0 && effects->grid[1] != 0) {
        if ((targeted && !moved) ||
            window_apply_grid_checked(targeted ? &send : NULL, sm, wm, window,
                                      effects->grid[0], effects->grid[1], effects->grid[2],
                                      effects->grid[3], effects->grid[4], effects->grid[5]) != WINDOW_OP_ERROR_SUCCESS)
            ++rule_placement_withheld;
    }
}

enum window_op_error window_manager_apply_grid(struct space_manager *sm, struct window_manager *wm, struct window *window, unsigned r, unsigned c, unsigned x, unsigned y, unsigned w, unsigned h)
{
    return window_apply_grid_checked(NULL,sm,wm,window,r,c,x,y,w,h);
}

void window_manager_make_window_floating(struct space_manager *sm, struct window_manager *wm, struct window *window, bool should_float, bool force, enum float_origin source)
{
    TIME_FUNCTION;

    if (!window_manager_is_window_eligible(window)) {
        // Preserve manage=off even if the current AX role is not eligible.
        if (force && should_float && source == FLOAT_RULE)
            window_manager_set_float_state(window, FLOAT_RULE, 0, source);
        return;
    }

    if (!force) {
        if (!window_is_standard(window) || !window_level_is_standard(window) || !window_can_move(window)) {
            if (!window_check_rule_flag(window, WINDOW_RULE_MANAGED)) {
                return;
            }
        }
    }

    if (should_float) {
        struct view *view = window_manager_find_managed_window(wm, window);
        if (view) {
            space_manager_untile_window(view, window);
            window_manager_remove_managed_window(wm, window->id);
            window_manager_purify_window(wm, window);
        }
        window_manager_set_float_state(window, source,
            source == FLOAT_GLOBAL ? FLOAT_REASON_GLOBAL : 0, source);
    } else {
        window_manager_set_float_state(window, FLOAT_NONE, 0, source);

        if (!window->defer_active_space_tiling && !window_check_flag(window, WINDOW_STICKY)) {
            if ((window_manager_should_manage_window(window)) && (!window_manager_find_managed_window(wm, window))) {
                uint64_t sid = space_manager_active_space();
                if (source == FLOAT_SCRATCHPAD && !space_manager_confirm_window_on_space(sid, window->id)) return;
                struct view *view = space_manager_tile_window_on_space(sm, window, sid);
                window_manager_add_managed_window(wm, window, view);
            }
        }
    }
}

void window_manager_make_window_sticky(struct space_manager *sm, struct window_manager *wm, struct window *window, bool should_sticky)
{
    TIME_FUNCTION;

    if (!window_manager_is_window_eligible(window)) return;

    if (should_sticky) {
        if (scripting_addition_set_sticky(window->id, true)) {
            struct view *view = window_manager_find_managed_window(wm, window);
            if (view) {
                space_manager_untile_window(view, window);
                window_manager_remove_managed_window(wm, window->id);
                window_manager_purify_window(wm, window);
            }
            window_record_sticky_request(window,true);
        }
    } else {
        if (scripting_addition_set_sticky(window->id, false)) {
            window_record_sticky_request(window,false);

            if (!window->defer_active_space_tiling && !window_check_flag(window, WINDOW_FLOAT)) {
                if ((window_manager_should_manage_window(window)) && (!window_manager_find_managed_window(wm, window))) {
                    struct view *view = space_manager_tile_window_on_space(sm, window, space_manager_active_space());
                    window_manager_add_managed_window(wm, window, view);
                }
            }
        }
    }
}

void window_manager_toggle_window_shadow(struct window *window)
{
    TIME_FUNCTION;

    bool shadow = !window_check_flag(window, WINDOW_SHADOW);
    if (scripting_addition_set_shadow(window->id, shadow)) {
        if (shadow) {
            window_set_flag(window, WINDOW_SHADOW);
        } else {
            window_clear_flag(window, WINDOW_SHADOW);
        }
    }
}

// Bound the polling phase; individual OS calls are not cancellable here.
#define FULLSCREEN_WAIT_NS UINT64_C(3000000000)

static bool fullscreen_before_deadline(uint64_t start)
{
    return read_os_timer() - start < FULLSCREEN_WAIT_NS;
}

// Recheck after sleeping and after each blocking observation. A late
// success must neither authorize a write nor confirm a transition.
static bool fullscreen_poll_again(uint64_t start)
{
    uint64_t elapsed = read_os_timer() - start;
    if (elapsed >= FULLSCREEN_WAIT_NS) return false;
    uint64_t remaining_us = (FULLSCREEN_WAIT_NS - elapsed) / 1000;
    if (!remaining_us) return false;
    usleep(remaining_us < 100000 ? (unsigned)remaining_us : 100000);
    return fullscreen_before_deadline(start);
}

static bool fullscreen_user_space_before_deadline(uint64_t sid, uint64_t start)
{
    return sid && fullscreen_before_deadline(start) && space_is_user(sid) && fullscreen_before_deadline(start);
}

bool window_manager_wait_for_native_fullscreen_transition(struct window *window)
{
    TIME_FUNCTION;
    bool modern = workspace_is_macos_monterey() || workspace_is_macos_ventura() ||
                  workspace_is_macos_sonoma() || workspace_is_macos_sequoia() ||
                  workspace_is_macos_tahoe() || workspace_is_macos_goldengate();
    uint64_t start = read_os_timer();
    do {
        if (modern) {
            if (fullscreen_user_space_before_deadline(window_space(window->id), start) &&
                fullscreen_user_space_before_deadline(space_manager_active_space(), start)) return true;
        } else {
            uint32_t did = window_display_id(window->id);
            if (did && fullscreen_before_deadline(start) && !display_manager_display_is_animating(did)) {
                return fullscreen_before_deadline(start);
            }
        }
    } while (fullscreen_poll_again(start));
    return false;
}

static bool window_manager_read_native_fullscreen(struct window *window, bool *result)
{
    CFTypeRef value = NULL;
    AXError err = diag_ax_copy(window->ref, kAXFullscreenAttribute, &value);
    bool valid = err == kAXErrorSuccess && value && CFGetTypeID(value) == CFBooleanGetTypeID();
    if (valid) *result = CFBooleanGetValue((CFBooleanRef)value);
    if (value) CFRelease(value);
    return valid;
}

bool window_manager_toggle_window_native_fullscreen(struct window *window)
{
    TIME_FUNCTION;
    uint64_t sid = window_space(window->id);
    bool was_fullscreen;
    if (!sid || !window_manager_read_native_fullscreen(window, &was_fullscreen)) return false;
    window_manager_focus_window_with_raise(&window->application->psn, window->id, window->ref);
    uint64_t start = read_os_timer();
    while (sid != space_manager_active_space()) {
        if (!fullscreen_poll_again(start)) return false;
    }
    if (!fullscreen_before_deadline(start)) return false;
    if (diag_ax_set(window->ref, kAXFullscreenAttribute,
                    was_fullscreen ? kCFBooleanFalse : kCFBooleanTrue) != kAXErrorSuccess) return false;
    start = read_os_timer();
    do {
        bool actual;
        if (window_manager_read_native_fullscreen(window, &actual) && actual != was_fullscreen) {
            if (!fullscreen_before_deadline(start)) return false;
            return !was_fullscreen || window_manager_wait_for_native_fullscreen_transition(window);
        }
    } while (fullscreen_poll_again(start));
    return false;
}

void window_manager_toggle_window_zoom_parent(struct window_manager *wm, struct window *window)
{
    TIME_FUNCTION;

    struct view *view = window_manager_find_managed_window(wm, window);
    if (!view || view->layout != VIEW_BSP) return;

    struct window_node *node = view_find_window_node(view, window->id);
    assert(node);

    if (!node->parent) return;

    if (node->zoom == node->parent) {
        node->zoom = NULL;
        if (space_is_visible(view->sid)) {
            // Unzooming can change the geometry of the entire parent subtree.
            window_node_flush(node->parent);
        } else {
            view_set_flag(view, VIEW_IS_DIRTY);
        }
    } else {
        node->zoom = node->parent;
        if (space_is_visible(view->sid)) {
            window_node_flush(node);
        } else {
            view_set_flag(view, VIEW_IS_DIRTY);
        }
    }
}

void window_manager_toggle_window_zoom_fullscreen(struct window_manager *wm, struct window *window)
{
    TIME_FUNCTION;

    struct view *view = window_manager_find_managed_window(wm, window);
    if (!view || view->layout != VIEW_BSP) return;

    struct window_node *node = view_find_window_node(view, window->id);
    assert(node);

    if (node == view->root) return;

    if (node->zoom == view->root) {
        node->zoom = NULL;
        if (space_is_visible(view->sid)) {
            window_node_flush(view->root);
        } else {
            view_set_flag(view, VIEW_IS_DIRTY);
        }
    } else {
        node->zoom = view->root;
        if (space_is_visible(view->sid)) {
            window_node_flush(node);
        } else {
            view_set_flag(view, VIEW_IS_DIRTY);
        }
    }
}

void window_manager_toggle_window_windowed_fullscreen(struct window *window)
{
    TIME_FUNCTION;

    uint32_t did = window_display_id(window->id);
    if (!did) return;

    if (window_check_flag(window, WINDOW_WINDOWED)) {
        window_clear_flag(window, WINDOW_WINDOWED);
        window_manager_animate_window((struct window_capture) { .window = window, .x = window->windowed_frame.origin.x , .y = window->windowed_frame.origin.y, .w = window->windowed_frame.size.width, .h = window->windowed_frame.size.height });
    } else {
        window_set_flag(window, WINDOW_WINDOWED);
        window->windowed_frame = window->frame;
        // Preserve configured external bar padding in windowed fullscreen.
        CGRect bounds = display_bounds_constrained(did, false);
        window_manager_animate_window((struct window_capture) { .window = window, .x = bounds.origin.x, .y = bounds.origin.y, .w = bounds.size.width, .h = bounds.size.height });
    }
}

void window_manager_toggle_window_expose(struct window *window)
{
    TIME_FUNCTION;

    window_manager_focus_window_with_raise(&window->application->psn, window->id, window->ref);
    CoreDockSendNotification(CFSTR("com.apple.expose.front.awake"), 0);
}

void window_manager_toggle_window_pip(struct space_manager *sm, struct window *window)
{
    TIME_FUNCTION;

    uint32_t did = window_display_id(window->id);
    if (!did) return;

    uint64_t sid = display_space_id(did);
    struct view *dview = space_manager_find_view(sm, sid);

    CGRect bounds = display_bounds_constrained(did, false);
    if (dview && view_check_flag(dview, VIEW_ENABLE_PADDING)) {
        bounds.origin.x    += dview->left_padding;
        bounds.size.width  -= ((double)dview->left_padding + dview->right_padding);
        bounds.origin.y    += dview->top_padding;
        bounds.size.height -= ((double)dview->top_padding + dview->bottom_padding);
    }

    scripting_addition_scale_window(window->id, bounds.origin.x, bounds.origin.y, bounds.size.width, bounds.size.height);
}

static struct scratchpad *window_manager_find_scratchpad(struct window_manager *wm, char *label)
{
    for (int i = 0; i < buf_len(wm->scratchpad_window); ++i)
        if (string_equals(wm->scratchpad_window[i].label, label)) return &wm->scratchpad_window[i];
    return NULL;
}

static bool scratchpad_current(struct window_manager *wm, const struct scratchpad *pad, uint64_t sid)
{
    struct window *window = window_manager_find_window(wm, pad->wid);
    struct application *app = window_manager_find_application(wm, pad->pid);
    return window && window == pad->window && window->scratchpad == pad->label &&
           window->id == pad->wid && window->event_token == pad->token && pad->token &&
           app && app == window->application && app->pid == pad->pid && pad->pid > 0 &&
           app->reconcile_generation == pad->generation && pad->generation &&
           __atomic_load_n(&window->id_ptr, __ATOMIC_ACQUIRE) == &window->id &&
           !mission_control_is_active() && sid && space_is_user(sid) &&
           space_manager_active_space() == sid && creation_server_owner(pad->wid, pad->pid);
}

static bool scratchpad_present(uint64_t sid, uint32_t wid, bool sticky)
{
    if (!sticky) return space_manager_confirm_window_on_space(sid, wid);
    int count = 0;
    uint64_t *spaces = window_space_list(wid, &count);
    if (!spaces || count < 2) return false;
    for (int i = 0; i < count; ++i)
        if (spaces[i] == sid) return true;
    return false;
}

// Removal always brings the window here first. Only a confirmed singleton can
// be released for normal tiling. A sticky window may still toggle in place.
static bool window_manager_toggle_scratchpad_window(struct window_manager *wm, const struct scratchpad *pad, bool removing)
{
    TIME_FUNCTION;
    uint64_t sid = space_manager_active_space();
    if (!scratchpad_current(wm, pad, sid)) return false;
    int count = 0;
    uint64_t *spaces = window_space_list(pad->wid, &count);
    if (!spaces || count < 1 || !spaces[0]) return false;
    bool sticky = count > 1;
    if (sticky && removing) return false;
    bool move = !sticky && spaces[0] != sid;
    if (move && !space_is_user(spaces[0])) return false;

    uint8_t ordered_in = 0;
    if (!move && SLSWindowIsOrderedIn(g_connection, pad->wid, &ordered_in) != kCGErrorSuccess) return false;
    if (move) {
        uint32_t wid = pad->wid;
        enum space_transfer_result result = space_manager_move_window_list_to_space(sid, &wid, 1);
        // A submitted bridge can settle immediately. Membership can never
        // establish that a failed compatibility cleanup succeeded.
        if (result != SPACE_TRANSFER_ACCEPTED && result != SPACE_TRANSFER_UNCONFIRMED) return false;
    }
    if (!scratchpad_present(sid, pad->wid, sticky) || !scratchpad_current(wm, pad, sid)) return false;

    if (ordered_in && !removing) {
        struct window *next = window_manager_find_window_on_space_by_rank_filtering_window(wm, sid, 1, pad->wid);
        if (!scripting_addition_order_window(pad->wid, 0, 0)) return false;
        if (!scratchpad_current(wm, pad, sid) || !scratchpad_present(sid, pad->wid, sticky)) return false;
        if (next) {
            window_manager_focus_window_with_raise(&next->application->psn, next->id, next->ref);
        } else {
            _SLPSSetFrontProcessWithOptions(&g_process_manager.finder_psn, 0, kCPSNoWindows);
        }
    } else {
        if (!ordered_in && !scripting_addition_order_window(pad->wid, 1, 0)) return false;
        if (!scratchpad_current(wm, pad, sid) || !scratchpad_present(sid, pad->wid, sticky)) return false;
        window_manager_focus_window_with_raise(&pad->window->application->psn, pad->wid, pad->window->ref);
    }

    return !removing || (scratchpad_current(wm, pad, sid) && space_manager_confirm_window_on_space(sid, pad->wid));
}

enum scratchpad_result window_manager_toggle_scratchpad_window_by_label(struct window_manager *wm, char *label)
{
    struct scratchpad *pad = window_manager_find_scratchpad(wm, label);
    if (!pad) return SCRATCHPAD_MISSING;
    return window_manager_toggle_scratchpad_window(wm, pad, false) ? SCRATCHPAD_OK : SCRATCHPAD_UNCONFIRMED;
}

bool window_manager_set_scratchpad_for_window(struct window_manager *wm, struct window *window, char *label)
{
    if (window_manager_find_scratchpad(wm, label)) return false;

    window_manager_remove_scratchpad_for_window(wm, window, false);
    buf_push(wm->scratchpad_window, ((struct scratchpad) {
        .label = label, .window = window, .wid = window->id, .token = window->event_token,
        .pid = window->application->pid, .generation = window->application->reconcile_generation
    }));
    window->scratchpad = label;
    window_manager_make_window_floating(&g_space_manager, wm, window, true, false, FLOAT_SCRATCHPAD);

    return true;
}

enum scratchpad_result window_manager_remove_scratchpad_for_window(struct window_manager *wm, struct window *window, bool unfloat)
{
    for (int i = 0; i < buf_len(wm->scratchpad_window); ++i) {
        struct scratchpad *pad = &wm->scratchpad_window[i];
        if (pad->window == window) {
            if (unfloat && !window_manager_toggle_scratchpad_window(wm, pad, true)) return SCRATCHPAD_UNCONFIRMED;
            window->scratchpad = NULL;
            free(pad->label);
            buf_del(wm->scratchpad_window, i);
            if (unfloat)
                window_manager_make_window_floating(&g_space_manager, wm, window, false, false, FLOAT_SCRATCHPAD);
            return SCRATCHPAD_OK;
        }
    }
    return SCRATCHPAD_MISSING;
}

void window_manager_scratchpad_recover_windows(void)
{
    int window_count;
    uint32_t *window_list = window_manager_existing_application_window_list(NULL, &window_count);
    if (!window_list) return;

    if (scripting_addition_order_window_in(window_list, window_count)) {
        space_manager_refresh_application_windows(&g_space_manager);
    }
}

static void window_manager_validate_windows_on_space(struct window_manager *wm, struct view *view, uint32_t *window_list, int window_count)
{
    int view_window_count;
    uint32_t *view_window_list = view_find_window_list(view, &view_window_count);

    for (int i = 0; i < view_window_count; ++i) {
        bool found = false;

        for (int j = 0; j < window_count; ++j) {
            if (view_window_list[i] == window_list[j]) {
                found = true;
                break;
            }
        }

        // WindowServer's per-Space window list may temporarily include a
        // transferred window after its authoritative Space association has
        // changed. Do not retain a stale BSP node on that basis alone.
        struct window *managed_window = window_manager_find_window(wm, view_window_list[i]);
        if (found && managed_window && !mouse_is_active_move(&g_mouse_state, managed_window)) {
            uint64_t actual_sid = window_single_space(managed_window->id);
            if (actual_sid && actual_sid != view->sid) found = false;
        }

        if (!found) {
            struct window *window = managed_window;
            uint32_t wid = view_window_list[i];
            struct view *owner = table_find(&wm->managed_window, &wid);
            // A stale leaf is local to this tree. Removing it cannot revoke
            // or adjust a newer placement with the same WindowServer ID.
            if (!window || owner != view) {
                if (window && mouse_is_active_move(&g_mouse_state, window)) continue;
                view_remove_window_id(view, wid);
                if (owner == view) window_manager_remove_managed_window(wm, wid);
                view_set_flag(view, VIEW_IS_DIRTY);
                continue;
            }

            // A managed window may appear on a destination display while the
            // modifier drag is still held. Retain its source BSP membership
            // until MOUSE_UP commits the intended drop.
            if (mouse_is_active_move(&g_mouse_state, window)) continue;

            //
            // @cleanup
            //
            // :AXBatching
            //
            // NOTE(asmvik): Batch all operations and mark the view as dirty so that we can perform a single flush,
            // making sure that each window is only moved and resized a single time, when the final layout has been computed.
            // This is necessary to make sure that we do not call the AX API for each modification to the tree.
            //

            view_remove_window_node(view, window);
            window_manager_adjust_layer(window, LAYER_NORMAL);
            window_manager_remove_managed_window(wm, window->id);
            window_manager_purify_window(wm, window);

            view_set_flag(view, VIEW_IS_DIRTY);
        }
    }
}

static void window_manager_check_for_windows_on_space(struct window_manager *wm, struct view *view, uint32_t *window_list, int window_count)
{
    for (int i = 0; i < window_count; ++i) {
        struct window *window = window_manager_find_window(wm, window_list[i]);
        if (!window) continue;

        // A fullscreen transition can temporarily clear move/resize flags;
        // restore them after the window returns to a normal user space.
        if (space_is_user(view->sid)) {
            if (window_check_flag(window, WINDOW_FULLSCREEN) && !window_is_fullscreen(window)) {
                window_clear_flag(window, WINDOW_FULLSCREEN);
            }
            if (!window_can_move(window) && window_ax_can_move(window)) {
                window_set_flag(window, WINDOW_MOVABLE);
            }
            if (!window_can_resize(window) && window_ax_can_resize(window)) {
                window_set_flag(window, WINDOW_RESIZABLE);
            }
        }

        if (!window_manager_should_manage_window(window)) continue;

        // During a Mission Control drag, the window list can contain a window
        // whose actual space association has not yet finished changing.
        if (!space_manager_confirm_window_on_space(view->sid, window->id)) continue;
        if (view->layout == VIEW_STACK && !view_stack_has_room(view->root, window->id)) continue;

        struct view *existing_view = window_manager_find_managed_window(wm, window);
        if (existing_view && existing_view->layout != VIEW_FLOAT && existing_view != view) {
            // WindowServer may report a window on the destination display
            // before the user releases an ongoing mouse drag. Retiling it now
            // races the drag and can bounce it between displays.
            if (mouse_is_active_move(&g_mouse_state, window)) continue;

            //
            // @cleanup
            //
            // :AXBatching
            //
            // NOTE(asmvik): Batch all operations and mark the view as dirty so that we can perform a single flush,
            // making sure that each window is only moved and resized a single time, when the final layout has been computed.
            // This is necessary to make sure that we do not call the AX API for each modification to the tree.
            //

            view_remove_window_node(existing_view, window);
            window_manager_adjust_layer(window, LAYER_NORMAL);
            window_manager_remove_managed_window(wm, window->id);
            window_manager_purify_window(wm, window);

            // The current caller flushes the destination view. The vacated
            // source view may be visible on another display and must also
            // be flushed or its old geometry remains as a visible gap.
            if (space_is_visible(existing_view->sid)) {
                window_node_flush(existing_view->root);
                view_clear_flag(existing_view, VIEW_IS_DIRTY);
            } else {
                view_set_flag(existing_view, VIEW_IS_DIRTY);
            }
        }

        if (!existing_view || (existing_view->layout != VIEW_FLOAT && existing_view != view)) {

            //
            // @cleanup
            //
            // :AXBatching
            //
            // NOTE(asmvik): Batch all operations and mark the view as dirty so that we can perform a single flush,
            // making sure that each window is only moved and resized a single time, when the final layout has been computed.
            // This is necessary to make sure that we do not call the AX API for each modification to the tree.
            //

            if (!view_add_window_node(view, window)) continue;
            if (!window_manager_add_managed_window(wm, window, view)) continue;
            window_manager_adjust_layer(window, LAYER_BELOW);
            view_set_flag(view, VIEW_IS_DIRTY);
        }
    }
}

void window_manager_validate_and_check_for_windows_on_space(struct space_manager *sm, struct window_manager *wm, uint64_t sid)
{
    struct view *view = space_manager_find_view(sm, sid);
    if (view->layout == VIEW_FLOAT) return;

    int window_count = 0;
    uint32_t *window_list;
    if (!space_window_inventory(sid, &window_list, &window_count)) {
        debug("Space %llu inventory incomplete, keeping current tree\n", sid);
        return;
    }
    window_manager_validate_windows_on_space(wm, view, window_list, window_count);
    window_manager_check_for_windows_on_space(wm, view, window_list, window_count);

    //
    // @cleanup
    //
    // :AXBatching
    //
    // NOTE(asmvik): Flush previously batched operations if the view is marked as dirty.
    // This is necessary to make sure that we do not call the AX API for each modification to the tree.
    //

    // Recompute geometry for a view whose space was moved to another display.
    // Re-homing its windows may not have dirtied the layout by itself.
    if (space_is_visible(view->sid) && view_is_invalid(view)) view_update(view);

    if (space_is_visible(view->sid) && view_is_dirty(view)) {
        window_node_flush(view->root);
        view_clear_flag(view, VIEW_IS_DIRTY);
    }
}

void window_manager_correct_for_mission_control_changes(struct space_manager *sm, struct window_manager *wm)
{
    int display_count;
    uint32_t *display_list = display_manager_active_display_list(&display_count);
    if (!display_list) return;

    float animation_duration = wm->window_animation_duration;
    wm->window_animation_duration = 0.0f;

    for (int i = 0; i < display_count; ++i) {
        uint32_t did = display_list[i];

        int space_count;
        uint64_t *space_list = display_space_list(did, &space_count);
        if (!space_list) continue;

        uint64_t sid = display_space_id(did);
        for (int j = 0; j < space_count; ++j) {
            // A just-destroyed Mission Control marker can still be present
            // in a lagging inventory. Do not recreate it during an exit pass.
            if (mission_control_space_known(space_list[j])) continue;
            if (space_list[j] == sid) {
                // A space can retain its ID while moving between displays.
                // Force recalculation of its cached display-relative frame.
                space_manager_mark_view_invalid(sm, sid);
                window_manager_validate_and_check_for_windows_on_space(sm, wm, sid);
            } else {
                space_manager_mark_view_invalid(sm, space_list[j]);
            }
        }
    }

    wm->window_animation_duration = animation_duration;

    // The first pass above refreshes visible layouts and invalidates hidden
    // ones. Also reconcile actual window ownership on hidden user Spaces
    // immediately; delayed passes repeat this when WindowServer settles.
    window_manager_reconcile_visible_spaces_after_mission_control(sm, wm);
}

// WindowServer can publish Mission Control transfers after the exit event.
// Reconcile all user Spaces, including hidden source/destination Spaces: on a
// single display neither side of a transfer is necessarily the active Space.
// Only changed BSP views are flushed; unchanged views incur no AX writes.
void window_manager_reconcile_visible_spaces_after_mission_control(struct space_manager *sm, struct window_manager *wm)
{
    int display_count;
    uint32_t *display_list = display_manager_active_display_list(&display_count);
    if (!display_list) return;

    float animation_duration = wm->window_animation_duration;
    wm->window_animation_duration = 0.0f;

    for (int i = 0; i < display_count; ++i) {
        int space_count;
        uint64_t *space_list = display_space_list(display_list[i], &space_count);
        if (!space_list) continue;

        for (int j = 0; j < space_count; ++j) {
            uint64_t sid = space_list[j];
            if (!space_is_user(sid)) continue;

            // Validate membership even for hidden Spaces. The ordinary helper
            // deliberately defers their frame writes until activation.
            window_manager_validate_and_check_for_windows_on_space(sm, wm, sid);

            struct view *view = space_manager_find_view(sm, sid);
            if (view->layout == VIEW_FLOAT) continue;

            // A hidden Space with a changed BSP tree must not retain stale
            // geometry until the user visits it. This runs only after Mission
            // Control exits, never while the user is dragging a window.
            if (view_is_invalid(view)) view_update(view);
            if (view_is_dirty(view)) {
                window_node_flush(view->root);
                view_clear_flag(view, VIEW_IS_DIRTY);
            }
        }
    }

    wm->window_animation_duration = animation_duration;
}

// A root flush writes every leaf. The first undersized member alone cannot
// establish that the rest of the tree is still safe to write.
bool window_manager_bsp_write_ready(struct window_manager *wm, struct view *view, uint64_t started)
{
    for (struct window_node *node=window_node_find_first_leaf(view->root); node;
         node=window_node_find_next_leaf(node)) {
        if (!managed_stack_valid(wm,view,node)) return false;
        for (int i=0; i<node->window_count; ++i) {
            if (started && !reconcile_before(diag_now(),started,LAYOUT_EFFECT_DEADLINE_NS)) return false;
            struct window *w=window_manager_find_window(wm,node->window_list[i]);
            if (!w || !w->application || w->application->is_hidden ||
                __atomic_load_n(&w->id_ptr,__ATOMIC_ACQUIRE)!=&w->id ||
                window_check_flag(w,WINDOW_MINIMIZE|WINDOW_FULLSCREEN|WINDOW_FLOAT|WINDOW_STICKY) ||
                !space_manager_confirm_window_on_space(view->sid,w->id)) return false;
        }
    }
    return !started || reconcile_before(diag_now(),started,LAYOUT_EFFECT_DEADLINE_NS);
}

// Membership can already be correct while an unaffected source tile retains
// its old geometry. Check the live AX frame against the BSP leaf's target
// region after the WindowServer order-event settling interval. Only repair
// undersized tiles: client-enforced minimum sizes are typically oversized and
// must not cause an endless correction loop.
void window_manager_reconcile_stale_bsp_geometry(struct space_manager *sm, struct window_manager *wm)
{
    if (mission_control_is_active() || g_mouse_state.current_action != MOUSE_MODE_NONE ||
        g_mouse_state.preview_resize_active) return;
    int display_count;
    uint32_t *displays = display_manager_active_display_list(&display_count);
    if (!displays) return;

    float animation_duration = wm->window_animation_duration;
    wm->window_animation_duration = 0.0f;

    for (int i = 0; i < display_count; ++i) {
        int space_count;
        uint64_t *space_list = display_space_list(displays[i], &space_count);
        if (!space_list) continue;

        for (int j = 0; j < space_count; ++j) {
            uint64_t sid = space_list[j];
            if (!space_is_user(sid)) continue;
            struct view *view = space_manager_find_view(sm, sid);
            if (!view || view->layout != VIEW_BSP || view_is_invalid(view)) continue;

            bool undersized = false;
            for (struct window_node *node = window_node_find_first_leaf(view->root);
                 node && !undersized; node = window_node_find_next_leaf(node)) {
                if (node->zoom || !managed_stack_valid(wm,view,node)) continue;
                for (int k = 0; k < node->window_count; ++k) {
                    struct window *window = window_manager_find_window(wm, node->window_list[k]);
                    if (!window || !window_can_resize(window) ||
                        mouse_is_active_move(&g_mouse_state, window) ||
                        window_is_fullscreen(window)) continue;
                    if (window_single_space(window->id) != sid) continue;

                    CGRect actual = window_ax_frame(window);
                    // Ignore small client-frame differences (Kitty can
                    // report 5-8 px less than its target without a stale
                    // layout). A missing half-height tile greatly exceeds
                    // this absolute and relative tolerance.
                    float width_slack = fmaxf(12.0f, node->area.w * 0.02f);
                    float height_slack = fmaxf(12.0f, node->area.h * 0.02f);
                    if ((node->area.w > actual.size.width + width_slack ||
                         node->area.h > actual.size.height + height_slack) &&
                        actual.size.width > 0.0f && actual.size.height > 0.0f) {
                        debug("MC_TRACE geometry_mismatch wid=%u sid=%llu expected=%.1fx%.1f actual=%.1fx%.1f\n",
                              window->id, (unsigned long long)sid, node->area.w, node->area.h,
                              actual.size.width, actual.size.height);
                        undersized = true;
                        break;
                    }
                }
            }
            if (undersized && window_manager_bsp_write_ready(wm,view,0)) {
                if (!space_is_visible(sid)) {
                    view_set_flag(view, VIEW_IS_DIRTY);
                    continue;
                }
                debug("MC_TRACE geometry_reconcile sid=%llu\n", (unsigned long long)sid);
                window_node_flush(view->root);
                view_clear_flag(view, VIEW_IS_DIRTY);
            }
        }
    }
    wm->window_animation_duration = animation_duration;
}

void window_manager_handle_display_add_and_remove(struct space_manager *sm, struct window_manager *wm, uint32_t did)
{
    int space_count;
    uint64_t *space_list = display_space_list(did, &space_count);
    if (!space_list) return;

    for (int i = 0; i < space_count; ++i) {
        if (space_is_user(space_list[i])) {
            int window_count;
            uint32_t *window_list = space_window_list(space_list[i], &window_count, false);
            if (window_list) {
                struct view *view = space_manager_find_view(sm, space_list[i]);
                if (view->layout != VIEW_FLOAT) {
                    window_manager_check_for_windows_on_space(wm, view, window_list, window_count);
                }
            }
            break;
        }
    }

    uint64_t sid = display_space_id(did);
    for (int i = 0; i < space_count; ++i) {
        if (space_list[i] == sid) {
            space_manager_refresh_view(sm, sid);
        } else {
            space_manager_mark_view_invalid(sm, space_list[i]);
        }
    }
}

void window_manager_init(struct window_manager *wm)
{
    wm->system_element = AXUIElementCreateSystemWide();
    AXUIElementSetMessagingTimeout(wm->system_element, 1.0);

    wm->ffm_mode = FFM_DISABLED;
    wm->purify_mode = PURIFY_DISABLED;
    wm->window_origin_mode = WINDOW_ORIGIN_DEFAULT;
    wm->enable_mff = false;
    wm->enable_window_sublayer_auto = true;
    wm->manage = true;
    wm->enable_window_opacity = false;
    wm->menubar_opacity = 1.0f;
    wm->active_window_opacity = 1.0f;
    wm->normal_window_opacity = 1.0f;
    wm->window_opacity_duration = 0.0f;
    wm->window_animation_duration = 0.0f;
    wm->window_animation_easing = ease_out_circ_type;
    wm->insert_feedback_color = rgba_color_from_hex(0xffd75f5f);

    table_init(&wm->application, 150, hash_wm, compare_wm);
    table_init(&wm->window, 150, hash_wm, compare_wm);
    table_init(&wm->managed_window, 150, hash_wm, compare_wm);
    table_init(&wm->window_lost_focused_event, 150, hash_wm, compare_wm);
    table_init(&wm->application_lost_front_switched_event, 150, hash_wm, compare_wm);
    table_init(&wm->window_animations_table, 150, hash_wm, compare_wm);
    table_init(&wm->insert_feedback, 150, hash_wm, compare_wm);
    pthread_mutex_init(&wm->window_animations_lock, NULL);
}

void window_manager_begin(struct space_manager *sm, struct window_manager *wm)
{
    NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
    table_for (struct process *process, g_process_manager.process, {
        if (!__atomic_load_n(&process->ns_application, __ATOMIC_ACQUIRE)) {
            // No KVO subscription is possible until NSRunningApplication exists.
            application_launch_retry(process);
        } else if (workspace_application_is_observable(process)) {
            struct application *application = application_create(process);

            if (application_observe(application)) {
                window_manager_add_application(wm, application);
                window_manager_add_existing_application_windows(sm, wm, application, -1);
            } else {
                bool retry=application->ax_retry;
                r1_application_rejected(application);
                application_unobserve(application);
                application_destroy(application);
                if(retry) application_launch_retry(process);
            }
        } else {
            debug("%s: %s (%d) is not observable, subscribing to activationPolicy changes\n", __FUNCTION__, process->name, process->pid);
            workspace_application_observe_activation_policy(g_workspace_context, process);
        }
    })
    [pool drain];

    struct window *window = window_manager_focused_window(wm);
    if (window) {
        wm->last_window_id = window->id;
        wm->focused_window_id = window->id;
        wm->focused_window_psn = window->application->psn;
        window_manager_set_window_opacity(wm, window, wm->active_window_opacity);
    }
}
