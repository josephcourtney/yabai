#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

enum {
    UNAVAILABLE, DUPLICATE_TARGET, MISSING_SOURCE, STALE_TREE, PARTIAL, PENDING, DRIFT, STICKY,
    TOKEN, GENERATION, DESTROYED, OWNER, INDEX, LOST_DISPLAY, DISPLAY_CHANGE, INCOMPLETE, EXTRA,
    DUPLICATE_ROW, MISSING_ROW, SUCCESS, NO_MOVES
};
static int scenario, snapshots, moves, probes, flushes, updates, layers;
static uint32_t display;
static uint64_t spaces[] = { UINT64_C(0x100000005), UINT64_C(0x200000005), UINT64_C(0x300000005) };
static uint64_t locations[4];

static bool inventory(uint64_t sid, uint32_t **windows, int *count)
{
    static uint32_t rows[3];
    *count = 0;
    *windows = rows;
    if (scenario == INCOMPLETE && snapshots == 2 && sid == spaces[2]) return false;
    for (uint32_t wid = 1; wid <= 2; ++wid) {
        // Even a plausible final list cannot replace direct singleton readback.
        if (snapshots == 2 && scenario == MISSING_ROW && wid == 1) continue;
        if (snapshots == 1 && scenario == MISSING_SOURCE && wid == 1) continue;
        if (sid == spaces[snapshots == 2 || scenario == NO_MOVES ? 2-wid : wid-1])
            rows[(*count)++] = wid;
    }
    if (snapshots == 2 && sid == spaces[2]) {
        if (scenario == EXTRA) rows[(*count)++] = 3;
        if (scenario == DUPLICATE_ROW) rows[(*count)++] = 2;
    }
    return true;
}

unsigned char __src_osax_payload[1], __src_osax_loader[1];
unsigned int __src_osax_payload_len, __src_osax_loader_len;
#include "manifest.m"

int main(int argc, char **argv)
{
    assert(argc == 2 && ts_init(1024 * 1024));
    struct application app = {.pid = 13, .name = "test"};
    struct window windows[] = {
        {.application = &app, .id = 1, .title = CFSTR("first")},
        {.application = &app, .id = 2, .title = CFSTR("second")},
        {.application = &app, .id = 3, .title = CFSTR("extra")},
    };
    struct view views[3] = {0};
    struct window_manager *wm = &g_window_manager;
    table_init(&wm->application, 8, hash_wm, compare_wm);
    table_init(&wm->window, 8, hash_wm, compare_wm);
    table_init(&wm->managed_window, 8, hash_wm, compare_wm);
    table_init(&g_space_manager.view, 8, hash_view, compare_view);
    table_add(&wm->application, &app.pid, &app);
    for (int i = 0; i < 3; ++i) {
        table_add(&wm->window, &windows[i].id, &windows[i]);
        table_add(&g_space_manager.view, &spaces[i], &views[i]);
    }
    for (scenario = UNAVAILABLE; scenario <= NO_MOVES; ++scenario) {
        ts_reset();
        app.reconcile_generation = 1;
        snapshots = moves = probes = flushes = updates = layers = 0;
        struct window_node *roots[3];
        for (int i = 0; i < 3; ++i) {
            views[i] = (struct view){.sid = spaces[i], .layout = VIEW_BSP, .window_gap = 8,
                                    .root = calloc(1, sizeof(struct window_node))};
            roots[i] = views[i].root;
            windows[i].event_token = UINT64_C(0x100000000) + windows[i].id;
            windows[i].id_ptr = &windows[i].id;
            if (i < 2 || scenario == STALE_TREE) {
                uint32_t wid = scenario == NO_MOVES ? 2-i : i+1;
                locations[wid] = spaces[i];
                views[i].insertion_point = wid;
                roots[i]->window_count = 1;
                roots[i]->window_list[0] = roots[i]->window_order[0] = wid;
                table_add(&wm->managed_window, &wid, &views[i]);
            }
        }
        char error[256] = {0}, path[PATH_MAX] = {0};
        bool ok = layout_store_restore_session(argv[1], path, sizeof path, error, sizeof error);
        if (scenario >= SUCCESS) {
            assert(ok && !strcmp(path, argv[1]) && snapshots == 2 && flushes == 3);
            assert(moves == (scenario == SUCCESS ? 2 : 0));
            assert(views[0].window_gap == 17 && views[1].window_gap == 17);
            for (int i = 0; i < 2; ++i) {
                assert(views[i].root->window_list[0] == 2-i);
                assert(window_manager_find_managed_window(wm, &windows[1-i]) == &views[i]);
            }
        } else {
            assert(!ok && error[0] && !path[0]);
            assert(!flushes && !updates && !layers);
            assert(moves == (scenario < PARTIAL ? 0 : scenario == PARTIAL ? 1 : 2));
            assert(probes == (scenario == PARTIAL || scenario == PENDING));
            for (int i = 0; i < 3; ++i) {
                assert(views[i].root == roots[i] && views[i].window_gap == 8);
                if (i < 2 || scenario == STALE_TREE) {
                    assert(views[i].insertion_point == i+1 && roots[i]->window_list[0] == i+1);
                    assert(window_manager_find_managed_window(wm, &windows[i]) == &views[i]);
                }
            }
        }
        for (int i = 0; i < 3; ++i) window_node_destroy(views[i].root);
        assert(wm->managed_window.count == 0);
    }
    return 0;
}
