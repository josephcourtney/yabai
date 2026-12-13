// Only the capture side resolves model references or performs OS reads.
// IDs in nested arrays are stored by value, in their original order.
struct topology_row {
    uint64_t id;
    uint32_t uuid, label, first, last;
    int index, display;
    unsigned start, count;
    CGRect frame;
    const char *layout;
    bool focus, visible, fullscreen;
};

struct topology_query {
    uint64_t flags;
    unsigned count, used, capacity;
    bool displays, single;
    uint32_t *members;
    struct query_strings strings;
    struct topology_row rows[];
};

static void topology_free(struct topology_query *q)
{
    if (!q) return;
    free(q->strings.text);
    free(q->members);
    free(q);
}

static bool topology_members(struct topology_query *q, struct topology_row *r, int n)
{
    if (n<0 || (unsigned)n>QUERY_IDS_MAX_WINDOWS-q->used) return false;
    if (q->used+n>q->capacity) {
        unsigned capacity = max(q->used+n,2*q->capacity);
        capacity = min(capacity,QUERY_IDS_MAX_WINDOWS);
        uint32_t *items = realloc(q->members,capacity*sizeof *items);
        if (!items) return false;
        q->members = items;
        q->capacity = capacity;
    }
    r->start = q->used;
    r->count = n;
    q->used += n;
    return true;
}

static int space_manager_compare_query_id(const void *lhs, const void *rhs);

static uint64_t *query_display_spaces(uint32_t did, int *count)
{
    size_t bytes = QUERY_IDS_MAX_SPACES*sizeof(uint64_t)+8;
    if (!did || g_temp_storage.used>g_temp_storage.size || bytes>g_temp_storage.size-g_temp_storage.used)
        return NULL;
    uint64_t *ids = display_space_list(did,count);
    if (!ids || *count<=0 || *count>QUERY_IDS_MAX_SPACES) return NULL;
    if (*count>1) {
        uint64_t sorted[*count];
        memcpy(sorted,ids,sizeof sorted);
        qsort(sorted,*count,sizeof *sorted,space_manager_compare_query_id);
        for (int i=1;i<*count;++i) if (sorted[i]==sorted[i-1]) return NULL;
    }
    return ids;
}

static bool topology_display(struct topology_query *q, struct topology_row *r, uint32_t did)
{
    uint64_t f = q->flags;
    r->id = did;
    if (f & DISPLAY_PROPERTY_UUID) {
        CFStringRef uuid = display_uuid(did);
        bool ok = query_string(&q->strings,uuid,&r->uuid);
        if (uuid) CFRelease(uuid);
        if (!ok) return false;
    }
    if (f & DISPLAY_PROPERTY_INDEX) r->index = display_manager_display_id_arrangement(did);
    if (f & DISPLAY_PROPERTY_LABEL) {
        struct display_label *label = display_manager_get_label_for_display(&g_display_manager,did);
        if (label && !query_copy(&q->strings,label->label,&r->label)) return false;
    }
    if (f & DISPLAY_PROPERTY_FRAME) {
        r->frame = CGDisplayBounds(did);
        if (!window_query_frame_valid(r->frame)) return false;
    }
    if (f & DISPLAY_PROPERTY_SPACES) {
        int n = 0;
        uint64_t *ids = query_display_spaces(did,&n);
        if (!ids || !topology_members(q,r,n)) return false;
        int first = space_manager_mission_control_index(ids[0]);
        if (first<=0 || first>INT_MAX-n+1) return false;
        for (int i=0;i<n;++i) q->members[r->start+i] = first+i;
    }
    r->focus = did==g_display_manager.current_display_id;
    return true;
}

