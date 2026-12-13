// Owner-only finite diagnostics. No AX/SLS observations or desktop mutations.
#define DIAG_WINDOW_CAP 1024
#define DIAG_NODE_CAP 512
#define DIAG_VIEW_CAP 128
struct diag_window_row { uint32_t id; uint64_t generation,sid,application_generation; int pid; unsigned flags,creation_path,admission_cause,float_origin,float_reasons,float_initial_reasons; uint64_t float_changed_ns,float_revision; bool eligible,live_request,observer_async; CGRect frame,requested; CGSize minimum; struct window_layout_effect effect; };
struct diag_node_row { uint64_t sid; int parent,left,right,zoom,count; float ratio; struct area area; uint32_t ids[NODE_MAX_WINDOW_COUNT]; int insert_dir; uint32_t feedback_id; };
struct diag_view_row { uint64_t sid; int layout,root; uint64_t flags; int padding[4],gap; uint32_t insertion_point; };
struct diag_snapshot {
    char session[sizeof diag_session];
    uint64_t revision,epoch,ns,sequence;
    uint32_t focused;
    uint64_t active_space;
    bool gesture,mission_control;
    unsigned windows,nodes,views,violations;
    bool truncated;
    struct diag_window_row w[DIAG_WINDOW_CAP];
    struct diag_node_row n[DIAG_NODE_CAP];
    struct diag_view_row v[DIAG_VIEW_CAP];
};
static struct diag_snapshot diag_snapshot, diag_mark_snapshot;
static const struct window_node *diag_seen[DIAG_NODE_CAP];
static int diag_capture_node(struct diag_snapshot *s,const struct window_node *n,
                            const struct window_node *parent,int parent_index,uint64_t sid,unsigned depth)
{
    if (!n) return -1;
    for (unsigned i=0;i<s->nodes;++i) if (diag_seen[i]==n) { ++s->violations; return -2; }
    if (depth>=64 || s->nodes>=DIAG_NODE_CAP) { s->truncated=true; return -2; }
    int idx=(int)s->nodes++;
    diag_seen[idx]=n;
    struct diag_node_row *r=&s->n[idx];
    *r=(struct diag_node_row){.sid=sid,.parent=parent_index,.left=-1,.right=-1,.zoom=-1,.count=n->window_count,.ratio=n->ratio,.area=n->area,
        .insert_dir=n->insert_dir,.feedback_id=n->feedback_window.id};
    if (n->parent!=parent || (!!n->left != !!n->right) ||
        n->window_count<0 || n->window_count>NODE_MAX_WINDOW_COUNT ||
        ((n->left||n->right) && n->window_count!=0)) ++s->violations;
    if (n->left && n->right && (!isfinite(n->ratio)||n->ratio<0||n->ratio>1)) ++s->violations;
    if (n->window_count>=0 && n->window_count<=NODE_MAX_WINDOW_COUNT) {
        for (int i=0;i<n->window_count;++i) {
            r->ids[i]=n->window_list[i];
            unsigned hits=0;
            for (int j=0;j<n->window_count;++j) if (n->window_order[j]==r->ids[i]) ++hits;
            if (!r->ids[i] || hits!=1) ++s->violations;
            for(int j=0;j<i;++j) if(r->ids[i]==r->ids[j]) ++s->violations;
        }
    }
    r->left=diag_capture_node(s,n->left,n,idx,sid,depth+1);
    r->right=diag_capture_node(s,n->right,n,idx,sid,depth+1);
    return idx;
}
// Independent of placement helpers. Hash immutable rows so a duplicate
// across leaves cannot hide a missing leaf by preserving total cardinality.
// Skip negative conclusions on incomplete snapshots.
static void diag_check_managed(struct diag_snapshot *s, unsigned mapped)
{
    if (s->truncated) return;
    if (mapped != (unsigned)g_window_manager.managed_window.count) ++s->violations;
    uint16_t index[2 * DIAG_WINDOW_CAP] = {0};
    bool seen[DIAG_WINDOW_CAP] = {0};
    for (unsigned i = 0; i < s->windows; ++i) {
        unsigned slot = s->w[i].id % array_count(index);
        while (index[slot]) slot = (slot + 1) % array_count(index);
        index[slot] = i + 1;
    }
    for (unsigned i = 0; i < s->nodes; ++i) {
        const struct diag_node_row *node = &s->n[i];
        if (node->count > NODE_MAX_WINDOW_COUNT) continue;
        for (int j = 0; j < node->count; ++j) {
            uint32_t id = node->ids[j];
            unsigned slot = id % array_count(index);
            while (index[slot] && s->w[index[slot]-1].id != id)
                slot = (slot + 1) % array_count(index);
            if (!index[slot]) { ++s->violations; continue; }
            unsigned k = index[slot] - 1;
            if (seen[k] || !node->sid || s->w[k].sid != node->sid) ++s->violations;
            seen[k] = true;
        }
    }
    for (unsigned i = 0; i < s->windows; ++i)
        if (s->w[i].sid && !seen[i]) ++s->violations;
}

