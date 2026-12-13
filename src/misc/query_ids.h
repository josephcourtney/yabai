#ifndef YABAI_QUERY_IDS_H
#define YABAI_QUERY_IDS_H

#include <stdio.h>
#include "socket_io.h"

enum query_id_kind { QUERY_IDS_WINDOWS, QUERY_IDS_SPACES, QUERY_IDS_DISPLAYS };
enum { QUERY_IDS_MAX_DISPLAYS = 32, QUERY_IDS_MAX_SPACES = 4096, QUERY_IDS_MAX_WINDOWS = 65536 };

// The owner publishes a single allocation. No scratch storage or CF objects
// cross the handoff. The last request reference frees the snapshot.
struct query_ids {
    enum query_id_kind kind;
    unsigned count;
    uint64_t values[];
};

static struct query_ids *query_ids_capture(enum query_id_kind kind, uint64_t deadline);

// The legacy serializers use signed decimal, including for high-bit CG IDs.
// The caller discards the entire response stream on failure.
static bool query_ids_serialize(FILE *rsp, const struct query_ids *snapshot, uint64_t deadline)
{
    _Static_assert(40u * QUERY_IDS_MAX_WINDOWS + 3 <= IPC_REPLY_LIMIT, "bound ID reply bytes");
    if (!rsp || !snapshot || ipc_now_ms() >= deadline) return false;
    switch (snapshot->kind) {
    case QUERY_IDS_WINDOWS:
        if (snapshot->count > QUERY_IDS_MAX_WINDOWS) return false;
        break;
    case QUERY_IDS_SPACES:
        if (!snapshot->count || snapshot->count > QUERY_IDS_MAX_SPACES) return false;
        break;
    case QUERY_IDS_DISPLAYS:
        if (!snapshot->count || snapshot->count > QUERY_IDS_MAX_DISPLAYS) return false;
        break;
    default:
        return false;
    }
    if (fputc('[', rsp) == EOF) return false;
    for (unsigned i = 0; i < snapshot->count; ++i) {
        if (!(i % 128) && ipc_now_ms() >= deadline) return false;
        long long value = snapshot->kind == QUERY_IDS_SPACES
                        ? (long long)snapshot->values[i] : (int32_t)snapshot->values[i];
        if (fprintf(rsp, "%s{\n\t\"id\":%lld\n}", i ? "," : "", value) < 0) return false;
    }
    return fputs("]\n", rsp) >= 0 && !ferror(rsp) && ipc_now_ms() < deadline;
}

#endif
