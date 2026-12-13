// Exercise production callback, owner, queue and teardown with no desktop tap.
// The only runloop source is a synthetic, unsignalled CFRunLoopSource.
#import <Carbon/Carbon.h>
#import <Cocoa/Cocoa.h>
#include <assert.h>
#include <stdbool.h>

static bool trusted = true, enabled, valid, reject_enable;
static enum { MISSING, DISABLED, NO_SOURCE, AVAILABLE } outcome;
static unsigned attempts, reposts, requested;
static CGEventType event_type;
static CGEventFlags flags;
static CFMachPortRef mock_create(CGEventMask mask)
{
    ++attempts;
    requested = (unsigned)mask;
    if (outcome == MISSING) return NULL;
    enabled = outcome != DISABLED;
    valid = true;
    return (CFMachPortRef)CFRetain(CFSTR("test port"));
}

static void mock_enable(CFMachPortRef port, bool value)
{
    assert(port);
    if (!trusted) {
        assert(!value);
        write(STDOUT_FILENO, "disabled", 8);
    }
    enabled = value && !reject_enable;
}

static CFRunLoopSourceRef mock_source(void)
{
    if (outcome == NO_SOURCE) return NULL;
    CFRunLoopSourceContext context = {0};
    return CFRunLoopSourceCreate(NULL, 0, &context);
}

static bool force_ready_timeout;
static long mock_wait(dispatch_semaphore_t semaphore, dispatch_time_t deadline)
{
    return force_ready_timeout ? 1 : dispatch_semaphore_wait(semaphore, deadline);
}

#define dispatch_semaphore_wait(s,d) mock_wait(s,d)
#define AXIsProcessTrusted() trusted
#define CGEventTapCreate(a,b,c,mask,d,e) mock_create(mask)
#define CGEventTapEnable(port,value) mock_enable(port,value)
#define CGEventTapIsEnabled(port) enabled
#define CFMachPortCreateRunLoopSource(a,b,c) mock_source()
#define CFMachPortIsValid(port) valid
#define CFMachPortInvalidate(port) (valid = false)
static int synthetic_phase;
#define CGEventGetIntegerValueField(event,field) ((field)==110?23:(field)==123?1:(field)==132?synthetic_phase:0)
#define CGEventGetFlags(event) flags
#define CGEventGetType(event) event_type
#define CGEventTapPostEvent(proxy,event) (++reposts)

unsigned char __src_osax_payload[1], __src_osax_loader[1];
unsigned int __src_osax_payload_len, __src_osax_loader_len;
#include "../../src/manifest.m"

static struct event_queue_item take(enum event_type type)
{
    struct event_queue_item item;
    assert(event_queue_pop(&g_event_loop.queue, &item));
    assert(item.type == type);
    return item;
}

static void empty(void)
{
    struct event_queue_item item;
    assert(!event_queue_pop(&g_event_loop.queue, &item));
}

static void due(struct mouse_state *state)
{
    assert(state->retry_at > diag_now());
    mouse_watch_tick(state);
    empty();
    state->retry_at = diag_now() - 1;
    for (int i = 0; i < 3; i++) mouse_watch_tick(state);
    take(MOUSE_TAP_RETRY);
    empty();
}