static void diag_capture(struct diag_snapshot *s)
{
    memset(s,0,sizeof *s);
    memcpy(s->session,diag_session,sizeof s->session);
    s->sequence=diag_history.sequence;
    s->revision=diag_revision; s->epoch=diag_epoch; s->ns=diag_now();
    s->focused=g_window_manager.focused_window_id; s->active_space=g_space_manager.current_space_id;
    s->gesture=g_mouse_state.current_action!=MOUSE_MODE_NONE || g_mouse_state.preview_resize_active;
    s->mission_control=g_mission_control_mode!=0;
    struct view *live_views[DIAG_VIEW_CAP];
    unsigned mapped = 0;
    table_for (struct view *v,g_space_manager.view,{
        if(s->views>=DIAG_VIEW_CAP) { s->truncated=true; break; }
        live_views[s->views] = v;
        struct diag_view_row *row=&s->v[s->views++];
        *row=((struct diag_view_row){.sid=v->sid,.layout=v->layout,.root=-1,.flags=v->flags,
            .padding={v->top_padding,v->right_padding,v->bottom_padding,v->left_padding},.gap=v->window_gap,
            .insertion_point=v->insertion_point});
        if(v->root) row->root=diag_capture_node(s,v->root,NULL,-1,v->sid,0);
    })
    table_for (struct window *w,g_window_manager.window,{
        if(s->windows>=DIAG_WINDOW_CAP) { s->truncated=true; break; }
        struct view *v=table_find(&g_window_manager.managed_window,&w->id);
        uint64_t sid = 0;
        if (v) {
            ++mapped;
            // Never dereference a map value until it matches a live view.
            for (unsigned j = 0; j < s->views; ++j) {
                if (live_views[j] != v) continue;
                if (s->v[j].layout != VIEW_FLOAT) sid = s->v[j].sid;
                break;
            }
            if (!sid && !s->truncated) ++s->violations;
        }
        s->w[s->windows++]=((struct diag_window_row){.id=w->id,.generation=w->event_token,
            .sid=sid,.pid=w->application?w->application->pid:0,
            .application_generation=w->application?w->application->reconcile_generation:0,
            .observer_async=w->application && w->application->observer_async,
            .creation_path=w->creation_path,.admission_cause=w->admission_cause,
            .flags=w->flags,.float_origin=w->float_origin,.float_reasons=w->float_reasons,
            .float_initial_reasons=w->float_initial_reasons,.float_changed_ns=w->float_changed_ns,
            .float_revision=w->float_revision,.eligible=w->is_eligible,.frame=w->frame,.live_request=w->live_resize_has_request,
            .requested=w->live_resize_target_frame,.minimum=w->live_resize_minimum,.effect=w->layout_effect});
    })
    diag_check_managed(s, mapped);
    for(unsigned i=0;i<s->nodes;++i) if(diag_seen[i]->zoom) {
        s->n[i].zoom=-2;
        for(unsigned j=0;j<s->nodes;++j) if(diag_seen[i]->zoom==diag_seen[j]) { s->n[i].zoom=(int)j; break; }
    }
    memset(diag_seen,0,sizeof diag_seen);
}
static const char *diag_record_name(const struct diag_record *r)
{
    if (r->kind==DIAG_EVENT) {
        switch(r->code) {
#define EVENT_TYPE_ENTRY(value) case value: return #value;
            EVENT_TYPE_LIST
#undef EVENT_TYPE_ENTRY
            default: return "unknown_event";
        }
    }
    if(r->kind==DIAG_API) {
        switch(r->code) {
            case DIAG_CG_DISPLAYS: return "CGGetActiveDisplayList";
            case DIAG_SLS_DISPLAY_SPACES: return "SLSCopyManagedDisplaySpaces";
            case DIAG_SLS_WINDOW_LIST: return "SLSCopyWindowsWithOptionsAndTags";
            case DIAG_SLS_WINDOW_QUERY: return "SLSWindowQueryWindows";
            case DIAG_SLS_WINDOW_ITERATOR: return "SLSWindowQueryResultCopyWindows";
            case DIAG_AX_COPY: return "AXUIElementCopyAttributeValue";
            case DIAG_AX_SET: return "AXUIElementSetAttributeValue";
            case DIAG_SUBSCRIPTION: return "SLSRequestNotificationsForWindows";
            case DIAG_AX_ID: return "_AXUIElementGetWindow";
            case DIAG_AX_PID: return "AXUIElementGetPid";
            case DIAG_AX_SETTABLE: return "AXUIElementIsAttributeSettable";
            case DIAG_AX_OBSERVE_ADD: return "AXObserverAddNotification";
            case DIAG_AX_OBSERVE_REMOVE: return "AXObserverRemoveNotification";
            case DIAG_RECONCILE_LIST: return "reconcile_worker_list";
            case DIAG_RECONCILE_IDS: return "reconcile_worker_ids";
            case DIAG_RECONCILE_WORKER: return "reconcile_worker_total";
            case DIAG_RECONCILE_REGISTER: return "reconcile_owner_register";
            case DIAG_SLS_BOUNDS: return "SLSGetWindowBounds";
            case DIAG_SLS_MEMBERSHIP: return "SLSCopySpacesForWindows";
            case DIAG_SLS_ASSOCIATED: return "SLSCopyAssociatedWindows";
            case DIAG_SLS_OWNER: return "SLSGetWindowOwner";
            case DIAG_SLS_WINDOW_PROPERTY: return "SLSCopyWindowProperty";
            case DIAG_SLS_WINDOW_DISPLAY: return "SLSCopyManagedDisplayForWindow";
            case DIAG_SLS_RECT_DISPLAY: return "SLSCopyBestManagedDisplayForRect";
            case DIAG_TITLE_WORKER: return "title_worker";
            case DIAG_APPLICATION_OBSERVER_WORKER: return "application_observer_worker";
            case DIAG_APPLICATION_RETIRE_WORKER: return "application_retire_worker";
            case DIAG_WINDOW_CREATION_WORKER: return "window_creation_worker";
            case DIAG_APPLICATION_INITIAL_WORKER: return "application_initial_worker";
            case DIAG_LAYOUT_EFFECT_WORKER: return "layout_effect_readback";
            case DIAG_RECONCILE_PREPARE: return "reconcile_worker_prepare";
            default: return "unknown_api";
        }
    }
    if(r->kind==DIAG_CHECK) return "structural";
    if(r->kind==DIAG_MARK) return "mark";
    if(r->kind==DIAG_MANAGEMENT) return "management_transition";
    return "unknown";
}
static void diag_print_record(FILE *rsp,const struct diag_record *r)
{
    fprintf(rsp,"{\"seq\":%llu,\"ns\":%llu,\"revision\":%llu,\"kind\":%u,\"code\":%u,\"name\":\"%s\",\"wall_ns\":%llu,\"cpu_ns\":%llu,\"wait_ns\":%llu,\"queue_depth\":%u,\"result\":%d",
        (unsigned long long)r->seq,(unsigned long long)r->ns,(unsigned long long)r->revision,r->kind,r->code,diag_record_name(r),
        (unsigned long long)r->wall_ns,(unsigned long long)r->cpu_ns,(unsigned long long)r->wait_ns,r->depth,r->result);
    if (r->kind==DIAG_MANAGEMENT) {
        struct diag_record trigger={.kind=DIAG_EVENT,.code=r->trigger?r->trigger-1:0};
        fprintf(rsp,",\"window_id\":%u,\"window_token\":%llu,\"old_origin\":\"%s\",\"new_origin\":\"%s\",\"old_reasons\":%u,\"reasons\":%u,\"source\":\"%s\",\"trigger_event_plus_one\":%u,\"trigger_event\":\"%s\"",
            r->window_id,(unsigned long long)r->window_token,float_origin_name(r->old_origin),
            float_origin_name(r->new_origin),r->old_reasons,r->reasons,float_origin_name(r->source),r->trigger,
            r->trigger?diag_record_name(&trigger):"startup");
    }
    fputc('}',rsp);
}
static void diag_history_capture(struct diag_history_reply *reply)
{
    memcpy(reply->session, diag_session, sizeof reply->session);
    reply->title_events = diag_title_events_aggregated;
    reply->title_workers = diag_title_workers_aggregated;
    reply->page = diag_copy_page(reply->management ? &diag_management_history : &diag_history,
                                 reply->resume, reply->after, reply->rows);
}

