#ifndef YABAI_SPACE_TRANSFER_H
#define YABAI_SPACE_TRANSFER_H

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "../osax/common.h"

// Dispatch outcome only. Even an accepted request needs membership readback.
enum space_transfer_result {
    SPACE_TRANSFER_REFUSED,
    SPACE_TRANSFER_ACCEPTED,
    SPACE_TRANSFER_UNCONFIRMED,
    SPACE_TRANSFER_PARTIAL,
};

// Two-byte length, envelope, revision, opcode, destination and count.
enum { SPACE_TRANSFER_MAX_WINDOWS = (SA_SOCKET_BUFF_LEN - 5 - 8 - 4) / 4 };

static int space_transfer_compare_id(const void *a, const void *b)
{
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return (x > y) - (x < y);
}

static inline bool space_transfer_valid(uint64_t sid, const uint32_t *ids, int count)
{
    if (!sid || !ids || count < 1 || count > SPACE_TRANSFER_MAX_WINDOWS) return false;
    if (count == 1) return ids[0] != 0;
    // Preserve the caller's order and reject an ambiguous batch before
    // selecting any backend, including ones without a wire size limit.
    uint32_t sorted[SPACE_TRANSFER_MAX_WINDOWS];
    memcpy(sorted, ids, (size_t)count * sizeof(*ids));
    qsort(sorted, count, sizeof(*ids), space_transfer_compare_id);
    if (!sorted[0]) return false;
    for (int i = 1; i < count; ++i) if (sorted[i-1] == sorted[i]) return false;
    return true;
}

#endif
