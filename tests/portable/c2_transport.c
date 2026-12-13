#define _POSIX_C_SOURCE 200809L
#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include "../../src/misc/runtime_socket.h"
#include "../../src/osax/protocol.h"
#include "../../src/osax/platform.h"
#include "../../src/osax/pattern_scan.h"

static void pause_ms(unsigned ms)
{
    struct timespec t = {ms/1000,(long)(ms%1000)*1000000};
    nanosleep(&t,NULL);
}

struct writer_args { int fd; const char *data; size_t size; unsigned ms; };
static void *fragment_writer(void *ctx)
{
    struct writer_args *a=ctx;
    for(size_t i=0;i<a->size;++i) {
        if(!ipc_write_exact(a->fd,a->data+i,1,ipc_now_ms()+300)) break;
        pause_ms(a->ms);
    }
    shutdown(a->fd,SHUT_WR);
    return NULL;
}

static void socket_pair(int f[2])
{
    assert(socketpair(AF_UNIX,SOCK_STREAM,0,f)==0);
    assert(ipc_prepare_socket(f[0]) && ipc_prepare_socket(f[1]));
}

static void connection_deadline(void)
{
    char directory[] = "/tmp/yabai-c2-XXXXXX";
    char path[sizeof directory + 8];
    assert(mkdtemp(directory));
    int n = snprintf(path, sizeof path, "%s/socket", directory);
    assert(n > 0 && (size_t)n < sizeof path);
    int server = ipc_listen(path, 2);
    assert(server >= 0);
    assert(ipc_connect(path, ipc_now_ms()) == -1 && errno == ETIMEDOUT);
    struct pollfd pending = { .fd = server, .events = POLLIN };
    assert(poll(&pending, 1, 0) == 0); // expired handshake never entered accept queue
    int client = ipc_connect(path, ipc_now_ms() + 1000);
    assert(client >= 0 && (fcntl(client, F_GETFL) & O_NONBLOCK));
    assert(poll(&pending, 1, 1000) == 1 && (pending.revents & POLLIN));
    int peer = accept(server, NULL, NULL);
    assert(peer >= 0);
    assert(ipc_write_exact(client, "q", 1, ipc_now_ms() + 100));
    char value;
    assert(ipc_read_exact(peer, &value, 1, ipc_now_ms() + 100) && value == 'q');
    close(peer); close(client); close(server);
    assert(unlink(path) == 0 && rmdir(directory) == 0);
    struct sockaddr_un addr;
    char long_path[sizeof addr.sun_path + 1];
    memset(long_path, 'x', sizeof long_path - 1);
    long_path[sizeof long_path - 1] = 0;
    assert(!ipc_address(long_path, &addr) && errno == ENAMETOOLONG);
    assert(!ipc_address("", &addr) && errno == EINVAL);
}

