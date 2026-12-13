#ifndef DIAGNOSTIC_RING_H
#define DIAGNOSTIC_RING_H
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#define DIAG_RING_CAP 4096u
#define DIAG_PRE_CAP 512u
#define DIAG_POST_CAP 256u
#define DIAG_POST_NS UINT64_C(10000000000)
enum diag_kind { DIAG_EVENT=1, DIAG_API, DIAG_CHECK, DIAG_MARK, DIAG_MANAGEMENT };
struct diag_record {
    uint64_t seq, ns, revision, wall_ns, cpu_ns, wait_ns;
    uint32_t kind, code, depth;
    int32_t result;
    uint64_t window_token;
    uint32_t window_id, old_origin, new_origin, old_reasons, reasons, source, trigger;
};
struct diag_ring {
    struct diag_record rows[DIAG_RING_CAP];
    uint64_t sequence, overwritten;
};
struct diag_incident {
    uint64_t id, deadline, pre_lost, post_lost;
    unsigned pre_count, post_count;
    bool active, complete;
    bool post_profile_changed, post_recording_interrupted;
    struct diag_record pre[DIAG_PRE_CAP], post[DIAG_POST_CAP];
};
static inline struct diag_record diag_ring_append(struct diag_ring *r, struct diag_record row)
{
    row.seq = ++r->sequence;
    if (row.seq > DIAG_RING_CAP) ++r->overwritten;
    r->rows[(row.seq-1) % DIAG_RING_CAP] = row;
    return row;
}
static inline uint64_t diag_ring_first(const struct diag_ring *r)
{
    return r->sequence > DIAG_RING_CAP ? r->sequence-DIAG_RING_CAP+1 : 1;
}
static inline bool diag_ring_get(const struct diag_ring *r, uint64_t seq, struct diag_record *out)
{
    if (!seq || seq < diag_ring_first(r) || seq > r->sequence) return false;
    *out = r->rows[(seq-1)%DIAG_RING_CAP];
    return out->seq == seq;
}
#define DIAG_PAGE_CAP 256u
struct diag_page {
    uint64_t first, sequence, overwritten;
    unsigned count;
    bool gap;
};

static inline bool diag_parse_cursor(const char *text, size_t length, uint64_t *cursor)
{
    uint64_t value = 0;
    if (!length || length > 20) return false;
    for (size_t i = 0; i < length; ++i) {
        unsigned digit = (unsigned)(text[i] - '0');
        if (digit > 9 || value > (UINT64_MAX-digit)/10) return false;
        value = value * 10 + digit;
    }
    *cursor = value;
    return true;
}

// The caller copies while on the sole owner thread. A stale subscription
// must resnapshot rather than treating lost events as an empty interval.
static inline struct diag_page diag_copy_page(const struct diag_ring *ring,
        bool resume, uint64_t after, struct diag_record *rows)
{
    struct diag_page page = {.first=diag_ring_first(ring), .sequence=ring->sequence,
                             .overwritten=ring->overwritten};
    if (resume && (after < page.first - 1 || after > page.sequence)) {
        page.gap = true;
        return page;
    }
    uint64_t cursor = resume ? after : page.first - 1;
    unsigned limit = resume ? DIAG_PAGE_CAP : DIAG_RING_CAP;
    while (cursor < page.sequence && page.count < limit) {
        if (!diag_ring_get(ring, ++cursor, &rows[page.count])) {
            page.gap = true;
            page.count = 0;
            break;
        }
        ++page.count;
    }
    return page;
}

static inline void diag_incident_tick(struct diag_incident *i, uint64_t now)
{
    if (i->active && now >= i->deadline) { i->active=false; i->complete=true; }
}
// Completion denotes the end of the collection interval only. A profile
// change cannot be inferred from event rows when recording was switched off.
static inline void diag_incident_profile(struct diag_incident *i, uint64_t now,
                                         unsigned previous, unsigned next)
{
    diag_incident_tick(i, now);
    if (!i->active || previous == next) return;
    i->post_profile_changed = true;
    if (!next) i->post_recording_interrupted = true;
}
static inline bool diag_incident_start(struct diag_incident *i, const struct diag_ring *r, uint64_t now)
{
    if (i->id || !r->sequence || now > UINT64_MAX-DIAG_POST_NS) return false;
    i->id=r->sequence; i->deadline=now+DIAG_POST_NS; i->active=true;
    uint64_t first=diag_ring_first(r);
    if (r->sequence-first+1 > DIAG_PRE_CAP) first=r->sequence-DIAG_PRE_CAP+1;
    i->pre_lost=first-1;
    for (unsigned n=0; n<=r->sequence-first; ++n)
        if (diag_ring_get(r,first+n,&i->pre[i->pre_count])) ++i->pre_count;
    return true;
}
static inline void diag_incident_append(struct diag_incident *i, struct diag_record row)
{
    diag_incident_tick(i,row.ns);
    if (!i->active || row.seq <= i->id) return;
    if (i->post_count==DIAG_POST_CAP) { ++i->post_lost; return; }
    i->post[i->post_count++]=row;
}
#endif
