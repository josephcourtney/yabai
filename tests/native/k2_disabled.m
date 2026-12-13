#include <CoreFoundation/CoreFoundation.h>
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "misc/admission.h"
#include "misc/registration_recovery.h"
#define max(a,b) ((a) > (b) ? (a) : (b))
static struct { unsigned used; } g_temp_storage;
#define ts_alloc_aligned(a,n) (abort(), (void *)0)
#include "misc/sbuffer.h"

typedef CFTypeRef AXUIElementRef;
typedef int AXError;
enum { kAXErrorSuccess, kAXErrorNoValue, WINDOW_ORIGIN_DEFAULT, VIEW_FLOAT,
       VIEW_IS_DIRTY, LAYER_BELOW, SPACE_FOCUS_REPLAY, MOUSE_MODE_NONE };
struct application { int pid, psn, connection; bool is_observing, startup_refresh_on_activation; uint64_t reconcile_generation; CFTypeRef ref; };
struct process { int pid, psn; bool terminated; };
struct window_manager {
    struct application **applications_to_refresh;
    struct { int count; } window;
    unsigned window_origin_mode;
};
struct space_manager { bool skip_window_focus_animation; };
struct window { struct application *application; uint32_t id; enum admission_cause admission_cause; bool managed; AXUIElementRef ref; uint32_t *volatile id_ptr; };
struct view { uint64_t sid; int layout; bool invalid, dirty; };
struct window_node { int value; };
static struct window_manager g_window_manager = {.window_origin_mode=99};
static struct space_manager g_space_manager;
static struct { int front_pid, last_front_pid, switch_event_time; } g_process_manager;
static struct application app = {.pid=52, .psn=71, .connection=77, .is_observing=true, .reconcile_generation=8};
static struct application other = {.pid=53};
static struct window windows[4];
static struct view destination = {.sid=17, .invalid=true};
static struct window_node node;
static uint32_t server_ids[] = {1, 2};
static int inventory_count=1, ax_count=1, scans, registered, inserted, updates, flushes, notifications;
static uint32_t reject;
static bool wrong_owner, wrong_pid, claimed, g_mission_control_mode, unknown_space;
static bool no_displays, partial_server, partial_display, invalid_item, hidden;
static struct r1_state registration_recovery;
static bool g_window_reconciliation_enabled, g_window_reconciliation_timer=true;
static int g_window_reconciliation_interval_ms = 750;
static uint64_t __last_cmd_tab_time;
#define diag_now() 100
#define debug(...) ((void)0)
#define EVENT_HANDLER(type) void type(void *context, int param1)
#define psn_equals(a,b) (*(a) == *(b))
#define window_manager_add_lost_front_switched_event(...) abort()
#define application_is_frontmost(a) true
#define space_manager_focus_generation() 0
#define read_os_timer() 0
#define read_os_freq() 1
#define GetCurrentEventTime() 0
enum { SIGNAL_APPLICATION_ACTIVATED, SIGNAL_APPLICATION_DEACTIVATED, SIGNAL_APPLICATION_FRONT_SWITCHED };
#define event_signal_push(sig,obj) assert((sig) <= SIGNAL_APPLICATION_FRONT_SWITCHED)
#define AXUIElementCopyAttributeValue(...) abort()
#define _AXUIElementCreateWithRemoteToken(data) (abort(), (AXUIElementRef)NULL)
#define kAXWindowRole CFSTR("AXWindow")
#define AXUIElementGetTypeID CFNumberGetTypeID
#define workspace_is_macos_sequoia() true
#define workspace_is_macos_tahoe() false
#define workspace_is_macos_goldengate() false
#define update_window_notifications() (++notifications)
#define mission_control_is_active() g_mission_control_mode
static struct { int current_action; bool preview_resize_active; } g_mouse_state = {.current_action=MOUSE_MODE_NONE};
#define window_creation_claims(a,r) claimed
#define creation_server_owner(id,pid) (!wrong_owner)
#define window_manager_find_application(wm,p) ((p)==app.pid ? &app : NULL)
#define window_manager_find_window(wm,wid) (windows[wid].id ? &windows[wid] : NULL)
#define window_manager_should_manage_window(w) true
#define window_manager_find_managed_window(wm,w) ((w)->managed ? &destination : NULL)
#define window_single_space(id) (unknown_space ? 0 : 17)
#define window_space(id) (abort(), 0)
#define space_manager_find_view(sm,id) ((id)==17 ? &destination : NULL)
#define space_is_visible(id) ((id)==17 && !hidden)
#define view_is_dirty(v) ((v)->dirty)
#define view_is_invalid(v) ((v)->invalid)
#define view_update(v) ((v)->invalid=false, ++updates)
#define view_set_flag(v,f) ((v)->dirty=true)
#define view_flush(v) ((v)->dirty=false, ++flushes)
#define window_node_flush(n) (++flushes)
#define view_remove_window_node(v,w) abort()
#define window_manager_adjust_layer(w,l) assert((w)->managed && (l)==LAYER_BELOW)
static struct window_node *view_add_window_node_with_insertion_point(struct view *v, struct window *w, uint32_t insertion)
{
    assert(v == &destination && (hidden || !v->invalid) && !w->managed && !insertion);
    ++inserted;
    return &node;
}
static bool window_manager_add_managed_window(struct window_manager *wm, struct window *w, struct view *v)
{
    assert(w->admission_cause == ADMISSION_DELAYED_STARTUP);
    w->managed=true;
    return true;
}
static uint32_t *display_manager_active_display_list(int *count)
{
    if (no_displays) { *count=0; return NULL; }
    static uint32_t displays[] = {1, 2};
    *count = 2;
    return displays;
}
static uint64_t *display_space_list(uint32_t did, int *count)
{
    static uint64_t spaces[] = {17, 99};
    *count = 1;
    return did == 2 && partial_display ? NULL : &spaces[did-1];
}
static uint32_t *space_read_windows(uint64_t *spaces, int n, int cid, int *count, bool minimized, bool *complete)
{
    assert(spaces[0] == 17 && n == (partial_display ? 1 : 2) && cid == app.connection && minimized);
    *complete = !partial_server;
    ++scans;
    *count=inventory_count;
    return inventory_count ? server_ids : NULL;
}
#define kAXWindowsAttribute CFSTR("AXWindows")
#define kAXFocusedWindowAttribute CFSTR("AXFocusedWindow")
#define kAXMainWindowAttribute CFSTR("AXMainWindow")
static bool copy_error, wrong_type, id_error;
static CFTypeRef observed;
static CFIndex retained;
static void check_released(void);
static AXError diag_ax_copy(AXUIElementRef app_ref, CFStringRef key, CFTypeRef *out)
{
    check_released();
    if (ax_count < 0) return kAXErrorNoValue;
    if (wrong_type) {
        observed = CFDataCreateMutable(NULL, 0);
    } else if (CFEqual(key, kAXWindowsAttribute)) {
        CFMutableArrayRef result=CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks);
        for (int i=1;i<=ax_count;++i) {
            int element = ax_count>65536 ? 1 : i;
            CFNumberRef value=CFNumberCreate(NULL,kCFNumberIntType,&element);
            CFArrayAppendValue(result,value);
            CFRelease(value);
        }
        if (invalid_item) CFArrayAppendValue(result, kCFNull);
        observed = result;
    } else {
        assert(CFEqual(key,kAXFocusedWindowAttribute) || CFEqual(key,kAXMainWindowAttribute));
        int id = 21;
        observed = CFNumberCreate(NULL, kCFNumberIntType, &id);
    }
    retained = CFGetRetainCount(observed);
    *out = CFRetain(observed);
    return copy_error ? kAXErrorNoValue : kAXErrorSuccess;
}
static void check_released(void)
{
    if (observed) {
        assert(CFGetRetainCount(observed) == retained);
        CFRelease(observed);
        observed = NULL;
    }
}
static uint32_t ax_window_id(AXUIElementRef ref)
{
    int id;
    assert(CFGetTypeID(ref) == CFNumberGetTypeID());
    assert(CFNumberGetValue(ref,kCFNumberIntType,&id));
    return id == 101 ? 1 : id; // different AX elements can report the same WID
}
#define diag_ax_id(r,p) (*(p)=ax_window_id(r),id_error ? kAXErrorNoValue : kAXErrorSuccess)
#define diag_ax_pid(r,p) (*(p)=wrong_pid ? 77 : app.pid,0)
static struct window *window_manager_create_and_add_window(struct space_manager *sm, struct window_manager *wm,
    struct application *a, AXUIElementRef ref, uint32_t id, enum admission_cause cause)
{
    assert(!admission_is_creation(cause) && id==ax_window_id(ref) && !windows[id].id);
    if (reject==id) { CFRelease(ref); return NULL; }
    ++registered;
    ++wm->window.count;
    windows[id]=(struct window){a,id,cause,false,ref,&windows[id].id};
    return &windows[id];
}
#include "disabled.inc"
#define CHECK(test) do { if (!(test)) { fprintf(stderr,"%s: failed line %d\n",argv[1],__LINE__); return 1; } } while (0)
#define IS(name) (!strcmp(argv[1], name))
int main(int argc, char **argv)
{
    assert(argc == 2);
    copy_error=IS("key_error_value") || IS("ax_error_value");
    wrong_type=IS("key_wrong_type") || IS("ax_wrong_type");
    id_error=IS("key_id_error");
    if (!strncmp(argv[1], "ax_", 3)) {
        CHECK(!application_window_list(&app));
        check_released();
    }
    if (!strncmp(argv[1], "key_", 4)) {
        uint32_t expected=IS("key_window") ? 21 : 0;
        CHECK(application_main_window(&app) == expected);
        check_released();
        CHECK(application_focused_window(&app) == expected);
        check_released();
        return 0;
    }
    struct process p = {app.pid, app.psn, false};
    if (IS("initial_empty") || IS("initial_failure") || IS("first_retry_empty") || IS("retry_disabled")) {
        no_displays = !IS("initial_empty");
        if (!no_displays) inventory_count=ax_count=0;
        for (int i=0;i<2;++i)
            window_manager_add_existing_application_windows(&g_space_manager,&g_window_manager,&app,-1);
        CHECK(!registered && !buf_len(g_window_manager.applications_to_refresh));
        CHECK(!space_manager_refresh_application_windows(&g_space_manager));
        no_displays=false;
        if (IS("first_retry_empty")) inventory_count=ax_count=0;
        else if (!IS("initial_empty")) inventory_count=ax_count=1;
        if (IS("retry_disabled")) {
            g_window_reconciliation_enabled=true;
            APPLICATION_FRONT_SWITCHED(&p,1);
            CHECK(!registered && !scans && !buf_len(g_window_manager.applications_to_refresh));
            g_window_reconciliation_enabled=false;
        }
        APPLICATION_FRONT_SWITCHED(&p,1);
        APPLICATION_FRONT_SWITCHED(&p,1);
        bool recovered=IS("initial_failure") || IS("retry_disabled");
        CHECK(registered==recovered && inserted==recovered && flushes==recovered && notifications==recovered);
        CHECK(!buf_len(g_window_manager.applications_to_refresh));
        CHECK(scans==(IS("initial_empty") ? 2 : 1));
        CHECK(!app.startup_refresh_on_activation);
        if (windows[1].ref) CFRelease(windows[1].ref);
        check_released();
        buf_free(g_window_manager.applications_to_refresh);
        return 0;
    }
    if (IS("startup")) {
        reject=1;
        for (int i=0;i<2;++i)
            window_manager_add_existing_application_windows(&g_space_manager,&g_window_manager,&app,-1);
        CHECK(buf_len(g_window_manager.applications_to_refresh)==1 && !registered);
        reject=0;
    } else {
        buf_push(g_window_manager.applications_to_refresh,&app);
    }
    if (IS("oversize")) ax_count=65537;
    partial_server=IS("partial_server");
    partial_display=IS("partial_display");
    invalid_item=IS("invalid_item");
    hidden=IS("hidden");
    if (IS("missing_known_ax")) ax_count=0;
    bool pending_destroy = IS("missing_known_ax") || IS("reused") || IS("retiring") || IS("lost_ref");
    if (IS("known") || pending_destroy || IS("foreign")) {
        int element = IS("reused") ? 101 : 1;
        windows[1]=(struct window){IS("foreign") ? &other : &app,1,ADMISSION_LAUNCH,true,
            IS("lost_ref") ? NULL : CFNumberCreate(NULL,kCFNumberIntType,&element),
            IS("retiring") ? NULL : &windows[1].id};
    }
    if (IS("detached")) app.is_observing=false;
    if (IS("stale")) ++p.psn;
    g_window_reconciliation_enabled=IS("enabled");
    if (IS("partial")) { inventory_count=2; ax_count=2; reject=2; }
    if (IS("space")) inventory_count=ax_count=2;
    if (IS("no_inventory")) ax_count=-1;
    wrong_owner=IS("wrong_owner");
    wrong_pid=IS("wrong_pid");
    claimed=IS("claimed");
    g_mission_control_mode=IS("mission");
    g_mouse_state.preview_resize_active=IS("preview");
    unknown_space=IS("unknown_space");
    if (IS("space")) {
        CHECK(space_manager_refresh_application_windows(&g_space_manager));
        CHECK(!space_manager_refresh_application_windows(&g_space_manager));
        CHECK(registered==2 && inserted==2 && updates==1 && flushes==1 && notifications==1);
    } else {
        APPLICATION_FRONT_SWITCHED(&p,1);
        if (IS("activation") || IS("startup") || IS("partial")) {
            CHECK(registered==1 && inserted==1 && updates==1 && flushes==1 && notifications==1);
            if (IS("partial")) {
                CHECK(buf_len(g_window_manager.applications_to_refresh)==1);
                reject=0;
                APPLICATION_FRONT_SWITCHED(&p,1);
                CHECK(registered==2 && inserted==2 && notifications==2 && flushes==2);
            }
            CHECK(!buf_len(g_window_manager.applications_to_refresh));
            APPLICATION_FRONT_SWITCHED(&p,1);
            CHECK(registered==1+IS("partial"));
        } else if (partial_server || partial_display || invalid_item) {
            CHECK(buf_len(g_window_manager.applications_to_refresh)==1 && registered==1);
            if (partial_server || partial_display) {
                int count;
                CHECK(!window_manager_existing_application_window_list(&app,&count));
            }
            partial_server=partial_display=invalid_item=false;
            APPLICATION_FRONT_SWITCHED(&p,1);
            CHECK(!buf_len(g_window_manager.applications_to_refresh));
            CHECK(registered==1 && inserted==1 && flushes==1 && notifications==1);
        } else if (hidden) {
            CHECK(registered==1 && inserted==1 && destination.dirty && !flushes && !updates);
        } else if (pending_destroy) {
            CHECK(buf_len(g_window_manager.applications_to_refresh)==1 && !registered && !inserted && !notifications);
            CHECK(windows[1].id==1 && windows[1].managed && windows[1].application==&app);
            if (windows[1].ref) CFRelease(windows[1].ref);
            ax_count=1;
            windows[1]=(struct window){0}; // existing destruction handler has retired the old registration
            APPLICATION_FRONT_SWITCHED(&p,1);
            APPLICATION_FRONT_SWITCHED(&p,1);
            CHECK(!buf_len(g_window_manager.applications_to_refresh));
            CHECK(registered==1 && inserted==1 && updates==1 && flushes==1 && notifications==1);
            CHECK(windows[1].admission_cause==ADMISSION_DELAYED_STARTUP);
        } else if (IS("known")) {
            CHECK(!buf_len(g_window_manager.applications_to_refresh) && !registered && !inserted && !notifications);
        } else if (unknown_space) {
            CHECK(registered==1 && !inserted && notifications==1);
        } else {
            CHECK(buf_len(g_window_manager.applications_to_refresh)==1);
            CHECK(!registered && !inserted && !notifications);
            if (IS("enabled") || IS("stale")) CHECK(!scans);
            if (IS("enabled")) CHECK(registration_recovery.front_pid==app.pid);
        }
    }
    if (copy_error || wrong_type) {
        copy_error=wrong_type=false;
        APPLICATION_FRONT_SWITCHED(&p,1);
        CHECK(!buf_len(g_window_manager.applications_to_refresh));
        CHECK(registered==1 && inserted==1 && notifications==1);
    }
    check_released();
    for (int i=1;i<4;++i) if (windows[i].ref) CFRelease(windows[i].ref);
    buf_free(g_window_manager.applications_to_refresh);
}
