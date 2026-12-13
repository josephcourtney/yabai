#include <assert.h>
unsigned char __src_osax_payload[1], __src_osax_loader[1];
unsigned int __src_osax_payload_len, __src_osax_loader_len;
#include "manifest.m"

static void run(enum swap_fault scenario, int sides, enum space_op_error expected, int calls, int scheduled)
{
    struct space_manager *sm = &g_space_manager;
    struct window_manager *wm = &g_window_manager;
    struct window_node x = {0}, y = {0};
    struct view a = {.sid=left_sid,.root=&x,.uuid=CFSTR("a"),.insertion_point=1};
    struct view b = {.sid=right_sid,.root=&y,.uuid=CFSTR("b"),.insertion_point=2};
    fault = scenario;
    clock_ns = 1;
    submissions = probes = updates = flushes = reads = 0;
    wm->window_animation_duration = .25f;
    table_init(&sm->view,8,hash_view,compare_view);
    table_init(&wm->application,8,hash_wm,compare_wm);
    owner.reconcile_generation = 7;
    if (fault != STALE_REGISTRATION) table_add(&wm->application,&owner.pid,&owner);
    table_init(&wm->window,8,hash_wm,compare_wm);
    table_init(&wm->managed_window,8,hash_wm,compare_wm);
    table_add(&sm->view,&a.sid,&a);
    bool lazy = scenario == LAZY_SUCCESS || scenario == LAZY_TIMEOUT || scenario == LAZY_INVALIDATED;
    if (!lazy) table_add(&sm->view,&b.sid,&b);
    buf_push(sm->labels,((struct space_label){left_sid,"a"}));
    buf_push(sm->labels,((struct space_label){right_sid,"b"}));
    locations[1] = locations[3] = (sides&1) ? left_sid : 0;
    locations[2] = (sides&2) ? right_sid : 0;
    for (int i=0; i<3; ++i) {
        if (!locations[i+1]) continue;
        struct window *w = &clients[i];
        w->id = i+1;
        w->application = &owner;
        w->event_token = UINT64_C(0x100000000) | w->id;
        w->id_ptr = &w->id;
        table_add(&wm->window,&w->id,w);
        if (i==2) { w->flags = WINDOW_MINIMIZE; continue; }
        struct view *v = i==0 ? &a : &b;
        v->root->window_list[0] = w->id;
        v->root->window_count = 1;
        table_add(&wm->managed_window,&w->id,v);
    }
    enum space_op_error result = space_manager_swap_space_with_space_on_display(1,left_sid,2,right_sid);
    if (result!=expected || submissions!=calls || probes!=scheduled)
        fprintf(stderr,"scenario=%d sides=%d result=%d expected=%d calls=%d probes=%d\n", scenario,sides,result,expected,submissions,probes);
    assert(result==expected && submissions==calls && probes==scheduled);
    bool success = expected==SPACE_OP_ERROR_SUCCESS;
    uint64_t other_sid = success ? left_sid : right_sid;
    assert(a.sid==(success?right_sid:left_sid) && table_find(&sm->view,&a.sid)==&a);
    struct view *other = table_find(&sm->view,&other_sid);
    if (!lazy) assert(other == &b && b.sid == other_sid);
    else if (success) {
        assert(other && other->sid == other_sid && CFEqual(other->uuid,CFSTR("a")));
        assert(!other->root->window_count);
        free(other->root);
        free(other);
    } else assert(!other && sm->view.count == 1);
    assert(sm->labels[0].sid==a.sid && sm->labels[1].sid==other_sid);
    assert(CFEqual(a.uuid,success?CFSTR("b"):CFSTR("a")));
    assert(a.insertion_point==1 && b.insertion_point==2);
    assert(updates==2*success && flushes==(hidden?1:2)*success);
    assert(wm->window_animation_duration==.25f);
    if (sides&1) assert(window_manager_find_managed_window(wm,&clients[0])==&a);
    if (sides&2) assert(window_manager_find_managed_window(wm,&clients[1])==&b);
    if (lazy && success) CFRelease(a.uuid);
    buf_free(sm->labels);
    sm->labels=NULL;
    table_free(&wm->managed_window);
    table_free(&wm->window);
    table_free(&wm->application);
    table_free(&sm->view);
}

