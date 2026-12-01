TEST_FUNC(c1_stack_capacity_and_duplicate_admission,
    struct window_node node = {0};
    struct window win = {0};
    for (uint32_t i = 1; i <= NODE_MAX_WINDOW_COUNT; ++i) {
        win.id = i;
        bool inserted = view_stack_window_node(&node, &win);
        TEST_CHECK(inserted, true);
        TEST_CHECK(node.window_count, (int)i);
    }
    struct window_node before = node;
    win.id = NODE_MAX_WINDOW_COUNT + 1;
    bool room = view_stack_has_room(&node, win.id);
    bool inserted = view_stack_window_node(&node, &win);
    TEST_CHECK(room, false);
    TEST_CHECK(inserted, false);
    TEST_CHECK(memcmp(&before, &node, sizeof(node)), 0);
    win.id = 1;
    inserted = view_stack_window_node(&node, &win);
    TEST_CHECK(inserted, false);
    TEST_CHECK(memcmp(&before, &node, sizeof(node)), 0);
)

TEST_FUNC(c1_large_tree_traversal,
    struct window_node *nodes = calloc(1023, sizeof(*nodes));
    if (!nodes) return false;
    for (int i = 0; i < 511; ++i) {
        nodes[i].left = &nodes[2*i+1];
        nodes[i].right = &nodes[2*i+2];
        nodes[2*i+1].parent = nodes[2*i+2].parent = &nodes[i];
    }
    TEST_CHECK(view_find_min_depth_leaf_node(nodes) == &nodes[511], true);
    TEST_CHECK(view_find_min_depth_leaf_node(&nodes[2]) == &nodes[767], true);
    free(nodes);
)

TEST_FUNC(c1_numeric_and_grid_admission,
    int integer;
    uint32_t hex;
    float number;
    struct token max = {"2147483647", 10};
    struct token overflow = {"2147483648", 10};
    struct token hex_overflow = {"0x100000000", 11};
    struct token nan = {"nan", 3};
    struct token inf = {"inf", 3};
    struct token exponent = {"1e999", 5};
    TEST_CHECK(token_is_positive_integer(max, &integer), true);
    TEST_CHECK(integer, INT_MAX);
    TEST_CHECK(token_is_positive_integer(overflow, &integer), false);
    TEST_CHECK(token_is_hexadecimal(hex_overflow, &hex), false);
    TEST_CHECK(token_is_float(nan, &number), false);
    TEST_CHECK(token_is_float(inf, &number), false);
    TEST_CHECK(token_is_float(exponent, &number), false);
    unsigned grid[6] = {0};
    TEST_CHECK(parse_grid("2:3:0:1:1:1", grid), true);
    TEST_CHECK(grid[1], 3);
    TEST_CHECK(parse_grid("0:3:0:1:1:1", grid), false);
    TEST_CHECK(parse_grid("2:3:0:-1:1:1", grid), false);
    TEST_CHECK(parse_grid("2:3:0:1:1:1junk", grid), false);
    TEST_CHECK(parse_grid("4294967296:3:0:1:1:1", grid), false);
    TEST_CHECK(grid[1], 3);
)

TEST_FUNC(c1_pattern_cost_admission,
    regex_t regex;
    bool valid = pattern_compile(NULL, &regex, "app", "^(Zen|Kitty)$");
    TEST_CHECK(valid, true);
    if (valid) regfree(&regex);
    bool expensive = pattern_compile(NULL, &regex, "app", "((a{255}){255}){255}");
    TEST_CHECK(expensive, false);
    if (expensive) regfree(&regex);
)

TEST_FUNC(c1_layout_json_types,
    @autoreleasepool {
        double value;
        TEST_CHECK(layout_store_number(@(0.5), &value), true);
        TEST_CHECK(layout_store_number(@"0.5", &value), false);
        TEST_CHECK(layout_store_number([NSNull null], &value), false);
        TEST_CHECK(layout_store_number(@YES, &value), false);
        TEST_CHECK(layout_store_integer(@(1.5)), false);
        TEST_CHECK(layout_store_settings_valid(@{@"top_padding": @(2)}), true);
        TEST_CHECK(layout_store_settings_valid(@{@"top_padding": @"2"}), false);
    }
)

TEST_FUNC(c1_ordered_rule_removal,
    int *values = NULL;
    buf_push(values, 1);
    buf_push(values, 2);
    buf_push(values, 3);
    buf_push(values, 4);
    buf_del_ordered(values, 1);
    TEST_CHECK(buf_len(values), 3);
    TEST_CHECK(values[0], 1);
    TEST_CHECK(values[1], 3);
    TEST_CHECK(values[2], 4);
    buf_free(values);
)
