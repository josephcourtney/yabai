// Local CF membership arrays and memory-only SA transport.
#import <Carbon/Carbon.h>
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>

const uint64_t source_sid = UINT64_C(0x100000011), target_sid = UINT64_C(0x200000011);
static const uint32_t first_id = UINT32_MAX - 42;
static uint64_t locations[4];
static unsigned probes, layers, animations, focuses, fronts, handshakes, writes, moves, setups, cleanups;
static bool swap, warp, stack, floating, sticky;
static int unsticks, orders, finder;
static bool test_unstick(uint32_t, bool);
static bool test_order(uint32_t, int, uint32_t);
static const char *mode;
#define CASE(s) (!strcmp(mode,s))
static struct window *sibling, *moving;
static struct view *source_view, *target_view;
static uint64_t clock_ns = 100;
static unsigned observations, new_views;
static bool withdrawn;
static struct view *test_new_view(uint64_t sid);
static bool test_owner(uint32_t id, pid_t pid);
static uint64_t test_now(void);
static struct window *test_focus_candidate(void);
static void test_focus(void);
uint32_t test_display(uint64_t);
static CFArrayRef test_membership(int, int, CFArrayRef);
static bool test_workaround(void);
static CGError test_front(int, uint64_t, ProcessSerialNumber);
static CGError test_compat(int, uint64_t, int);
static CGError test_move(int, uint32_t *, int, int);
static void test_direct(int, CFArrayRef, uint64_t);
static bool test_scripting_addition_request_handshake_until(char *, uint32_t *, uint64_t);
#define test_scripting_addition_connect(d) 31
#define test_shutdown(fd,how) assert((fd)==31)
#define test_socket_close(fd) assert((fd)==31)
#define test_ipc_recv(fd,ptr,size,d) 0
#define test_finder(...) (++finder)
static bool test_ipc_write_exact(int, const unsigned char *, size_t, uint64_t);
static bool test_ipc_read_exact(int, unsigned char *, int, uint64_t);
unsigned char __src_osax_payload[1], __src_osax_loader[1];
unsigned int __src_osax_payload_len, __src_osax_loader_len;
#include "manifest.m"

static uint64_t test_now(void) { return clock_ns; }

static bool test_owner(uint32_t id, pid_t pid)
{
    if (CASE("warp-before-owner") && id == first_id+2) return false;
    if (CASE("warp-rank-owner") && id == first_id+1) return false;
    if (CASE("stack-anchor-owner") && id == first_id+2 && moves) return false;
    if (CASE("unstick-before-owner") && id == first_id) return false;
    assert(id - first_id < (swap || warp || stack ? 4 : 2) && pid == (id == first_id+3 ? 813 : 812));
    if (CASE("swap-pre-owner") && id == first_id+3) return false;
    if (CASE("swap-one-owner") && id == first_id+1 && moves) return false;
    if (CASE("swap-end-owner") && id == first_id+3 && moves == 2) return false;
    return !CASE("before-owner") && !(CASE("owner") && moves);
}

static bool test_unstick(uint32_t id, bool state)
{
    assert(sticky && !state && id == first_id && !unsticks && !moves && window_check_flag(moving,WINDOW_FLOAT));
    ++unsticks;
    if (CASE("unstick-expired")) clock_ns += UINT64_C(3000000000);
    if (CASE("unstick-budget")) clock_ns += UINT64_C(1500000000);
    if (CASE("unstick-dead")) moving->id_ptr = NULL;
    if (CASE("unstick-anchor")) locations[2] = source_sid;
    return !CASE("unstick-failed");
}

static bool test_order(uint32_t id, int order, uint32_t other)
{
    assert(stack && id == first_id && order == 1 && other == first_id+2);
    ++orders;
    return true;
}

static struct view *test_new_view(uint64_t sid)
{
    assert(CASE("lazy") && sid == target_sid && moves == 1 && !new_views);
    ++new_views;
    return target_view;
}

