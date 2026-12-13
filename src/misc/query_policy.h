#ifndef YABAI_QUERY_POLICY_H
#define YABAI_QUERY_POLICY_H

// Snapshots of rule --list and signal --list. Only capture may inspect
// the owner's buffers. No regex handles, scratch pointers or OS lookups
// survive the handoff. Indices in the response follow the owner's order.
enum policy_kind { POLICY_NONE, POLICY_RULES, POLICY_SIGNALS };

struct policy_row {
    char *label, *app, *title;
    union {
        struct {
            char *role, *subrole;
            struct rule_effects effects;
            uint16_t flags;
            int display, space;
        } rule;
        struct {
            char *command;
            int active;
            enum signal_type type;
        } signal;
    };
};

struct policy_list {
    enum policy_kind kind;
    unsigned count;
    size_t row_max;
    char *strings;
    struct policy_row rows[];
};

static enum policy_kind policy_query(const char *body, size_t size)
{
    static const char rules[] = DOMAIN_RULE "\0" COMMAND_RULE_LS "\0";
    static const char signals[] = DOMAIN_SIGNAL "\0" COMMAND_SIGNAL_LS "\0";
    if (size==sizeof rules && !memcmp(body,rules,size)) return POLICY_RULES;
    if (size==sizeof signals && !memcmp(body,signals,size)) return POLICY_SIGNALS;
    return POLICY_NONE;
}

static void policy_list_free(struct policy_list *list)
{
    if (list) free(list->strings);
    free(list);
}

// Measure and then relocate every string. The same field walk is used for
// both passes, including the scratchpad pointer inside the effect record.
static bool policy_strings(struct policy_list *list, size_t *bytes, uint64_t deadline)
{
    size_t limit = list->strings ? *bytes : IPC_REPLY_LIMIT;
    size_t used = 0;
    for (unsigned i=0; i<list->count; ++i) {
        if (!(i%128) && ipc_now_ms()>=deadline) return false;
        struct policy_row *row = &list->rows[i];
        bool rule = list->kind==POLICY_RULES;
        char **fields[] = {&row->label, &row->app, &row->title,
                           rule ? &row->rule.role : &row->signal.command,
                           &row->rule.subrole, &row->rule.effects.scratchpad};
        size_t start = used;
        for (unsigned j=0; j<(rule ? 6 : 4); ++j) {
            char *s = *fields[j];
            if (!s) continue;
            size_t n = strnlen(s,limit-used);
            if (n==limit-used) return false;
            if (list->strings) {
                memcpy(list->strings+used,s,n+1);
                *fields[j] = list->strings+used;
            }
            used += n+1;
        }
        if (used-start > list->row_max) list->row_max = used-start;
    }
    if (list->strings && used!=limit) return false;
    *bytes = used;
    return ipc_now_ms()<deadline;
}

static struct policy_list *policy_capture(enum policy_kind kind, uint64_t deadline)
{
    // Even an empty signal record requires more than 96 bytes of JSON.
    const unsigned max_count = IPC_REPLY_LIMIT/96;
    unsigned count = 0;
    if (ipc_now_ms()>=deadline) return NULL;
    if (kind==POLICY_RULES) {
        count = buf_len(g_window_manager.rules);
        if (count>max_count) return NULL;
    } else if (kind==POLICY_SIGNALS) {
        for (int type=SIGNAL_APPLICATION_LAUNCHED; type<SIGNAL_TYPE_COUNT; ++type) {
            unsigned n = buf_len(g_signal_event[type]);
            if (n>max_count-count) return NULL;
            count += n;
        }
    } else return NULL;

