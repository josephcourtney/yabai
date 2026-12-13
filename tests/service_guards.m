// Compile the actual service header with no launchctl, real home, daemon or socket.
#import <Foundation/Foundation.h>
#include <assert.h>
#include <libproc.h>
#include <mach-o/dyld.h>
#include <pwd.h>
#include <spawn.h>
#include <sys/wait.h>
#include "../src/misc/socket_io.h"
#include "../src/misc/log.h"
#define MAXLEN 512

static NSString *test_home;
static bool loaded, wrong_user, wrong_program, missing_socket, inject_write_failure, corrupt_stage;
static pid_t launch_pid, socket_pid;
static uint64_t fake_clock;
static int probes;
static struct passwd account = { .pw_name = "fake" };

static char *cfstring_copy(CFStringRef s) { return strdup([(__bridge NSString *)s UTF8String]); }
// Supply a pipe writer instead of a child. There is no subprocess or signal.
enum inspection_fault { NORMAL, UNKNOWN_TEXT, SPAWN_FAILURE, HANG_READ, HANG_EXIT, FAILED_WAIT, SIGNALED };
static enum inspection_fault fault;
static int write_end, held_open=-1, status_code, cancellations;
static bool canceled;
static int fake_pipe(int fds[2])
{
    int code=pipe(fds);
    if (!code) write_end=fds[1];
    return code;
}
static int fake_spawn(pid_t *pid,const char *path,const posix_spawn_file_actions_t *actions,
                      const posix_spawnattr_t *attr,char *const argv[],char *const env[])
{
    assert(actions && !attr && env && !strcmp(env[0],"LC_ALL=C"));
    assert(!strcmp(path,"/bin/launchctl") && !strcmp(argv[1],"print") && argv[2] && !argv[3]);
    if (fault==SPAWN_FAILURE) return EIO;
    *pid=123456;
    canceled=false;
    const char *label=strrchr(argv[2],'/')+1;
    bool present=loaded && !strcmp(label,"com.asmvik.yabai");
    status_code=present ? 0 : 113;
    if (fault==UNKNOWN_TEXT) {
        assert(dprintf(write_end,"Could not find domain\n")>0);
    } else if (present) {
        assert(dprintf(write_end,"%s = {\n\tstate = %s\n",argv[2],launch_pid ? "running":"not running")>0);
        if (launch_pid) assert(dprintf(write_end,"\tpid = %d\n",launch_pid)>0);
        assert(dprintf(write_end,"}\n")>0);
    } else {
        assert(dprintf(write_end,"Bad request.\nCould not find service \"%s\" in domain for user gui: %u\n",
                       label,(unsigned)getuid())>0);
    }
    if (fault==HANG_READ) held_open=dup(write_end);
    return 0;
}
static pid_t fake_wait(pid_t pid,int *status,int options)
{
    assert(pid==123456 && options==WNOHANG);
    if (fault==FAILED_WAIT) { errno=ECHILD; return -1; }
    if (!canceled && (fault==HANG_EXIT || fault==HANG_READ)) return 0;
    *status=(canceled || fault==SIGNALED) ? SIGKILL : status_code<<8;
    return pid;
}
static int fake_kill(pid_t pid,int sig)
{
    assert(pid==123456 && sig==SIGKILL);
    if (held_open>=0) { close(held_open); held_open=-1; }
    canceled=true;
    ++cancellations;
    return 0;
}
static int fake_poll(struct pollfd *fds,nfds_t count,int timeout)
{
    assert(count==1 && fds[0].events==POLLIN && timeout>0 && timeout<=2000);
    fake_clock+=timeout;
    return 0;
}
static int process_path(pid_t pid, char *path, uint32_t size)
{
    assert(pid == launch_pid);
    if (wrong_program) return 0;
    return _NSGetExecutablePath(path,&size) == 0 ? (int)strlen(path) : 0;
}
static int probe_socket(const char *path, uint64_t deadline)
{
    assert(!strcmp(path,"/tmp/yabai_fake.socket"));
    assert(deadline>fake_clock);
    ++probes;
    return missing_socket ? -1 : open("/dev/null",O_RDONLY);
}
static int fake_peer(int fd, int level, int opt, void *data, socklen_t *len)
{
    assert(fd>=0 && level==SOL_LOCAL && opt==LOCAL_PEERPID && *len==sizeof(pid_t));
    *(pid_t *)data=socket_pid;
    return 0;
}
static ssize_t checked_write(int fd, const void *buf, size_t length)
{
    if (inject_write_failure) { errno=ENOSPC; return -1; }
    if (corrupt_stage && length) {
        assert(write(fd, "!", 1)==1);
        assert(write(fd, (const char *)buf+1, length-1)==(ssize_t)length-1);
        return length;
    }
    return write(fd,buf,length);
}
#define file_exists(path) (access(path,F_OK)==0)
#define NSHomeDirectoryForUser(user) test_home
#define pipe fake_pipe
#define posix_spawn fake_spawn
#define waitpid fake_wait
#define kill fake_kill
#define poll fake_poll
#define proc_pidpath(pid,path,size) process_path(pid,path,size)
#define ipc_now_ms() fake_clock
#define ipc_connect(path,deadline) probe_socket(path,deadline)
#define ipc_peer_is(fd,uid) (!wrong_user)
#define getsockopt fake_peer
#define getpwuid(uid) (&account)
#define write checked_write
#define usleep(delay) do { fake_clock += (delay)/1000; } while (0)
#include "../src/misc/service.h"