static bool topology_space(struct topology_query *q, struct topology_row *r, struct view *v)
{
    uint64_t f = q->flags;
    r->id = v->sid;
    if ((f & SPACE_PROPERTY_UUID) && !query_string(&q->strings,v->uuid,&r->uuid)) return false;
    if (f & SPACE_PROPERTY_INDEX) r->index = space_manager_mission_control_index(v->sid);
    if (f & SPACE_PROPERTY_LABEL) {
        struct space_label *label = space_manager_get_label_for_space(&g_space_manager,v->sid);
        if (label && !query_copy(&q->strings,label->label,&r->label)) return false;
    }
    if (f & SPACE_PROPERTY_TYPE) {
        if ((unsigned)v->layout>=array_count(view_type_str)) return false;
        r->layout = view_type_str[v->layout];
    }
    if (f & SPACE_PROPERTY_DISPLAY) r->display = display_manager_display_id_arrangement(space_display_id(v->sid));
    if (f & SPACE_PROPERTY_WINDOWS) {
        int n = 0;
        bool complete = false;
        uint32_t *ids = space_read_windows(&v->sid,1,0,&n,true,&complete);
        if (!complete || (n && !ids) || !topology_members(q,r,n)) return false;
        if (n) memcpy(q->members+r->start,ids,n*sizeof *ids);
    }
    if (f & SPACE_PROPERTY_FIRST_WINDOW) {
        struct window_node *first = window_node_find_first_leaf(v->root);
        if (first) r->first = first->window_order[0];
    }
    if (f & SPACE_PROPERTY_LAST_WINDOW) {
        struct window_node *last = window_node_find_last_leaf(v->root);
        if (last) r->last = last->window_order[0];
    }
    r->focus = v->sid==g_space_manager.current_space_id;
    if (f & SPACE_PROPERTY_IS_VISIBLE) r->visible = space_is_visible(v->sid);
    if (f & SPACE_PROPERTY_IS_FULLSCREEN) r->fullscreen = space_is_fullscreen(v->sid);
    return true;
}

static struct topology_query *topology_capture(bool displays, enum query_scope scope, uint64_t id,
                                               uint64_t flags, uint64_t deadline, struct view *direct)
{
    if (ipc_now_ms()>=deadline || (!id && scope!=QUERY_SCOPE_ALL && !direct)) return NULL;
    bool single = displays ? scope==QUERY_SCOPE_DISPLAY : scope==QUERY_SCOPE_SPACE;
    int n = 1;
    uint64_t *ids = &id;
    struct query_ids *all = NULL;
    if (scope==QUERY_SCOPE_ALL) {
        all = query_ids_capture(displays ? QUERY_IDS_DISPLAYS : QUERY_IDS_SPACES,deadline);
        if (!all) return NULL;
        ids = all->values;
        n = all->count;
    } else if (!single) {
        if (displays) return NULL;
        if (scope==QUERY_SCOPE_DISPLAY) ids = query_display_spaces(id,&n);
        else if (scope==QUERY_SCOPE_WINDOW) ids = window_space_list(id,&n);
        else return NULL;
    }
    struct topology_query *q = NULL;
    if (!ids || n<=0 || n>(displays ? QUERY_IDS_MAX_DISPLAYS : QUERY_IDS_MAX_SPACES)) goto fail;
    q = calloc(1,sizeof *q+n*sizeof *q->rows);
    if (!q) goto fail;
    q->displays = displays;
    q->single = single;
    q->count = n;
    q->flags = flags ? flags : UINT64_MAX;
    for (int i=0; i<n; ++i) {
        if (ipc_now_ms()>=deadline) goto fail;
        size_t start = q->strings.used;
        if (displays) {
            if (!topology_display(q,&q->rows[i],ids[i])) goto fail;
        } else {
            struct view *v = direct ? direct : space_manager_query_view(&g_space_manager,ids[i]);
            if (!v || v->sid!=ids[i] || !topology_space(q,&q->rows[i],v)) goto fail;
        }
        q->strings.row_max = max(q->strings.row_max,q->strings.used-start);
    }
    if (ipc_now_ms()>=deadline) goto fail;
    free(all);
    return q;
fail:
    free(all);
    topology_free(q);
    return NULL;
}