    struct policy_list *list = calloc(1,sizeof *list + count*sizeof *list->rows);
    if (!list) return NULL;
    list->kind = kind;
    list->count = count;
    if (kind==POLICY_RULES) {
        // Cache positive owner observations for this one list only. Aliases
        // force another lookup and never substitute a different identity.
        struct index_entry { uint64_t id; int index; };
        struct index_entry displays[32]={0}, spaces[64]={0};
        for (unsigned i=0; i<count; ++i) {
            if (ipc_now_ms()>=deadline) goto fail;
            const struct rule *r = &g_window_manager.rules[i];
            struct policy_row *row = &list->rows[i];
            row->label = r->label;
            row->app = r->app;
            row->title = r->title;
            row->rule.role = r->role;
            row->rule.subrole = r->subrole;
            row->rule.flags = r->flags;
            row->rule.effects = r->effects;
            uint32_t did = r->effects.did;
            uint64_t sid = r->effects.sid;
            if (did) {
                struct index_entry *e = &displays[did % array_count(displays)];
                if (e->id!=did) {
                    int index = display_manager_display_id_arrangement(did);
                    if (index>0) *e = (struct index_entry){did,index};
                    row->rule.display = index;
                } else row->rule.display = e->index;
            }
            if (sid) {
                struct index_entry *e = &spaces[sid % array_count(spaces)];
                if (e->id!=sid) {
                    if (ipc_now_ms()>=deadline) goto fail;
                    int index = space_manager_mission_control_index(sid);
                    if (index>0) *e = (struct index_entry){sid,index};
                    row->rule.space = index;
                } else row->rule.space = e->index;
            }
        }
    } else {
        unsigned i = 0;
        for (int type=SIGNAL_APPLICATION_LAUNCHED; type<SIGNAL_TYPE_COUNT; ++type) {
            for (int j=0; j<buf_len(g_signal_event[type]); ++j) {
                if (i>=count || (!(i%128) && ipc_now_ms()>=deadline)) goto fail;
                const struct signal *s = &g_signal_event[type][j];
                list->rows[i++] = (struct policy_row){
                    .label=s->label, .app=s->app, .title=s->title,
                    .signal={.command=s->command,.active=s->active,.type=type}
                };
            }
        }
        if (i!=count) goto fail;
    }
    size_t bytes = 0;
    if (!policy_strings(list,&bytes,deadline)) goto fail;
    if (bytes) {
        list->strings = malloc(bytes);
        if (!list->strings || !policy_strings(list,&bytes,deadline)) goto fail;
    }
    return list;
fail:
    policy_list_free(list);
    return NULL;
}

static bool policy_write(FILE *rsp, const struct policy_list *list, uint64_t deadline)
{
    if (!list || ipc_now_ms()>=deadline) return false;
    // A byte can expand to six JSON bytes. Reuse storage across rows.
    struct json_scratch scratch = {.capacity=list->row_max*6};
    if (scratch.capacity>IPC_REPLY_LIMIT) scratch.capacity=IPC_REPLY_LIMIT;
    if (scratch.capacity && !(scratch.memory=malloc(scratch.capacity))) return false;
    bool ok = fputc('[',rsp)!=EOF;
    ts_json_failed = false;
    for (unsigned i=0; ok && i<list->count; ++i) {
        if (ipc_now_ms()>=deadline || (i && fputc(',',rsp)==EOF)) { ok=false; break; }
        const struct policy_row *row = &list->rows[i];
        scratch.used = 0;
        if (list->kind==POLICY_RULES) {
            struct rule r = {.label=row->label,.app=row->app,.title=row->title,
                .role=row->rule.role,.subrole=row->rule.subrole,
                .effects=row->rule.effects,.flags=row->rule.flags};
            rule_write(rsp,&r,i,row->rule.display,row->rule.space,&scratch);
        } else {
            struct signal s = {.label=row->label,.app=row->app,.title=row->title,
                .active=row->signal.active,.command=row->signal.command};
            event_signal_write(rsp,&s,row->signal.type,i,&scratch);
        }
        ok = !ts_json_failed && !ferror(rsp);
    }
    free(scratch.memory);
    return ok && fputs("]\n",rsp)>=0 && ipc_now_ms()<deadline;
}

#endif
