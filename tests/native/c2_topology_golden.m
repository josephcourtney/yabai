// Synthetic display and Space observations. No connection to WindowServer.
#import <Carbon/Carbon.h>
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

static const uint32_t main_id = UINT32_MAX - 6, aux_id = 73;
static uint64_t spaces[] = {UINT64_C(0x100000003), UINT64_C(0x200000003), UINT64_C(0x300000003)};
static bool primary(uint32_t did)
{
    assert(did == main_id || did == aux_id);
    return did == main_id;
}

static CFStringRef golden_display_uuid(uint32_t did)
{
    return CFRetain(primary(did) ? CFSTR("10000000-1111-2222-3333-444444444444") :
                                  CFSTR("20000000-1111-2222-3333-444444444444"));
}

static int golden_display_manager_display_id_arrangement(uint32_t did)
{
    return primary(did) ? 3 : 4;
}

static CGRect golden_CGDisplayBounds(uint32_t did)
{
    return primary(did) ? CGRectMake(-1440.25, -0.0, 1440, 900.5) : CGRectMake(0, 16.125, 1920, 1080);
}

static uint64_t *golden_display_space_list(uint32_t did, int *count)
{
    *count = primary(did) ? 2 : 1;
    return primary(did) ? spaces : spaces+2;
}

static int golden_space_manager_mission_control_index(uint64_t sid)
{
    for (int i=0; i<3; ++i) if (spaces[i] == sid) return 5+i;
    abort();
}

static uint32_t golden_space_display_id(uint64_t sid)
{
    return golden_space_manager_mission_control_index(sid) == 7 ? aux_id : main_id;
}

static uint32_t *golden_space_read_windows(uint64_t *ids, int n, int cid, int *count, bool minimized, bool *complete)
{
    assert(ids && n==1 && !cid);
    uint64_t sid = *ids;
    *complete = true;
    assert(minimized);
    static uint32_t bsp[] = {44, UINT32_C(0x80000000), 9, UINT32_MAX, 10};
    static uint32_t stack[] = {87, 5};
    switch (golden_space_manager_mission_control_index(sid)) {
        case 5: *count = 5; return bsp;
        case 6: *count = 2; return stack;
        default: *count = 0; return NULL;
    }
}

static bool golden_space_is_visible(uint64_t sid) { return golden_space_manager_mission_control_index(sid) != 6; }
static bool golden_space_is_fullscreen(uint64_t sid) { return golden_space_manager_mission_control_index(sid) == 7; }

unsigned char __src_osax_payload[1], __src_osax_loader[1];
unsigned int __src_osax_payload_len, __src_osax_loader_len;
#include "manifest.m"

static void emit_all(uint32_t did, struct view *view)
{
    unsigned limit = view ? 4096 : 128;
    for (unsigned mask=0; mask<limit; ++mask) {
        ts_reset();
        ts_json_failed = false;
        char *bytes = NULL;
        size_t length = 0;
        FILE *stream = open_memstream(&bytes,&length);
        assert(stream);
        if (view) view_serialize(stream,view,mask);
        else display_serialize(stream,did,mask);
        assert(fclose(stream) == 0 && !ts_json_failed && bytes && length);
        assert(fwrite(bytes,1,length,stdout) == length);
        putchar(0);
        free(bytes);
    }
}

int main(void)
{
    assert(ts_init(1024 * 1024));
    g_display_manager.current_display_id = main_id;
    g_space_manager.current_space_id = spaces[0];
    buf_push(g_display_manager.labels, ((struct display_label){main_id,"雪\n\"Main\"\\\001"}));
    buf_push(g_space_manager.labels, ((struct space_label){spaces[0],"Desk\tβ\\\"\037"}));
    buf_push(g_space_manager.labels, ((struct space_label){spaces[1],""}));

    // The inventory order is deliberately different from the leaf order.
    struct window_node root = {0};
    struct window_node first = {.parent=&root,.window_count=2,.window_list={10,9},.window_order={9,10}};
    struct window_node last = {.parent=&root,.window_count=2,.window_list={44,UINT32_MAX},.window_order={UINT32_MAX,44}};
    root.left = &first;
    root.right = &last;
    struct window_node stack = {.window_count=2,.window_list={87,5},.window_order={5,87}};
    struct window_node empty = {0};
    struct view views[] = {
        {.sid=spaces[0], .uuid=CFSTR("A0000000-1111-2222-3333-444444444444"), .layout=VIEW_BSP, .root=&root},
        {.sid=spaces[1], .uuid=CFSTR("B0000000-1111-2222-3333-444444444444"), .layout=VIEW_STACK, .root=&stack},
        {.sid=spaces[2], .uuid=CFSTR("C0000000-1111-2222-3333-444444444444"), .layout=VIEW_FLOAT, .root=&empty},
    };
    emit_all(main_id,NULL);
    emit_all(aux_id,NULL);
    for (int i=0; i<3; ++i) emit_all(0,views+i);
    buf_free(g_display_manager.labels);
    buf_free(g_space_manager.labels);
    return 0;
}
