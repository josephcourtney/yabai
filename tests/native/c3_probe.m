#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <dispatch/dispatch.h>
#include <Block.h>
static uint64_t now=UINT64_C(1000000000);
static unsigned timers, high_water, calls, repairs, geometry;
static bool overlay, mismatch;
static struct { uint64_t at; dispatch_block_t block; } pending[8];
static void arm(uint64_t delay,dispatch_block_t block) {
    assert(timers<5);
    assert(delay && delay<=5*NSEC_PER_SEC);
    pending[timers++]=(typeof(pending[0])){now+delay,Block_copy(block)};
    if (timers>high_water) high_water=timers;
}
#define dispatch_time(base,delay) (delay)
#define dispatch_after(delay,queue,callback) arm(delay,callback)
#define EVENT_HANDLER(type) void on_timer(void *context, int param1)
#define event_loop_post(loop,type,context,param) on_timer(context,param)
#define array_count(a) (sizeof(a)/sizeof(*(a)))
#define diag_now() now
#define debug(...) ((void)0)
#define mission_control_is_active() overlay
#define space_membership_probe_dock_overlay() false
#define space_membership_probe_mismatch() (++calls,mismatch)
#define window_manager_reconcile_stale_bsp_geometry(sm,wm) (++geometry)
#define window_manager_reconcile_visible_spaces_after_mission_control(sm,wm) (++repairs)
static void on_timer(void *context, int param1);
#include "probe.inc"
static void advance(uint64_t ms) {
    uint64_t end=now+ms*NSEC_PER_MSEC;
    while (timers) {
        unsigned i=0;
        for (unsigned j=1;j<timers;++j) if (pending[j].at<pending[i].at) i=j;
        if (pending[i].at>end) break;
        now=pending[i].at;
        dispatch_block_t work=pending[i].block;
        pending[i]=pending[--timers];
        work();
        Block_release(work);
    }
    now=end;
}
int main(void) {
    mismatch=true;
    for(unsigned i=0;i<100000;i++) space_membership_probe_schedule();
    assert(high_water==5);
    advance(299);
    assert(!calls);
    space_membership_probe_schedule();
    advance(299);
    assert(!calls);
    advance(1);
    assert(calls==1 && !repairs && !geometry);
    advance(449);
    assert(calls==1);
    advance(1);
    assert(calls==2 && repairs==1);
    mismatch=false;
    advance(4250);
    assert(calls==5 && repairs==1 && geometry==3 && !timers);
    overlay=true;
    space_membership_probe_schedule();
    advance(34999);
    assert(timers==1 && calls==5);
    advance(1);
    assert(!timers && calls==5);
    space_membership_probe_schedule();
    advance(5250);
    assert(timers==1);
    overlay=false;
    space_membership_probe_schedule();
    advance(299);
    assert(calls==5);
    advance(1);
    assert(calls==6 && geometry==3);
    advance(4700);
    assert(calls==10 && geometry==7 && !timers);
}