static void test_focus(void)
{
    ++focuses;
    if (CASE("warp-focus-expired")) clock_ns += UINT64_C(3000000000);
    if (CASE("warp-focus-anchor")) locations[2] = source_sid;
    if (CASE("warp-focus-dead")) moving->id_ptr = NULL;
}

static struct window *test_focus_candidate(void)
{
    if (CASE("warp-no-candidate")) return NULL;
    if (CASE("warp-rank-expired")) clock_ns += UINT64_C(3000000000);
    if (CASE("warp-rank-focus")) g_window_manager.focused_window_id = sibling->id;
    if (CASE("warp-rank-dead")) sibling->id_ptr = NULL;
    if (CASE("warp-rank-space")) locations[1] = target_sid;
    if (CASE("warp-rank-anchor")) locations[2] = source_sid;
    if (CASE("warp-rank-moving")) locations[0] = source_sid;
    if (CASE("dead-candidate")) sibling->id_ptr = NULL;
    if (CASE("late-rank")) clock_ns += UINT64_C(3000000000);
    if (CASE("destroyed-rank")) moving->id_ptr = NULL;
    return sibling;
}

uint32_t test_display(uint64_t sid)
{
    if (sid == target_sid && CASE("stack-display") && moves) return 4;
    if (sid == source_sid && CASE("swap-one-display") && moves) return 3;
    if (sid == target_sid && CASE("swap-end-display") && moves == 2) return 4;
    if (sid == source_sid) return CASE("source-display") && moves ? 3 : 1;
    if (sid == target_sid && CASE("target-display") && moves) return 3;
    if (sid != target_sid || withdrawn) return 0;
    if ((CASE("withdrawn") || CASE("swap-withdrawn-first")) && moves) return 0;
    if (CASE("swap-withdrawn") && moves == 2) return 0;
    return 2;
}

static uint32_t decode(CFArrayRef ids, int index)
{
    int32_t value;
    assert(CFNumberGetValue(CFArrayGetValueAtIndex(ids,index), kCFNumberSInt32Type, &value));
    return (uint32_t)value;
}

static CFArrayRef test_membership(int cid, int selector, CFArrayRef ids)
{
    assert(!cid && selector == 7 && CFArrayGetCount(ids) == 1);
    uint32_t i = decode(ids, 0) - first_id;
    assert(i < 4);
    if (!i && CASE("float-empty")) return (CFArrayRef)[@[] retain];
    if (!i && CASE("unstick-before-invalid")) return NULL;
    if (!i && sticky && (!unsticks || CASE("unstick-multi")))
        return (CFArrayRef)[@[@(source_sid), @(target_sid)] retain];
    if (i == 2 && CASE("warp-before-token")) ++moving->event_token;
    if (!i && CASE("warp-rank-token") && moves) ++sibling->event_token;
    if (i == 1 && moves == 2 && CASE("swap-end-late-token")) ++moving[3].event_token;
    if (i == 1 && moves == 1 && CASE("swap-one-drift")) locations[3] = source_sid;
    if (i == 3) {
        if (CASE("swap-pre-expired")) clock_ns += UINT64_C(3000000000);
        if (CASE("swap-pre-token")) ++sibling->event_token;
        if (CASE("swap-one-retired") && moves) source_view->retirement_token = 1;
        if (CASE("swap-end-token") && moves == 2) ++sibling->event_token;
    }
    if (!i) {
        ++observations;
        if (CASE("before-deadline")) clock_ns += UINT64_C(3000000000);
        if (CASE("before-reused")) ++moving->event_token;
        if (CASE("before-membership") && observations == 2) locations[i] = target_sid;
        if (CASE("late-membership") && moves) moving->id_ptr = NULL;
        if (CASE("withdrawn-readback") && moves) withdrawn = true;
        if (CASE("reused-candidate") && moves) ++sibling->event_token;
    }
    if (CASE("empty")) return (CFArrayRef)[@[] retain];
    if (CASE("sticky")) return (CFArrayRef)[@[@(source_sid), @(target_sid)] retain];
    if (CASE("duplicate")) return (CFArrayRef)[@[@(source_sid), @(source_sid)] retain];
    if (CASE("fractional")) return (CFArrayRef)[@[@(source_sid + 0.25)] retain];
    if (CASE("bad-readback") && moves) return (CFArrayRef)[@[@(target_sid), [NSNull null]] retain];
    if (CASE("swap-missing") && i == 1) return NULL;
    return (CFArrayRef)[@[@(locations[i])] retain];
}

