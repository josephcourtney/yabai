#ifndef LAYOUT_EFFECT_H
#define LAYOUT_EFFECT_H
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#define LAYOUT_EFFECT_SETTLE_NS UINT64_C(100000000)
#define LAYOUT_EFFECT_DEADLINE_NS UINT64_C(2000000000)
#define LAYOUT_EFFECT_TOLERANCE 1.5
enum layout_effect_state {
    LAYOUT_EFFECT_NONE, LAYOUT_EFFECT_PENDING, LAYOUT_EFFECT_MATCH,
    LAYOUT_EFFECT_DIVERGED, LAYOUT_EFFECT_UNOBSERVABLE, LAYOUT_EFFECT_SUPERSEDED
};
struct layout_effect_frame { double x,y,w,h; };
static inline bool layout_effect_valid(struct layout_effect_frame r)
{
    return isfinite(r.x)&&isfinite(r.y)&&isfinite(r.w)&&isfinite(r.h)&&r.w>0&&r.h>0;
}
static inline bool layout_effect_equal(struct layout_effect_frame a,struct layout_effect_frame b)
{
    return layout_effect_valid(a)&&layout_effect_valid(b)&&
        fabs(a.x-b.x)<=LAYOUT_EFFECT_TOLERANCE&&fabs(a.y-b.y)<=LAYOUT_EFFECT_TOLERANCE&&
        fabs(a.w-b.w)<=LAYOUT_EFFECT_TOLERANCE&&fabs(a.h-b.h)<=LAYOUT_EFFECT_TOLERANCE;
}
static inline bool layout_effect_current(uint64_t token,uint64_t live_token,uint64_t serial,uint64_t live_serial,
    uint64_t epoch,uint64_t live_epoch,uint64_t sid,uint64_t live_sid)
{
    return token&&token==live_token&&serial&&serial==live_serial&&epoch==live_epoch&&sid&&sid==live_sid;
}
static inline enum layout_effect_state layout_effect_classify(struct layout_effect_frame target,
    struct layout_effect_frame ax,struct layout_effect_frame cg,struct layout_effect_frame previous,
    bool observed,bool previous_valid,uint64_t now,uint64_t started,uint64_t previous_ns)
{
    if(!started||now<started||now-started>=LAYOUT_EFFECT_DEADLINE_NS) return LAYOUT_EFFECT_UNOBSERVABLE;
    if(!observed||!layout_effect_equal(ax,cg)) return LAYOUT_EFFECT_PENDING;
    if(!previous_valid||now<previous_ns||now-previous_ns<LAYOUT_EFFECT_SETTLE_NS||
       !layout_effect_equal(ax,previous)) return LAYOUT_EFFECT_PENDING;
    return layout_effect_equal(target,ax)?LAYOUT_EFFECT_MATCH:LAYOUT_EFFECT_DIVERGED;
}
#endif