static void private_socket(void)
{
    char root[]="/tmp/yabai-runtime-XXXXXX";
    assert(mkdtemp(root));
    char dir[80],legacy[80],other[80];
    snprintf(dir,sizeof dir,"%s/private",root);
    snprintf(legacy,sizeof legacy,"%s/legacy",root);
    snprintf(other,sizeof other,"%s/other",root);
    struct ipc_endpoint ep,again;
    struct stat st;
    char selected[sizeof ep.path];
    assert(ipc_client_path(dir,selected,sizeof selected)==IPC_ROUTE_LEGACY);
    assert(lstat(dir,&st)<0 && errno==ENOENT);
    assert(ipc_client_path(dir,selected,3)==IPC_ROUTE_REFUSED);
    assert(!symlink(root,dir));
    assert(ipc_client_path(dir,selected,sizeof selected)==IPC_ROUTE_REFUSED);
    assert(ipc_publish_daemon(&ep,dir,legacy,4)<0);
    assert(!unlink(dir) && !mkdir(dir,0700) && !chmod(dir,0755));
    assert(ipc_client_path(dir,selected,sizeof selected)==IPC_ROUTE_REFUSED);
    assert(ipc_publish_daemon(&ep,dir,legacy,4)<0);
    assert(!chmod(dir,0700));
    assert(ipc_client_path(dir,selected,sizeof selected)==IPC_ROUTE_LEGACY);
    assert(!symlink(legacy,selected));
    assert(ipc_client_path(dir,selected,sizeof selected)==IPC_ROUTE_REFUSED);
    assert(!unlink(selected));
    int unexpected=open(selected,O_CREAT|O_EXCL|O_WRONLY,0600);
    assert(unexpected>=0 && !close(unexpected));
    assert(ipc_client_path(dir,selected,sizeof selected)==IPC_ROUTE_REFUSED);
    assert(!unlink(selected));
    assert(!symlink(dir,legacy));
    assert(ipc_publish_daemon(&ep,dir,legacy,4)<0);
    assert(!lstat(legacy,&st) && S_ISLNK(st.st_mode) && !unlink(legacy));
    int file=open(legacy,O_CREAT|O_EXCL|O_WRONLY,0600);
    assert(file>=0 && !close(file));
    assert(ipc_publish_daemon(&ep,dir,legacy,4)<0);
    assert(!lstat(legacy,&st) && S_ISREG(st.st_mode) && !unlink(legacy));
    int old=ipc_listen(legacy,4);
    assert(old>=0 && ipc_publish_daemon(&ep,dir,legacy,4)<0);
    assert(!close(old)); // a stale old-version socket can be replaced
    int server=ipc_publish_daemon(&ep,dir,legacy,4);
    assert(server>=0 && ipc_endpoint_matches(&ep.identity,legacy));
    assert(ipc_client_path(dir,selected,sizeof selected)==IPC_ROUTE_PRIVATE);
    assert(!strcmp(ep.path,selected));
    assert(!link(selected,other));
    assert(ipc_client_path(dir,selected,sizeof selected)==IPC_ROUTE_REFUSED);
    assert(!unlink(other));
    assert(!chmod(selected,0644));
    assert(ipc_client_path(dir,selected,sizeof selected)==IPC_ROUTE_REFUSED);
    assert(!chmod(selected,0600));
    assert(ipc_client_path(dir,selected,sizeof selected)==IPC_ROUTE_PRIVATE);
    assert(!lstat(legacy,&st) && st.st_nlink==2 && (st.st_mode&0777)==0600);
    assert(!lstat(dir,&st) && (st.st_mode&0777)==0700);
    for (int i=0;i<2;++i) {
        int client=ipc_connect(i?legacy:ep.path,ipc_now_ms()+500);
        assert(client>=0);
        struct pollfd ready={server,POLLIN,0};
        assert(poll(&ready,1,500)==1);
        int peer=accept(server,NULL,NULL);
        assert(peer>=0);
#ifdef __APPLE__
        assert(ipc_peer_is(peer,geteuid()) && ipc_peer_is(client,geteuid()));
#endif
        char c;
        assert(ipc_write_exact(client,"x",1,ipc_now_ms()+500));
        assert(ipc_read_exact(peer,&c,1,ipc_now_ms()+500) && c=='x');
        close(client); close(peer);
    }
    assert(ipc_publish_daemon(&again,dir,legacy,4)<0);
    assert(ipc_publish_daemon(&again,dir,other,4)<0);
    assert(ipc_endpoint_matches(&ep.identity,legacy) && !close(server));
    server=ipc_publish_daemon(&ep,dir,legacy,4);
    assert(server>=0 && ipc_endpoint_matches(&ep.identity,legacy));
    assert(!unlink(legacy));
    int replacement=ipc_listen(legacy,4);
    assert(replacement>=0 && !ipc_endpoint_matches(&ep.identity,legacy));
    enum ipc_client_route route=ipc_client_path(dir,selected,sizeof selected);
    assert(route==IPC_ROUTE_LEGACY);
    // After a downgrade the replacement still speaks V2. The old listener
    // has a live private name, but should never receive this request.
    uint64_t deadline=ipc_now_ms()+1000;
    int client=ipc_connect(route==IPC_ROUTE_LEGACY?legacy:selected,deadline);
    assert(client>=0);
    struct pollfd pending[]={{server,POLLIN,0},{replacement,POLLIN,0}};
    assert(poll(pending,2,500)==1 && (pending[1].revents&POLLIN));
    int peer=accept(replacement,NULL,NULL);
    assert(peer>=0 && ipc_prepare_socket(peer));
    const char body[]=IPC_V2_TOKEN "\0query\0--windows\0id\0";
    int32_t length=sizeof body, received=0;
    char buffer[sizeof body];
    assert(ipc_write_exact(client,&length,sizeof length,deadline));
    assert(ipc_write_exact(client,body,sizeof body,deadline) && !shutdown(client,SHUT_WR));
    assert(ipc_read_exact(peer,&received,sizeof received,deadline) && received==length);
    assert(ipc_read_exact(peer,buffer,sizeof buffer,deadline) && !memcmp(buffer,body,sizeof body));
    assert(ipc_recv(peer,buffer,1,deadline)==0);
    assert(ipc_reply_frame_write(peer,"[]",2,deadline) && !shutdown(peer,SHUT_WR));
    size_t size=0;
    assert(ipc_reply_frame_read(client,buffer,sizeof buffer,&size,deadline));
    assert(size==2 && !memcmp(buffer,"[]",2) && poll(pending,2,0)==0);
    close(peer);
    close(client);
    ipc_endpoint_cleanup(&ep,legacy);
    assert(!lstat(legacy,&st) && S_ISSOCK(st.st_mode));
    assert(!close(replacement) && !close(server) && !unlink(legacy));
    assert(!rmdir(dir) && !rmdir(root));
}

