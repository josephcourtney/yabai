// Use production framing, queue, worker, capture and serializer. Only the
// operation timeout is shortened. All connections are local socket pairs.
#include <assert.h>
#include "../../src/misc/socket_io.h"
#undef IPC_OPERATION_MS
#define IPC_OPERATION_MS 250
unsigned char __src_osax_payload[1], __src_osax_loader[1];
unsigned int __src_osax_payload_len, __src_osax_loader_len;
#include "../../src/manifest.m"

static void *serve_one(void *arg)
{
    int fd = (int)(intptr_t)arg;
    message_serve(fd);
    close(fd);
    return NULL;
}

static pthread_t worker;
static const char snapshot[] = IPC_V2_TOKEN "\0diagnostics\0--snapshot\0";
static int submit(const char *body, int32_t size)
{
    int fd[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, fd) == 0);
    assert(ipc_peer_is(fd[1], geteuid()));
    assert(ipc_prepare_socket(fd[0]));
    assert(write(fd[0], &size, sizeof size) == sizeof size);
    assert(write(fd[0], body, size) == size);
    assert(!shutdown(fd[0], SHUT_WR));
    assert(!pthread_create(&worker, NULL, serve_one, (void *)(intptr_t)fd[1]));
    return fd[0];
}

static struct message_request *take(void)
{
    struct event_queue_item item;
    uint64_t until = ipc_now_ms() + 2000;
    while (!event_queue_pop(&g_event_loop.queue, &item)) {
        assert(ipc_now_ms() < until);
        usleep(100);
    }
    assert(item.type == DAEMON_MESSAGE);
    return item.context;
}

static void response(int fd, const char *contains)
{
    char reply[4096] = {0};
    size_t size;
    assert(ipc_reply_frame_read(fd, reply, sizeof reply-1, &size, ipc_now_ms()+2000));
    assert(size && strstr(reply, contains));
    close(fd);
    assert(!pthread_join(worker, NULL));
}

static void *format_snapshot(void *arg)
{
    assert(!pthread_main_np());
    message_format_reply(arg);
    return NULL;
}

