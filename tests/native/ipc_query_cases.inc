    static const char spaces[] = IPC_V2_TOKEN "\0query\0--spaces\0id\0";
    static const char displays[] = "query\0--displays\0id\0";
    static const char windows[] = IPC_TIMING_TOKEN "\0query\0--windows\0id\0";
    static const char illegal[] = IPC_TIMING_TOKEN "\0query\0--windows\0id\0extra\0";
    static const char restricted[] = IPC_V2_TOKEN "\0query\0--windows\0id\0--space\0";
    fd = submit(spaces,sizeof spaces);
    r = take();
    assert(r->id_query && r->kind==QUERY_IDS_SPACES && !r->ids);
    fixture_id = UINT64_C(4294967311);
    message_request_execute(r);
    fixture_id = 0;
    response(fd,"[{\n\t\"id\":4294967311\n}]\n");
    fd = submit(spaces,sizeof spaces);
    message_request_execute(take());
    response(fd,"inventory unavailable or incomplete");

    fd = submit(displays,sizeof displays);
    r = take();
    assert(r->id_query && !r->framed && r->kind==QUERY_IDS_DISPLAYS);
    fixture_id = 123;
    message_request_execute(r);
    static const char expected[] = "[{\n\t\"id\":123\n}]\n";
    char json[sizeof expected] = {0};
    assert(ipc_read_exact(fd,json,sizeof expected-1,ipc_now_ms()+2000));
    assert(!strcmp(json,expected));
    assert(!ipc_recv(fd,json,1,ipc_now_ms()+2000));
    close(fd);
    assert(!pthread_join(worker,NULL));

    fd = submit(windows,sizeof windows);
    r = take();
    assert(r->id_query && r->timed && r->kind==QUERY_IDS_WINDOWS);
    message_request_execute(r);
    uint32_t header[2];
    uint64_t trailer[7];
    assert(ipc_read_exact(fd,header,sizeof header,ipc_now_ms()+2000));
    assert(header[0]==IPC_V2_MAGIC && header[1]==sizeof expected-1);
    assert(ipc_read_exact(fd,json,header[1],ipc_now_ms()+2000));
    assert(!strcmp(json,expected));
    assert(ipc_read_exact(fd,trailer,sizeof trailer,ipc_now_ms()+2000));
    assert(trailer[0]==IPC_TIMING_MAGIC && trailer[1]);
    for (int i=2;i<7;++i) assert(trailer[i]>=trailer[i-1]);
    assert(!ipc_recv(fd,json,1,ipc_now_ms()+2000));
    close(fd);
    assert(!pthread_join(worker,NULL));
    response(submit(illegal,sizeof illegal),"malformed framed request");
    fd = submit(restricted,sizeof restricted);
    r = take();
    assert(!r->id_query);
    message_request_reject(r);
    response(fd,"event queue overloaded");
    assert(fixture_id_reads==4 && !message_outstanding);

    // Duplicate targets reuse the owner observation. Later IDs deliberately
    // collide with both cache slots, including a Space with identical low bits.
    static const char list_rules[] = IPC_V2_TOKEN "\0rule\0--list\0";
    for (int i=0; i<4; ++i) {
        struct rule row = {.effects={.did=i==2 ? 49 : 17,.sid=i==2 ? UINT64_C(4294967301) : 5}};
        buf_push(g_window_manager.rules,row);
    }
    for (unsigned trial=1; trial<=2; ++trial) {
        fd = submit(list_rules,sizeof list_rules);
        r = take();
        assert(r->policy==POLICY_RULES && !r->list);
        __atomic_add_fetch(&r->references,1,__ATOMIC_RELAXED);
        message_request_execute(r);
        response(fd,"\"display\":3,\n\t\"space\":6");
        assert(fixture_display_calls==3*trial && fixture_space_calls==3*trial);
        assert(r->list->count==4 && !r->failure);
        for (unsigned i=0; i<4; ++i) {
            assert(r->list->rows[i].rule.display==(i==2 ? 3 : 2));
            assert(r->list->rows[i].rule.space==(i==2 ? 6 : 4));
        }
        message_request_release(r);
    }
    buf_free(g_window_manager.rules);
    g_window_manager.rules=NULL;
