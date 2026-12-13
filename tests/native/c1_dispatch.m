// Only local CF objects, pthreads and dispatch semaphores. No daemon startup.
#import <Foundation/Foundation.h>
#include <assert.h>
#include <pthread.h>
#include <unistd.h>
#include "event_loop.h"

typedef CFTypeRef AXUIElementRef;
struct process { uint32_t references; char *name; };
#define workspace_application_destroy_running_ns_application(ctx,p) abort()
enum query_id_kind { QUERY_IDS_WINDOWS };
enum policy_kind { POLICY_NONE };
// Rejection precedes owner capture. Any attached result would violate that path.
struct topology_query;
static void topology_free(struct topology_query *q) { assert(!q); }
struct policy_list;
struct window_query;
static void policy_list_free(struct policy_list *list) { assert(!list); }
static void window_query_free(struct window_query *windows) { assert(!windows); }
#define FAILURE_MESSAGE "!"
#define array_count(a) (sizeof(a) / sizeof(*(a)))
struct { int threads[4]; } g_message_loop;
#include "ownership.inc"

static struct event_loop loop;
static struct process process = {.references = 1};
static struct { unsigned generation, stale_samples, retry_refusals; bool retry_pending; } g_mouse_state;
static bool layout_effect_wake_pending;
static bool diag_owner, diag_own_request, diag_timer_pending;
static unsigned diag_current_event, diag_revision, diag_epoch, diag_tick_skipped;
static unsigned float_recovery_gesture_revision, g_reconcile_metadata_revision, diag_title_events_aggregated;
static struct { unsigned id; } diag_incident;
enum { DIAG_STANDARD = 2, DIAG_TRACE = 3 };
#define diag_level() 0u
#define diag_now() 0
#define diag_clock(c) 0
#define diag_elapsed(a,b) ((b)-(a))
#define diag_record(kind,type,w,cpu,time,depth,result) ((void)(cpu), (void)(depth))
#define diag_mark() abort()
#define diag_trigger(t) abort()
#define space_manager_focus_generation() 1
#define creation_title_record(...) abort()
#define float_recovery_pump() ((void)0)
#define event_signal_flush() ((void)0)
#define ts_reset() ((void)0)
#define profile_begin() ((void)0)
#define profile_end_and_print() ((void)0)

static unsigned handled, freed, outstanding, peak;
static bool continuous;
@interface DispatchWitness : NSObject
@end
@implementation DispatchWitness
- (void)dealloc
{
    assert(outstanding);
    --outstanding;
    [super dealloc];
}
@end
static void *refresh;
static bool stopping, inject_before_clear, inject_after_clear, overflow_on_owner;
static dispatch_semaphore_t idle, step, reserved, publish;
static void wait_for(dispatch_semaphore_t gate)
{
    assert(dispatch_semaphore_wait(gate, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC)) == 0);
}

// Pause between whole drains, after the autorelease pool has drained.
// The original ready and wake semaphores still have to deliver every wake.
static long owner_wait(dispatch_semaphore_t semaphore, dispatch_time_t timeout)
{
    if (semaphore == loop.semaphore) {
        dispatch_semaphore_signal(idle);
        wait_for(step);
        if (stopping) pthread_exit(NULL);
    }
    long result = dispatch_semaphore_wait(semaphore, timeout);
    if (semaphore == loop.semaphore && inject_before_clear) {
        inject_before_clear = false;
        event_loop_post(&loop, WINDOW_RECONCILE_RESULT, NULL, 2);
    }
    return result;
}
static bool owner_pop(struct event_queue *q, struct event_queue_item *item)
{
    if (inject_after_clear) {
        assert(!loop.wake_pending);
        inject_after_clear = false;
        event_loop_post(&loop, WINDOW_RECONCILE_RESULT, NULL, 3);
    }
    return event_queue_pop(q, item);
}
// Only the deliberate hole splits reserve and publish. The producer still
// executes the production wake code immediately after publication.
static bool producer_push(struct event_queue *q, uint64_t limit, struct event_queue_item item)
{
    if (item.type != FLOAT_RECOVERY_RESULT) return event_queue_push(q, limit, item);
    uint64_t ticket;
    if (!event_queue_reserve(q, limit, &ticket)) return false;
    dispatch_semaphore_signal(reserved);
    wait_for(publish);
    event_queue_publish(q, ticket, item);
    return true;
}
static void dispose(void *pointer)
{
    assert(pointer == refresh && !freed++);
    free(pointer);
}

