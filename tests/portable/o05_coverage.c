// CPU-only adapters. Neither link to nor call WindowServer.
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#define HASHTABLE_IMPLEMENTATION
#include "misc/hashtable.h"

struct window { uint32_t id; };
struct window_node { uint32_t window_order[1]; };
static struct { struct table window, insert_feedback; } g_window_manager;
static int g_connection = 7;
static int version, expected, calls, recorded, failure, allocations, live, result;
static bool workspace_is_macos_sequoia(void) { return version == 15; }
static bool workspace_is_macos_tahoe(void) { return version == 26; }
static bool workspace_is_macos_goldengate(void) { return version == 27; }
#define workspace_is_macos_monterey() false
#define workspace_is_macos_ventura() false
#define workspace_is_macos_sonoma() false
#define array_count(a) (sizeof(a) / sizeof(*(a)))
typedef int CGError;
enum { kCGErrorSuccess = 0, DIAG_SUBSCRIPTION = 42 };
struct diag_span { int value; };
static struct diag_span diag_span_begin(void) { return (struct diag_span){99}; }
static void diag_span_end(struct diag_span span, int code, int error)
{
    assert(span.value == 99 && code == DIAG_SUBSCRIPTION && error == result);
    ++recorded;
}

enum { MAXIMUM = 2049, OFFSET = 10000 };
static int SLSRequestNotificationsForWindows(int cid, uint32_t *ids, int count)
{
    assert(cid == g_connection && count == expected);
    bool seen[MAXIMUM] = {0};
    for (int i = 0; i < count; ++i) {
        uint32_t index = ids[i] - (version < 15 ? OFFSET : 0) - 1;
        assert(index < (uint32_t)count && !seen[index]);
        seen[index] = true;
    }
    ++calls;
    return result;
}

static void *grow(void *old, size_t size)
{
    if (++allocations == failure) return NULL;
    if (!old) ++live;
    void *p = realloc(old, size);
    assert(p);
    return p;
}
static void release(void *p) { assert(p); --live; free(p); }

#define malloc(size) grow(NULL, size)
#define realloc(p,size) grow(p, size)
#define free(p) release(p)
#include "subscription.inc"
#include "builder.inc"
#undef malloc
#undef realloc
#undef free

static unsigned long hash(void *key) { return *(uint32_t *)key; }
static int equal(void *a, void *b) { return *(uint32_t *)a == *(uint32_t *)b; }

static void run(int count, int fail, int error)
{
    struct window windows[MAXIMUM];
    struct window_node feedback[MAXIMUM];
    expected = count;
    result = error;
    failure = fail;
    allocations = calls = recorded = 0;
    table_init(&g_window_manager.window, 16, hash, equal);
    table_init(&g_window_manager.insert_feedback, 16, hash, equal);
    for (int i = count - 1; i >= 0; --i) {
        windows[i].id = i + 1;
        feedback[i].window_order[0] = i + 1 + OFFSET;
        table_add(&g_window_manager.window, &windows[i].id, &windows[i]);
        table_add(&g_window_manager.insert_feedback, &windows[i].id, &feedback[i]);
    }
    struct diag_subscription prior = diag_subscription;
    update_window_notifications();
    assert(diag_subscription.updates == prior.updates+1);
    assert(diag_subscription.all_windows == (version >= 15));
    assert(diag_subscription.submitted == !fail);
    assert(diag_subscription.collected == (fail ? fail*1024 : count));
    assert(diag_subscription.incomplete == prior.incomplete+!!fail);
    assert(diag_subscription.rejected == prior.rejected+!!error);
    if (!fail) assert(diag_subscription.request_error == error);
    assert(calls == !fail && recorded == calls && live == 0);
    assert(allocations == (count > 2048 ? 2 : count > 1024 ? 1 : 0));
    table_free(&g_window_manager.window);
    table_free(&g_window_manager.insert_feedback);
}

#define debug(...) ((void)0)
#define read_os_timer() 1
static volatile uint64_t __last_cmd_tab_time;
static int g_event_loop, posted, last_type;
enum { MISSION_CONTROL_ENTER, SLS_SPACE_CREATED, SLS_SPACE_DESTROYED,
       SLS_WINDOW_ORDERED, SLS_WINDOW_DESTROYED };
static void event_loop_post(int *loop, int type, void *context, int param)
{
    assert(loop == &g_event_loop && (uintptr_t)context == 987 && param == 0);
    ++posted;
    last_type = type;
}
#include "callback.inc"

int main(void)
{
    int versions[] = {14, 15, 26, 27};
    for (size_t i = 0; i < array_count(versions); ++i) {
        version = versions[i];
        run(0, 0, 0);
        run(1, 0, 0);
        run(1023, 0, 0);
        run(1024, 0, 1001);
        run(1025, 0, 0);
        run(2049, 0, 0);
        run(1025, 1, 0);
        run(2049, 2, 0);
    }
    uint32_t *empty = NULL;
    int count = 0x40000000, capacity = count;
    bool heap = false;
    assert(!window_notification_append(&empty, &count, &capacity, &heap, 1));
    assert(empty == NULL && !heap && count == capacity);

    uint32_t wid = 987, zero = 0;
    int events[] = {808, 804};
    for (size_t i = 0; i < array_count(events); ++i) {
        posted = 0;
        connection_handler(events[i], NULL, sizeof(wid), NULL, 7);
        connection_handler(events[i], &zero, sizeof(zero), NULL, 7);
        connection_handler(events[i], &wid, sizeof(wid)-1, NULL, 7);
        assert(!posted);
        connection_handler(events[i], &wid, sizeof(wid), NULL, 7);
        assert(posted == 1 && last_type == (i ? SLS_WINDOW_DESTROYED : SLS_WINDOW_ORDERED));
    }
}