int main(void)
{
    run(SWAP_OK,3,SPACE_OP_ERROR_SUCCESS,2,0);
    run(SWAP_OK,2,SPACE_OP_ERROR_SUCCESS,1,0);
    run(SWAP_OK,1,SPACE_OP_ERROR_SUCCESS,1,0);
    run(SWAP_OK,0,SPACE_OP_ERROR_SUCCESS,0,0);
    hidden=true;
    run(SWAP_OK,3,SPACE_OP_ERROR_SUCCESS,2,0);
    run(NO_INVENTORY,3,SPACE_OP_ERROR_TRANSFER_REFUSED,0,0);
    run(DUPLICATE,3,SPACE_OP_ERROR_TRANSFER_REFUSED,0,0);
    run(MISSING_LEAF,3,SPACE_OP_ERROR_TRANSFER_REFUSED,0,0);
    run(REFUSE_FIRST,3,SPACE_OP_ERROR_TRANSFER_REFUSED,1,0);
    run(SUBSET,3,SPACE_OP_ERROR_TRANSFER_PARTIAL,1,1);
    run(LOST_FIRST,3,SPACE_OP_ERROR_TRANSFER_PENDING,1,1);
    run(REUSED,3,SPACE_OP_ERROR_TRANSFER_PARTIAL,1,1);
    run(VANISHED,3,SPACE_OP_ERROR_TRANSFER_PARTIAL,1,1);
    run(TIMEOUT,3,SPACE_OP_ERROR_TRANSFER_PENDING,1,1);
    run(CLEANUP,3,SPACE_OP_ERROR_TRANSFER_PARTIAL,1,1);
    run(REFUSE_SECOND,3,SPACE_OP_ERROR_TRANSFER_PARTIAL,2,1);
    run(LOST_SECOND,3,SPACE_OP_ERROR_TRANSFER_PARTIAL,2,1);
    run(RACE,3,SPACE_OP_ERROR_TRANSFER_PARTIAL,2,1);
    run(LATE_EXTRA,3,SPACE_OP_ERROR_TRANSFER_PARTIAL,2,1);
    run(SOURCE_DRIFT,3,SPACE_OP_ERROR_TRANSFER_REFUSED,0,0);
    run(STALE_REGISTRATION,3,SPACE_OP_ERROR_TRANSFER_REFUSED,0,0);
    run(NEW_GENERATION,3,SPACE_OP_ERROR_TRANSFER_PENDING,1,1);
    run(LATE_SECOND,3,SPACE_OP_ERROR_TRANSFER_PARTIAL,1,1);
    run(INVALIDATED_SECOND,3,SPACE_OP_ERROR_TRANSFER_PARTIAL,1,1);
    run(INVALIDATED_FINAL,3,SPACE_OP_ERROR_TRANSFER_PARTIAL,2,1);
    run(RETIRED_FINAL,3,SPACE_OP_ERROR_TRANSFER_PARTIAL,2,1);
    run(EXPIRED_FINAL,3,SPACE_OP_ERROR_TRANSFER_PARTIAL,2,1);
    run(BEFORE_BOUNDARY,3,SPACE_OP_ERROR_SUCCESS,2,0);
    run(FIRST_TIMEOUT,3,SPACE_OP_ERROR_TRANSFER_REFUSED,0,0);
    run(LAZY_SUCCESS,1,SPACE_OP_ERROR_SUCCESS,1,0);
    run(LAZY_TIMEOUT,1,SPACE_OP_ERROR_TRANSFER_PARTIAL,1,1);
    run(LAZY_INVALIDATED,1,SPACE_OP_ERROR_TRANSFER_PARTIAL,1,1);
}