static void diag_history_write(FILE *rsp, const struct diag_history_reply *reply)
{
    const struct diag_page *page = &reply->page;
    fprintf(rsp,"{\"schema\":1,\"session\":\"%s\",\"overwritten\":%llu,\"first\":%llu,\"sequence\":%llu,\"gap\":%s,",
            reply->session, (unsigned long long)page->overwritten, (unsigned long long)page->first,
            (unsigned long long)page->sequence, page->gap ? "true" : "false");
    if (reply->management)
        fprintf(rsp,"\"title_events_aggregated\":%llu,\"title_workers_aggregated\":%llu,",
                (unsigned long long)reply->title_events, (unsigned long long)reply->title_workers);
    fputs("\"events\":[",rsp);
    for (unsigned i=0; i<page->count; ++i) {
        if (i) fputc(',',rsp);
        diag_print_record(rsp,&reply->rows[i]);
    }
    fputs("]}\n",rsp);
}

static void diag_print_frame(FILE *rsp,CGRect f)
{
    if(isfinite(f.origin.x)&&isfinite(f.origin.y)&&isfinite(f.size.width)&&isfinite(f.size.height))
        fprintf(rsp,"[%.6f,%.6f,%.6f,%.6f]",f.origin.x,f.origin.y,f.size.width,f.size.height);
    else fputs("null",rsp);
}
static void diag_print_snapshot(FILE *rsp,const struct diag_snapshot *s)
{
    fprintf(rsp,"{\"sequence\":%llu,\"revision\":%llu,\"epoch\":%llu,\"ns\":%llu,\"truncated\":%s,\"structural_violations\":%u,\"focused\":%u,\"active_space\":%llu,\"gesture\":%s,\"mission_control\":%s,\"windows\":[",
        (unsigned long long)s->sequence,(unsigned long long)s->revision,(unsigned long long)s->epoch,(unsigned long long)s->ns,s->truncated?"true":"false",s->violations,s->focused,(unsigned long long)s->active_space,s->gesture?"true":"false",s->mission_control?"true":"false");
    for(unsigned i=0;i<s->windows;++i) {
        const struct diag_window_row *w=&s->w[i];
        fprintf(rsp,"%s{\"id\":%u,\"generation\":%llu,\"pid\":%d,\"managed_space\":%llu,\"application_generation\":%llu,\"observer_async\":%s,\"creation_path\":%u,\"admission_cause\":\"%s\",\"flags\":%u,\"eligible\":%s,\"cached_frame\":",
            i?",":"",w->id,(unsigned long long)w->generation,w->pid,(unsigned long long)w->sid,
            (unsigned long long)w->application_generation,w->observer_async?"true":"false",w->creation_path,admission_name(w->admission_cause),
            w->flags,w->eligible?"true":"false");
        diag_print_frame(rsp,w->frame);
        fprintf(rsp,",\"float_origin\":\"%s\",\"float_reasons\":%u,\"float_initial_reasons\":%u,\"float_revision\":%llu,\"float_changed_ns\":%llu",
            float_origin_name(w->float_origin),w->float_reasons,w->float_initial_reasons,
            (unsigned long long)w->float_revision,(unsigned long long)w->float_changed_ns);
        fputs(",\"last_live_requested\":",rsp);
        if(w->live_request) diag_print_frame(rsp,w->requested); else fputs("null",rsp);
        fputs(",\"learned_minimum\":",rsp);
        if(isfinite(w->minimum.width)&&isfinite(w->minimum.height))
            fprintf(rsp,"[%.6f,%.6f]",w->minimum.width,w->minimum.height);
        else fputs("null",rsp);
        const struct window_layout_effect *e=&w->effect;
        fprintf(rsp,",\"layout_effect\":{\"serial\":%llu,\"epoch\":%llu,\"state\":%u,\"started_ns\":%llu,\"sample_ns\":%llu,\"attempted\":%u,\"ax_status\":[%d,%d,%d,%d,%d],\"target\":",
            (unsigned long long)e->serial,(unsigned long long)e->epoch,e->state,
            (unsigned long long)e->started,(unsigned long long)e->last_ns,e->attempted,
            e->status[0],e->status[1],e->status[2],e->status[3],e->status[4]);
        if(e->serial) diag_print_frame(rsp,e->target); else fputs("null",rsp);
        fputs(",\"last_agreed_sample\":",rsp);
        if(e->previous_valid) diag_print_frame(rsp,e->last); else fputs("null",rsp);
        fputs("}}",rsp);
    }
    fputs("],\"views\":[",rsp);
    for(unsigned i=0;i<s->views;++i) {
        const struct diag_view_row *v=&s->v[i];
        fprintf(rsp,"%s{\"sid\":%llu,\"layout\":%d,\"root\":%d,\"flags\":%llu,\"padding\":[%d,%d,%d,%d],\"gap\":%d,\"insertion_point\":%u}",i?",":"",(unsigned long long)v->sid,v->layout,v->root,(unsigned long long)v->flags,v->padding[0],v->padding[1],v->padding[2],v->padding[3],v->gap,v->insertion_point);
    }
    fputs("],\"nodes\":[",rsp);
    for(unsigned i=0;i<s->nodes;++i) {
        const struct diag_node_row *n=&s->n[i];
        fprintf(rsp,"%s{\"sid\":%llu,\"parent\":%d,\"left\":%d,\"right\":%d,\"count\":%d,\"ratio\":",i?",":"",(unsigned long long)n->sid,n->parent,n->left,n->right,n->count);
        if(isfinite(n->ratio)) fprintf(rsp,"%.6f",n->ratio); else fputs("null",rsp);
        fprintf(rsp,",\"zoom\":%d,\"raw_area\":",n->zoom);
        diag_print_frame(rsp,CGRectMake(n->area.x,n->area.y,n->area.w,n->area.h));
        fprintf(rsp,",\"insert_dir\":%d,\"feedback_id\":%u,\"windows\":[",n->insert_dir,n->feedback_id);
        for(int j=0;j<n->count&&j<NODE_MAX_WINDOW_COUNT;++j) fprintf(rsp,"%s%u",j?",":"",n->ids[j]);
        fputs("]}",rsp);
    }
    fputs("]}",rsp);
}
// No manager pointers or borrowed storage cross the worker boundary.
static struct diag_snapshot *diag_snapshot_allocate(void)
{
    return malloc(sizeof(struct diag_snapshot));
}

static void diag_snapshot_write(FILE *rsp, const struct diag_snapshot *s)
{
    fprintf(rsp,"{\"schema\":1,\"session\":\"%s\",\"snapshot\":",s->session);
    diag_print_snapshot(rsp,s);
    fputs("}\n",rsp);
}