static void apply(uint64_t sid, const uint32_t *ids, unsigned n)
{
    assert(!fronts && !focuses && !layers && !animations);
    assert(sid == (moves ? source_sid : target_sid));
    assert(n == (swap ? 2 : 1) && moves < (swap ? 2 : 1));
    for (unsigned i=0; i<n; ++i) {
        unsigned index = moves*2+i;
        assert(ids[i] == first_id + index);
        if (CASE("delayed") || CASE("lost-delayed") ||
            (CASE("swap-first") && index==1) || (CASE("swap-second") && index==3)) continue;
        locations[index]=sid;
    }
    if (CASE("swap-regress") && moves) locations[0]=source_sid;
    if (CASE("warp-epoch")) ++diag_epoch;
    if (CASE("stack-expired")) clock_ns += UINT64_C(3000000000);
    if (CASE("unstick-budget")) clock_ns += UINT64_C(1500000000);
    if (CASE("stack-anchor")) locations[2] = source_sid;
    if (CASE("stack-anchor-token")) ++moving[2].event_token;
    if (CASE("stack-moving")) moving->id_ptr = NULL;
    if (CASE("swap-one-app")) ++moving[3].application->reconcile_generation;
    if (CASE("swap-one-dead")) moving[3].id_ptr = NULL;
    if (CASE("swap-one-epoch")) ++diag_epoch;
    if (CASE("swap-one-expired")) clock_ns += UINT64_C(3000000000);
    if (CASE("swap-one-regressed")) --clock_ns;
    if (CASE("swap-end-expired") || CASE("swap-inside"))
        clock_ns += UINT64_C(1500000000) - (moves && CASE("swap-inside"));
    if (CASE("swap-end-mission") && moves) ++g_mission_control_reconcile_generation;
    if (CASE("swap-end-replaced") && moves) target_view->uuid = CFSTR("changed");
    if (CASE("swap-end-registration") && moves) table_remove(&g_window_manager.application,&moving[3].application->pid);
    if (CASE("retired")) table_remove(&g_window_manager.application,&moving->application->pid);
    if (CASE("generation")) ++moving->application->reconcile_generation;
    if (CASE("destroyed")) moving->id_ptr = NULL;
    if (CASE("reused")) ++moving->event_token;
    if (CASE("source-retired")) source_view->retirement_token = 1;
    if (CASE("target-retired")) target_view->retirement_token = 1;
    if (CASE("source-replaced")) source_view->uuid = CFSTR("changed");
    if (CASE("target-replaced")) target_view->uuid = CFSTR("changed");
    if (CASE("epoch")) ++diag_epoch;
    if (CASE("mission")) ++g_mission_control_reconcile_generation;
    if (CASE("expired") || CASE("lazy-expired")) clock_ns += UINT64_C(3000000000);
    if (CASE("inside")) clock_ns += UINT64_C(2999999999);
    if (CASE("regressed")) --clock_ns;
    ++moves;
}

static bool test_workaround(void) { return !CASE("direct"); }

static bool test_scripting_addition_request_handshake_until(char *version, uint32_t *mask, uint64_t deadline)
{
    assert(deadline);
    ++handshakes;
    if (CASE("cleanup") || CASE("swap-cleanup")) return false;
    strcpy(version, OSAX_VERSION);
    *mask=OSAX_ATTRIB_PLATFORM;
    return true;
}