static void test_policy_queries(void)
{
    static const char rules[] = "rule\0--list\0";
    static const char signals[] = "signal\0--list\0";
    static const char framed[] = IPC_V2_TOKEN "\0signal\0--list\0";
    static const char extra[] = "rule\0--list\0extra\0";
    static const char timed[] = IPC_TIMING_TOKEN "\0signal\0--list\0";
    assert(policy_query(extra,sizeof extra)==POLICY_NONE);
    assert(policy_query(rules,sizeof rules-1)==POLICY_NONE);
    assert(policy_query(signals,sizeof signals)==POLICY_SIGNALS);
    assert(!policy_capture(POLICY_NONE,UINT64_MAX));
    assert(!policy_capture(POLICY_RULES,ipc_now_ms()));
    assert(ts_init(1024*1024));

    for (int i=0; i<2; ++i) {
        bool rule = i==0;
        char *name = strdup("x\t雪\n\"\\");
        if (rule) {
            struct rule row = {.label=name,.app=name,.title=name,.role=name,.subrole=name,.flags=RULE_ONE_SHOT,
                .effects={.manage=RULE_PROP_ON,.opacity=.25f,.scratchpad=name,.grid={3,5,1,2,2,3},
                          .layer=LAYER_ABOVE,.flags=RULE_LAYER|RULE_FOLLOW_SPACE}};
            buf_push(g_window_manager.rules,row);
            buf_push(g_window_manager.rules,((struct rule){0}));
        } else {
            struct signal row = {.label=name,.app=name,.title=name,.command=name,.active=1};
            buf_push(g_signal_event[SIGNAL_WINDOW_CREATED],row);
            buf_push(g_signal_event[SIGNAL_APPLICATION_LAUNCHED],((struct signal){.command="second"}));
        }
        struct message_request reference = {.body=calloc(sizeof signals+2,1)};
        memcpy(reference.body,rule ? rules : signals,rule ? sizeof rules : sizeof signals);
        message_format_reply(&reference);
        assert(!reference.failure && reference.size && g_temp_storage.used);
        assert(memmem(reference.reply,reference.size,"x\\t雪\\n",strlen("x\\t雪\\n")));
        ts_reset();
        struct message_request *r = message_request_create();
        assert(r);
        r->policy = rule ? POLICY_RULES : POLICY_SIGNALS;
        r->deadline = ipc_now_ms()+2000;
        r->completed = dispatch_semaphore_create(0);
        __atomic_add_fetch(&r->references,1,__ATOMIC_RELAXED);
        message_request_execute(r);
        assert(r->list && !r->reply && !r->failure && r->list->count==2);
        // Free every live row, poison the owner scratch and serialize on a
        // different thread. The handoff must not depend on either lifetime.
        free(name);
        buf_free(g_window_manager.rules);
        g_window_manager.rules=NULL;
        for (int j=0; j<SIGNAL_TYPE_COUNT; ++j) {
            buf_free(g_signal_event[j]);
            g_signal_event[j]=NULL;
        }
        memset(g_temp_storage.memory,0xaa,g_temp_storage.size);
        g_temp_storage.used=g_temp_storage.size;
        pthread_t writer;
        assert(!pthread_create(&writer,NULL,format_snapshot,r));
        assert(!pthread_join(writer,NULL));
        assert(!r->failure && r->size==reference.size && !memcmp(r->reply,reference.reply,r->size));
        assert(!policy_write(stdout,r->list,0));
        message_request_release(r);
        free(reference.body);
        free(reference.reply);
        ts_reset();
    }
    int fd = submit(rules,sizeof rules);
    struct message_request *r = take();
    assert(r->policy==POLICY_RULES && !r->list && !r->framed);
    message_request_execute(r);
    char text[4]={0};
    assert(ipc_read_exact(fd,text,3,ipc_now_ms()+2000) && !strcmp(text,"[]\n"));
    close(fd);
    assert(!pthread_join(worker,NULL));
    response(submit(timed,sizeof timed),"malformed framed request");
    static const char framed_rules[] = IPC_V2_TOKEN "\0rule\0--list\0";
    struct rule invalid = {.effects={.flags=RULE_LAYER,.layer=-1}};
    buf_push(g_window_manager.rules,invalid);
    for (int i=0;i<2;++i) {
        fd=submit(framed_rules,sizeof framed_rules);
        message_request_execute(take());
        response(fd,"policy list reply unavailable");
        g_window_manager.rules[0].effects.layer=LAYER_NORMAL;
        g_window_manager.rules[0].effects.opacity=NAN;
    }
    buf_free(g_window_manager.rules);
    g_window_manager.rules=NULL;

    fd=submit(framed_rules,sizeof framed_rules);
    r=take();
    response(fd,"request timed out");
    assert(message_outstanding==1 && r->policy==POLICY_RULES && !r->list);
    message_request_execute(r);
    assert(!message_outstanding);
    struct signal bad = {.command="\xc0"};
    buf_push(g_signal_event[SIGNAL_WINDOW_CREATED],bad);
    fd = submit(framed,sizeof framed);
    r = take();
    assert(r->policy==POLICY_SIGNALS && !r->list && r->framed);
    message_request_execute(r);
    response(fd,"policy list reply unavailable");
    struct signal *s = g_signal_event[SIGNAL_WINDOW_CREATED];
    s->command="a\nb";
    fd = submit(framed,sizeof framed);
    message_request_execute(take());
    response(fd,"\"action\":\"a\\nb\"");
    s->command=malloc(IPC_REPLY_LIMIT+1);
    memset(s->command,'a',IPC_REPLY_LIMIT);
    s->command[IPC_REPLY_LIMIT]=0;
    assert(!policy_capture(POLICY_SIGNALS,ipc_now_ms()+2000));
    free(s->command);
    buf_free(g_signal_event[SIGNAL_WINDOW_CREATED]);
    g_signal_event[SIGNAL_WINDOW_CREATED]=NULL;
    assert(!message_outstanding);
}

