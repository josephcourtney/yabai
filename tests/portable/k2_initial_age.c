#include <assert.h>
#include <stdio.h>
#include "misc/reconcile_observation.h"

struct process { bool present_at_startup; };
struct application { int pid; bool is_hidden; };
struct application_observer_job {
    struct application *application;
    struct process *process;
    bool initial_complete;
    uint64_t initial_epoch, initial_started, initial_revision;
    unsigned initial_count;
    struct { uint32_t id; } initial[2];
};
enum { WINDOW_ORIGIN_DEFAULT };
static struct { int window_origin_mode, rules; } g_window_manager;
#define buf_len(x) (x)
#define window_manager_find_window(wm,id) false
static bool g_mission_control_mode;
static unsigned application_initial_stale, application_initial_inventory_mismatch, application_initial_collection_failed;
static uint64_t g_reconcile_metadata_revision=11, diag_epoch=1, now;
static unsigned slow, calls;
static uint64_t diag_now(void) { return now; }
static uint32_t *window_manager_existing_application_window_list(struct application *app, int *count)
{
    static uint32_t ids[] = {7,9};
    assert(app->pid==34);
    if (++calls==slow) now+=RECONCILE_RESULT_AGE_NS;
    *count=2;
    return ids;
}
static bool creation_server_owner(uint32_t id, int pid)
{
    assert(pid==34 && (id==7 || id==9));
    if (++calls==slow) now+=RECONCILE_RESULT_AGE_NS;
    return true;
}
#include "initial.inc"
int main(void)
{
    struct application app={.pid=34};
    struct process process={0};
    struct application_observer_job job={.application=&app,.process=&process,.initial_complete=true,
        .initial_started=15,.initial_epoch=1,.initial_revision=10,.initial_count=2,.initial={{7},{9}}};
    unsigned missed=0;
    for (slow=0;slow<=3;++slow) {
        calls=0;
        now=15;
        bool accepted=application_initial_accept(&job);
        if (accepted!=(slow==0) || calls!=(slow ? slow : 3)) ++missed;
    }
    if (missed) fprintf(stderr,"missed %u age checks\n",missed);
    assert(!missed && application_initial_stale==3 && !application_initial_inventory_mismatch);
    now=15+RECONCILE_RESULT_AGE_NS;
    calls=0;
    assert(!application_initial_accept(&job) && !calls && application_initial_stale==4);
    now=15;
    job.initial[1].id=8;
    assert(!application_initial_accept(&job) && application_initial_inventory_mismatch==1);
    job.initial_complete=false;
    assert(!application_initial_accept(&job) && application_initial_collection_failed==1);
}
