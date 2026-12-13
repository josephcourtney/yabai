#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

enum { WINDOW_STICKY = 1, WINDOW_MINIMIZE = 2 };
struct application { int psn; bool is_hidden; };
struct window {
    struct application *application;
    uint32_t id;
    uint32_t *volatile id_ptr;
    void *ref;
    bool is_eligible;
    int flags;
};
typedef int CGPoint;
typedef const char *CFStringRef;

static struct application apps[66];
static struct window windows[66];
static int memberships[66];
static uint64_t spaces[66][2];
static uint32_t ids[66];
static int count, g_connection, g_window_manager;
static int probes, raised, centered, warped, menu, releases, reads;
static uint32_t target_id, active_display, home_display;
static uint64_t active_space;
static bool complete, in_mc, race, destroyed, lost_uuid;

static bool space_window_inventory(uint64_t sid, uint32_t **list, int *length)
{
    assert(sid == 13);
    *list = ids;
    *length = count;
    return complete;
}
static struct window *window_manager_find_window(int *manager, uint32_t id)
{
    assert(manager == &g_window_manager);
    return id && id <= 66 ? &windows[id - 1] : NULL;
}
static bool window_check_flag(struct window *w, int bit) { return w->flags & bit; }
static uint64_t *window_space_list(uint32_t id, int *n)
{
    ++probes;
    if (destroyed) windows[id - 1].id_ptr = NULL;
    *n = memberships[id - 1];
    return *n ? spaces[id - 1] : NULL;
}
static bool mission_control_is_active(void) { return in_mc; }
static uint64_t display_space_id(uint32_t did)
{
    assert(did == 7);
    ++reads;
    return race && reads >= 2 ? 99 : 13;
}
static uint32_t space_display_id(uint64_t sid) { assert(sid == 13); return home_display; }
static uint64_t space_manager_active_space(void) { return active_space; }
static uint32_t display_manager_active_display_id(void) { return active_display; }
static CFStringRef display_uuid(uint32_t did) { assert(did == 7); return lost_uuid ? NULL : "fixture"; }
static void SLSSetActiveMenuBarDisplayIdentifier(int cid, CFStringRef uuid, CFStringRef repeat)
{
    assert(cid == g_connection && uuid && uuid == repeat);
    ++menu;
}
static void CFRelease(CFStringRef uuid) { assert(uuid); ++releases; }
static void window_manager_focus_window_with_raise(int *psn, uint32_t id, void *ref)
{
    assert(psn == &apps[id - 1].psn && ref == &windows[id - 1]);
    target_id = id;
    ++raised;
}
static void window_manager_center_mouse(int *manager, struct window *w)
{
    assert(manager == &g_window_manager && w->id == target_id);
    ++centered;
}
static CGPoint display_center(uint32_t did) { assert(did == 7); return 54; }
static void CGWarpMouseCursorPosition(CGPoint point) { assert(point == 54); ++warped; }
#define debug(...) ((void)0)
#include "display_focus.inc"

static void reset(int length)
{
    count = length;
    for (int i = 0; i < count; ++i) {
        ids[i] = i + 1;
        apps[i].is_hidden = false;
        windows[i] = (struct window){ &apps[i], ids[i], &windows[i].id, &windows[i], true, 0 };
        memberships[i] = 1;
        spaces[i][0] = 13;
        spaces[i][1] = 14;
    }
    complete = true;
    in_mc = race = destroyed = lost_uuid = false;
    home_display = active_display = 7;
    active_space = 13;
    raised = centered = warped = menu = releases = probes = reads = target_id = 0;
}

static void refused(void)
{
    assert(!display_manager_focus_display(7, 13));
    assert(!raised && !centered && !warped && !menu && !releases);
}

int main(void)
{
    reset(11);
    ids[0] = 100;
    windows[1].is_eligible = false;
    windows[2].flags = WINDOW_STICKY;
    windows[3].flags = WINDOW_MINIMIZE;
    apps[4].is_hidden = true;
    windows[5].id_ptr = NULL;
    memberships[6] = 2;
    spaces[7][0] = 9;
    memberships[8] = 0;
    assert(display_manager_focus_display(7, 13));
    assert(target_id == 10 && probes == 4 && raised == 1 && centered == 1);
    assert(!warped && menu == 1 && releases == 1);

    reset(1);
    windows[0].flags = WINDOW_STICKY;
    assert(display_manager_focus_display(7, 13));
    assert(!raised && !centered && !probes && warped == 1 && menu == 1);

    reset(0);
    assert(display_manager_focus_display(7, 13));
    assert(warped == 1 && menu == 1 && !raised);
    reset(0);
    active_space = 8;
    assert(!display_manager_focus_display(7, 13));
    reset(0);
    active_display = 8;
    assert(!display_manager_focus_display(7, 13));

    reset(1);
    assert(!display_manager_focus_display(0, 13));
    assert(!display_manager_focus_display(7, 0));
    assert(!display_manager_focus_display(7, 12));
    assert(!raised && !warped && !menu);
    reset(1); complete = false; refused();
    reset(1); memberships[0] = 0; refused();
    reset(1); home_display = 8; refused();
    reset(1); race = true; refused();
    reset(1); destroyed = true; refused();
    reset(1); in_mc = true; refused();
    reset(65);
    for (int i = 0; i < 64; ++i) memberships[i] = 2;
    refused();
    assert(probes == 64);
    reset(0);
    lost_uuid = true;
    display_manager_set_active_display_id(7);
    assert(!menu && !releases);
}