static void overflow(void)
{
    assert(loop.queue.reserved - loop.queue.consumed == EVENT_QUEUE_CAPACITY);
    puts("critical queue full");
    fflush(stdout);
    event_loop_post(&loop, WINDOW_RECONCILE_RESULT, NULL, 0);
    abort();
}

static void handle(enum event_type type, void *context, int param)
{
    assert(diag_owner && diag_current_event == (unsigned)type + 1);
    ++handled;
    if (continuous) {
        assert(type==WINDOW_RECONCILE_RESULT && param==(int)handled);
        [[[DispatchWitness alloc] init] autorelease];
        if (++outstanding>peak) peak=outstanding;
        if (handled<100000) event_loop_post(&loop,WINDOW_RECONCILE_RESULT,NULL,param+1);
        return;
    }
    if (type >= MOUSE_DOWN && type <= MOUSE_MOVED) {
        assert(context && CFDataGetTypeID() == CFGetTypeID(context));
        int number;
        CFDataGetBytes(context, CFRangeMake(0, sizeof(number)), (UInt8 *)&number);
        assert(number == (int)handled && (param >> 8) == 7);
        CFRelease(context);
        return;
    }
    assert(param == (int)handled);
    switch (type) {
        case LAYOUT_EFFECT_RESULT:
            // The owner already reclaimed the current and look-ahead slots.
            assert(handled == 1 && loop.queue.consumed == 2);
            event_loop_post(&loop, WINDOW_RECONCILE_RESULT, NULL, EVENT_QUEUE_CAPACITY + 1);
            event_loop_post(&loop, APPLICATION_LAUNCHED, &process, EVENT_QUEUE_CAPACITY + 2);
            assert(process.references == 2);
            if (overflow_on_owner) overflow();
            break;
        case APPLICATION_LAUNCHED:
            assert(context == &process && process.references == 2);
            break;
        case FLOAT_RECOVERY_RESULT: case WINDOW_RECONCILE_RESULT: case DIAGNOSTIC_TICK:
            break;
        case WINDOW_TITLE_RESULT:
            // No look-ahead item was available when the owner entered this handler.
            assert(loop.queue.reserved == loop.queue.consumed);
            event_loop_post(&loop, WINDOW_RECONCILE_RESULT, NULL, param + 1);
            break;
        default: abort();
    }
}
#define EVENT_TYPE_ENTRY(name) static EVENT_HANDLER(name) { handle(name, context, param1); }
EVENT_TYPE_LIST
#undef EVENT_TYPE_ENTRY
#define dispatch_semaphore_wait owner_wait
#define event_queue_pop owner_pop
#define event_queue_push producer_push
#define free dispose
#include "dispatch.inc"
#undef free
#undef event_queue_push
#undef event_queue_pop
#undef dispatch_semaphore_wait