static void malformed_replies(void)
{
    // Every truncation of a complete, nonempty frame is an error.
    uint32_t header[2] = { IPC_V2_MAGIC, 3 };
    char frame[sizeof header + 4], buf[3];
    memcpy(frame, header, sizeof header);
    memcpy(frame + sizeof header, "abc!", 4);
    for (size_t bytes = 0; bytes <= sizeof frame; ++bytes) {
        int f[2];
        socket_pair(f);
        assert(ipc_write_exact(f[0], frame, bytes, ipc_now_ms() + 100));
        assert(shutdown(f[0], SHUT_WR) == 0);
        size_t size = 99;
        errno = ETIMEDOUT;
        bool ok = ipc_reply_frame_read(f[1], buf, sizeof buf, &size, ipc_now_ms()+100);
        if (bytes == sizeof header + 3) {
            assert(ok && size == 3 && memcmp(buf, "abc", 3) == 0);
        } else {
            assert(!ok && size == 0 && errno == EPROTO);
        }
        close(f[0]); close(f[1]);
    }

    int f[2];
    socket_pair(f);
    size_t size = 99;
    assert(!ipc_reply_frame_write(f[0], "a", IPC_REPLY_LIMIT+1u, ipc_now_ms()+100));
    assert(errno == EMSGSIZE);
    assert(!ipc_reply_frame_write(f[0], NULL, 1, ipc_now_ms()+100) && errno == EINVAL);
    struct pollfd pending = { .fd = f[1], .events = POLLIN };
    assert(poll(&pending, 1, 0) == 0); // no prefix written for a rejected body
    assert(ipc_write_exact(f[0], header, sizeof header, ipc_now_ms()+100));
    assert(!ipc_reply_frame_read(f[1], buf, 2, &size, ipc_now_ms()+100));
    assert(size == 0 && errno == EMSGSIZE);
    close(f[0]); close(f[1]);

    socket_pair(f);
    header[0] ^= 1;
    assert(ipc_write_exact(f[0], header, sizeof header, ipc_now_ms()+100));
    assert(!ipc_reply_frame_read(f[1], buf, sizeof buf, &size, ipc_now_ms()+100));
    assert(size == 0 && errno == EPROTO);
    close(f[0]); close(f[1]);

    socket_pair(f);
    assert(ipc_reply_frame_write(f[0], "abc", 3, ipc_now_ms()+100));
    assert(!ipc_reply_frame_read(f[1], buf, sizeof buf, &size, ipc_now_ms()+50));
    assert(size == 0 && errno == ETIMEDOUT); // valid body but no final EOF
    close(f[0]); close(f[1]);
}

static void *framed_writer(void *ctx)
{
    struct writer_args *a = ctx;
    assert(ipc_reply_frame_write(a->fd, a->data, a->size, ipc_now_ms()+a->ms));
    assert(shutdown(a->fd, SHUT_WR) == 0);
    return NULL;
}

static void partial_write(void)
{
    // Larger than the socket buffer, with nonconstant data to catch a
    // duplicated prefix or a skipped suffix on a resumed partial write.
    int f[2], buffer_size = 16384;
    socket_pair(f);
    assert(setsockopt(f[0], SOL_SOCKET, SO_SNDBUF, &buffer_size, sizeof buffer_size) == 0);
    char *data = malloc(IPC_REPLY_LIMIT), *reply = malloc(IPC_REPLY_LIMIT);
    assert(data && reply);
    for (size_t i = 0; i < IPC_REPLY_LIMIT; ++i) data[i] = (char)(i % 251);
    struct writer_args a = { f[0], data, IPC_REPLY_LIMIT, 5000 };
    pthread_t writer;
    assert(pthread_create(&writer, NULL, framed_writer, &a) == 0);
    size_t size = 0;
    assert(ipc_reply_frame_read(f[1], reply, IPC_REPLY_LIMIT, &size, ipc_now_ms()+5000));
    assert(pthread_join(writer, NULL) == 0);
    assert(size == IPC_REPLY_LIMIT && memcmp(data, reply, size) == 0);
    free(data); free(reply);
    close(f[0]); close(f[1]);
}

