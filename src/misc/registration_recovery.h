#ifndef REGISTRATION_RECOVERY_H
#define REGISTRATION_RECOVERY_H
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <limits.h>
#define R1_CAP 256u
#define R1_HISTORY 4096u
#define R1_SECOND UINT64_C(1000000000)
#define R1_SETTLE UINT64_C(250000000)
#define R1_MAX_DELAY (60*R1_SECOND)
enum r1_reason { R1_MISSING=1,R1_AX_FOUND,R1_AX_ABSENT,R1_AX_ERROR,R1_DEADLINE,
    R1_PAGE,R1_STALE,R1_CLAIMED,R1_REGISTERED,R1_UNKNOWN,R1_NOTIFY_ERROR,
    R1_OBSERVER_REJECTED,R1_PREPARE_FAILED,R1_ALLOC_FAILED,R1_APP_NOTIFY_ERROR,R1_APP_REJECTED,
    R1_QUAL_SCOPE_REJECTED,R1_QUAL_SUPPRESSED,R1_QUAL_MEMBERSHIP,R1_QUAL_PENDING_MEMBERSHIP,R1_QUAL_SCAN_REJECTED,R1_QUAL_SCAN_ABSENT,
    R1_QUAL_SCAN_INCOMPLETE };
struct r1_key { int32_t pid; uint32_t wid; uint64_t generation; };
struct r1_candidate {
    struct r1_key key;
    uint64_t sid,seen,first,due,offset;
    unsigned failures,reason;
    bool ax_found;
    uint64_t page_total;
    int page_error;
};
struct r1_event { uint64_t seq,ns,sid; struct r1_key key; unsigned reason,detail; int status; };
struct r1_state {
    struct r1_candidate candidates[R1_CAP];
    struct r1_event events[R1_HISTORY];
    uint64_t scan,scan_ns,scan_epoch,seq,overwritten,dropped;
    // Owner-only hint. No AX refs or window pointers survive activation.
    int32_t front_pid;
    uint64_t front_generation,front_until,next_priority;
    bool ordinary_turn;
    unsigned unadmitted;
    bool complete;
};
static inline bool r1_equal(struct r1_key a,struct r1_key b)
{ return a.pid==b.pid && a.wid==b.wid && a.generation==b.generation; }
static inline void r1_note(struct r1_state *s,struct r1_key k,uint64_t sid,uint64_t now,
    unsigned reason,int status,unsigned detail)
{
    uint64_t n=++s->seq;
    if(n>R1_HISTORY) ++s->overwritten;
    s->events[(n-1)%R1_HISTORY]=(struct r1_event){n,now,sid,k,reason,detail,status};
}
static inline uint64_t r1_delay(unsigned n)
{
    if(!n) return R1_SETTLE;
    if(n>=7) return R1_MAX_DELAY;
    return R1_SECOND<<(n-1);
}
static inline uint64_t r1_due(uint64_t now,uint64_t delay)
{ return now>UINT64_MAX-delay?UINT64_MAX:now+delay; }
static inline struct r1_candidate *r1_find(struct r1_state *s,struct r1_key key)
{
    for(unsigned i=0;i<R1_CAP;++i)
        if(s->candidates[i].seen && r1_equal(s->candidates[i].key,key)) return &s->candidates[i];
    return NULL;
}
static inline void r1_begin(struct r1_state *s,uint64_t now)
{ ++s->scan; s->scan_ns=now; s->complete=true; s->unadmitted=0; }
static inline struct r1_candidate *r1_touch(struct r1_state *s,struct r1_key key,uint64_t sid,uint64_t now)
{
    if(!s->scan || key.pid<=0 || !key.wid || !key.generation || !sid) return NULL;
    struct r1_candidate *c=r1_find(s,key);
    if(c && (c->sid!=sid || s->scan-c->seen>1)) memset(c,0,sizeof *c);
    if(!c) for(unsigned i=0;i<R1_CAP;++i) {
        struct r1_candidate *p=&s->candidates[i];
        if(!p->seen || s->scan-p->seen>1) { c=p; break; }
    }
    if(!c) { ++s->dropped; s->complete=false; return NULL; }
    if(!c->seen || !r1_equal(c->key,key)) {
        *c=(struct r1_candidate){.key=key,.sid=sid,.first=now,
            .due=r1_due(now,R1_SETTLE),.reason=R1_MISSING};
        r1_note(s,key,sid,now,R1_MISSING,0,0);
    }
    c->seen=s->scan;
    return c;
}
static inline void r1_activate(struct r1_state *s,int32_t pid,uint64_t generation,uint64_t now,uint64_t interval)
{
    s->front_pid=pid;
    s->front_generation=generation;
    s->front_until=r1_due(now,2*interval+R1_SECOND);
}
static inline bool r1_earlier(struct r1_candidate *c,struct r1_candidate *best)
{
    return !best || c->due<best->due || (c->due==best->due && c->key.wid<best->key.wid);
}
static inline struct r1_candidate *r1_pick(struct r1_state *s,uint64_t now)
{
    struct r1_candidate *best=NULL,*front=NULL;
    bool prioritize=!s->ordinary_turn && now>=s->next_priority && now<s->front_until;
    for(unsigned i=0;i<R1_CAP;++i) {
        struct r1_candidate *c=&s->candidates[i];
        if(!c->seen || c->seen!=s->scan || now<c->due) continue;
        if(r1_earlier(c,best)) best=c;
        if(prioritize && c->key.pid==s->front_pid && c->key.generation==s->front_generation &&
           r1_earlier(c,front)) front=c;
    }
    if(front) {
        s->front_until=0;
        s->next_priority=r1_due(now,R1_SECOND);
        s->ordinary_turn=front!=best;
        return front;
    }
    if(best) s->ordinary_turn=false;
    return best;
}
// A missing element, failed lookup or zero ID cannot prove a negative.
static inline bool r1_identified(uint32_t id,int status,int missing,int *first_error)
{
    if(!status && id) return true;
    if(!*first_error) *first_error=status?status:missing;
    return false;
}
// Only the owner folds accepted pages. An unresolved ID can hide a miss,
// but does not erase a later positive observation of the requested ID.
static inline unsigned r1_page_result(struct r1_candidate *c,uint64_t sid,uint64_t offset,
    uint64_t total,uint64_t next,unsigned matches,int *status)
{
    if(!c || c->sid!=sid || c->offset!=offset) return R1_STALE;
    if(matches) return matches==1?R1_AX_FOUND:R1_AX_ERROR;
    if(offset && c->page_total!=total) return R1_STALE;
    if(offset && c->page_error) *status=c->page_error;
    if(next) {
        c->page_total=total;
        c->page_error=*status;
        return R1_PAGE;
    }
    return *status?R1_AX_ERROR:R1_AX_ABSENT;
}
static inline void r1_finish(struct r1_state *s,struct r1_key key,uint64_t sid,uint64_t now,
    unsigned reason,int status,uint64_t offset)
{
    struct r1_candidate *c=r1_find(s,key);
    r1_note(s,key,sid,now,reason,status,0);
    if(!c || (sid && c->sid!=sid)) return;
    c->reason=reason;
    if(reason==R1_REGISTERED) { memset(c,0,sizeof *c); return; }
    if(reason!=R1_PAGE) { c->page_total=0; c->page_error=0; }
    if(reason==R1_AX_ABSENT) c->ax_found=false;
    if(reason==R1_PAGE || reason==R1_STALE || reason==R1_CLAIMED) {
        c->offset=offset; c->due=r1_due(now,R1_SETTLE); return;
    }
    c->offset=0;
    if(c->failures<UINT_MAX) ++c->failures;
    c->due=r1_due(now,r1_delay(c->failures));
}
static inline const char *r1_name(unsigned r)
{
    switch(r) {
    case R1_MISSING:return "missing";
    case R1_AX_FOUND:return "ax_found";
    case R1_AX_ABSENT:return "ax_absent";
    case R1_AX_ERROR:return "ax_error";
    case R1_DEADLINE:return "deadline";
    case R1_PAGE:return "page_continue";
    case R1_STALE:return "stale";
    case R1_CLAIMED:return "ordinary_creation_claimed";
    case R1_REGISTERED:return "registered";
    case R1_UNKNOWN:return "ax_unknown";
    case R1_NOTIFY_ERROR:return "window_notification_error";
    case R1_OBSERVER_REJECTED:return "window_observer_rejected";
    case R1_PREPARE_FAILED:return "prepare_failed";
    case R1_ALLOC_FAILED:return "allocation_failed";
    case R1_APP_NOTIFY_ERROR:return "application_notification_error";
    case R1_APP_REJECTED:return "application_observer_rejected";
    case R1_QUAL_SCOPE_REJECTED:return "qualification_scope_rejected";
    case R1_QUAL_SUPPRESSED:return "qualification_suppressed";
    case R1_QUAL_MEMBERSHIP:return "qualification_membership_observed";
    case R1_QUAL_PENDING_MEMBERSHIP:return "qualification_pending_membership";
    case R1_QUAL_SCAN_REJECTED:return "qualification_scan_rejected";
    case R1_QUAL_SCAN_ABSENT:return "qualification_scan_absent";
    case R1_QUAL_SCAN_INCOMPLETE:return "qualification_scan_incomplete";
    default:return "unknown";
    }
}
#endif