static void make_plist(const char *path, NSArray *arguments, NSString *program)
{
    NSMutableDictionary *dict = [@{@"Label":@"com.asmvik.yabai",@"ProgramArguments":arguments} mutableCopy];
    if (program) dict[@"Program"]=program;
    assert([dict writeToFile:[NSString stringWithUTF8String:path] atomically:YES]);
    [dict release];
}

static void test_inspection(void)
{
    char text[1024];
    pid_t pid=42;
    const char *label="com.asmvik.yabai";
    snprintf(text,sizeof(text),"Could not find service \"%s\" in domain for user gui: %u\n",label,(unsigned)getuid());
    assert(service_parse_job(text,113,label,&pid)==SERVICE_JOB_ABSENT && !pid);
    assert(service_parse_job(text,112,label,&pid)==SERVICE_JOB_UNKNOWN);
    assert(service_parse_job(text,3,label,&pid)==SERVICE_JOB_UNKNOWN);
    assert(service_parse_job(text,113,"other",&pid)==SERVICE_JOB_UNKNOWN);
    strcat(text,"unexpected extra diagnostic");
    assert(service_parse_job(text,113,label,&pid)==SERVICE_JOB_UNKNOWN);
    const char *invalid[]={"\tpid = 42junk\n}","\tpid = 12\n\tpid = 13\n}","\tpid = 0\n}",
                           "\tpid = 42","\tpid = 42\n}\nextra","\t\tpid = 45\n}","}"};
    for (unsigned i=0;i<sizeof(invalid)/sizeof(*invalid);++i) {
        snprintf(text,sizeof(text),"gui/%u/%s = {\n\tstate = running\n%s",(unsigned)getuid(),label,invalid[i]);
        assert(service_parse_job(text,0,label,&pid)==SERVICE_JOB_UNKNOWN && pid==0);
    }
    snprintf(text,sizeof(text),"gui/%u/%s = {\n\tstate = running\n\tpid = 44\n\t\tpid = 12\n}\n",
             (unsigned)getuid(),label);
    assert(service_parse_job(text,0,label,&pid)==SERVICE_JOB_LOADED && pid==44);
    snprintf(text,sizeof(text),"gui/%u/%s = {\n\tstate = not running\n\tpid = 44\n}\n",
             (unsigned)getuid(),label);
    assert(service_parse_job(text,0,label,&pid)==SERVICE_JOB_UNKNOWN && !pid);
    snprintf(text,sizeof(text),"gui/%u/%s = {\n\tstate = changed format\n}\n",
             (unsigned)getuid(),label);
    assert(service_parse_job(text,0,label,&pid)==SERVICE_JOB_UNKNOWN && !pid);
    snprintf(text,sizeof(text),"gui/%u/%s = {\n\tstate = not running\n}\n",
             (unsigned)getuid(),label);
    assert(service_parse_job(text,0,label,&pid)==SERVICE_JOB_LOADED && !pid);
    for (int i=UNKNOWN_TEXT;i<=SIGNALED;++i) {
        fault=i;
        uint64_t start=fake_clock;
        assert(service_inspect_job(label,&pid,start+27)==SERVICE_JOB_UNKNOWN && !pid);
        assert(fake_clock-start<=27);
    }
    assert(cancellations==2 && held_open==-1);
    fault=HANG_READ;
    uint64_t start=fake_clock;
    assert(service_launchd_job(label,NULL)==SERVICE_JOB_UNKNOWN && fake_clock-start==2000);
    fault=NORMAL;
    FILE *large=tmpfile();
    char *buffer=malloc(SERVICE_PRINT_LIMIT+1);
    assert(buffer && large);
    memset(buffer,'x',SERVICE_PRINT_LIMIT+1);
    assert(fwrite(buffer,1,SERVICE_PRINT_LIMIT+1,large)==SERVICE_PRINT_LIMIT+1);
    rewind(large);
    assert(service_read_print(123456,fileno(large),buffer,fake_clock+10)==-1);
    free(buffer);
    fclose(large);
    fake_clock=0;
}