int main(void)
{
    assert(event_queue_init(&g_event_loop.queue, g_event_loop.slots, EVENT_QUEUE_CAPACITY));
    g_event_loop.semaphore = dispatch_semaphore_create(0);
    test_policy_queries();
    strcpy(diag_session, "session-A");
    int fd = submit(snapshot, sizeof snapshot);
    struct message_request *r = take();
    assert(r->snapshot && !r->reply);
    __atomic_add_fetch(&r->references, 1, __ATOMIC_RELAXED);
    message_request_execute(r);
    assert(diag_own_request);
    strcpy(diag_session, "session-B");
    response(fd, "\"session\":\"session-A\"");
    assert(r->size && !r->failure);
    message_request_release(r);

    static const char legacy[] = "diagnostics\0--snapshot\0";
    fd = submit(legacy, sizeof legacy);
    r = take();
    assert(!r->framed && r->snapshot);
    message_request_execute(r);
    char text[4096] = {0};
    size_t used = 0;
    for (;;) {
        assert(used < sizeof text - 1);
        ssize_t n = ipc_recv(fd, text + used, sizeof text - 1 - used, ipc_now_ms()+2000);
        assert(n >= 0);
        if (!n) break;
        used += n;
    }
    assert(text[0] == '{' && strstr(text, "\"session\":\"session-B\""));
    close(fd);
    assert(!pthread_join(worker, NULL));

    static const char extra[] = IPC_V2_TOKEN "\0diagnostics\0--snapshot\0forbidden\0";
    fd = submit(extra, sizeof extra);
    r = take();
    assert(!r->snapshot);
    message_request_execute(r);
    response(fd, "unexpected diagnostic argument");

    static const char status[] = IPC_V2_TOKEN "\0diagnostics\0--status\0";
    static const char stats[] = IPC_V2_TOKEN "\0diagnostics\0--statistics\0";
    uint64_t marker = EVENT_OVERLOAD_TAG | (UINT64_C(41)<<16) | 0x107;
    for (int i=0; i<3; ++i) {
        g_event_loop.overload = (struct event_overload){i ? &marker : NULL, i==2 ? marker : EVENT_OVERLOAD_TAG};
        rule_placement_withheld=4294967400ULL+i;
        __atomic_store_n(&border_send_failures,4294967300ULL+i,__ATOMIC_RELAXED);
        diag_subscription = (struct diag_subscription){.updates=i,.submitted=i==1,
            .collected=1024,.all_windows=true,.attempted_808=true,.error_808=0,
            .request_error=1001,.attempted_804=i==1,.error_804=-3};
        diag_revision = UINT64_C(4294967302);
        fd = submit(i ? status : stats,i ? sizeof status : sizeof stats);
        r = take();
        assert(r->status && !r->reply && !r->report);
        __atomic_add_fetch(&r->references,1,__ATOMIC_RELAXED);
        message_request_execute(r);
        rule_placement_withheld=0;
        __atomic_store_n(&border_send_failures,0,__ATOMIC_RELAXED);
        diag_subscription = (struct diag_subscription){0};
        g_event_loop.overload = (struct event_overload){0};
        diag_revision = 5;
        response(fd, "\"revision\":4294967302,");
        @autoreleasepool {
            NSData *data = [NSData dataWithBytes:r->reply length:r->size];
            NSDictionary *parsed = [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL];
            assert([parsed[@"schema"] intValue]==1 && [parsed[@"session"] isEqual:@"session-B"]);
            assert([parsed[@"rule_placement_withheld"] unsignedLongLongValue]==4294967400ULL+i);
            assert([parsed[@"border_send_failures"] unsignedLongLongValue]==4294967300ULL+i);
            NSDictionary *sub = parsed[@"window_subscription"];
            assert([sub[@"updates"] intValue] == i && [sub[@"registration_808_error"] isEqual:@0]);
            assert(sub[@"accepted_identity_count"] == [NSNull null] && sub[@"delivered"] == [NSNull null]);
            if (i==1) {
                assert([sub[@"requested"] isEqual:@1024] && [sub[@"request_error"] isEqual:@1001]);
                assert([sub[@"registration_804_error"] isEqual:@(-3)]);
            } else {
                assert(!sub[@"requested"] && !sub[@"request_error"] && !sub[@"registration_804_error"]);
                if (!i) assert(!sub[@"submitted"]);
                else assert([sub[@"submitted"] isEqual:@NO]);
            }
            id prior = parsed[@"prior_critical_overflow"];
            if (i==0) assert(prior==[NSNull null]);
            if (i==1) assert(([prior isEqual:@{@"count":@0}]));
            if (i==2) assert(([prior isEqual:@{@"count":@41,@"owner":@YES,@"event_ordinal":@7}]));
            assert([parsed[@"mouse_tap"][@"state"] isEqual:@"stopped"]);
            assert([parsed[@"qualification_recovery"][@"retired_ns"] isEqual:@0]);
        }
        message_request_release(r);
    }
    static const char bad_status[] = IPC_V2_TOKEN "\0diagnostics\0--status\0extra\0";
    fd = submit(bad_status,sizeof bad_status);
    r = take();
    assert(!r->status);
    message_request_execute(r);
    response(fd,"unexpected diagnostic argument");

    static const char check[] = IPC_V2_TOKEN "\0diagnostics\0--check\0structural\0";
    for (int i = 0; i < 2; ++i) {
        diag_set_level(i ? DIAG_STANDARD : DIAG_OFF);
        uint64_t before = diag_history.sequence;
        fd = submit(check, sizeof check);
        r = take();
        assert(r->report && r->report->kind==DIAG_REPORT_CHECK);
        message_request_execute(r);
        response(fd, "\"structural\":\"pass\"");
        assert(diag_history.sequence == before + i);
    }
    static const char cursor[] = IPC_V2_TOKEN "\0diagnostics\0--history\0" "0\0";
    fd = submit(cursor, sizeof cursor);
    r = take();
    assert(r->history && r->history->resume && !r->history->after);
    message_request_execute(r);
    response(fd, "\"gap\":false,\"events\":[{\"seq\":1");
    static const char future[] = IPC_V2_TOKEN "\0diagnostics\0--history\0" "2\0";
    fd = submit(future, sizeof future);
    message_request_execute(take());
    response(fd, "\"gap\":true,\"events\":[]");
    static const char invalid[] = IPC_V2_TOKEN "\0diagnostics\0--history\0" "1\0extra\0";
    response(submit(invalid, sizeof invalid), "invalid history cursor");
    static const char decisions[] = IPC_V2_TOKEN "\0diagnostics\0--management-history\0";
    fd = submit(decisions, sizeof decisions);
    r = take();
    assert(r->history && r->history->management && !r->history->resume);
    message_request_execute(r);
    response(fd, "\"title_events_aggregated\":0");
    fd = submit(snapshot, sizeof snapshot);
    message_request_reject(take());
    response(fd, "event queue overloaded");
    assert(!message_outstanding);

    static const char registration[] = IPC_V2_TOKEN "\0diagnostics\0--registration-history\0";
    static const char incident[] = IPC_V2_TOKEN "\0diagnostics\0--incident\0";
    static const char malformed[] = IPC_V2_TOKEN "\0diagnostics\0--check\0all\0extra\0";
    fd = submit(malformed,sizeof malformed);
    r = take();
    assert(!r->report);
    message_request_execute(r);
    response(fd,"too many diagnostic arguments");
    fd = submit(incident,sizeof incident);
    r = take();
    assert(r->report && r->report->kind==DIAG_REPORT_INCIDENT);
    message_request_execute(r);
    response(fd,"no incident");
    assert(diag_mark());
    diag_set_level(DIAG_OFF);
    diag_set_level(DIAG_STANDARD);
    assert(diag_incident.active && diag_incident.post_recording_interrupted);
    fd = submit(incident,sizeof incident);
    r = take();
    assert(r->report && r->report->kind==DIAG_REPORT_INCIDENT);
    message_request_execute(r);
    memset(&diag_incident,0,sizeof diag_incident);
    memset(&diag_mark_snapshot,0,sizeof diag_mark_snapshot);
    response(fd,"\"id\":2,\"complete\":false,\"pre_lost\":0,\"post_lost\":0,\"post_profile_changed\":true,\"post_recording_interrupted\":true");
    r1_note(&registration_recovery,(struct r1_key){42,99,7},11,12,R1_MISSING,0,13);
    fd = submit(registration,sizeof registration);
    r = take();
    assert(r->report && r->report->kind==DIAG_REPORT_REGISTRATION);
    message_request_execute(r);
    memset(&registration_recovery,0,sizeof registration_recovery);
    response(fd,"\"pid\":42,\"id\":99");
    assert(!message_outstanding);
    struct message_request *late[4];
    for (int i = 0; i < 4; ++i) {
        fd = i == 0 ? submit(check,sizeof check) : i == 1 ? submit(incident,sizeof incident) :
             i == 2 ? submit(registration,sizeof registration) : submit(snapshot,sizeof snapshot);
        late[i] = take();
        response(fd, "request timed out");
    }
    assert(message_outstanding == 4);
    response(submit(snapshot, sizeof snapshot), "request slots unavailable");
    struct event_queue_item item;
    assert(!event_queue_pop(&g_event_loop.queue, &item));
    diag_own_request = false;
    for (int i = 0; i < 4; ++i) message_request_execute(late[i]);
    assert(!message_outstanding && !diag_own_request);
    fd = submit(snapshot, sizeof snapshot);
    message_request_execute(take());
    response(fd, "\"session\":\"session-B\"");
    assert(!message_outstanding);
    dispatch_release(g_event_loop.semaphore);
}
