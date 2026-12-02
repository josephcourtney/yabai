#ifndef CREATION_REVISION_H
#define CREATION_REVISION_H
#include <stdbool.h>
#include <stdint.h>
#define CREATION_TITLE_CAP 128
struct creation_title_history {
    uint64_t sequence;
    uint32_t ids[CREATION_TITLE_CAP];
};
static inline void creation_title_record(struct creation_title_history *h,uint32_t id)
{
    h->ids[h->sequence%CREATION_TITLE_CAP]=id;
    ++h->sequence;
}
// The full revision still counts every title event for periodic reconciliation.
// Exclude only witnessed titles for other IDs; unknown IDs or ring loss fail closed.
static inline bool creation_revision_accept(const struct creation_title_history *h,
    uint64_t revision,uint64_t current_revision,uint64_t title_sequence,uint32_t id)
{
    if(!id || current_revision<revision || h->sequence<title_sequence) return false;
    uint64_t titles=h->sequence-title_sequence;
    if(titles>CREATION_TITLE_CAP || current_revision-revision!=titles) return false;
    for(uint64_t n=title_sequence;n<h->sequence;++n) {
        uint32_t changed=h->ids[n%CREATION_TITLE_CAP];
        if(!changed || changed==id) return false;
    }
    return true;
}
#endif
