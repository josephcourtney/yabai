// Only local CF values and in-memory yabai data reach the formatter.
#import <Carbon/Carbon.h>
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdbool.h>

static const uint32_t tracked = UINT32_MAX - 7, other = UINT32_C(0x80000000);
static const uint64_t home = UINT64_C(0x100000003), away = UINT64_C(0x200000003);
static bool is_ax(uint32_t id)
{
    assert(id == tracked || id == other);
    return id == tracked;
}
static CGError golden_SLSGetWindowOwner(int cid, uint32_t wid, int *conn)
{
    assert(!cid && wid == other);
    *conn = 45;
    return kCGErrorSuccess;
}
static CGError golden_SLSConnectionGetPID(int conn, pid_t *pid)
{
    assert(conn == 45);
    *pid = 202;
    return kCGErrorSuccess;
}
static int golden_proc_name(int pid, void *buffer, uint32_t size)
{
    assert(pid == 202);
    return snprintf(buffer, size, "Helper \\ 雪");
}
static CGError golden_SLSGetWindowBounds(int cid, uint32_t wid, CGRect *frame)
{
    assert(!cid && wid == other);
    *frame = CGRectMake(-0.0, 21.25, 0.0, 768.875);
    return kCGErrorSuccess;
}
static int failure;
static CGError golden_SLSCopyWindowProperty(int cid, uint32_t wid, CFStringRef key, CFTypeRef *value)
{
    assert(!cid && wid == other && CFEqual(key, CFSTR("kCGSWindowTitle")));
    if (failure==1) { *value = CFRetain(kCFBooleanTrue); return kCGErrorSuccess; }
    if (failure==2) return kCGErrorFailure;
    *value = CFRetain(CFSTR("Aux \t\"β\""));
    return kCGErrorSuccess;
}
static CGError golden_SLSWindowIsOrderedIn(int cid, uint32_t wid, uint8_t *ordered)
{
    assert(!cid && wid == tracked);
    if (failure==3) return kCGErrorFailure;
    *ordered = 1;
    return kCGErrorSuccess;
}
static bool golden_window_read_properties(uint32_t id, uint32_t *parent, int *level)
{
    assert(parent || level);
    if (parent) { assert(id == other); *parent = 11; }
    if (level) *level = is_ax(id) ? -2 : 0;
    return true;
}
static uint64_t golden_window_space(uint32_t id) { return is_ax(id) ? home : away; }
static uint32_t golden_space_display_id(uint64_t sid) { assert(sid == home || sid == away); return sid == home ? 17 : 18; }
static int golden_display_manager_display_id_arrangement(uint32_t did) { assert(did == 17 || did == 18); return did - 16; }
static int golden_space_manager_mission_control_index(uint64_t sid) { assert(sid == home || sid == away); return sid == home ? 5 : 9; }
static bool golden_space_is_fullscreen(uint64_t sid) { assert(sid == away); return true; }
static bool golden_space_is_visible(uint64_t sid) { assert(sid == home); return true; }
static int golden_window_sub_level(uint32_t id) { return is_ax(id) ? 3 : -27; }
static float golden_window_opacity(uint32_t id) { return is_ax(id) ? .78125f : .125f; }
static bool golden_window_shadow(uint32_t id) { return is_ax(id); }
static bool golden_window_is_sticky(uint32_t id) { return !is_ax(id); }

unsigned char __src_osax_payload[1], __src_osax_loader[1];
unsigned int __src_osax_payload_len, __src_osax_loader_len;
#include "manifest.m"

static void emit(struct window *w, uint64_t mask)
{
    ts_reset();
    ts_json_failed = false;
    char *bytes = NULL;
    size_t length = 0;
    FILE *stream = open_memstream(&bytes, &length);
    assert(stream);
    if (w) window_serialize(stream, w, mask);
    else window_nonax_serialize(stream, other, mask);
    assert(fclose(stream) == 0 && !ts_json_failed && bytes && length);
    assert(fwrite(bytes, 1, length, stdout) == length);
    putchar(0);
    free(bytes);
}

int main(void)
{
    assert(ts_init(1024 * 1024));
    g_layer_below_window_level = -2;
    g_layer_normal_window_level = 0;
    g_layer_above_window_level = 3;
    struct application app = {.pid=101, .name="A \"雪\""};
    struct window w = {.application=&app, .id=tracked, .is_root=true,
        .role=CFSTR("AX\"Window"), .subrole=CFSTR("AX\\Main"), .title=CFSTR("T\nα\001"),
        .scratchpad="pad\r1", .frame=CGRectMake(-12.875, 0.25, 1234.5, 600),
        .flags=WINDOW_MOVABLE | WINDOW_RESIZABLE};
    struct window_node root = {.split=SPLIT_X}, parent = {.parent=&root,.split=SPLIT_Y};
    struct window_node left = {.parent=&root, .window_count=1, .window_list={1}};
    struct window_node side = {.parent=&parent, .window_count=1, .window_list={2}};
    struct window_node leaf = {.parent=&parent, .zoom=&parent, .window_count=2,
        .window_list={33,tracked}, .window_order={tracked,33}};
    root.left=&left;
    root.right=&parent;
    parent.left=&side;
    parent.right=&leaf;
    struct view v = {.sid=home, .layout=VIEW_BSP, .root=&root};
    table_init(&g_window_manager.managed_window, 8, hash_wm, compare_wm);
    table_add(&g_window_manager.managed_window, &w.id, &v);
    g_window_manager.focused_window_id = tracked;
    g_mouse_state.window = &w;

    for (int i=0; i<2; ++i) {
        struct window *row = i ? NULL : &w;
        emit(row, 0);
        emit(row, (UINT64_C(1)<<33)-1);
        for (unsigned bit=0; bit<33; ++bit) emit(row, UINT64_C(1)<<bit);
        emit(row, WINDOW_PROPERTY_ID | WINDOW_PROPERTY_FRAME | WINDOW_PROPERTY_IS_GRABBED);
        emit(row, WINDOW_PROPERTY_TITLE | WINDOW_PROPERTY_LAYER | WINDOW_PROPERTY_IS_VISIBLE);
    }
    // Invert cached flags and use a different zoom to discriminate defaults.
    app.is_hidden = true;
    w.flags = WINDOW_FULLSCREEN | WINDOW_MINIMIZE | WINDOW_FLOAT | WINDOW_STICKY;
    leaf.zoom = &root;
    g_window_manager.focused_window_id = 0;
    g_mouse_state.window = NULL;
    emit(&w, 0);
    for (failure=1;failure<=3;++failure) {
        ts_json_failed=false;
        if (failure==3) window_serialize(stderr,&w,WINDOW_PROPERTY_IS_VISIBLE);
        else window_nonax_serialize(stderr,other,WINDOW_PROPERTY_TITLE);
        assert(ts_json_failed);
    }
    ts_json_failed=false;
    w.title=CFSTR("bad\0title");
    window_serialize(stderr,&w,WINDOW_PROPERTY_TITLE);
    assert(ts_json_failed);
    table_free(&g_window_manager.managed_window);
    return 0;
}