static void drain(void)
{
    dispatch_semaphore_signal(step);
    wait_for(idle);
}
static void reject_expendable(void)
{
    uint64_t before = loop.queue.reserved;
    CFMutableArrayRef ref = CFArrayCreateMutable(NULL, 0, NULL);
    assert(!event_loop_try_post(&loop, MOUSE_MOVED, (void *)CFRetain(ref), 0));
    assert(loop.rejected_motion == 1 && CFGetRetainCount(ref) == 1);
    struct window_refresh_event *event = refresh = calloc(1, sizeof(*event));
    event->ref = CFRetain(ref);
    assert(!event_loop_try_post(&loop, WINDOW_CREATED, event, 0));
    assert(freed == 1 && CFGetRetainCount(ref) == 1);
    CFRelease(ref);
    diag_timer_pending = g_mouse_state.retry_pending = true;
    assert(!event_loop_try_post(&loop, DIAGNOSTIC_TICK, NULL, 0));
    assert(!diag_timer_pending && diag_tick_skipped == 1);
    layout_effect_wake_pending = true;
    assert(!event_loop_try_post(&loop, LAYOUT_EFFECT_WAKE, NULL, 0));
    assert(!layout_effect_wake_pending && diag_tick_skipped == 2);
    assert(!event_loop_try_post(&loop, MOUSE_TAP_RETRY, NULL, 0));
    assert(!g_mouse_state.retry_pending && g_mouse_state.retry_refusals == 1);
    struct message_request *request = message_request_create();
    assert(request && request->references == 1 && message_outstanding == 1);
    request->completed = dispatch_semaphore_create(0);
    request->body = strdup("synthetic");
    ++request->references;
    assert(!event_loop_try_post(&loop, DAEMON_MESSAGE, request, 0));
    wait_for(request->completed);
    assert(request->references == 1 && loop.rejected_ipc == 1);
    assert(!strcmp(request->failure, FAILURE_MESSAGE "event queue overloaded\n"));
    message_request_release(request);
    assert(!message_outstanding && loop.queue.reserved == before);
}
static void saturate(bool overflow_on_producer)
{
    const unsigned normal = EVENT_QUEUE_CAPACITY - EVENT_QUEUE_CRITICAL_RESERVE;
    event_loop_post(&loop, LAYOUT_EFFECT_RESULT, NULL, 1);
    for (unsigned i = 2; i <= normal; ++i)
        assert(event_loop_try_post(&loop, DIAGNOSTIC_TICK, NULL, i));
    reject_expendable();
    for (unsigned i = normal + 1; i <= EVENT_QUEUE_CAPACITY; ++i)
        assert(event_loop_try_post(&loop, WINDOW_RECONCILE_RESULT, NULL, i));
    assert(!loop.queue.consumed && loop.queue.high_water == EVENT_QUEUE_CAPACITY && loop.wake_pending);
    if (overflow_on_producer) overflow();
    event_loop_activate(&loop);
    wait_for(idle);
    drain();
    assert(handled == EVENT_QUEUE_CAPACITY + 2 && process.references == 1);
    assert(loop.queue.consumed == handled && loop.wake_pending);
    drain();
    assert(!loop.wake_pending && loop.queue.consumed == handled);
}
static void *delayed_head(void *unused)
{
    (void)unused;
    event_loop_post(&loop, FLOAT_RECOVERY_RESULT, NULL, 1);
    return NULL;
}
static void publication_hole(void)
{
    pthread_t producer;
    assert(!pthread_create(&producer, NULL, delayed_head, NULL));
    wait_for(reserved);
    event_loop_post(&loop, WINDOW_RECONCILE_RESULT, NULL, 2);
    drain();
    assert(!handled && !loop.queue.consumed && !loop.wake_pending);
    dispatch_semaphore_signal(publish);
    assert(!pthread_join(producer, NULL));
    drain();
    assert(handled == 2 && !loop.wake_pending);
}
static void motion(void)
{
    g_mouse_state.generation = 7;
    enum event_type types[] = {MOUSE_MOVED, MOUSE_MOVED, MOUSE_DOWN, MOUSE_DRAGGED,
                               MOUSE_DRAGGED, MOUSE_UP, MOUSE_MOVED, MOUSE_UP};
    int ids[] = {0, 1, 2, 0, 3, 4, 5, 0};
    CFMutableDataRef refs[array_count(ids)];
    for (unsigned i = 0; i < array_count(ids); ++i) {
        refs[i] = CFDataCreateMutable(NULL, 0);
        CFDataAppendBytes(refs[i], (UInt8 *)&ids[i], sizeof(ids[i]));
        event_loop_post(&loop, types[i], (void *)CFRetain(refs[i]), (i == 7 ? 6 : 7) << 8);
    }
    drain();
    assert(loop.coalesced_motion == 2 && g_mouse_state.stale_samples == 1 && handled == 5);
    assert(float_recovery_gesture_revision == 3);
    for (unsigned i = 0; i < array_count(ids); ++i) {
        assert(CFGetRetainCount(refs[i]) == 1);
        CFRelease(refs[i]);
    }
}
static void wake(void)
{
    inject_before_clear = inject_after_clear = true;
    event_loop_post(&loop, WINDOW_RECONCILE_RESULT, NULL, 1);
    drain();
    assert(handled == 3 && loop.wake_pending);
    drain();
    assert(!loop.wake_pending && handled == 3);
    event_loop_post(&loop, WINDOW_TITLE_RESULT, NULL, 4);
    drain();
    assert(handled == 5 && loop.wake_pending);
    drain();
    assert(handled == 5 && !loop.wake_pending);
}
int main(int argc, char **argv)
{
    assert(argc == 2 || argc == 3);
    if (argc == 3) loop.overload = event_overload_open(argv[2]);
    if (!strcmp(argv[1], "record")) {
        assert(loop.overload.word);
        uint64_t prior = loop.overload.prior;
        printf("%u %u %u\n",event_overload_count(prior),(unsigned)(prior&255),
               (unsigned)((prior>>8)&1));
        return 0;
    }
    if (!strcmp(argv[1], "contend")) {
        assert(loop.overload.word);
        dispatch_apply(64,dispatch_get_global_queue(0,0),^(size_t i) {
            event_overload_mark(loop.overload,(unsigned)i,i%2);
        });
        return 0;
    }
    idle = dispatch_semaphore_create(0);
    step = dispatch_semaphore_create(0);
    reserved = dispatch_semaphore_create(0);
    publish = dispatch_semaphore_create(0);
    assert(event_loop_begin(&loop));
    overflow_on_owner = !strcmp(argv[1], "owner-overflow");
    if (!strcmp(argv[1], "reserve") || !strcmp(argv[1], "overflow") || overflow_on_owner) {
        saturate(!strcmp(argv[1], "overflow"));
    } else {
        event_loop_activate(&loop);
        wait_for(idle);
        if (!strcmp(argv[1], "hole")) publication_hole();
        else if (!strcmp(argv[1], "motion")) motion();
        else if (!strcmp(argv[1], "wake")) wake();
        else if (!strcmp(argv[1], "continuous")) {
            continuous=true;
            event_loop_post(&loop,WINDOW_RECONCILE_RESULT,NULL,1);
            drain();
            assert(!outstanding && handled==100000 && loop.wake_pending);
            if (peak>256) fprintf(stderr,"peak=%u\n",peak);
            assert(peak>0 && peak<=256);
            drain();
            assert(!loop.wake_pending);
        }
        else abort();
    }
    assert(loop.queue.reserved == loop.queue.consumed && !loop.critical_overflow);
    assert(diag_revision == handled && !diag_epoch && !diag_title_events_aggregated);
    assert(g_reconcile_metadata_revision == (!strcmp(argv[1], "reserve") ? 1u : 0u));
    assert(dispatch_semaphore_wait(loop.semaphore, DISPATCH_TIME_NOW) != 0);
    stopping = true;
    dispatch_semaphore_signal(step);
    assert(!pthread_join(loop.thread, NULL));
    dispatch_release(loop.ready);
    dispatch_release(loop.semaphore);
    dispatch_release(idle);
    dispatch_release(step);
    dispatch_release(reserved);
    dispatch_release(publish);
    return 0;
}