static bool test_ipc_write_exact(int fd, const unsigned char *bytes, size_t length, uint64_t deadline)
{
    assert(fd==31 && deadline && length>=21 && bytes[2]==SA_OPCODE_ENVELOPE && bytes[3]==SA_WIRE_REVISION);
    assert(bytes[4]==SA_OPCODE_WINDOW_LIST_TO_SPACE);
    uint32_t ids[2], n=sa_u32(bytes+13);
    assert(n<=2 && length==17+4*n);
    memcpy(ids,bytes+17,n*sizeof(*ids));
    ++writes;
    apply(sa_u64(bytes+5),ids,n);
    return true;
}

static bool test_ipc_read_exact(int fd, unsigned char *ack, int length, uint64_t deadline)
{
    assert(fd==31 && deadline && length==1);
    *ack=SA_ACK_ACCEPTED;
    return !CASE("lost-ack") && !CASE("lost-delayed") && !CASE("swap-lost");
}

static void test_direct(int cid, CFArrayRef list, uint64_t sid)
{
    assert(!cid && CASE("direct") && CFArrayGetCount(list)==1);
    uint32_t wid=decode(list,0);
    apply(sid,&wid,1);
}
static CGError test_compat(int cid, uint64_t sid, int workspace)
{
    assert(!cid && sid==target_sid);
    if (workspace) { ++setups; return kCGErrorSuccess; }
    ++cleanups;
    return kCGErrorFailure;
}
static CGError test_move(int cid, uint32_t *ids, int n, int workspace)
{
    assert(!cid && workspace && setups==1 && !cleanups);
    apply(target_sid,ids,n);
    return kCGErrorSuccess;
}
static CGError test_front(int cid, uint64_t sid, ProcessSerialNumber psn)
{
    assert(!cid && sid==target_sid && psn.lowLongOfPSN==9);
    ++fronts;
    return kCGErrorSuccess;
}