static void transport(void)
{
    assert(ipc_legacy_frame_valid("query\0--windows\0",17));
    assert(!ipc_legacy_frame_valid("query\0\0trailing\0",16));
    assert(!ipc_legacy_frame_valid("x\0x",3));
    assert(!ipc_legacy_frame_valid("\0\0",3));
    assert(!ipc_legacy_frame_valid("x\0",IPC_REQUEST_LIMIT+1u));
    int f[2]; char buf[64]; size_t n=0;
    socket_pair(f);
    struct writer_args a={f[0],"abcdef",6,10};
    pthread_t t;
    assert(pthread_create(&t,NULL,fragment_writer,&a)==0);
    assert(ipc_read_exact(f[1],buf,6,ipc_now_ms()+500));
    assert(memcmp(buf,"abcdef",6)==0);
    assert(pthread_join(t,NULL)==0);
    assert(ipc_recv(f[1],buf,1,ipc_now_ms()+100)==0);
    close(f[0]);close(f[1]);

    socket_pair(f);
    a=(struct writer_args){f[0],"abcdef",6,60};
    assert(pthread_create(&t,NULL,fragment_writer,&a)==0);
    uint64_t start=ipc_now_ms();
    assert(!ipc_read_exact(f[1],buf,6,start+140));
    assert(errno==ETIMEDOUT && ipc_now_ms()-start<1000);
    assert(pthread_join(t,NULL)==0);
    close(f[0]);close(f[1]);

    socket_pair(f);
    assert(ipc_reply_frame_write(f[0],"abc",3,ipc_now_ms()+100));
    shutdown(f[0],SHUT_WR);
    assert(ipc_reply_frame_read(f[1],buf,sizeof buf,&n,ipc_now_ms()+100)&&n==3);
    assert(memcmp(buf,"abc",3)==0);
    close(f[0]);close(f[1]);

    socket_pair(f);
    assert(ipc_reply_frame_write(f[0],NULL,0,ipc_now_ms()+100));
    shutdown(f[0],SHUT_WR);
    assert(ipc_reply_frame_read(f[1],buf,sizeof buf,&n,ipc_now_ms()+100)&&n==0);
    close(f[0]);close(f[1]);

    socket_pair(f);
    uint32_t header[]={IPC_V2_MAGIC,5};
    assert(ipc_write_exact(f[0],header,sizeof header,ipc_now_ms()+100));
    assert(ipc_write_exact(f[0],"a",1,ipc_now_ms()+100));
    shutdown(f[0],SHUT_WR);
    assert(!ipc_reply_frame_read(f[1],buf,sizeof buf,&n,ipc_now_ms()+100));
    close(f[0]);close(f[1]);

    socket_pair(f);
    header[1]=IPC_REPLY_LIMIT+1u;
    assert(ipc_write_exact(f[0],header,sizeof header,ipc_now_ms()+100));
    shutdown(f[0],SHUT_WR);
    assert(!ipc_reply_frame_read(f[1],buf,sizeof buf,&n,ipc_now_ms()+100));
    close(f[0]);close(f[1]);

    socket_pair(f);
    close(f[1]);
    assert(!ipc_write_exact(f[0],"x",1,ipc_now_ms()+100)); // no SIGPIPE
    close(f[0]);

    socket_pair(f);
    int small=1024;
    assert(setsockopt(f[0],SOL_SOCKET,SO_SNDBUF,&small,sizeof small)==0);
    char *large=calloc(IPC_REPLY_LIMIT,1);
    assert(large);
    start=ipc_now_ms();
    assert(!ipc_write_exact(f[0],large,IPC_REPLY_LIMIT,start+100));
    assert(errno==ETIMEDOUT && ipc_now_ms()-start<1000);
    free(large);close(f[0]);close(f[1]);
}

