// Local CoreFoundation values only. Every OS interaction, clock and wait is a stub.
#include <CoreFoundation/CoreFoundation.h>
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

struct application { unsigned psn; };
struct window { unsigned id; void *ref; struct application *application; };
static struct application app = { 3 };
static struct window window = { 4, &app, &app };
static const char *scenario;
#define IS(name) (!strcmp(scenario, name))
#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "%s: %s failed at %d\n", scenario, #expr, __LINE__); return 1; } } while (0)
#define MS UINT64_C(1000000)
#define TIME_FUNCTION ((void)0)
typedef int AXError;
enum { kAXErrorSuccess = 0, kAXFullscreenAttribute = 7 };
static uint64_t now, origin, activate_after, settle_after;
static int focused, writes, reads, waits, display_reads, active_reads;
static bool exiting, fake_modern = true;
static CFTypeRef invalid_value;
static uint64_t read_os_timer(void) { return now; }
static int fake_sleep(unsigned us)
{
    assert(us && us <= 100000 && ++waits <= 100);
    now += us * UINT64_C(1000);
    return 0;
}
#define usleep fake_sleep
#define workspace_is_macos_monterey() false
#define workspace_is_macos_ventura() false
#define workspace_is_macos_sonoma() false
#define workspace_is_macos_sequoia() false
#define workspace_is_macos_tahoe() false
#define workspace_is_macos_goldengate() fake_modern
static uint32_t window_display_id(uint32_t id)
{
    assert(id == window.id);
    ++display_reads;
    if (IS("legacy_missing")) return 0;
    return IS("legacy_late_display") && display_reads == 1 ? 0 : 71;
}
static bool display_manager_display_is_animating(uint32_t did)
{
    assert(did == 71);
    if (IS("legacy_slow")) now += 3001 * MS;
    return now < settle_after;
}
static uint64_t window_space(uint32_t id)
{
    assert(id == window.id);
    if (IS("no_space")) return 0;
    if (IS("slow_exit")) now += 3001 * MS;
    if (writes && exiting && now - origin < settle_after) return 12;
    return 11;
}
static bool space_is_user(uint64_t sid)
{
    // SLSSpaceGetType == 0 is ambiguous on failed lookup.
    if (IS("slow_space_type") && active_reads) now += 3001 * MS;
    return sid == 11 || !sid;
}
static uint64_t space_manager_active_space(void)
{
    ++active_reads;
    if (IS("slow_activation")) now += 3001 * MS;
    if (IS("clip_sleep") && active_reads == 1) now += 2975 * MS;
    if (IS("unknown_active")) return 0;
    return now - origin < activate_after ? 10 : 11;
}
static void window_manager_focus_window_with_raise(unsigned *psn, unsigned id, void *ref)
{
    assert(psn == &app.psn && id == window.id && ref == window.ref);
    ++focused;
}
static AXError fake_read(void *ref, int key, CFTypeRef *value)
{
    assert(ref == window.ref && key == kAXFullscreenAttribute && !*value);
    ++reads;
    if (IS("no_value")) return 0;
    if (IS("bad_type") || IS("initial_error") || (IS("transient_error") && reads == 2) ||
        (IS("wrong_ack_type") && writes)) {
        *value = CFRetain(invalid_value);
        return IS("bad_type") || IS("wrong_ack_type") ? 0 : -1;
    }
    if (IS("slow_ax") && writes) now += 3001 * MS;
    bool changed = writes && !IS("no_ack") && (!IS("late_exit") || now >= 5800 * MS);
    *value = CFRetain(exiting != changed ? kCFBooleanTrue : kCFBooleanFalse);
    return 0;
}
#define AXUIElementCopyAttributeValue fake_read
#define diag_ax_copy fake_read
static AXError diag_ax_set(void *ref, int key, CFTypeRef value)
{
    assert(ref == window.ref && key == kAXFullscreenAttribute && focused == 1);
    assert(value == (exiting ? kCFBooleanFalse : kCFBooleanTrue));
    ++writes;
    return IS("reject") ? -1 : 0;
}
#include "fullscreen.inc"

int main(int argc, char **argv)
{
    assert(argc == 2);
    scenario = argv[1];
    invalid_value = CFArrayCreateMutable(NULL, 0, NULL);
    if (IS("unknown_active") || IS("slow_exit") || IS("slow_space_type") ||
        IS("legacy_missing") || IS("legacy_slow")) {
        fake_modern = !IS("legacy_missing") && !IS("legacy_slow");
        CHECK(!window_manager_wait_for_native_fullscreen_transition(&window));
        CHECK(now >= 3000 * MS && !writes);
        if (IS("slow_exit")) CHECK(!active_reads);
    } else if (IS("legacy_late_display") || IS("legacy_animating")) {
        fake_modern = false;
        settle_after = 200 * MS;
        CHECK(window_manager_wait_for_native_fullscreen_transition(&window));
        CHECK(now == settle_after && !active_reads);
    } else {
        if (IS("wrap")) now = origin = UINT64_MAX - 50 * MS;
        if (IS("activate_boundary")) activate_after = 3000 * MS;
        if (IS("never_active") || IS("clip_sleep")) activate_after = UINT64_MAX;
        if (IS("enter") || IS("wrap")) activate_after = 200 * MS;
        if (IS("late_exit")) { exiting = true; activate_after = 2900 * MS; settle_after = 8700 * MS; }
        if (IS("exit_timeout")) { exiting = true; settle_after = UINT64_MAX; }
        bool ok = window_manager_toggle_window_native_fullscreen(&window);
        bool invalid = IS("bad_type") || IS("initial_error") || IS("no_value") || IS("no_space");
        bool inactive = IS("activate_boundary") || IS("slow_activation") || IS("never_active") || IS("clip_sleep");
        CHECK(writes == !(invalid || inactive));
        CHECK(focused == !invalid);
        CHECK(ok == (IS("enter") || IS("late_exit") || IS("transient_error") || IS("wrap")));
        if (IS("clip_sleep") || IS("never_active") || IS("activate_boundary") || IS("no_ack") ||
            IS("wrong_ack_type") || IS("exit_timeout"))
            CHECK(now == 3000 * MS);
        if (IS("late_exit")) CHECK(now == 8700 * MS);
        if (IS("enter") || IS("wrap")) CHECK(now - origin == 200 * MS);
        if (IS("reject")) CHECK(reads == 1 && waits == 0);
        if (IS("transient_error")) CHECK(reads == 3 && waits == 1);
    }
    CHECK(CFGetRetainCount(invalid_value) == 1);
    CFRelease(invalid_value);
}
