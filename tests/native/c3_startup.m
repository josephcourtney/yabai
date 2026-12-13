#include <assert.h>
static unsigned insertions, mappings, writes, layers;
unsigned char __src_osax_payload[1], __src_osax_loader[1];
unsigned int __src_osax_payload_len, __src_osax_loader_len;
#include "manifest.m"

static void effects(unsigned expected, struct window *w)
{
    assert(insertions == expected && mappings == expected);
    assert(layers == expected && writes == expected);
    assert(!!window_manager_find_managed_window(&g_window_manager,w) == !!expected);
}

int main(int argc, char **argv)
{
    assert(argc == 3 || argc == 5);
    bool expected = !strcmp(argv[2],"on");
    bool setting = !expected;
    bool found = read_config_manage_setting(argv[1],strlen(argv[1])+1,&setting);
    assert(found == !!strcmp(argv[2],"none"));
    assert(setting == (found ? expected : !expected));
    if (argc == 3) return 0;

    assert(ts_init(1024*1024));
    struct window_manager *wm = &g_window_manager;
    struct space_manager *sm = &g_space_manager;
    struct application app = {.pid=15,.name="fixture"};
    struct window w = {.id=17,.is_root=true,.application=&app,.role=kAXWindowRole,
        .subrole=kAXStandardWindowSubrole,.flags=WINDOW_MOVABLE|WINDOW_RESIZABLE,
        .frame=CGRectMake(20,20,700,600)};
    w.id_ptr = &w.id;
    struct window_node root = {0};
    struct view view = {.root=&root,.sid=42,.layout=VIEW_FLOAT};
    table_init(&wm->window,8,hash_wm,compare_wm);
    table_init(&wm->managed_window,8,hash_wm,compare_wm);
    table_init(&wm->window_lost_focused_event,8,hash_wm,compare_wm);
    table_init(&sm->view,8,hash_view,compare_view);
    table_add(&sm->view,&view.sid,&view);
    bool wrong = !strcmp(argv[4],"wrong_bootstrap");
    bool override = !strcmp(argv[4],"override");
    bool off_first = !strcmp(argv[4],"off_first");
    bool delayed = !strcmp(argv[4],"delayed");
    enum view_type layout = !strcmp(argv[3],"bsp") ? VIEW_BSP : VIEW_STACK;
    wm->manage = wrong || setting;
    if (override) window_set_rule_flag(&w,WINDOW_RULE_MANAGED);
    if (delayed) space_manager_set_layout_for_all_spaces(sm,layout);
    enum admission_cause cause = delayed ? ADMISSION_DELAYED_STARTUP : ADMISSION_INITIAL;
    assert(window_manager_register_window(sm,wm,&w,cause)==&w);
    if (delayed) assert(!admission_place(&w,0,0,true));
    effects(0,&w);
    if (off_first) window_manager_set_manage_enabled(sm,wm,false);
    space_manager_set_layout_for_all_spaces(sm,layout);
    assert(view.layout == layout);
    effects(wrong || override || setting,&w);
    if (!off_first) window_manager_set_manage_enabled(sm,wm,setting);
    if (wrong) {
        // A final-state-only check would miss the earlier placement and write.
        assert(!window_manager_find_managed_window(wm,&w) && !root.window_count);
        assert(insertions==1 && mappings==1 && writes==1 && layers==2);
    } else {
        effects(override || setting,&w);
        space_manager_set_layout_for_all_spaces(sm,layout);
        effects(override || setting ? 2 : 0,&w);
    }
    table_free(&sm->view);
    table_free(&wm->window_lost_focused_event);
    table_free(&wm->managed_window);
    table_free(&wm->window);
}