static void protocol(void)
{
    unsigned char b[64]={SA_OPCODE_WINDOW_FOCUS,1};
    assert(sa_command_valid(b,5));
    assert(!sa_command_valid(b,4));
    assert(!sa_command_valid(b,6));
    b[1]=0;assert(!sa_command_valid(b,5));
    b[0]=SA_OPCODE_WINDOW_SHADOW;b[1]=1;b[5]=2;
    assert(!sa_command_valid(b,6));
    b[5]=1;assert(sa_command_valid(b,6));

    memset(b,0,sizeof b);b[0]=SA_OPCODE_WINDOW_OPACITY_FADE;b[1]=1;
    float alpha=0.5f,duration=1.0f;
    memcpy(b+5,&alpha,4);memcpy(b+9,&duration,4);
    assert(sa_command_valid(b,13));
    alpha=NAN;memcpy(b+5,&alpha,4);assert(!sa_command_valid(b,13));
    alpha=0.5f;duration=INFINITY;memcpy(b+5,&alpha,4);memcpy(b+9,&duration,4);
    assert(!sa_command_valid(b,13));

    memset(b,0,sizeof b);b[0]=SA_OPCODE_WINDOW_SWAP_PROXY_IN;
    b[1]=2;b[9]=4;b[13]=5;
    assert(sa_command_valid(b,17)); // skipped first entry, second pair
    assert(!sa_command_valid(b,16));
    assert(!sa_command_valid(b,18));
    b[1]=255;b[2]=255;b[3]=255;b[4]=255;
    assert(!sa_command_valid(b,17));

    memset(b,0,sizeof b);b[0]=SA_OPCODE_WINDOW_LIST_TO_SPACE;b[1]=2;b[9]=1;b[13]=3;
    assert(sa_command_valid(b,17));
    b[13]=0;assert(!sa_command_valid(b,17));
    b[0]=255;assert(!sa_command_valid(b,17));

    char version[32];uint32_t attrs=0;
    unsigned char hs[12]={'2','.','1','.','3','4',0,0x80,0,0,0,'\n'};
    assert(sa_handshake_parse(hs,sizeof hs,version,sizeof version,&attrs));
    assert(strcmp(version,OSAX_VERSION)==0 && attrs==OSAX_ATTRIB_PLATFORM);
    for(size_t i=0;i<sizeof hs;++i) assert(!sa_handshake_parse(hs,i,version,sizeof version,&attrs));
    hs[6]='x';assert(!sa_handshake_parse(hs,sizeof hs,version,sizeof version,&attrs));
    assert(sa_required_attributes(SA_OPCODE_SPACE_MOVE)&OSAX_ATTRIB_MOV_SPACE);

    // Fixed-seed malformed input exercise: no accepted bytes are executed.
    uint32_t rng=1;
    for(unsigned i=0;i<100000;++i) {
        for(size_t j=0;j<sizeof b;++j) { rng=rng*1664525u+1013904223u;b[j]=(unsigned char)(rng>>24); }
        (void)sa_command_valid(b,i%sizeof b);
        (void)sa_handshake_parse(b,i%sizeof b,version,sizeof version,&attrs);
    }
}

static void patterns(void)
{
    const unsigned char data[]={0xa8,0x22,0x33,0,0xb9,0x22,0x44,0};
    size_t match=99;
    assert(sa_unique_pattern(data,sizeof data,"?8 22 33",4,&match)&&match==0);
    assert(sa_unique_pattern(data,sizeof data,"B? 22 44",4,&match)&&match==4);
    assert(!sa_unique_pattern(data,sizeof data,"?? 22",4,&match));
    assert(!sa_unique_pattern(data,1,"A8 22",1,&match));
    assert(!sa_unique_pattern(data,sizeof data,"??",1,&match));
    assert(!sa_unique_pattern(data,sizeof data,"G8 22",1,&match));
    const uint32_t context[]={0x52846528,0x6b0802bf,0x54000641};
    assert(sa_dock_spaces_context((const unsigned char *)context,sizeof context));
    assert(!sa_dock_spaces_context((const unsigned char *)context,8));
    uint32_t wrong[]={0x52846528,0x6b0802bf,0x54000640};
    assert(!sa_dock_spaces_context((const unsigned char *)wrong,sizeof wrong));
    wrong[2]=context[2]; wrong[0]^=32;
    assert(!sa_dock_spaces_context((const unsigned char *)wrong,sizeof wrong));
    assert(OSAX_ATTRIB_REQUIRED==0xBF);
    assert((0xBE & OSAX_ATTRIB_REQUIRED)!=OSAX_ATTRIB_REQUIRED);
    assert((0xBF & OSAX_ATTRIB_REQUIRED)==OSAX_ATTRIB_REQUIRED);
    assert(sa_platform_candidate("26A434",true));
    assert(!sa_platform_candidate("26A434",false));
    assert(!sa_platform_candidate("26A435",true));
    assert(!sa_platform_candidate(NULL,true));
}
int main(void)
{
    connection_deadline();private_socket();malformed_replies();partial_write();
    transport();protocol();patterns();
    puts("C2: framing, deadlines, disconnect, SA validation/fuzz, unique scan and exact build passed");
    return 0;
}