static bool diag_mark(void)
{
    if(diag_incident.id) { ++diag_suppressed_incidents; return false; }
    diag_capture(&diag_mark_snapshot);
    diag_record(DIAG_MARK,0,0,0,0,0,0);
    return diag_incident_start(&diag_incident,&diag_history,diag_now());
}
static uint64_t diag_last_check;
static void diag_periodic(void)
{
    if (space_gesture.sid) space_manager_gesture_expire(diag_now());
    diag_incident_tick(&diag_incident,diag_now());
    if(diag_level()<DIAG_STANDARD) return;
    uint64_t start=diag_now(), cpu=diag_clock(CLOCK_THREAD_CPUTIME_ID);
    diag_capture(&diag_snapshot);
    diag_last_check=diag_now();
    diag_record(DIAG_CHECK,1,diag_elapsed(start,diag_last_check),diag_elapsed(cpu,diag_clock(CLOCK_THREAD_CPUTIME_ID)),0,0,diag_snapshot.violations?1:diag_snapshot.truncated?-1:0);
    if(diag_snapshot.violations) diag_mark();
}
static void diag_trigger(unsigned type)
{
    layout_effect_pump();
    // Cheap bounded check at a settled owner boundary; bursts coalesce into the
    // next eligible event or periodic tick. This is structural only.
    switch(type) {
        case WINDOW_CREATED: case WINDOW_AX_CREATED: case WINDOW_CREATION_RESULT: case WINDOW_DESTROYED: case SLS_WINDOW_DESTROYED:
        case APPLICATION_TERMINATED: case APPLICATION_LAUNCHED: case APPLICATION_OBSERVER_RESULT:
        case SPACE_CHANGED: case SLS_SPACE_CREATED: case SLS_SPACE_DESTROYED: case SPACE_RETIRE_CHECK:
        case DISPLAY_ADDED: case DISPLAY_REMOVED: case DISPLAY_MOVED:
        case DISPLAY_RESIZED: case MISSION_CONTROL_EXIT: case MISSION_CONTROL_RECONCILE:
        case WINDOW_RECONCILE: case WINDOW_RECONCILE_RESULT: case SYSTEM_WOKE:
            if(diag_elapsed(diag_last_check,diag_now())>=UINT64_C(250000000) || !diag_last_check)
                diag_periodic();
            break;
        default: break;
    }
}
static void diag_init(void)
{
    unsigned char bytes[16]; arc4random_buf(bytes,sizeof bytes);
    for(unsigned i=0;i<sizeof bytes;++i) snprintf(diag_session+i*2,3,"%02x",bytes[i]);
    // Timer callbacks never inspect mutable state and use the expendable reserve.
    dispatch_source_t timer=dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER,0,0,dispatch_get_main_queue());
    if(!timer) return;
    dispatch_source_set_timer(timer,dispatch_time(DISPATCH_TIME_NOW,5*NSEC_PER_SEC),5*NSEC_PER_SEC,NSEC_PER_SEC);
    dispatch_source_set_event_handler(timer,^{
        // Also drives operational float recovery, independent of recording.
        if(!__atomic_exchange_n(&diag_timer_pending,true,__ATOMIC_ACQ_REL))
            event_loop_post(&g_event_loop,DIAGNOSTIC_TICK,NULL,0);
        else __atomic_add_fetch(&diag_tick_skipped,1,__ATOMIC_RELAXED);
    });
    dispatch_resume(timer);
}
// Report storage is request-owned. Resolve live registrations on the owner.
// Workers only read copied values, including freshness and incident completion.
struct diag_report {
    enum diag_report_kind kind;
    char session[sizeof diag_session];
    bool enabled, fresh;
    struct diag_snapshot snapshot;
    union { struct r1_state registration; struct diag_incident incident; };
};

static struct diag_report *diag_report_allocate(enum diag_report_kind kind)
{
    struct diag_report *r=malloc(sizeof *r);
    if (r) r->kind=kind;
    return r;
}

static void diag_report_capture(struct diag_report *r)
{
    memcpy(r->session,diag_session,sizeof r->session);
    if (r->kind == DIAG_REPORT_INCIDENT) {
        diag_incident_tick(&diag_incident,diag_now());
        r->incident=diag_incident;
        if (r->incident.id) r->snapshot=diag_mark_snapshot;
        return;
    }
    if (r->kind == DIAG_REPORT_CHECK) {
        diag_capture(&r->snapshot);
        diag_record(DIAG_CHECK,1,0,0,0,0,r->snapshot.violations?1:r->snapshot.truncated?-1:0);
        if (r->snapshot.violations && diag_level()) diag_mark();
    }
    struct r1_state *s=&r->registration;
    const struct r1_state *live=&registration_recovery;
    s->complete=live->complete;
    s->scan=live->scan;
    s->scan_ns=live->scan_ns;
    s->dropped=live->dropped;
    s->unadmitted=live->unadmitted;
    s->seq=live->seq;
    s->overwritten=live->overwritten;
    if (r->kind==DIAG_REPORT_REGISTRATION) memcpy(s->events,live->events,sizeof s->events);
    uint64_t now=diag_now();
    r->enabled=g_window_reconciliation_enabled;
    r->fresh=r->enabled && s->complete && s->scan_ns && live->scan_epoch==diag_epoch &&
        !g_mission_control_mode && now>=s->scan_ns && now-s->scan_ns <
        (uint64_t)g_window_reconciliation_interval_ms*NSEC_PER_MSEC+2*R1_SECOND;
    for (unsigned j=0;j<R1_CAP;++j) {
        const struct r1_candidate *c=&live->candidates[j];
        s->candidates[j].seen=0;
        if (!c->seen || c->seen!=s->scan || window_manager_find_window(&g_window_manager,c->key.wid)) continue;
        struct application *app=window_manager_find_application(&g_window_manager,c->key.pid);
        if (app && app->reconcile_generation==c->key.generation) s->candidates[j]=*c;
    }
}

