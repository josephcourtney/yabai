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
#include "message.c"
#undef query_ids_capture
