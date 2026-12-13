#include <stdint.h>
#include <assert.h>
#include <string.h>
static uint64_t active, locations[2];
static int disposition, moves, orders, focuses, last_order, ordered_in, read_error;
static int server_owner, order_ok, user_space, memberships, bad_inventory;
static int settle, change_token, change_active, change_owner, change_generation, withdraw;
static int drift_after_order, drift_after_focus;
static int fake_ordered_in(int cid, uint32_t wid, uint8_t *out)
{
    assert(wid == 9);
    *out = ordered_in;
    return read_error;
}
#define fake_front(...) (++focuses)
unsigned char __src_osax_payload[1], __src_osax_loader[1];
unsigned int __src_osax_payload_len, __src_osax_loader_len;
#include "manifest.m"

static struct application app = {.pid = 11};
static struct window target = {.application = &app, .id = 9};

static void command(char *tokens, const char *expected)
{
    char *response = NULL;
    size_t length = 0;
    FILE *stream = open_memstream(&response, &length);
    assert(stream);
    handle_domain_window(stream, (struct token){.text = "window", .length = 6}, tokens);
    assert(!fclose(stream));
    if (expected) assert(length && strstr(response, expected));
    else assert(length == 0);
    free(response);
}

static void setup(void)
{
    disposition = SPACE_TRANSFER_ACCEPTED;
    active = UINT64_C(0x200000003);
    locations[0] = UINT64_C(0x100000003);
    locations[1] = active;
    moves = orders = focuses = ordered_in = read_error = bad_inventory = 0;
    server_owner = order_ok = user_space = memberships = 1;
    change_token = change_active = change_owner = change_generation = withdraw = 0;
    settle = drift_after_order = drift_after_focus = 0;
    target.event_token = UINT64_C(0x100000009);
    target.id_ptr = &target.id;
    app.reconcile_generation = 7;
    if (target.scratchpad) window_manager_remove_scratchpad_for_window(&g_window_manager, &target, false);
    assert(window_manager_set_scratchpad_for_window(&g_window_manager, &target, strdup("work")));
    assert(target.float_origin == FLOAT_SCRATCHPAD);
}

static void retained(uint64_t revision)
{
    assert(buf_len(g_window_manager.scratchpad_window) == 1);
    assert(target.scratchpad && strcmp(target.scratchpad, "work") == 0);
    assert(target.float_origin == FLOAT_SCRATCHPAD && target.float_revision == revision);
    assert(window_check_flag(&target, WINDOW_FLOAT));
}

int main(void)
{
    assert(ts_init(1024 * 1024));
    struct window_manager *wm = &g_window_manager;
    table_init(&wm->window, 8, hash_wm, compare_wm);
    table_init(&wm->managed_window, 8, hash_wm, compare_wm);
    table_init(&wm->application, 8, hash_wm, compare_wm);
    table_add(&wm->window, &target.id, &target);
    table_add(&wm->application, &app.pid, &app);
    @autoreleasepool {
        setup();
        uint64_t revision = target.float_revision;
        command("--toggle\0missing\0", "unknown value");
        command("--toggle\0work\0--toggle\0work\0", "toggle was not confirmed");
        assert(moves == 1 && !orders && !focuses);
        retained(revision);
        locations[0] = active; // late completion, no second move for an explicit retry
        command("--scratchpad\0", NULL);
        assert(moves == 1 && orders == 1 && focuses == 1 && !target.scratchpad);
        assert(target.float_origin == FLOAT_NONE && !buf_len(wm->scratchpad_window));
        command("--scratchpad\0", "not assigned");

        for (int i = 0; i < 13; ++i) {
            setup();
            revision = target.float_revision;
            settle = 1;
            switch (i) {
            case 0: settle = 0; break;
            case 1: change_token = 1; break;
            case 2: change_active = 1; break;
            case 3: change_owner = 1; break;
            case 4: change_generation = 1; break;
            case 5: withdraw = 1; break;
            case 6: bad_inventory = 1; break;
            case 7: memberships = 0; break;
            case 8: memberships = 2; break;
            case 9: target.id_ptr = NULL; break;
            case 10: server_owner = 0; break;
            case 11: active = 0; break;
            case 12: ++target.event_token; break;
            }
            command("--scratchpad\0", "label was retained");
            assert(moves == (i < 6) && !orders && !focuses);
            retained(revision);
        }
        for (int i = 0; i < 3; ++i) {
            setup();
            revision = target.float_revision;
            disposition = i == 0 ? SPACE_TRANSFER_REFUSED : i == 1 ? SPACE_TRANSFER_PARTIAL : SPACE_TRANSFER_UNCONFIRMED;
            settle = i != 2;
            command("--scratchpad\0", "label was retained");
            assert(moves == 1 && !orders && !focuses);
            retained(revision);
        }
        setup();
        revision = target.float_revision;
        settle = 1;
        order_ok = 0;
        command("--scratchpad\0", "label was retained");
        assert(moves == 1 && orders == 1 && !focuses);
        retained(revision);
        setup();
        settle = drift_after_order = 1;
        command("--scratchpad\0", "label was retained");
        assert(moves == 1 && orders == 1 && !focuses);
        retained(revision);
        setup();
        settle = drift_after_focus = 1;
        command("--scratchpad\0", "label was retained");
        assert(moves == 1 && orders == 1 && focuses == 1);
        retained(revision);
        setup();
        memberships = 2;
        ordered_in = 1;
        command("--toggle\0work\0", NULL);
        assert(!moves && orders == 1 && last_order == 0 && focuses == 1);
        locations[1]++;
        command("--toggle\0work\0", "toggle was not confirmed");
        assert(!moves && orders == 1 && focuses == 1);
        retained(revision);
        setup();
        locations[0] = active;
        read_error = 1;
        command("--toggle\0work\0", "toggle was not confirmed");
        assert(!moves && !orders && !focuses);
        setup();
        settle = 1;
        disposition = SPACE_TRANSFER_UNCONFIRMED;
        command("--toggle\0work\0", NULL);
        assert(moves == 1 && orders == 1 && last_order == 1 && focuses == 1);
        retained(revision);
        ordered_in = 1;
        command("--scratchpad\0", NULL);
        assert(moves == 1 && orders == 1 && focuses == 2 && !target.scratchpad);
        setup();
        settle = 1;
        command("--scratchpad\0", NULL);
        assert(moves == 1 && orders == 1 && focuses == 1 && !target.scratchpad);
        assert(!window_check_flag(&target, WINDOW_FLOAT));
    }
    return 0;
}
