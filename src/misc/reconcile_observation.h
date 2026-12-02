#ifndef RECONCILE_OBSERVATION_H
#define RECONCILE_OBSERVATION_H
#include <stdint.h>
#include <stdbool.h>
#define RECONCILE_BUDGET_NS UINT64_C(500000000)
#define RECONCILE_RESULT_AGE_NS UINT64_C(1000000000)
#define RECONCILE_PAGE_CAP 128
enum reconcile_outcome {
    RECONCILE_OK=0, RECONCILE_AX_ERROR, RECONCILE_DEADLINE,
    RECONCILE_STALE, RECONCILE_PARTIAL, RECONCILE_ALLOC_FAILED
};
static inline bool reconcile_before(uint64_t now, uint64_t start, uint64_t budget)
{
    return start && now >= start && now-start < budget;
}
static inline bool reconcile_accept(uint64_t now, uint64_t start,
    uint64_t config, uint64_t current_config, uint64_t epoch, uint64_t current_epoch,
    bool enabled, bool same_application, bool visible, bool transitioning)
{
    return enabled && same_application && visible && !transitioning &&
        config == current_config && epoch == current_epoch &&
        reconcile_before(now,start,RECONCILE_RESULT_AGE_NS);
}
static inline bool reconcile_prepare_accept(bool valid, bool prepared,
    uint64_t revision, uint64_t current_revision, bool missing, uint64_t now, uint64_t started)
{
    return valid && prepared && revision==current_revision && missing &&
        reconcile_before(now,started,RECONCILE_RESULT_AGE_NS);
}
// Caller supplies validated indices; avoid overflow even for malformed input.
static inline uint64_t reconcile_next_offset(uint64_t offset,uint64_t count,uint64_t total)
{
    if (offset>=total || count>=total-offset) return 0;
    return offset+count;
}
#endif