#define CHECK(test) do { if (!(test)) { fprintf(stderr,"%s line %d: %s\n",mode,__LINE__,#test); return 1; } } while (0)
static int exercise(void)
{
    assert(ts_init(1024*1024));
    struct window_manager *wm=&g_window_manager;
    struct space_manager *sm=&g_space_manager;
    table_init(&sm->view,8,hash_view,compare_view);
    table_init(&wm->window,8,hash_wm,compare_wm);
    table_init(&wm->managed_window,8,hash_wm,compare_wm);
    struct window_node roots[2]={0};
    struct view a={.sid=source_sid,.layout=VIEW_BSP,.root=&roots[0]};
    struct view b={.sid=target_sid,.layout=VIEW_BSP,.root=&roots[1]};
    table_add(&sm->view,&a.sid,&a);
    sm->layout = VIEW_BSP;
    if (!CASE("lazy") && !CASE("lazy-expired")) table_add(&sm->view,&b.sid,&b);
    buf_push(sm->labels, ((struct space_label){source_sid, "source"}));
    buf_push(sm->labels, ((struct space_label){target_sid, "destination"}));
    source_view = &a;
    target_view = &b;
    a.uuid = CFSTR("source");
    b.uuid = CFSTR("target");
    if (CASE("before-source")) a.retirement_token = 1;
    if (CASE("before-target")) b.retirement_token = 1;
    struct application app={.psn.lowLongOfPSN=9,.pid=812,.reconcile_generation=11};
    table_init(&wm->application,8,hash_wm,compare_wm);
    if (!CASE("before-registration") && !CASE("before-same")) table_add(&wm->application,&app.pid,&app);
    struct window w[4]={0};
    sibling=&w[1];
    moving=&w[0];
    swap=!strncmp(mode,"swap",4);
    warp=!strncmp(mode,"warp",4);
    sticky=!strncmp(mode,"unstick",7);
    floating=sticky || !strncmp(mode,"float",5);
    stack=floating || !strncmp(mode,"stack",5);
    struct application peer={.pid=813,.reconcile_generation=21};
    if (swap) table_add(&wm->application,&peer.pid,&peer);
    for (unsigned i=0;i<(swap ? 4 : warp || stack ? 3 : 2);++i) {
        struct view *v=i<2?&a:&b;
        unsigned j=(CASE("unmapped-rule") || floating) ? 0 : i%2;
        locations[i]=v->sid;
        w[i].id=first_id+i;
        w[i].id_ptr=&w[i].id;
        w[i].event_token=UINT64_C(0x400000000)|w[i].id;
        w[i].application=i==3?&peer:&app;
        table_add(&wm->window,&w[i].id,&w[i]);
        if (!i && floating) {
            w->flags = WINDOW_FLOAT | (sticky ? WINDOW_STICKY : 0);
            w->sticky_requested = sticky;
            w->float_origin = FLOAT_USER;
            if (CASE("float-local") || CASE("unstick-local")) locations[0] = target_sid;
            continue;
        }
        if (CASE("unmapped-rule") && !i) continue;
        v->root->window_list[j]=v->root->window_order[j]=w[i].id;
        ++v->root->window_count;
        assert(window_manager_add_managed_window(wm,&w[i],v));
    }
    if (CASE("full")) {
        b.layout=VIEW_STACK;
        b.root->window_count=NODE_MAX_WINDOW_COUNT;
        for (int i=0;i<NODE_MAX_WINDOW_COUNT;++i) b.root->window_list[i]=b.root->window_order[i]=i+1;
    }
    a.insertion_point=CASE("unmapped-rule") ? w[1].id : w[0].id;
    if (swap) b.insertion_point=w[2].id;
    if (warp) b.root->insert_dir=STACK;
    if (CASE("stack-before-retired")) b.retirement_token=7;
    if (CASE("unstick-before-anchor")) locations[2] = source_sid;
    if (floating) a.insertion_point=w[1].id;
    bool rule = CASE("rule") || CASE("unmapped-rule");
    wm->focused_window_id=rule || CASE("warp-unfocused") ? 0 : w[0].id;
    struct window_node prior[2];
    memcpy(prior,roots,sizeof prior);
    diag_owner=true;
    if (warp || stack) {
        enum window_op_error r = warp ? window_manager_warp_window(sm,wm,w,w+2) :
                                         window_manager_stack_window(sm,wm,w+2,w);
        bool ok = CASE("warp") || CASE("warp-unfocused") || CASE("warp-no-candidate") ||
                  CASE("stack") || CASE("float") || CASE("float-local") || CASE("unstick") || CASE("unstick-local");
        bool before = strstr(mode,"-before-") || CASE("float-empty");
        bool dispatch = !before && !CASE("float-local") && (!sticky || CASE("unstick") || CASE("unstick-budget"));
        CHECK(unsticks == (sticky && !before));
        CHECK(moves == dispatch && handshakes == moves && writes == moves);
        CHECK(probes == (!ok && !before));
        CHECK(r == (ok ? WINDOW_OP_ERROR_SUCCESS : WINDOW_OP_ERROR_SPACE_UNCONFIRMED));
        CHECK(focuses == (CASE("warp") || !strncmp(mode,"warp-focus-",11)) && finder == CASE("warp-no-candidate"));
        CHECK(!fronts && orders == (ok && stack) && animations == (ok && stack));
        CHECK(layers == (ok ? (floating ? 1 : 2) : 0));
        CHECK(!!window_check_flag(w, WINDOW_FLOAT) == (floating && !ok));
        CHECK(w->float_revision == (floating && ok));
        CHECK(!!window_check_flag(w, WINDOW_STICKY) == (sticky && !ok && !CASE("unstick-budget") && !CASE("unstick-anchor")));
        CHECK(w->sticky_requested == window_check_flag(w, WINDOW_STICKY));
        CHECK(w->sticky_revision == (sticky && !w->sticky_requested));
        CHECK(window_manager_find_managed_window(wm,w) == (ok ? &b : floating ? NULL : &a));
        CHECK(window_manager_find_managed_window(wm,w+1) == &a && window_manager_find_managed_window(wm,w+2) == &b);
        if (ok) {
            CHECK(b.root->window_count == 2 && view_find_window_node(&b,w->id) == b.root);
            CHECK(!view_find_window_node(&a,w->id));
        } else {
            CHECK(!memcmp(prior,roots,sizeof prior) && a.insertion_point == (floating ? w[1].id : w->id));
            CHECK(!b.insertion_point && !view_is_dirty(&a) && !view_is_dirty(&b));
        }
        goto done;
    }
    enum window_op_error result=swap?window_manager_swap_window(sm,wm,w,w+2):
        window_manager_send_window_to_space(sm,wm,w,(CASE("same")||CASE("before-same"))?source_sid:target_sid,rule);
    bool success=rule || CASE("swap-inside") || CASE("lazy") || CASE("inside") || CASE("single") || CASE("direct") || CASE("lost-ack") || CASE("swap") || CASE("swap-lost");
    bool noop=!strncmp(mode,"swap-pre-",9) || !strncmp(mode,"before-",7) || CASE("same") || CASE("sticky") || CASE("empty") || CASE("full") || CASE("swap-missing") ||
              CASE("duplicate") || CASE("fractional");
    bool partial=CASE("cleanup") || CASE("swap-cleanup");
    unsigned expected=noop ? 0 : (swap && strncmp(mode,"swap-one-",9) && !CASE("swap-first") && !CASE("swap-withdrawn-first") && !partial) ? 2 : 1;
    CHECK(moves==expected);
    CHECK(handshakes==(CASE("direct")?0:expected));
    CHECK(writes==(partial?0:handshakes));
    CHECK(cleanups==partial && setups==partial);
    CHECK(result==((success||CASE("same")) ? WINDOW_OP_ERROR_SUCCESS :
        CASE("full") ? WINDOW_OP_ERROR_MAX_STACK : WINDOW_OP_ERROR_SPACE_UNCONFIRMED));
    CHECK(probes==(!success && !noop));
    CHECK(focuses==success && fronts==(success && !swap));
    CHECK(animations==(success && swap) && layers==(success && !swap ? (CASE("unmapped-rule") ? 1 : 2) : 0));
    CHECK(a.insertion_point==(success ? (swap?w[2].id:w[1].id) : w[0].id));
    CHECK(b.insertion_point==(swap ? (success?w[0].id:w[2].id) : 0));
    CHECK(!view_is_dirty(&a) && view_is_dirty(&b)==success);
    CHECK(new_views == CASE("lazy"));
    CHECK(table_find(&sm->view,&a.sid)==&a && table_find(&sm->view,&b.sid)==(CASE("lazy-expired") ? NULL : &b));
    CHECK(sm->labels[0].sid==source_sid && sm->labels[1].sid==target_sid);
    if (!success) CHECK(!memcmp(prior,roots,sizeof prior));
    for (unsigned i=0;i<(swap?4:2);++i) {
        struct view *v=i<2?&a:&b;
        if (success && (swap || i==0)) v=v==&a?&b:&a;
        CHECK(window_manager_find_managed_window(wm,&w[i])==v && view_find_window_node(v,w[i].id)==v->root);
    }
done:
    table_free(&wm->application);
    table_free(&wm->managed_window);
    table_free(&wm->window);
    table_free(&sm->view);
    buf_free(sm->labels);
    return 0;
}

int main(int argc,char **argv)
{
    assert(argc==2);
    mode=argv[1];
    @autoreleasepool { return exercise(); }
}