static void r1_print(FILE *rsp,const struct diag_report *r)
{
    const struct r1_state *s=&r->registration;
    bool fresh=r->fresh;
    unsigned missing=0,confirmed=0;
    fprintf(rsp,"{\"scope\":\"visible_normal_root_admitted\",\"enabled\":%s,\"fresh\":%s,"
        "\"scan_complete\":%s,\"scan\":%llu,\"scan_ns\":%llu,\"dropped\":%llu,"
        "\"unadmitted_cg_windows\":%u,\"candidates\":[",
        r->enabled?"true":"false",fresh?"true":"false",s->complete?"true":"false",
        (unsigned long long)s->scan,(unsigned long long)s->scan_ns,
        (unsigned long long)s->dropped,s->unadmitted);
    for(unsigned j=0;j<R1_CAP;++j) {
        const struct r1_candidate *c=&s->candidates[j];
        if (!c->seen) continue;
        if(c->ax_found) ++confirmed;
        fprintf(rsp,"%s{\"pid\":%d,\"id\":%u,\"application_generation\":%llu,"
            "\"sid\":%llu,\"first_ns\":%llu,\"retry_after_ns\":%llu,\"failures\":%u,"
            "\"ax_found\":%s,\"last_reason\":\"%s\"}",missing++?",":"",
            c->key.pid,c->key.wid,(unsigned long long)c->key.generation,(unsigned long long)c->sid,
            (unsigned long long)c->first,(unsigned long long)c->due,c->failures,
            c->ax_found?"true":"false",r1_name(c->reason));
    }
    fprintf(rsp,"],\"missing_candidates\":%u,\"ax_confirmed_candidates\":%u,\"verdict\":\"%s\","
        "\"history_sequence\":%llu,\"history_overwritten\":%llu",missing,confirmed,
        !fresh?"unobservable":confirmed?"ax_inventory_gap":missing?"candidate_gap":"no_candidate_gap",
        (unsigned long long)s->seq,(unsigned long long)s->overwritten);
    if(r->kind==DIAG_REPORT_REGISTRATION) {
        fputs(",\"events\":[",rsp);
        uint64_t first=s->seq>R1_HISTORY?s->seq-R1_HISTORY+1:1;
        for(uint64_t n=first;n && n<=s->seq;++n) {
            const struct r1_event *e=&s->events[(n-1)%R1_HISTORY];
            fprintf(rsp,"%s{\"seq\":%llu,\"ns\":%llu,\"pid\":%d,\"id\":%u,"
                "\"application_generation\":%llu,\"sid\":%llu,\"reason\":\"%s\","
                "\"ax_status\":%d,\"detail\":%u}",n==first?"":",",
                (unsigned long long)e->seq,(unsigned long long)e->ns,e->key.pid,e->key.wid,
                (unsigned long long)e->key.generation,(unsigned long long)e->sid,
                r1_name(e->reason),e->status,e->detail);
        }
        fputc(']',rsp);
    }
    fputc('}',rsp);
}

static void diag_report_write(FILE *rsp, const struct diag_report *r)
{
    if (r->kind==DIAG_REPORT_CHECK) {
        fprintf(rsp,"{\"schema\":1,\"session\":\"%s\",\"structural\":\"%s\",\"independent\":\"unobservable\",\"snapshot\":",r->session,
            r->snapshot.violations?"structural_violation":r->snapshot.truncated?"unobservable":"pass");
        diag_print_snapshot(rsp,&r->snapshot);
        fputs(",\"registration\":",rsp); r1_print(rsp,r);
        fputs("}\n",rsp); return;
    } else if (r->kind==DIAG_REPORT_INCIDENT) {
        if(!r->incident.id) { daemon_fail(rsp,"no incident\n"); return; }
        fprintf(rsp,"{\"schema\":1,\"session\":\"%s\",\"id\":%llu,\"complete\":%s,\"pre_lost\":%llu,\"post_lost\":%llu,\"post_profile_changed\":%s,\"post_recording_interrupted\":%s,\"snapshot\":",
            r->session,(unsigned long long)r->incident.id,r->incident.complete?"true":"false",
            (unsigned long long)r->incident.pre_lost,(unsigned long long)r->incident.post_lost,
            r->incident.post_profile_changed?"true":"false",r->incident.post_recording_interrupted?"true":"false");
        diag_print_snapshot(rsp,&r->snapshot);
        fputs(",\"pre\":[",rsp);
        for(unsigned i=0;i<r->incident.pre_count;++i) { if(i) fputc(',',rsp); diag_print_record(rsp,&r->incident.pre[i]); }
        fputs("],\"post\":[",rsp);
        for(unsigned i=0;i<r->incident.post_count;++i) { if(i) fputc(',',rsp); diag_print_record(rsp,&r->incident.post[i]); }
        fputs("]}\n",rsp); return;
    } else {
        fprintf(rsp,"{\"schema\":1,\"session\":\"%s\",\"registration\":",r->session);
        r1_print(rsp,r); fputs("}\n",rsp); return;
    }
}

static void diag_report_direct(FILE *rsp, enum diag_report_kind kind)
{
    struct diag_report *r=diag_report_allocate(kind);
    if (!r) { daemon_fail(rsp,"diagnostic allocation failed\n"); return; }
    diag_report_capture(r);
    diag_report_write(rsp,r);
    free(r);
}

