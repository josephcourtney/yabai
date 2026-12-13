#include <assert.h>
#include <stdlib.h>
#include <sys/types.h>
#include "misc/creation_revision.h"
#include "misc/reconcile_observation.h"

typedef struct element { unsigned refs; int error, pid_error; pid_t pid; uint32_t id; } *AXUIElementRef, *AXObserverRef;
typedef int AXError;
enum { kAXErrorSuccess=0,kAXErrorNoValue=1, WINDOW_ORIGIN_DEFAULT=0, ADMISSION_AX_CREATED=1,
       WINDOW_CREATION_PREPARED,WINDOW_CREATION_INLINE,WINDOW_CREATION_FALLBACK };
struct application { AXUIElementRef ref,observer_ref; pid_t pid; uint64_t reconcile_generation; };
struct application_window_event { AXUIElementRef element,observer; };
struct window { int creation_path; };
struct window_ax_observation { int unused; };
static struct element identity={.refs=1},observer={.refs=1},element;
static struct application active={&identity,&observer,11,42};
static struct window created;
static struct { int rules,window_origin_mode; } g_window_manager;
static struct { pid_t pid; uint64_t generation,armed_ns; uint32_t recovered_id; } qualification_recovery;
static struct creation_title_history creation_titles;
static uint64_t g_reconcile_metadata_revision,diag_epoch;
static uint32_t g_mission_control_reconcile_generation,g_mission_control_mode;
static unsigned reads,registered,disposed,checks;
static bool owned,known,withdraw;
#define EVENT_HANDLER(name) void name(void *context)
#define CFGetTypeID(x) 1
#define AXUIElementGetTypeID() 1
#define CFEqual(a,b) ((a)==(b))
#define diag_ax_id(ref,p) (++reads,*(p)=(ref)->id,(ref)->error)
#define diag_ax_pid(ref,p) (*(p)=(ref)->pid,(ref)->pid_error)
#define ax_window_id(ref) (++reads,(ref)->id)
#define ax_window_pid(ref) ((ref)->pid)
#define diag_now() 100
#define diag_level() 0
#define diag_record(...) ((void)0)
#define buf_len(x) (x)
#define table_for(decl,t,body) for (decl=&active; candidate; candidate=NULL) body
#define window_manager_find_application(wm,p) ((p)==active.pid ? &active : NULL)
#define window_manager_find_window(wm,id) known
#define creation_server_owner(i,p) (++checks,owned && (!withdraw || checks==1) && (i)==2 && (p)==11)
#define qualification_recovery_enabled() false
#define qualification_recovery_suppress(a,b) false
#define QUALIFICATION_RECOVERY_LEASE_NS 100
#define window_creation_submit(a,b,i) (g_window_manager.rules==0)
#define window_ax_observation_dispose(x) (++disposed)
static AXUIElementRef CFRetain(AXUIElementRef ref) { ++ref->refs; return ref; }
static void CFRelease(AXUIElementRef ref) { assert(ref->refs>1); --ref->refs; }
static struct window *create(AXUIElementRef ref,uint32_t id,int cause)
{
    assert(ref==&element && id==2 && cause==ADMISSION_AX_CREATED);
    ++registered;
    CFRelease(ref);
    return &created;
}
#define window_create_with_observation(a,r,i,o) create(r,i,ADMISSION_AX_CREATED)
#define window_manager_register_window(sm,wm,w,c) (w)
#define window_manager_create_and_add_window(sm,wm,a,r,i,c) create(r,i,c)
#define window_created_finish(w) assert((w)==&created)
#include "handlers.inc"

enum route { INLINE, UNRESOLVED, STALE, PREPARED };
enum fault { NONE, ID_ERROR, PID_ERROR, FOREIGN, NO_ID, WRONG_PID, DUPLICATE, REUSED, WITHDRAW };
static void run(enum route route,enum fault fault)
{
    g_window_manager.rules=route==INLINE;
    checks=reads=registered=disposed=0;
    withdraw=fault==WITHDRAW;
    owned=fault!=FOREIGN;
    known=fault==DUPLICATE;
    element=(struct element){1,fault==ID_ERROR,fault==PID_ERROR,fault==WRONG_PID?12:11,
                              fault==NO_ID?0:fault==REUSED?3:2};
    if (route==INLINE) {
        struct application_window_event *event=malloc(sizeof *event);
        *event=(struct application_window_event){CFRetain(&element),CFRetain(&observer)};
        WINDOW_AX_CREATED(event);
    } else {
        struct window_creation_job *job=calloc(1,sizeof *job);
        job->ref=CFRetain(&element);
        job->identity=CFRetain(&identity);
        job->generation=42;
        job->pid=11;
        job->id=2;
        job->started=1;
        job->revision=g_reconcile_metadata_revision+(route==STALE);
        job->resolved=route!=UNRESOLVED;
        job->prepared=job->resolved;
        window_creation_pending=job;
        WINDOW_CREATION_RESULT(job);
        assert(!window_creation_pending && disposed==1);
    }
    assert(registered==(fault==NONE));
    assert(element.refs==1 && identity.refs==1 && observer.refs==1);
    if (route==PREPARED) assert(!reads);
    if (registered) assert(created.creation_path==(route==INLINE?WINDOW_CREATION_INLINE:
        route==PREPARED?WINDOW_CREATION_PREPARED:WINDOW_CREATION_FALLBACK));
}
int main(void)
{
    for (int route=INLINE;route<=PREPARED;++route) {
        run(route,NONE);
        run(route,FOREIGN);
        run(route,DUPLICATE);
        if (route==PREPARED) continue;
        run(route,ID_ERROR);
        run(route,PID_ERROR);
        run(route,NO_ID);
        run(route,WRONG_PID);
        if (route!=INLINE) { run(route,REUSED); run(route,WITHDRAW); }
    }
}
