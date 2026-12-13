// These rules only change cached booleans. Neither needs AX or a real window.
TEST_FUNC(k2_admission_rules,
{
    struct application app = { .name = "fixture" };
    enum admission_cause causes[] = {
        ADMISSION_INITIAL, ADMISSION_DELAYED_STARTUP, ADMISSION_MISSED,
        ADMISSION_REFRESH, ADMISSION_LAUNCH, ADMISSION_AX_CREATED,
    };
    for (unsigned i = 0; i < array_count(causes); ++i) {
        bool created = i >= 4;
        struct window_manager wm = {0};
        struct window window = { .application = &app };
        struct rule persistent = { .effects.mff = RULE_PROP_ON };
        struct rule once = { .flags = RULE_ONE_SHOT, .effects.ffm = RULE_PROP_ON };
        buf_push(wm.rules, persistent);
        buf_push(wm.rules, once);
        bool one_shot_rules = admission_is_creation(causes[i]);
        window_manager_apply_manage_rules_to_window(NULL, &wm, &window, "fixture",
            "AXWindow", "AXStandardWindow", one_shot_rules);
        TEST_CHECK(rule_check_flag(&wm.rules[1], RULE_ONE_SHOT_REMOVE), created);
        window_manager_apply_rules_to_window(NULL, &wm, &window, "fixture",
            "AXWindow", "AXStandardWindow", one_shot_rules);
        TEST_CHECK(window_check_rule_flag(&window, WINDOW_RULE_MFF_VALUE), true);
        TEST_CHECK(window_check_rule_flag(&window, WINDOW_RULE_FFM_VALUE), created);
        window_manager_remove_consumed_rules(&wm);
        TEST_CHECK(buf_len(wm.rules), created ? 1 : 2);
        TEST_CHECK(wm.rules[0].effects.mff, RULE_PROP_ON);
        buf_free(wm.rules);
    }
});

TEST_FUNC(k2_admission_origin,
{
    enum window_origin_mode saved_mode = g_window_manager.window_origin_mode;
    uint64_t saved_sid = g_space_manager.current_space_id;
    g_space_manager.current_space_id = UINT64_C(0x100000007);
    g_window_manager.window_origin_mode = WINDOW_ORIGIN_FOCUSED;
    TEST_CHECK(admission_configured_space(ADMISSION_LAUNCH) == g_space_manager.current_space_id, true);
    TEST_CHECK(admission_configured_space(ADMISSION_AX_CREATED) == g_space_manager.current_space_id, true);
    for (int mode = WINDOW_ORIGIN_DEFAULT; mode <= WINDOW_ORIGIN_CURSOR; ++mode) {
        g_window_manager.window_origin_mode = mode;
        TEST_CHECK(admission_configured_space(ADMISSION_INITIAL) == 0, true);
        TEST_CHECK(admission_configured_space(ADMISSION_DELAYED_STARTUP) == 0, true);
        TEST_CHECK(admission_configured_space(ADMISSION_MISSED) == 0, true);
        TEST_CHECK(admission_configured_space(ADMISSION_REFRESH) == 0, true);
    }
    g_window_manager.window_origin_mode = saved_mode;
    g_space_manager.current_space_id = saved_sid;
});

TEST_FUNC(k2_refresh_lifetime,
{
    struct table saved_apps = g_window_manager.application;
    struct table saved_windows = g_window_manager.window;
    table_init(&g_window_manager.application, 16, hash_wm, compare_wm);
    table_init(&g_window_manager.window, 16, hash_wm, compare_wm);
    struct application app = { .pid = 101, .reconcile_generation = 23 };
    struct window window = { .id = 701, .application = &app };
    window_manager_add_application(&g_window_manager, &app);
    // This is a lifetime witness only. A stale generation, duplicate ID or
    // saturated queue must dispose it before any AX access.
    CFMutableDataRef witness = CFDataCreateMutable(NULL, 0);
    CFIndex refs = CFGetRetainCount(witness);
    for (unsigned i = 0; i < 3; ++i) {
        struct window_refresh_event *event = malloc(sizeof(*event));
        *event = (struct window_refresh_event) {
            .ref = (AXUIElementRef)CFRetain(witness), .pid = app.pid, .id = window.id,
            .generation = i == 0 ? app.reconcile_generation - 1 : app.reconcile_generation,
        };
        if (i == 1) table_add(&g_window_manager.window, &window.id, &window);
        if (i == 2) {
            struct event_loop *loop = calloc(1, sizeof(*loop));
            event_queue_init(&loop->queue, loop->slots, EVENT_QUEUE_CAPACITY);
            loop->queue.reserved = EVENT_QUEUE_CAPACITY - EVENT_QUEUE_CRITICAL_RESERVE;
            bool posted = event_loop_try_post(loop, WINDOW_CREATED, event, 0);
            TEST_CHECK(posted, false);
            TEST_CHECK(loop->queue.reserved == EVENT_QUEUE_CAPACITY - EVENT_QUEUE_CRITICAL_RESERVE, true);
            free(loop);
        } else {
            EVENT_HANDLER_WINDOW_CREATED(event, 0);
        }
        TEST_CHECK(CFGetRetainCount(witness) == refs, true);
    }
    CFRelease(witness);
    table_free(&g_window_manager.application);
    table_free(&g_window_manager.window);
    g_window_manager.application = saved_apps;
    g_window_manager.window = saved_windows;
});