int main(int argc, char **argv)
{
    struct mouse_state *state = &g_mouse_state;
    mouse_state_init(state);
    CGEventRef sample = (CGEventRef)CFSTR("synthetic event");
    if (argc == 2) {
        trusted = false;
        if (strcmp(argv[1], "absent") == 0) mouse_watch_tick(state);
        else {
            state->handle = (CFMachPortRef)CFSTR("disabled port");
            mouse_handler(NULL, kCGEventTapDisabledByTimeout, sample, state);
        }
        return 42; // any continued execution after revocation is a failure
    }

    assert(event_queue_init(&g_event_loop.queue, g_event_loop.slots, EVENT_QUEUE_CAPACITY));
    g_event_loop.semaphore = dispatch_semaphore_create(0);
    assert(!mouse_handler_begin(state, MOUSE_EVENT_MASK));
    assert(!state->handle && !strcmp(mouse_handler_status(state), "unavailable"));
    assert(!mouse_handler_begin(state, MOUSE_EVENT_MASK_FFM));
    assert(attempts == 1);
    due(state);
    outcome = DISABLED;
    EVENT_HANDLER_MOUSE_TAP_RETRY(NULL, 0);
    assert(!state->handle && !valid && attempts == 2 && requested == (MOUSE_EVENT_MASK_FFM));
    due(state);
    outcome = NO_SOURCE;
    EVENT_HANDLER_MOUSE_TAP_RETRY(NULL, 0);
    assert(!state->handle && !valid && !state->runloop_source);
    due(state);
    outcome = AVAILABLE;
    force_ready_timeout = true;
    EVENT_HANDLER_MOUSE_TAP_RETRY(NULL, 0);
    force_ready_timeout = false;
    assert(!state->handle && !state->runloop && !state->ready && !state->runloop_source);

    // Saturate only normal admission. Refusal must unstick the retry bit.
    for (unsigned i = 0; i < EVENT_QUEUE_CAPACITY - EVENT_QUEUE_CRITICAL_RESERVE; ++i)
        event_loop_post(&g_event_loop, MOUSE_MOVED, NULL, 0);
    state->retry_at = diag_now() - 1;
    mouse_watch_tick(state);
    assert(state->retry_refusals == 1 && !state->retry_pending);
    for (unsigned i = 0; i < EVENT_QUEUE_CAPACITY - EVENT_QUEUE_CRITICAL_RESERVE; ++i)
        take(MOUSE_MOVED);
    mouse_watch_tick(state);
    take(MOUSE_TAP_RETRY);
    EVENT_HANDLER_MOUSE_TAP_RETRY(NULL, 0);
    assert(state->handle && !state->retry_at && !state->failures);
    assert(requested == (MOUSE_EVENT_MASK_FFM) && !strcmp(mouse_handler_status(state), "enabled"));

    for (int end = 4; end <= 8; end *= 2) {
        synthetic_phase = 1;
        assert(mouse_handler(NULL, 30, sample, state) == sample);
        assert(horizontal_swipe_ns && __pending_gesture && space_manager_gesture_busy());
        synthetic_phase = 2;
        assert(mouse_handler(NULL, 30, sample, state) == sample);
        assert(space_manager_gesture_busy());
        synthetic_phase = end;
        assert(mouse_handler(NULL, 30, sample, state) == sample);
        assert(!horizontal_swipe_ns && !__pending_gesture && !space_manager_gesture_busy());
        empty();
    }
    event_type = kCGEventLeftMouseDown;
    assert(mouse_handler(NULL, event_type, sample, state) == sample);
    CFRelease(take(MOUSE_DOWN).context);
    assert(mouse_handler(NULL, kCGEventLeftMouseUp, sample, state) == sample);
    CFRelease(take(MOUSE_UP).context);
    assert(!reposts);
    flags = kCGEventFlagMaskSecondaryFn;
    assert(!mouse_handler(NULL, event_type, sample, state));
    CFRelease(take(MOUSE_DOWN).context);
    assert(!mouse_handler(NULL, kCGEventLeftMouseUp, sample, state));
    CFRelease(take(MOUSE_UP).context);
    assert(reposts == 2 && !state->consumed_event);

    assert(!mouse_handler(NULL, event_type, sample, state));
    CFRelease(take(MOUSE_DOWN).context);
    state->current_action = MOUSE_MODE_MOVE;
    state->window = (struct window *)1;
    enabled = false;
    assert(!strcmp(mouse_handler_status(state), "disabled"));
    assert(mouse_handler(NULL, kCGEventTapDisabledByTimeout, sample, state) == sample);
    assert(!enabled && !state->consumed_event && !state->consume_mouse_click);
    EVENT_HANDLER_MOUSE_TAP_DISABLED(NULL, take(MOUSE_TAP_DISABLED).param1);
    assert(enabled && !state->window && state->current_action == MOUSE_MODE_NONE);
    assert(mouse_handler(NULL, kCGEventLeftMouseUp, sample, state) == sample);
    CFRelease(take(MOUSE_UP).context);
    assert(reposts == 2);

    reject_enable = true;
    enabled = false;
    assert(mouse_handler(NULL, kCGEventTapDisabledByUserInput, sample, state) == sample);
    EVENT_HANDLER_MOUSE_TAP_DISABLED(NULL, take(MOUSE_TAP_DISABLED).param1);
    assert(!state->handle && state->retry_at && !state->runloop);
    due(state);
    unsigned before = attempts;
    mouse_handler_end(state);
    EVENT_HANDLER_MOUSE_TAP_RETRY(NULL, 0);
    assert(attempts == before && !state->retry_pending && !state->retry_at);
    assert(!strcmp(mouse_handler_status(state), "stopped"));

    outcome = MISSING;
    assert(!mouse_handler_begin(state, MOUSE_EVENT_MASK));
    for (int i = 0; i < 8; ++i) {
        due(state);
        EVENT_HANDLER_MOUSE_TAP_RETRY(NULL, 0);
    }
    mouse_watch_tick(state);
    empty();
    assert(attempts == before + 9 && !state->retry_at);
    outcome = AVAILABLE;
    reject_enable = false;
    assert(mouse_handler_begin(state, MOUSE_EVENT_MASK));
    for (int i = 0; i < 50; ++i) {
        unsigned previous = state->generation;
        assert(mouse_handler_begin(state, i % 2 ? (MOUSE_EVENT_MASK) : (MOUSE_EVENT_MASK_FFM)));
        assert(state->generation != previous);
        state->current_action = MOUSE_MODE_MOVE;
        EVENT_HANDLER_MOUSE_TAP_DISABLED(NULL, previous);
        assert(state->current_action == MOUSE_MODE_MOVE);
    }
    mouse_handler_end(state);
    assert(!state->handle && !state->runloop_source && !state->runloop && !state->ready);
    empty();
    dispatch_release(g_event_loop.semaphore);
    return 0;
}
