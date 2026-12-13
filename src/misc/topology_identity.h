#ifndef YABAI_TOPOLOGY_IDENTITY_H
#define YABAI_TOPOLOGY_IDENTITY_H

#include <stdbool.h>
#include <stdint.h>

#define TOPOLOGY_LIMIT 256u
#define TOPOLOGY_NONE UINT32_MAX

// Borrowed immutable snapshots. UUID equality is supplied by the owner (CFEqual).
// Only the owner can prove that a destination view is safe to retire.
struct topology_identity {
    uint64_t sid;
    const void *uuid;
    bool discardable;
};

struct topology_move {
    unsigned source;      // old index
    unsigned destination; // incoming index
    unsigned placeholder; // old index or TOPOLOGY_NONE
};

struct topology_plan {
    unsigned count;
    struct topology_move moves[TOPOLOGY_LIMIT];
};

enum topology_result {
    TOPOLOGY_OK,
    TOPOLOGY_UNKNOWN,
    TOPOLOGY_CONFLICT,
    TOPOLOGY_CAPACITY
};

// Only return a complete one-to-one plan. Remove all moving keys and explicitly
// approved placeholders before publishing any destination, even for a swap.
static inline enum topology_result topology_plan_reconnect(
    const struct topology_identity *old, unsigned old_count,
    const struct topology_identity *incoming, unsigned incoming_count,
    bool (*equal)(const void *, const void *), struct topology_plan *out)
{
    if (!out) return TOPOLOGY_UNKNOWN;
    out->count = 0;
    if (old_count > TOPOLOGY_LIMIT || incoming_count > TOPOLOGY_LIMIT) return TOPOLOGY_CAPACITY;
    if (!equal || (old_count && !old) || !incoming || !incoming_count) return TOPOLOGY_UNKNOWN;

    for (unsigned i = 0; i < old_count; ++i) {
        if (!old[i].sid || !old[i].uuid) return TOPOLOGY_UNKNOWN;
        for (unsigned j = 0; j < i; ++j)
            if (old[i].sid == old[j].sid) return TOPOLOGY_CONFLICT;
    }

    bool leaving[TOPOLOGY_LIMIT] = { false };
    unsigned count = 0;
    for (unsigned i = 0; i < incoming_count; ++i) {
        if (!incoming[i].sid || !incoming[i].uuid) return TOPOLOGY_UNKNOWN;
        for (unsigned j = 0; j < i; ++j)
            if (incoming[i].sid == incoming[j].sid || equal(incoming[i].uuid, incoming[j].uuid))
                return TOPOLOGY_CONFLICT;

        unsigned source = TOPOLOGY_NONE, placeholder = TOPOLOGY_NONE;
        for (unsigned j = 0; j < old_count; ++j) {
            if (!equal(old[j].uuid, incoming[i].uuid)) continue;
            if (old[j].sid == incoming[i].sid) {
                placeholder = j;
            } else {
                if (source != TOPOLOGY_NONE) return TOPOLOGY_CONFLICT;
                source = j;
            }
        }
        if (source == TOPOLOGY_NONE) continue; // Unchanged or genuinely new.
        if (placeholder != TOPOLOGY_NONE && !old[placeholder].discardable) return TOPOLOGY_CONFLICT;
        leaving[source] = true;
        out->moves[count++] = (struct topology_move){ source, i, placeholder };
    }

    // Include new Spaces in this pass. A recycled numeric ID alone cannot
    // authorize the use or destruction of a different Space's layout.
    for (unsigned i = 0; i < incoming_count; ++i) {
        for (unsigned j = 0; j < old_count; ++j) {
            if (incoming[i].sid == old[j].sid && !leaving[j] &&
                !equal(incoming[i].uuid, old[j].uuid)) return TOPOLOGY_CONFLICT;
        }
    }
    out->count = count;
    return TOPOLOGY_OK;
}

#endif