int main(int argc, char **argv)
{
    @autoreleasepool {
        assert(argc==2);
        test_inspection();
        test_home=[NSString stringWithUTF8String:argv[1]];
        assert([test_home.lastPathComponent isEqualToString:@"fake-home"]);
        char *path=populate_plist_path();
        char actual[4096], current[4096];
        assert(service_self_executable(current,sizeof(current)));
        NSString *exe=[NSString stringWithUTF8String:current];
        assert(!service_same_executable("relative","relative"));
        NSString *alias=[test_home stringByAppendingPathComponent:@"alias"];
        assert(!symlink(current,alias.fileSystemRepresentation));
        assert(service_same_executable(current,alias.fileSystemRepresentation));
        assert(!unlink(alias.fileSystemRepresentation));
        assert(!service_same_executable(current,alias.fileSystemRepresentation));

        // A missing hierarchy is created, and the exact path round trips through XML.
        fault=UNKNOWN_TEXT;
        assert(service_install(false)!=0 && access(path,F_OK)!=0);
        assert(service_start()!=0 && service_restart()!=0);
        fault=NORMAL;
        assert(service_install(false)==0);
        assert(service_read_plist_executable(path,actual,sizeof(actual))==SERVICE_PLIST_VALID);
        assert(!strcmp(current,actual));
        fault=SPAWN_FAILURE;
        assert(service_stop()!=0 && service_status()!=0);
        fault=NORMAL;
        struct stat st;
        assert(!lstat(path,&st) && (st.st_mode&0777)==0644);
        NSString *library=[test_home stringByAppendingPathComponent:@"Library"];
        NSString *moved=[test_home stringByAppendingPathComponent:@"moved"];
        assert(!rename(library.fileSystemRepresentation,moved.fileSystemRepresentation));
        assert(!symlink(moved.fileSystemRepresentation,library.fileSystemRepresentation));
        assert(!ensure_directory_exists(path));
        assert(service_install(true)!=0);
        assert(!unlink(library.fileSystemRepresentation));
        assert(!rename(moved.fileSystemRepresentation,library.fileSystemRepresentation));

        make_plist(path,@[exe,@"--config",@"/fake/config"],exe);
        assert(!lstat(path,&st));
        loaded=true;
        assert(service_install(true)==0);
        struct stat after;
        assert(!lstat(path,&after) && st.st_ino==after.st_ino);
        make_plist(path,@[exe],@"/different/program");
        assert(service_install(true)!=0);
        make_plist(path,@[exe,@1],nil);
        assert(service_install(true)!=0);
        make_plist(path,@[@"/old/path"],nil);
        assert(service_install(true)!=0);
        loaded=false;
        assert(service_install(false)!=0);
        assert(service_read_plist(path,actual,sizeof(actual),&st,NULL)==SERVICE_PLIST_VALID);
        make_plist(path,@[@"/changed/path"],nil);
        assert(service_install_internal(path,current,&st)!=0);
        assert(service_install_internal(path,current,NULL)!=0);
        inject_write_failure=true;
        assert(service_install(true)!=0);
        inject_write_failure=false;
        corrupt_stage=true;
        assert(service_install(true)!=0);
        corrupt_stage=false;
        assert(service_read_plist_executable(path,actual,sizeof(actual))==SERVICE_PLIST_VALID);
        assert(!strcmp(actual,"/changed/path"));
        assert(service_install(true)==0);
        assert(service_read_plist_executable(path,actual,sizeof(actual))==SERVICE_PLIST_VALID);
        assert(!strcmp(actual,current));
        assert(!link(path,alias.fileSystemRepresentation));
        assert(service_install(true)!=0);
        assert(!unlink(alias.fileSystemRepresentation));
        assert(!rename(path,alias.fileSystemRepresentation));
        assert(!symlink(alias.fileSystemRepresentation,path));
        assert(service_install(true)!=0);
        assert(!unlink(path));
        assert(!rename(alias.fileSystemRepresentation,path));

        launch_pid=socket_pid=44;
        loaded=true;
        assert(service_status()==0);
        probes=0;
        assert(service_wait_for_ready(0)==0 && probes==1);
        assert(service_wait_for_ready(44)!=0 && probes==1 && fake_clock==30000);
        wrong_program=true;
        assert(service_wait_for_ready(0)!=0 && probes==1);
        wrong_program=false;
        wrong_user=true;
        assert(!service_message_socket_reachable(44,fake_clock+10));
        wrong_user=false;
        socket_pid=45;
        assert(service_wait_for_ready(0)!=0);
        socket_pid=44;
        missing_socket=true;
        assert(service_wait_for_ready(0)!=0);
        missing_socket=false;
        assert(service_wait_for_ready(43)==0);
        free(path);
    }
    return 0;
}
