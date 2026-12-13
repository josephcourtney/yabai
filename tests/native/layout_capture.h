#include "layout_capture.c"

static void captured_geometry(void)
{
    static struct lg_capture frozen;
    static struct lg_scratch work;
    struct window_manager wm = {0};
    struct space_manager sm = {0};
    table_init(&sm.view,8,hash_view,compare_view);
    table_init(&wm.window,8,hash_wm,compare_wm);
    table_init(&wm.application,8,hash_wm,compare_wm);
    table_init(&wm.managed_window,8,hash_wm,compare_wm);
    struct application app={.pid=123,.reconcile_generation=22};
    table_add(&wm.application,&app.pid,&app);
    struct window_node tree[5]={0};
    struct view v={.sid=UINT64_C(0x100000002),.layout=VIEW_BSP,.root=&tree[4],
        .flags=VIEW_IS_VALID|VIEW_ENABLE_GAP|VIEW_ENABLE_PADDING,.window_gap=3,
        .left_padding=8,.right_padding=10,.top_padding=12,.bottom_padding=6};
    table_add(&sm.view,&v.sid,&v);
    tree[4]=(struct window_node){.left=&tree[2],.right=&tree[3],.split=SPLIT_Y,.ratio=.5f};
    tree[2]=(struct window_node){.parent=&tree[4],.left=tree,.right=&tree[1],.split=SPLIT_X,.ratio=.4f};
    tree[0].parent=tree[1].parent=&tree[2];
    tree[3].parent=&tree[4];
    struct window windows[4]={0};
    for (unsigned i=0;i<4;++i) {
        struct window *w=&windows[i];
        w->id=i+1;
        w->id_ptr=&w->id;
        w->event_token=(UINT64_C(3)<<32)|w->id;
        w->is_root=w->is_eligible=true;
        w->application=&app;
        table_add(&wm.window,&w->id,w);
        table_add(&wm.managed_window,&w->id,&v);
        struct window_node *n=&tree[i<2?0:i==2?1:3];
        int j=n->window_count++;
        n->window_list[j]=n->window_order[j]=w->id;
    }
    struct lg_frame display={{-1024,0},{1024,768}};
    struct nt_scope scope={v.sid,1,2,3,4,false,true,false};
    struct lg_binding slots[4];
    struct lg_report reports[4];
    struct lg_evidence_view evidence={slots,reports,4,41,900,100,{0},scope};
    struct lg_member limits[4];
    struct lg_frame frames[5];
    uint64_t revision=41;
    #define FREEZE() lg_capture_view(&frozen,&wm,&sm,scope,revision,display)
    #define PLAN_CAPTURE() lg_plan_capture(&frozen,evidence,limits,&work,frames)
    assert(FREEZE()==LG_OK && frozen.members==4 && frozen.count==5);
    for (int i=0;i<4;++i) {
        slots[i]=(struct lg_binding){.member=frozen.identities[i],
            .context={windows[i].event_token,v.sid,2,4,8}};
        reports[3-i]=(struct lg_report){.binding=slots[i],.revision=41,.sampled_ns=850,.verified_source=true};
        for (int d=0;d<2;++d) reports[3-i].axis[d]=(struct lg_axis_report){
            .lower={LG_FINITE,1},.upper={LG_FINITE,2000}};
    }
    // Destructive changes to the input cannot alter the owned snapshot.
    v.window_gap=90;
    tree[4].ratio=.25f;
    windows[1].id_ptr=NULL;
    assert(PLAN_CAPTURE()==LG_OK);
    struct area expected[5]={[4]={-1016,12,1006,750}};
    area_make_pair(SPLIT_Y,3,.5f,&expected[4],&expected[2],&expected[3]);
    area_make_pair(SPLIT_X,3,.4f,&expected[2],&expected[0],&expected[1]);
    for (int i=0;i<5;++i) {
        assert(frames[i].origin[0]==expected[i].x && frames[i].origin[1]==expected[i].y);
        assert(frames[i].size[0]==expected[i].w && frames[i].size[1]==expected[i].h);
    }
    reports[2].axis[0].lower.value=600;
    assert(PLAN_CAPTURE()==LG_OK && frames[0].size[0]==600 && frames[1].size[0]==600);
    reports[0].axis[0].lower.value=500;
    assert(PLAN_CAPTURE()==LG_INFEASIBLE && frames[2].size[0]==600);
    reports[2].axis[0].lower.value=reports[0].axis[0].lower.value=1;
    assert(PLAN_CAPTURE()==LG_OK && frames[2].size[0]==502);
    ++evidence.scope.intent;
    assert(PLAN_CAPTURE()==LG_UNKNOWN);
    evidence.scope=scope;
    assert(FREEZE()==LG_UNKNOWN && PLAN_CAPTURE()==LG_UNKNOWN);
    windows[1].id_ptr=&windows[1].id;
    ++revision;
    assert(FREEZE()==LG_OK && PLAN_CAPTURE()==LG_UNKNOWN);
    evidence.revision=revision;
    assert(PLAN_CAPTURE()==LG_UNKNOWN); // retained reports are still stale
    for (int i=0;i<4;++i) reports[i].revision=revision;
    assert(PLAN_CAPTURE()==LG_OK && frames[2].size[0]==229);
    ++slots[0].member.app.incarnation;
    assert(PLAN_CAPTURE()==LG_UNKNOWN);
    --slots[0].member.app.incarnation;
    windows[1].layout_effect.state=LAYOUT_EFFECT_PENDING;
    assert(FREEZE()==LG_UNKNOWN);
    windows[1].layout_effect.state=LAYOUT_EFFECT_NONE;
    windows[2].flags|=WINDOW_FLOAT;
    assert(FREEZE()==LG_UNKNOWN);
    windows[2].flags&=~WINDOW_FLOAT;
    tree[0].zoom=v.root;
    assert(FREEZE()==LG_UNKNOWN);
    tree[0].zoom=NULL;
    tree[0].parent=NULL;
    assert(FREEZE()==LG_INVALID);
    tree[0].parent=&tree[2];
    uint32_t orphan=10;
    table_add(&wm.managed_window,&orphan,&v);
    assert(FREEZE()==LG_INVALID);
    table_remove(&wm.managed_window,&orphan);
    v.retirement_token=42;
    assert(FREEZE()==LG_UNKNOWN);
    table_free(&wm.managed_window);
    table_free(&wm.window);
    table_free(&wm.application);
    table_free(&sm.view);
    #undef FREEZE
    #undef PLAN_CAPTURE
}