static bool topology_write_row(FILE *rsp, const struct topology_query *q, const struct topology_row *r,
                               struct json_scratch *scratch, uint64_t deadline)
{
    bool comma = false;
    scratch->used = 0;
    if (fputs("{\n",rsp)<0) return false;
    unsigned count = q->displays ? array_count(display_property_val) : array_count(space_property_val);
    for (unsigned i=0;i<count;++i) {
        uint64_t key = q->displays ? display_property_val[i] : space_property_val[i];
        if (!(q->flags & key)) continue;
        const char *name = q->displays ? display_property_str[i] : space_property_str[i];
        if (fprintf(rsp,"%s\t\"%s\":",comma ? ",\n" : "",name)<0) return false;
        comma = true;
        // The first four properties have the same wire names and bit values.
        _Static_assert((int)DISPLAY_PROPERTY_ID==(int)SPACE_PROPERTY_ID &&
                       (int)DISPLAY_PROPERTY_UUID==(int)SPACE_PROPERTY_UUID &&
                       (int)DISPLAY_PROPERTY_INDEX==(int)SPACE_PROPERTY_INDEX &&
                       (int)DISPLAY_PROPERTY_LABEL==(int)SPACE_PROPERTY_LABEL,"shared topology properties");
        if (key==SPACE_PROPERTY_ID) {
            if (q->displays) fprintf(rsp,"%d",(int32_t)r->id);
            else fprintf(rsp,"%lld",(long long)r->id);
        } else if (key==SPACE_PROPERTY_UUID) {
            fprintf(rsp,"\"%s\"",r->uuid ? query_text(&q->strings,r->uuid,scratch) : "<unknown>");
        } else if (key==SPACE_PROPERTY_INDEX) fprintf(rsp,"%d",r->index);
        else if (key==SPACE_PROPERTY_LABEL) fprintf(rsp,"\"%s\"",query_text(&q->strings,r->label,scratch));
        else if (key==(q->displays ? DISPLAY_PROPERTY_SPACES : SPACE_PROPERTY_WINDOWS)) {
            fputc('[',rsp);
            for (unsigned j=0;j<r->count;++j) {
                if (!(j%128) && ipc_now_ms()>=deadline) return false;
                if (fprintf(rsp,"%s%d",j ? ", " : "",(int32_t)q->members[r->start+j])<0) return false;
            }
            fputc(']',rsp);
        } else if (key==(q->displays ? DISPLAY_PROPERTY_HAS_FOCUS : SPACE_PROPERTY_HAS_FOCUS))
            fputs(json_bool(r->focus),rsp);
        else if (q->displays && key==DISPLAY_PROPERTY_FRAME)
            fprintf(rsp,"{\n\t\t\"x\":%.4f,\n\t\t\"y\":%.4f,\n\t\t\"w\":%.4f,\n\t\t\"h\":%.4f\n\t}",
                    r->frame.origin.x,r->frame.origin.y,r->frame.size.width,r->frame.size.height);
        else if (q->displays) return false;
        else switch (key) {
        case SPACE_PROPERTY_TYPE: fprintf(rsp,"\"%s\"",r->layout); break;
        case SPACE_PROPERTY_DISPLAY: fprintf(rsp,"%d",r->display); break;
        case SPACE_PROPERTY_FIRST_WINDOW: fprintf(rsp,"%d",(int32_t)r->first); break;
        case SPACE_PROPERTY_LAST_WINDOW: fprintf(rsp,"%d",(int32_t)r->last); break;
        case SPACE_PROPERTY_IS_VISIBLE: fputs(json_bool(r->visible),rsp); break;
        case SPACE_PROPERTY_IS_FULLSCREEN: fputs(json_bool(r->fullscreen),rsp); break;
        default: return false;
        }
        if (ts_json_failed || ferror(rsp)) return false;
    }
    return fputs("\n}",rsp)>=0;
}

static bool topology_write(FILE *rsp, const struct topology_query *q, uint64_t deadline, bool newline)
{
    if (!q || ipc_now_ms()>=deadline) return false;
    struct json_scratch scratch = {.capacity=min(q->strings.row_max*6,IPC_REPLY_LIMIT)};
    if (scratch.capacity && !(scratch.memory=malloc(scratch.capacity))) return false;
    bool ok = q->single || fputc('[',rsp)!=EOF;
    for (unsigned i=0; ok && i<q->count; ++i) {
        ok = ipc_now_ms()<deadline && (!i || fputc(',',rsp)!=EOF) &&
             topology_write_row(rsp,q,&q->rows[i],&scratch,deadline);
    }
    free(scratch.memory);
    return ok && (q->single || fputc(']',rsp)!=EOF) && (!newline || fputc('\n',rsp)!=EOF) &&
           !ferror(rsp) && ipc_now_ms()<deadline;
}

void display_serialize(FILE *rsp, uint32_t did, uint64_t flags)
{
    struct topology_query *q = topology_capture(true,QUERY_SCOPE_DISPLAY,did,flags,UINT64_MAX,NULL);
    if (!topology_write(rsp,q,UINT64_MAX,false)) ts_json_failed = true;
    topology_free(q);
}

void view_serialize(FILE *rsp, struct view *view, uint64_t flags)
{
    struct topology_query *q = topology_capture(false,QUERY_SCOPE_SPACE,view->sid,flags,UINT64_MAX,view);
    if (!topology_write(rsp,q,UINT64_MAX,false)) ts_json_failed = true;
    topology_free(q);
}