static void diag_status_capture(struct diag_status *s)
{
    diag_incident_tick(&diag_incident,diag_now());
    memcpy(s->session,diag_session,sizeof s->session);
    s->daemon_pid = getpid();
    s->subscription = diag_subscription;
    s->rule_placement_withheld = rule_placement_withheld;
    s->border_send_failures = __atomic_load_n(&border_send_failures, __ATOMIC_RELAXED);
    s->space_gestures_submitted = space_gesture.submitted;
    s->space_gestures_confirmed = space_gesture.confirmed;
    s->space_gestures_expired = space_gesture.expired;
    s->space_gestures_refused = space_gesture.refused;
    s->mc_exit_unconfirmed = mc_exit_unconfirmed;
    s->mc_recovered_exits = mc_recovered_exits;
    s->profile = diag_level();
    s->mouse_tap_state = mouse_handler_status(&g_mouse_state);
    s->mouse_tap_mask = g_mouse_state.requested_mask;
    s->mouse_tap_failures = g_mouse_state.failures;
    s->mouse_tap_retry_at_ns = __atomic_load_n(&g_mouse_state.retry_at,__ATOMIC_ACQUIRE);
    s->mouse_tap_retry_refusals = __atomic_load_n(&g_mouse_state.retry_refusals,__ATOMIC_RELAXED);
    s->mouse_tap_stale_samples = g_mouse_state.stale_samples;
    s->revision = diag_revision;
    s->epoch = diag_epoch;
    s->sequence = diag_history.sequence;
    s->overwritten = diag_history.overwritten;
    s->incident = diag_incident.id;
    s->incident_complete = diag_incident.complete;
    s->suppressed_incidents = diag_suppressed_incidents;
    s->queue_high_water = __atomic_load_n(&g_event_loop.queue.high_water,__ATOMIC_RELAXED);
    s->rejected_motion = __atomic_load_n(&g_event_loop.rejected_motion,__ATOMIC_RELAXED);
    s->rejected_ipc = __atomic_load_n(&g_event_loop.rejected_ipc,__ATOMIC_RELAXED);
    s->coalesced_motion = __atomic_load_n(&g_event_loop.coalesced_motion,__ATOMIC_RELAXED);
    s->overload_history_available = g_event_loop.overload.word != NULL;
    s->overload_history = g_event_loop.overload.prior;
    s->critical_overflow = __atomic_load_n(&g_event_loop.critical_overflow,__ATOMIC_RELAXED);
    s->diagnostic_tick_skipped = __atomic_load_n(&diag_tick_skipped,__ATOMIC_RELAXED);
    s->reconciliation_submitted = g_reconcile_submitted;
    s->reconciliation_completed = g_reconcile_completed;
    s->reconciliation_stale = g_reconcile_stale;
    s->reconciliation_deadline = g_reconcile_deadline;
    s->reconciliation_errors = g_reconcile_errors;
    s->reconciliation_partial = g_reconcile_partial;
    s->reconciliation_registration_attempts = g_reconcile_attempts;
    s->reconciliation_registration_prepared = g_reconcile_prepared;
    s->reconciliation_registration_prepare_failed = g_reconcile_prepare_failed;
    s->reconciliation_registration_prepare_stale = g_reconcile_prepare_stale;
    s->reconciliation_registered = g_reconcile_registered;
    s->reconciliation_registration_failed = g_reconcile_registration_failed;
    s->reconciliation_ordinary_deferred = g_reconcile_ordinary_deferred;
    s->title_observations_submitted = title_submitted;
    s->title_observations_completed = title_completed;
    s->title_observations_applied = title_applied;
    s->title_observations_superseded = title_superseded;
    s->title_observations_expired = title_expired;
    s->title_observations_failed = title_failed;
    s->title_observations_gone = title_gone;
    s->title_observations_allocation_failed = title_alloc_failed;
    s->application_observers_submitted = application_observer_submitted;
    s->application_observers_completed = application_observer_completed;
    s->application_observers_admitted = application_observer_admitted;
    s->application_observers_failed = application_observer_failed;
    s->application_observers_stale = application_observer_stale;
    s->application_observers_deferred = application_observer_deferred;
    s->application_observers_retire_submitted = application_retire_submitted;
    s->application_observers_retire_completed = application_retire_completed;
    s->application_observers_retire_inline = application_retire_inline;
    s->initial_discovery_submitted = application_initial_submitted;
    s->initial_discovery_completed = application_initial_completed;
    s->initial_discovery_applied = application_initial_applied;
    s->initial_discovery_fallback = application_initial_fallback;
    s->initial_discovery_windows = application_initial_windows;
    s->initial_discovery_collection_failed = application_initial_collection_failed;
    s->initial_discovery_stale = application_initial_stale;
    s->initial_discovery_inventory_mismatch = application_initial_inventory_mismatch;
    s->window_creation_submitted = window_creation_submitted;
    s->window_creation_completed = window_creation_completed;
    s->window_creation_applied = window_creation_applied;
    s->window_creation_fallback = window_creation_fallback;
    s->window_creation_discarded = window_creation_discarded;
    s->window_creation_inline = window_creation_inline;
    s->window_creation_registration_failed = window_creation_registration_failed;
    s->window_creation_collection_failed = window_creation_collection_failed;
    s->window_creation_revision_stale = window_creation_revision_stale;
    s->window_creation_context_stale = window_creation_context_stale;
    s->window_creation_identity_failed = window_creation_identity_failed;
    s->window_creation_identity_inline = window_creation_identity_inline;
    s->layout_effects_submitted = layout_effect_submitted;
    s->layout_effects_completed = layout_effect_completed;
    s->layout_effects_stale = layout_effect_stale;
    s->layout_effects_matched = layout_effect_matched;
    s->layout_effects_diverged = layout_effect_diverged;
    s->layout_effects_unobservable = layout_effect_unobservable;
    s->layout_effects_write_errors = layout_effect_write_errors;
    s->qualification_recovery_pid = qualification_recovery.pid;
    s->qualification_recovery_generation = qualification_recovery.generation;
    s->qualification_recovery_sid = qualification_recovery.sid;
    s->qualification_recovery_armed_ns = qualification_recovery.armed_ns;
    s->qualification_recovery_suppressed_id = qualification_recovery.suppressed_id;
    s->qualification_recovery_suppressed_count = qualification_recovery.suppressed_count;
    s->qualification_recovery_suppressed_ns = qualification_recovery.suppressed_ns;
    s->qualification_recovery_recovered_id = qualification_recovery.recovered_id;
    s->qualification_recovery_recovered_ns = qualification_recovery.recovered_ns;
    s->qualification_recovery_retired_ns = qualification_recovery.retired_ns;
}

