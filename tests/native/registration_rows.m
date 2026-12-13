#include <CoreFoundation/CoreFoundation.h>
#include <assert.h>
#include <limits.h>
#include <string.h>
#include "misc/admission.h"

typedef CFTypeRef AXUIElementRef;
typedef int AXError;
enum { kAXErrorSuccess, kAXErrorNoValue, kAXErrorCannotComplete, WINDOW_CREATED };
#define kAXWindowsAttribute CFSTR("AXWindows")
#define AXUIElementGetTypeID CFDataGetTypeID
#define EVENT_HANDLER(type) void type##_handler(void *context, int param1)
#define ts_alloc_list(type,n) calloc(n, sizeof(type))
struct application { bool startup_refresh_on_activation; pid_t pid; uint64_t reconcile_generation; CFTypeRef ref; };
static struct application app = { .pid = 43, .reconcile_generation = 99 };
struct window { uint32_t id; enum admission_cause cause; };
static struct window windows[4];
static struct window_manager { int unused; } g_window_manager;
static struct space_manager { int unused; } g_space_manager;
static int g_event_loop;
static CFArrayRef inventory;
static void *events[3];
static unsigned submitted, rules, finished, reads;
static const char *fault;
#define ISSUE(name) (!strcmp(fault, name))

static AXError diag_ax_copy(AXUIElementRef ref, CFStringRef key, CFTypeRef *value)
{
    assert(CFEqual(key, kAXWindowsAttribute));
    *value = CFRetain(inventory);
    return ISSUE("unavailable") ? kAXErrorCannotComplete : kAXErrorSuccess;
}

static uint32_t element_id(AXUIElementRef ref)
{
    assert(ref && CFGetTypeID(ref) == AXUIElementGetTypeID());
    return CFDataGetBytePtr(ref)[0];
}

static AXError diag_ax_id(AXUIElementRef ref, uint32_t *id)
{
    ++reads;
    *id = element_id(ref);
    if (*id == 2 && ISSUE("desktop")) { *id = 0; return kAXErrorNoValue; }
    if (*id == 2 && ISSUE("id-error")) return kAXErrorCannotComplete;
    return kAXErrorSuccess;
}

static AXError diag_ax_pid(AXUIElementRef ref, pid_t *pid)
{
    unsigned id = element_id(ref);
    *pid = id == 2 && ISSUE("foreign") ? 90 : app.pid;
    return id == 2 && ISSUE("pid-error") ? kAXErrorCannotComplete : kAXErrorSuccess;
}

static uint32_t ax_window_id(AXUIElementRef ref)
{
    uint32_t id = 0;
    diag_ax_id(ref, &id);
    return id;
}

static pid_t ax_window_pid(AXUIElementRef ref)
{
    pid_t pid;
    diag_ax_pid(ref, &pid);
    return pid;
}

#define window_manager_find_application(wm,p) ((p)==app.pid ? &app : NULL)
#define window_manager_find_window(wm,wid) (windows[wid].id ? windows+(wid) : NULL)
#define creation_server_owner(wid,pid) (!ISSUE("server") || (wid)!=2)
#define qualification_recovery_suppress(a,wid) false
#define window_manager_remove_consumed_rules(wm) (++rules)
static struct window *window_manager_create_and_add_window(struct space_manager *sm, struct window_manager *wm,
    struct application *a, AXUIElementRef ref, uint32_t id, enum admission_cause cause)
{
    assert(a == &app && id == element_id(ref) && !windows[id].id);
    CFRelease(ref);
    if (id==2 && ISSUE("reject")) return NULL;
    windows[id] = (struct window){ id, cause };
    return &windows[id];
}

static bool event_loop_try_post(int *loop, int type, void *context, int param)
{
    assert(type == WINDOW_CREATED && submitted < 3);
    events[submitted++] = context;
    return true;
}

static void window_created_finish(struct window *window)
{
    assert(window && window->cause == ADMISSION_REFRESH);
    ++finished;
}

#include "rows.inc"

int main(int argc, char **argv)
{
    assert(argc == 3);
    bool dispatch = !strcmp(argv[1], "dispatch");
    fault = dispatch ? "valid" : argv[2];
    const void *refs[3];
    for (UInt8 i = 0; i < 3; ++i) {
        UInt8 id = i + 1;
        refs[i] = id == 2 && ISSUE("malformed") ? CFRetain(kCFNull) : CFDataCreate(NULL, &id, 1);
    }
    inventory = CFArrayCreate(NULL, refs, 3, &kCFTypeArrayCallBacks);
    if (ISSUE("unavailable")) {
        bool delayed = !strcmp(argv[1],"delayed");
        int count = -1;
        assert(!window_manager_add_application_windows(&g_space_manager, &g_window_manager,
            &app, &count, delayed ? ADMISSION_DELAYED_STARTUP : ADMISSION_LAUNCH));
        assert(!count && !reads && !rules && app.startup_refresh_on_activation==delayed);
        assert(CFGetRetainCount(inventory)==1);
        CFRelease(inventory);
        for (int i=0;i<3;++i) CFRelease(refs[i]);
        return 0;
    }
    bool valid = ISSUE("valid") && !dispatch;
    unsigned expected = valid ? 3 : 2;
    enum admission_cause cause = ADMISSION_REFRESH;
    if (dispatch || !strcmp(argv[1], "refresh")) {
        int queued = 0;
        bool complete = queue_missing_application_windows(&app, &queued);
        assert(complete == (dispatch || valid || ISSUE("desktop")));
        assert(queued == (int)submitted && submitted == (dispatch ? 3 : expected));
        unsigned initial = reads;
        if (dispatch) {
            fault = argv[2];
            if (ISSUE("generation")) ((struct window_refresh_event *)events[1])->generation--;
            if (ISSUE("duplicate")) windows[2].id = 2;
        }
        for (unsigned i = 0; i < submitted; ++i) WINDOW_CREATED_handler(events[i], 0);
        assert(finished == expected && rules == 0);
        if (ISSUE("generation") || ISSUE("duplicate")) assert(reads == initial + 2);
    } else {
        cause = !strcmp(argv[1], "launch") ? ADMISSION_LAUNCH : ADMISSION_DELAYED_STARTUP;
        int count = 0;
        struct window **list = window_manager_add_application_windows(&g_space_manager, &g_window_manager,
                                                                      &app, &count, cause);
        assert(count == (int)expected && list[0]->id == 1 && list[count-1]->id == 3);
        assert(rules == (cause == ADMISSION_LAUNCH));
        assert(app.startup_refresh_on_activation ==
               (cause==ADMISSION_DELAYED_STARTUP && !valid && !ISSUE("desktop")));
        free(list);
    }
    assert(windows[1].cause == cause && windows[3].cause == cause);
    assert(!!windows[2].id == (valid || ISSUE("duplicate")));
    assert(CFGetRetainCount(inventory) == 1);
    CFRelease(inventory);
    for (unsigned i = 0; i < 3; ++i) {
        if (refs[i] != kCFNull) assert(CFGetRetainCount(refs[i]) == 1);
        CFRelease(refs[i]);
    }
}
