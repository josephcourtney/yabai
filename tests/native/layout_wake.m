#include <assert.h>
#include <dispatch/dispatch.h>
static uint64_t virtual_ns = 5000000000, scheduled, fixture_sid = 0x100000002;
static uint64_t lookup_delay;
static int membership = 1;
static dispatch_block_t wake;
unsigned char __src_osax_payload[1], __src_osax_loader[1];
unsigned int __src_osax_payload_len, __src_osax_loader_len;
#include "manifest.m"

static void tick(void)
{
    assert(wake && scheduled);
    if (virtual_ns < scheduled) virtual_ns = scheduled;
    scheduled = 0;
    dispatch_block_t block = wake;
    wake = NULL;
    block();
    Block_release(block);
    struct event_queue_item item;
    assert(event_queue_pop(&g_event_loop.queue,&item));
    assert(item.type == LAYOUT_EFFECT_WAKE);
    EVENT_HANDLER_LAYOUT_EFFECT_WAKE(item.context,item.param1);
    if (diag_level() >= DIAG_STANDARD) diag_trigger(item.type);
}

static void complete(void)
{
    struct layout_effect_job *job = layout_effect_pending;
    assert(job);
    job->sampled = virtual_ns;
    job->observed = true;
    job->ax = job->cg = CGRectMake(10,20,400,300);
    EVENT_HANDLER_LAYOUT_EFFECT_RESULT(job,0);
    if (diag_level() >= DIAG_STANDARD) diag_trigger(LAYOUT_EFFECT_RESULT);
}

int main(int argc, char **argv)
{
    assert(argc==2);
    assert(event_queue_init(&g_event_loop.queue,g_event_loop.slots,EVENT_QUEUE_CAPACITY));
    g_event_loop.semaphore=dispatch_semaphore_create(0);
    table_init(&g_window_manager.window,8,hash_wm,compare_wm);
    table_init(&g_window_manager.managed_window,8,hash_wm,compare_wm);
    struct application app={.pid=123};
    bool fair=!strcmp(argv[1],"fair");
    unsigned size=fair ? 3 : 2;
    struct window windows[3]={0};
    struct view views[3]={0};
    struct window_node nodes[3]={0};
    diag_owner=true;
    diag_set_level(DIAG_STANDARD);
    for (unsigned i=0; i<size; ++i) {
        struct window *w=&windows[i];
        w->id=i+1;
        w->id_ptr=&w->id;
        w->event_token=(UINT64_C(1)<<32)|w->id;
        w->application=&app;
        w->ref=(AXUIElementRef)CFArrayCreateMutable(NULL,0,NULL);
        nodes[i]=(struct window_node){.area={10,20,400,300},.window_count=1,.window_list={w->id}};
        views[i]=(struct view){.layout=VIEW_BSP,.sid=fixture_sid,.root=&nodes[i]};
        table_add(&g_window_manager.window,&w->id,w);
        table_add(&g_window_manager.managed_window,&w->id,&views[i]);
        layout_effect_begin(w,CGRectMake(10,20,400,300));
        layout_effect_write(w,1,kAXErrorSuccess);
        layout_effect_end(w);
    }
    if (!strcmp(argv[1],"slow")) lookup_delay=LAYOUT_EFFECT_DEADLINE_NS;
    if (!strcmp(argv[1],"invalid")) windows[0].id_ptr=windows[1].id_ptr=NULL;
    diag_trigger(DAEMON_MESSAGE);
    if (!strcmp(argv[1],"off")) {
        diag_set_level(DIAG_OFF);
        tick();
        assert(!wake && !layout_effect_submitted);
    } else {
        unsigned ticks=0;
        bool stalled=!strcmp(argv[1],"stalled");
        while (wake) {
            assert(++ticks<=44);
            tick();
            if (!layout_effect_pending || stalled) continue;
            if (fair && layout_effect_submitted<=size)
                assert(layout_effect_pending->wid==layout_effect_submitted);
            if (!strcmp(argv[1],"ambiguous")) membership=2;
            if (!strcmp(argv[1],"missing")) membership=0;
            if (!strcmp(argv[1],"replaced")) {
                struct window *replacement=&windows[layout_effect_pending->wid-1];
                ++replacement->event_token;
                replacement->layout_effect=(struct window_layout_effect){0};
            }
            complete();
        }
        if (stalled) complete();
        if (!strcmp(argv[1],"slow")) {
            assert(layout_effect_unobservable==2 && !layout_effect_submitted);
        } else if (!strcmp(argv[1],"quiet") || !strcmp(argv[1],"fair")) {
            assert(layout_effect_matched==size && layout_effect_submitted==2*size);
            assert(virtual_ns < UINT64_C(7000000000));
        } else if (stalled) {
            assert(layout_effect_unobservable==2 && layout_effect_submitted==1 && !layout_effect_matched);
        } else assert(layout_effect_stale==2 && !layout_effect_matched);
    }
    assert(!layout_effect_pending);
    for (unsigned i=0; i<size; ++i) {
        assert(CFGetRetainCount(windows[i].ref)==1);
        CFRelease(windows[i].ref);
    }
    if (layout_effect_worker) dispatch_release(layout_effect_worker);
    dispatch_release(g_event_loop.semaphore);
    table_free(&g_window_manager.window);
    table_free(&g_window_manager.managed_window);
}
