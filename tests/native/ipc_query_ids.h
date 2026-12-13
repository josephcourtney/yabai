// Replace just the OS inventory boundary. The production worker still owns
// parsing, scheduling, timeouts, framing, JSON serialization and release.
#include "misc/query_ids.h"
static unsigned fixture_id_reads;
static uint64_t fixture_id;
static struct query_ids *fixture_capture(enum query_id_kind kind, uint64_t deadline)
{
    assert(pthread_main_np() && ipc_now_ms()<deadline);
    ++fixture_id_reads;
    if (!fixture_id) return NULL;
    struct query_ids *result = malloc(sizeof *result + sizeof fixture_id);
    assert(result);
    result->kind = kind;
    result->count = 1;
    result->values[0] = fixture_id;
    return result;
}
#define query_ids_capture fixture_capture
static unsigned fixture_display_calls, fixture_space_calls;
static int fixture_arrangement(uint32_t did)
{
    assert(pthread_main_np() && (did==17 || did==49));
    ++fixture_display_calls;
    return did==17 ? 2 : 3;
}
static int fixture_mission_index(uint64_t sid)
{
    assert(pthread_main_np() && (sid==5 || sid==UINT64_C(4294967301)));
    ++fixture_space_calls;
    return sid==5 ? 4 : 6;
}
#define display_manager_display_id_arrangement fixture_arrangement
#define space_manager_mission_control_index fixture_mission_index
static struct window *fixture_focus;
static uint64_t fixture_spaces[] = {42,43};
static int fixture_count = 1;
static bool fixture_complete = true;
static uint64_t *fixture_display_spaces(uint32_t did,int *count)
{
    assert(pthread_main_np() && did==77);
    *count = 2;
    return fixture_spaces;
}
static uint32_t *fixture_read_windows(uint64_t *spaces,int n,int cid,int *count,bool minimized,bool *complete)
{
    static uint32_t wid = 123;
    assert(pthread_main_np() && !cid && minimized);
    assert(n==(spaces==fixture_spaces ? 2 : 1) && (*spaces==42 || *spaces==43));
    *count = fixture_count;
    *complete = fixture_complete;
    return fixture_count ? &wid : NULL;
}
#define window_manager_focused_window(wm) fixture_focus
#define display_manager_active_display_id() 77
#define space_manager_active_space() 42
#include "message.c"
#undef window_manager_focused_window
#undef display_manager_active_display_id
#undef space_manager_active_space
#undef display_manager_display_id_arrangement
#undef space_manager_mission_control_index
#undef query_ids_capture