static void diag_status_write(FILE *rsp, const struct diag_status *s)
{
    fprintf(rsp,"{\"schema\":1,\"session\":\"%s\",\"daemon_pid\":%d,\"space_gestures\":{\"submitted\":%llu,\"confirmed\":%llu"
                ",\"expired\":%llu,\"refused\":%llu}",
            s->session, s->daemon_pid, s->space_gestures_submitted,
            s->space_gestures_confirmed, s->space_gestures_expired, s->space_gestures_refused);
    fprintf(rsp,",\"mc_exit_unconfirmed\":%llu,\"mc_recovered_exits\":%llu,\"profile\":%u,\"mouse_tap\":{\"state\":\"%s\""
                ",\"mask\":%u,\"failures\":%u,\"retry_at_ns\":%llu,\"retry_refusals\":%llu,\"stale_samples\":%llu}",
            s->mc_exit_unconfirmed, s->mc_recovered_exits, s->profile,
            s->mouse_tap_state, s->mouse_tap_mask, s->mouse_tap_failures,
            s->mouse_tap_retry_at_ns, s->mouse_tap_retry_refusals, s->mouse_tap_stale_samples);
    fprintf(rsp,",\"revision\":%llu,\"epoch\":%llu,\"sequence\":%llu,\"overwritten\":%llu,\"incident\":%llu"
                ",\"incident_complete\":%s,\"suppressed_incidents\":%llu,\"queue_high_water\":%llu,\"rejected_motion\":%llu"
                ",\"rejected_ipc\":%llu,\"coalesced_motion\":%llu,\"critical_overflow\":%llu"
                ",\"diagnostic_tick_skipped\":%llu,\"reconciliation\":{\"submitted\":%llu,\"completed\":%llu,\"stale\":%llu"
                ",\"deadline\":%llu,\"errors\":%llu,\"partial\":%llu,\"registration_attempts\":%llu"
                ",\"registration_prepared\":%llu,\"registration_prepare_failed\":%llu,\"registration_prepare_stale\":%llu"
                ",\"registered\":%llu,\"registration_failed\":%llu,\"ordinary_deferred\":%llu}",
            s->revision, s->epoch, s->sequence,
            s->overwritten, s->incident, s->incident_complete ? "true" : "false",
            s->suppressed_incidents, s->queue_high_water, s->rejected_motion,
            s->rejected_ipc, s->coalesced_motion, s->critical_overflow,
            s->diagnostic_tick_skipped, s->reconciliation_submitted, s->reconciliation_completed,
            s->reconciliation_stale, s->reconciliation_deadline, s->reconciliation_errors,
            s->reconciliation_partial, s->reconciliation_registration_attempts, s->reconciliation_registration_prepared,
            s->reconciliation_registration_prepare_failed, s->reconciliation_registration_prepare_stale, s->reconciliation_registered,
            s->reconciliation_registration_failed, s->reconciliation_ordinary_deferred);
    fprintf(rsp,",\"border_send_failures\":%llu",s->border_send_failures);
    fprintf(rsp,",\"rule_placement_withheld\":%llu",s->rule_placement_withheld);
    const struct diag_subscription *sub = &s->subscription;
    fprintf(rsp,",\"window_subscription\":{\"updates\":%llu,\"rejected\":%llu,\"incomplete\":%llu",
            sub->updates,sub->rejected,sub->incomplete);
    if (sub->attempted_804) fprintf(rsp,",\"registration_804_error\":%d",sub->error_804);
    if (sub->attempted_808) fprintf(rsp,",\"registration_808_error\":%d",sub->error_808);
    if (sub->updates) {
        fprintf(rsp,",\"scope\":\"%s\",\"collected\":%d,\"submitted\":%s",
                sub->all_windows ? "tracked" : "feedback",sub->collected,sub->submitted ? "true" : "false");
        if (sub->submitted) fprintf(rsp,",\"requested\":%d,\"request_error\":%d",
                                    sub->collected,sub->request_error);
    }
    fputs(",\"accepted_identity_count\":null,\"delivered\":null}",rsp);
    if (!s->overload_history_available) {
        fputs(",\"prior_critical_overflow\":null",rsp);
    } else {
        uint64_t prior = s->overload_history;
        fprintf(rsp,",\"prior_critical_overflow\":{\"count\":%u",event_overload_count(prior));
        if (event_overload_count(prior))
            fprintf(rsp,",\"event_ordinal\":%u,\"owner\":%s",(unsigned)(prior&255),(prior&256)?"true":"false");
        fputc('}',rsp);
    }
    fprintf(rsp,",\"title_observations\":{\"submitted\":%llu,\"completed\":%llu,\"applied\":%llu,\"superseded\":%llu"
                ",\"expired\":%llu,\"failed\":%llu,\"gone\":%llu,\"allocation_failed\":%llu}",
            s->title_observations_submitted, s->title_observations_completed, s->title_observations_applied,
            s->title_observations_superseded, s->title_observations_expired, s->title_observations_failed,
            s->title_observations_gone, s->title_observations_allocation_failed);
    fprintf(rsp,",\"application_observers\":{\"submitted\":%llu,\"completed\":%llu,\"admitted\":%llu,\"failed\":%llu"
                ",\"stale\":%llu,\"deferred\":%llu,\"retire_submitted\":%llu,\"retire_completed\":%llu"
                ",\"retire_inline\":%llu}",
            s->application_observers_submitted, s->application_observers_completed, s->application_observers_admitted,
            s->application_observers_failed, s->application_observers_stale, s->application_observers_deferred,
            s->application_observers_retire_submitted, s->application_observers_retire_completed, s->application_observers_retire_inline);
    fprintf(rsp,",\"initial_discovery\":{\"submitted\":%llu,\"completed\":%llu,\"applied\":%llu,\"fallback\":%llu"
                ",\"windows\":%llu,\"collection_failed\":%llu,\"stale\":%llu,\"inventory_mismatch\":%llu}",
            s->initial_discovery_submitted, s->initial_discovery_completed, s->initial_discovery_applied,
            s->initial_discovery_fallback, s->initial_discovery_windows, s->initial_discovery_collection_failed,
            s->initial_discovery_stale, s->initial_discovery_inventory_mismatch);
    fprintf(rsp,",\"window_creation\":{\"submitted\":%llu,\"completed\":%llu,\"applied\":%llu,\"fallback\":%llu"
                ",\"discarded\":%llu,\"inline\":%llu,\"registration_failed\":%llu,\"collection_failed\":%llu"
                ",\"revision_stale\":%llu,\"context_stale\":%llu,\"identity_failed\":%llu,\"identity_inline\":%llu}",
            s->window_creation_submitted, s->window_creation_completed, s->window_creation_applied,
            s->window_creation_fallback, s->window_creation_discarded, s->window_creation_inline,
            s->window_creation_registration_failed, s->window_creation_collection_failed, s->window_creation_revision_stale,
            s->window_creation_context_stale, s->window_creation_identity_failed, s->window_creation_identity_inline);
    fprintf(rsp,",\"layout_effects\":{\"submitted\":%llu,\"completed\":%llu,\"stale\":%llu,\"matched\":%llu,\"diverged\":%llu"
                ",\"unobservable\":%llu,\"write_errors\":%llu}",
            s->layout_effects_submitted, s->layout_effects_completed, s->layout_effects_stale,
            s->layout_effects_matched, s->layout_effects_diverged, s->layout_effects_unobservable,
            s->layout_effects_write_errors);
    fprintf(rsp,",\"qualification_recovery\":{\"pid\":%d,\"generation\":%llu,\"sid\":%llu,\"armed_ns\":%llu"
                ",\"suppressed_id\":%u,\"suppressed_count\":%u,\"suppressed_ns\":%llu,\"recovered_id\":%u"
                ",\"recovered_ns\":%llu,\"retired_ns\":%llu}",
            s->qualification_recovery_pid, s->qualification_recovery_generation, s->qualification_recovery_sid,
            s->qualification_recovery_armed_ns, s->qualification_recovery_suppressed_id, s->qualification_recovery_suppressed_count,
            s->qualification_recovery_suppressed_ns, s->qualification_recovery_recovered_id, s->qualification_recovery_recovered_ns,
            s->qualification_recovery_retired_ns);
    fputs("}\n",rsp);
}

