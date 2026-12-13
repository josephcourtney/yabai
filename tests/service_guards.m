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
static FILE *job(const char *cmd)
{
    assert(strstr(cmd,"launchctl print gui/"));
    FILE *file = tmpfile();
    assert(file);
    if (loaded) fprintf(file,"\tpid = %d\n",launch_pid);
    rewind(file);
    return file;
}
static int finish_job(FILE *file) { fclose(file); return loaded ? 0 : 1 << 8; }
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
#define posix_spawn(pid, path, ...) ((void)(path), abort(), 1)
#define popen(cmd, mode) job(cmd)
#define pclose(file) finish_job(file)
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

int main(int argc, char **argv)
{
    @autoreleasepool {
        assert(argc==2);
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
        assert(service_install(false)==0);
        assert(service_read_plist_executable(path,actual,sizeof(actual))==SERVICE_PLIST_VALID);
        assert(!strcmp(current,actual));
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
