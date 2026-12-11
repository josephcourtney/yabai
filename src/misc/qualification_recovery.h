#ifndef QUALIFICATION_RECOVERY_H
#define QUALIFICATION_RECOVERY_H
#include <stdint.h>
#include <stdbool.h>
#define QUALIFICATION_RECOVERY_LEASE_NS UINT64_C(20000000000)
struct qualification_recovery_state {
    int32_t pid;
    uint64_t generation,sid,armed_ns,suppressed_ns,recovered_ns,retired_ns;
    uint32_t suppressed_id,recovered_id;
    unsigned suppressed_count;
};
static inline bool qualification_recovery_candidate(const struct qualification_recovery_state *q,
    bool enabled,int32_t pid,uint64_t generation,uint64_t sid,uint32_t id,uint64_t now)
{
    return enabled && q->pid>0 && q->pid==pid && q->generation && q->generation==generation &&
        q->sid && q->sid==sid && id && q->armed_ns && now>=q->armed_ns &&
        now-q->armed_ns<QUALIFICATION_RECOVERY_LEASE_NS && !q->recovered_id &&
        (!q->suppressed_id || q->suppressed_id==id);
}
// Pending membership is not an admission witness. Only the explicitly
// authorized native fixture may drop its early creation notification while
// WindowServer reports no Space IDs, with a positive contained-frame witness.
// Conflicting or malformed nonempty membership is never accepted.
static inline bool qualification_recovery_membership(bool exact,bool native,
    bool suppressing,int count,bool contained)
{
    return exact || (native && suppressing && count==0 && contained);
}
static inline bool qualification_recovery_record_suppressed(struct qualification_recovery_state *q,
    bool enabled,int32_t pid,uint64_t generation,uint64_t sid,uint32_t id,uint64_t now)
{
    if(!qualification_recovery_candidate(q,enabled,pid,generation,sid,id,now)) return false;
    if(!q->suppressed_id) { q->suppressed_id=id; q->suppressed_ns=now; }
    if(q->suppressed_count<UINT32_MAX) ++q->suppressed_count;
    return true;
}
static inline bool qualification_recovery_record_registered(struct qualification_recovery_state *q,
    bool enabled,int32_t pid,uint64_t generation,uint64_t sid,uint32_t id,uint64_t now)
{
    if(!qualification_recovery_candidate(q,enabled,pid,generation,sid,id,now) ||
       q->suppressed_id!=id || !q->suppressed_count || now<q->suppressed_ns) return false;
    q->recovered_id=id; q->recovered_ns=now;
    return true;
}
static inline bool qualification_recovery_record_retired(struct qualification_recovery_state *q,
    int32_t pid,uint64_t generation,uint64_t now)
{
    if(!q->armed_ns || q->pid!=pid || q->generation!=generation ||
       q->retired_ns || now<q->armed_ns) return false;
    q->retired_ns=now; return true;
}
#endif