static void diag_command(FILE *rsp,char *message)
{
    diag_own_request=true;
    struct token cmd=get_token(&message), arg=get_token(&message), extra=get_token(&message);
    if(token_is_valid(extra)) { daemon_fail(rsp,"too many diagnostic arguments\n"); return; }
    if(token_equals(cmd,"--focus-state")) {
        if(token_is_valid(arg)) { daemon_fail(rsp,"unexpected diagnostic argument\n"); return; }
        // Explicit observation, not a structural snapshot or focus mutation.
        uint32_t menu=display_manager_active_display_id();
        uint64_t menu_sid=menu?display_space_id(menu):0;
        struct application *front=window_manager_focused_application(&g_window_manager);
        uint32_t actual=front?application_focused_window(front):0;
        struct window *window=actual?window_manager_find_window(&g_window_manager,actual):NULL;
        bool tracked=window && window->application==front;
        uint32_t did=actual?window_display_id(actual):0;
        uint64_t sid=did?display_space_id(did):0;
        uint64_t member=actual?window_single_space(actual):0;
        fprintf(rsp,"{\"schema\":1,\"session\":\"%s\",\"revision\":%llu,\"epoch\":%llu,"
            "\"cached_display\":%u,\"cached_space\":%llu,\"cached_front_pid\":%d,\"cached_window\":%u,"
            "\"menu_display\":%u,\"menu_space\":%llu,\"front_application_pid\":%d,"
            "\"ax_focused_window\":%u,\"ax_window_tracked\":%s,\"ax_window_display\":%u,"
            "\"ax_display_space\":%llu,\"ax_window_membership\":%llu,\"reconcile_pending\":%s}\n",
            diag_session,(unsigned long long)diag_revision,(unsigned long long)diag_epoch,
            g_display_manager.current_display_id,(unsigned long long)g_space_manager.current_space_id,
            g_process_manager.front_pid,g_window_manager.focused_window_id,menu,(unsigned long long)menu_sid,
            front?front->pid:0,actual,tracked?"true":"false",did,(unsigned long long)sid,
            (unsigned long long)member,focus_reconcile_pending?"true":"false");
        return;
    } else if(token_equals(cmd,"--qualification-arm-recovery")) {
        int pid=0;
        uint64_t sid=g_space_manager.current_space_id;
        struct space_label *label=space_manager_get_label_for_space(&g_space_manager,sid);
        if(!qualification_recovery_enabled() || qualification_recovery.pid ||
           !g_window_reconciliation_enabled ||
           g_mission_control_mode || !label ||
           space_manager_active_space()!=sid ||
           !token_is_positive_integer(arg,&pid) || pid<=0) {
            daemon_fail(rsp,"qualification recovery arm refused\n"); return;
        }
        struct application *app=window_manager_find_application(&g_window_manager,pid);
        if(!app || !qualification_recovery_scope(app,label) || app->is_hidden || !app->is_observing) {
            daemon_fail(rsp,"qualification recovery requires registered visible authorized fixture\n"); return;
        }
        int count=0;
        uint32_t *members=space_window_list(sid,&count,true);
        bool foreign=!members || count<=0 || count>64;
        unsigned owned=0;
        uint32_t anchor_id=0;
        bool native=qualification_recovery_env("YABAI_QUAL_REGISTRATION") &&
            string_equals(label->label,"yabai-registration-qualification");
        if(!foreign) for(int i=0;i<count;++i) {
            struct window *window=window_manager_find_window(&g_window_manager,members[i]);
            if(!window || window->application!=app || !qualification_window_in_space(members[i],sid))
                foreign=true;
            else { ++owned; anchor_id=members[i]; }
        }
        table_for (struct window *window,g_window_manager.window,{
            if(window->application==app && !qualification_window_in_space(window->id,sid)) foreign=true;
        })
        if(!owned || foreign || (native && owned!=1)) {
            daemon_fail(rsp,"qualification recovery requires isolated fixture Space\n"); return;
        }
        qualification_recovery=(struct qualification_recovery_state){
            .pid=app->pid,.generation=app->reconcile_generation,.sid=sid,.armed_ns=diag_now(),
            .anchor_id=native?anchor_id:0
        };
        fprintf(rsp,"{\"armed\":true,\"pid\":%d,\"sid\":%llu}\n",pid,(unsigned long long)sid);
        return;
    } else if(token_equals(cmd,"--enable") || token_equals(cmd,"--disable") || token_equals(cmd,"--profile")) {
        unsigned p=DIAG_STANDARD;
        if(token_equals(cmd,"--disable")) p=DIAG_OFF;
        if(token_equals(cmd,"--profile")) {
            if(token_equals(arg,"off")) p=DIAG_OFF;
            else if(token_equals(arg,"minimal")) p=DIAG_MINIMAL;
            else if(token_equals(arg,"standard")) p=DIAG_STANDARD;
            else if(token_equals(arg,"trace")) p=DIAG_TRACE;
            else { daemon_fail(rsp,"invalid diagnostic profile\n"); return; }
        } else if(token_is_valid(arg)) { daemon_fail(rsp,"unexpected diagnostic argument\n"); return; }
        diag_set_level(p);
    } else if(token_equals(cmd,"--check")) {
        if(token_is_valid(arg)&&!token_equals(arg,"all")&&!token_equals(arg,"structural")) {
            daemon_fail(rsp,"only structural checks implemented\n"); return;
        }
        diag_report_direct(rsp,DIAG_REPORT_CHECK); return;
    } else if(token_is_valid(arg)) { daemon_fail(rsp,"unexpected diagnostic argument\n"); return; }
    else if(token_equals(cmd,"--snapshot")) {
        diag_capture(&diag_snapshot);
        diag_snapshot_write(rsp,&diag_snapshot);
        return;
    } else if(token_equals(cmd,"--mark")) {
        if(!diag_level()) { daemon_fail(rsp,"enable recording before marking an incident\n"); return; }
        if(!diag_mark()) { daemon_fail(rsp,"incident slot occupied; export and explicitly clear first\n"); return; }
    } else if(token_equals(cmd,"--clear-incident")) {
        diag_incident_tick(&diag_incident,diag_now());
        if(diag_incident.active) { daemon_fail(rsp,"incident still collecting\n"); return; }
        memset(&diag_incident,0,sizeof diag_incident); memset(&diag_mark_snapshot,0,sizeof diag_mark_snapshot);
    } else if(token_equals(cmd,"--incident")) {
        diag_report_direct(rsp,DIAG_REPORT_INCIDENT); return;
    } else if(token_equals(cmd,"--registration-history")) {
        diag_report_direct(rsp,DIAG_REPORT_REGISTRATION); return;
    } else if(!token_equals(cmd,"--status")&&!token_equals(cmd,"--statistics")) {
        daemon_fail(rsp,"unknown diagnostics command\n"); return;
    }
    struct diag_status status;
    diag_status_capture(&status);
    diag_status_write(rsp,&status);
}
