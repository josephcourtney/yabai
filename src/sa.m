#include "osax/protocol.h"
#include "osax/platform.h"
#include "misc/space_transfer.h"
#include "sa.h"

extern int csr_get_active_config(uint32_t *config);
#define CSR_ALLOW_UNRESTRICTED_FS 0x02
#define CSR_ALLOW_TASK_FOR_PID    0x04

extern char g_sa_socket_file[MAXLEN];

static char osax_base_dir[MAXLEN];
static char osax_contents_dir[MAXLEN];
static char osax_contents_macos_dir[MAXLEN];
static char osax_contents_res_dir[MAXLEN];
static char osax_info_plist[MAXLEN];
static char osax_payload_dir[MAXLEN];
static char osax_payload_contents_dir[MAXLEN];
static char osax_payload_contents_macos_dir[MAXLEN];
static char osax_payload_plist[MAXLEN];
static char osax_bin_payload[MAXLEN];
static char osax_bin_loader[MAXLEN];

static char sa_plist[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
    "<plist version=\"1.0\">\n"
    "<dict>\n"
    "<key>CFBundleDevelopmentRegion</key>\n"
    "<string>en</string>\n"
    "<key>CFBundleExecutable</key>\n"
    "<string>loader</string>\n"
    "<key>CFBundleIdentifier</key>\n"
    "<string>com.asmvik.yabai-osax</string>\n"
    "<key>CFBundleInfoDictionaryVersion</key>\n"
    "<string>6.0</string>\n"
    "<key>CFBundleName</key>\n"
    "<string>yabai</string>\n"
    "<key>CFBundlePackageType</key>\n"
    "<string>osax</string>\n"
    "<key>CFBundleShortVersionString</key>\n"
    "<string>"OSAX_VERSION"</string>\n"
    "<key>CFBundleVersion</key>\n"
    "<string>"OSAX_VERSION"</string>\n"
    "<key>NSHumanReadableCopyright</key>\n"
    "<string>Copyright © 2019 Åsmund Vikane. All rights reserved.</string>\n"
    "<key>OSAXHandlers</key>\n"
    "<dict>\n"
    "</dict>\n"
    "</dict>\n"
    "</plist>";

static char sa_bundle_plist[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
    "<plist version=\"1.0\">\n"
    "<dict>\n"
    "<key>CFBundleDevelopmentRegion</key>\n"
    "<string>en</string>\n"
    "<key>CFBundleExecutable</key>\n"
    "<string>payload</string>\n"
    "<key>CFBundleIdentifier</key>\n"
    "<string>com.asmvik.yabai-sa</string>\n"
    "<key>CFBundleInfoDictionaryVersion</key>\n"
    "<string>6.0</string>\n"
    "<key>CFBundleName</key>\n"
    "<string>payload</string>\n"
    "<key>CFBundlePackageType</key>\n"
    "<string>BNDL</string>\n"
    "<key>CFBundleShortVersionString</key>\n"
    "<string>"OSAX_VERSION"</string>\n"
    "<key>CFBundleVersion</key>\n"
    "<string>"OSAX_VERSION"</string>\n"
    "<key>NSHumanReadableCopyright</key>\n"
    "<string>Copyright © 2019 Åsmund Vikane. All rights reserved.</string>\n"
    "<key>NSPrincipalClass</key>\n"
    "<string></string>\n"
    "</dict>\n"
    "</plist>";

static void scripting_addition_set_path(void)
{
    snprintf(osax_base_dir, sizeof(osax_base_dir), "%s", "/Library/ScriptingAdditions/yabai.osax");

    snprintf(osax_contents_dir, sizeof(osax_contents_dir), "%s/%s", osax_base_dir, "Contents");
    snprintf(osax_contents_macos_dir, sizeof(osax_contents_macos_dir), "%s/%s", osax_contents_dir, "MacOS");
    snprintf(osax_contents_res_dir, sizeof(osax_contents_res_dir), "%s/%s", osax_contents_dir, "Resources");
    snprintf(osax_info_plist, sizeof(osax_info_plist), "%s/%s", osax_contents_dir, "Info.plist");

    snprintf(osax_payload_dir, sizeof(osax_payload_dir), "%s/%s", osax_contents_res_dir, "payload.bundle");
    snprintf(osax_payload_contents_dir, sizeof(osax_payload_contents_dir), "%s/%s", osax_payload_dir, "Contents");
    snprintf(osax_payload_contents_macos_dir, sizeof(osax_payload_contents_macos_dir), "%s/%s", osax_payload_contents_dir, "MacOS");
    snprintf(osax_payload_plist, sizeof(osax_payload_plist), "%s/%s", osax_payload_contents_dir, "Info.plist");

    snprintf(osax_bin_loader, sizeof(osax_bin_loader), "%s/%s", osax_contents_macos_dir, "loader");
    snprintf(osax_bin_payload, sizeof(osax_bin_payload), "%s/%s", osax_payload_contents_macos_dir, "payload");
}

static bool scripting_addition_create_directory(void)
{
    if (mkdir(osax_base_dir, 0755))                   goto err;
    if (mkdir(osax_contents_dir, 0755))               goto err;
    if (mkdir(osax_contents_macos_dir, 0755))         goto err;
    if (mkdir(osax_contents_res_dir, 0755))           goto err;
    if (mkdir(osax_payload_dir, 0755))                goto err;
    if (mkdir(osax_payload_contents_dir, 0755))       goto err;
    if (mkdir(osax_payload_contents_macos_dir, 0755)) goto err;
    return true;
err:
    return false;
}

static bool scripting_addition_write_file(char *buffer, unsigned int size, char *file, char *file_mode)
{
    FILE *handle = fopen(file, file_mode);
    if (!handle) return false;

    size_t bytes = fwrite(buffer, size, 1, handle);
    bool result = bytes == 1 && fflush(handle) == 0;
    if (fclose(handle) != 0) result = false;

    return result;
}

static bool scripting_addition_prepare_binaries(void)
{
    const char *paths[] = { osax_bin_loader, osax_bin_payload };
    for (size_t i=0;i<2;++i) {
        if (chmod(paths[i],0755)!=0) return false;
        char cmd[MAXLEN];
        int n=snprintf(cmd,sizeof cmd,"/usr/bin/codesign -f -s - %s 2>/dev/null",paths[i]);
        if(n<0 || (size_t)n>=sizeof cmd || system(cmd)!=0) return false;
        n=snprintf(cmd,sizeof cmd,"/usr/bin/codesign --verify %s 2>/dev/null",paths[i]);
        if(n<0 || (size_t)n>=sizeof cmd || system(cmd)!=0) return false;
    }
    return true;
}

static void scripting_addition_restart_dock(void)
{
    NSArray *dock = [NSRunningApplication runningApplicationsWithBundleIdentifier:@"com.apple.dock"];
    [dock makeObjectsPerformSelector:@selector(terminate)];
}

static uid_t sa_expected_uid;
static bool sa_expected_uid_set;

static bool scripting_addition_set_socket_path(void)
{
    const char *sudo_uid = getenv("SUDO_UID");

    uid_t uid = getuid();
    assert(uid == 0);

    if (!sudo_uid || !*sudo_uid) return false;
    char *end;
    errno = 0;
    unsigned long parsed = strtoul(sudo_uid, &end, 10);
    if (errno || *end || parsed == 0 || parsed > UINT32_MAX) return false;
    uid = (uid_t)parsed;

    struct passwd *pw = getpwuid(uid);
    if (!pw) return false;

    snprintf(g_sa_socket_file, sizeof(g_sa_socket_file), SA_SOCKET_PATH_FMT, pw->pw_name);
    sa_expected_uid = uid;
    sa_expected_uid_set = true;
    return true;
}

static bool scripting_addition_is_installed(void)
{
    if (osax_base_dir[0] == 0) scripting_addition_set_path();

    DIR *dir = opendir(osax_base_dir);
    if (!dir) return false;

    closedir(dir);
    return true;
}

static int scripting_addition_check(void)
{
    bool result = 0;
    NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];

    if (scripting_addition_is_installed()) {
        NSString *payload_path = [NSString stringWithUTF8String:osax_payload_dir];
        NSBundle *payload_bundle = [NSBundle bundleWithPath:payload_path];
        NSString *ns_version = [payload_bundle objectForInfoDictionaryKey:@"CFBundleVersion"];

        bool status = [ns_version isKindOfClass:[NSString class]] && string_equals([ns_version UTF8String], OSAX_VERSION);
        result = status ? 0 : 1;
    } else {
        result = 1;
    }

    [pool drain];
    return result;
}

static bool scripting_addition_remove(void)
{
    char cmd[MAXLEN];
    snprintf(cmd, sizeof(cmd), "%s %s %s", "rm -rf", osax_base_dir, "2>/dev/null");

    int code = system(cmd);
    return code == 0;
}

static int scripting_addition_install(void)
{
    umask(S_IWGRP | S_IWOTH);

    if ((scripting_addition_is_installed()) && (!scripting_addition_remove())) {
        return 1;
    }

    if (!scripting_addition_create_directory()) {
        goto cleanup;
    }

    if (!scripting_addition_write_file(sa_plist, strlen(sa_plist), osax_info_plist, "w")) {
        goto cleanup;
    }

    if (!scripting_addition_write_file(sa_bundle_plist, strlen(sa_bundle_plist), osax_payload_plist, "w")) {
        goto cleanup;
    }

    if (!scripting_addition_write_file((char *) __src_osax_loader, __src_osax_loader_len, osax_bin_loader, "wb")) {
        goto cleanup;
    }

    if (!scripting_addition_write_file((char *) __src_osax_payload, __src_osax_payload_len, osax_bin_payload, "wb")) {
        goto cleanup;
    }

    if (!scripting_addition_prepare_binaries()) goto cleanup;
    scripting_addition_restart_dock();
    return 0;

cleanup:
    scripting_addition_remove();
    return 2;
}

static int scripting_addition_connect(uint64_t deadline)
{
    uid_t uid = sa_expected_uid_set ? sa_expected_uid : geteuid();
    struct stat st;
    if (lstat(g_sa_socket_file, &st) != 0 || !S_ISSOCK(st.st_mode) ||
        st.st_uid != uid || (st.st_mode & 077)) return -1;
    int fd = ipc_connect(g_sa_socket_file, deadline);
    if (fd >= 0 && !ipc_peer_is(fd, uid)) { socket_close(fd); return -1; }
    return fd;
}

static bool scripting_addition_request_handshake_until(char *version, uint32_t *attrib, uint64_t deadline)
{
    unsigned char rsp[SA_SOCKET_BUFF_LEN];
    unsigned char bytes[3] = {1, 0, SA_OPCODE_HANDSHAKE};
    int fd = scripting_addition_connect(deadline);
    if (fd < 0) return false;
    bool result = false;
    if (ipc_write_exact(fd, bytes, sizeof bytes, deadline)) {
        shutdown(fd, SHUT_WR);
        size_t size = 0;
        while (size < sizeof rsp) {
            ssize_t n = ipc_recv(fd, rsp+size, sizeof rsp-size, deadline);
            if (n < 0) break;
            if (!n) {
                result = sa_handshake_parse(rsp,size,version,SA_SOCKET_BUFF_LEN,attrib);
                break;
            }
            size += (size_t)n;
        }
    }
    socket_close(fd);
    return result;
}

static bool scripting_addition_request_handshake(char *version, uint32_t *attrib)
{
    return scripting_addition_request_handshake_until(version, attrib, ipc_now_ms() + SA_HANDSHAKE_MS);
}

static int scripting_addition_perform_validation(void)
{
    uint32_t attrib = 0;
    char version[SA_SOCKET_BUFF_LEN] = {0};
    if (!scripting_addition_request_handshake(version,&attrib)) {
        notify("scripting-addition","connection failed or handshake malformed");
        return 1;
    }
    if (!string_equals(version,OSAX_VERSION)) {
        notify("scripting-addition","payload version mismatch; no automatic replacement");
        return 1;
    }
    if ((attrib&OSAX_ATTRIB_REQUIRED)!=OSAX_ATTRIB_REQUIRED) {
        notify("scripting-addition","partial capabilities (0x%X); full support not qualified",attrib);
        return 1;
    }
    notify("scripting-addition","payload v%s",version);
    return 0;
}

static bool scripting_addition_is_sip_friendly(void)
{
    uint32_t config = 0;
    csr_get_active_config(&config);

    if (!(config & CSR_ALLOW_UNRESTRICTED_FS)) {
        return false;
    }

    if (!(config & CSR_ALLOW_TASK_FOR_PID)) {
        return false;
    }

    return true;
}

#ifdef __arm64__
static bool scripting_addition_is_arm64e_enabled(void)
{
    char bootargs[2048];
    size_t len = sizeof(bootargs) - 1;

    if (sysctlbyname("kern.bootargs", bootargs, &len, NULL, 0) == 0) {
        if (strnstr(bootargs, "-arm64e_preview_abi", len)) {
            return true;
        }
    }

    return false;
}
#endif

static bool mach_loader_inject_payload(void)
{
    struct stat st;
    if(lstat(osax_bin_loader,&st)!=0 || !S_ISREG(st.st_mode) ||
       st.st_uid!=0 || (st.st_mode&022) || !(st.st_mode&S_IXUSR)) return false;
    if(lstat(osax_bin_payload,&st)!=0 || !S_ISREG(st.st_mode) ||
       st.st_uid!=0 || (st.st_mode&022)) return false;
    extern char **environ;
    char *args[]={osax_bin_loader,NULL};
    pid_t child=0;
    if(posix_spawn(&child,osax_bin_loader,NULL,NULL,args,environ)!=0) return false;
    uint64_t deadline=ipc_now_ms()+5000;
    int status;
    while(ipc_now_ms()<deadline) {
        pid_t done=waitpid(child,&status,WNOHANG);
        if(done==child) return WIFEXITED(status) && WEXITSTATUS(status)==0;
        if(done<0 && errno!=EINTR) return false;
        usleep(10000);
    }
    kill(child,SIGKILL);
    deadline=ipc_now_ms()+200;
    while(ipc_now_ms()<deadline) {
        pid_t done=waitpid(child,&status,WNOHANG);
        if(done==child || (done<0 && errno!=EINTR)) break;
        usleep(10000);
    }
    // Killing the loader is not proof that a remote operation did not run.
    return false;
}

int scripting_addition_uninstall(void)
{
    if (!scripting_addition_is_sip_friendly()) {
        warn("yabai: System Integrity Protection: Filesystem Protections and Debugging Restrictions must be disabled!\n");
        notify("scripting-addition", "System Integrity Protection: Filesystem Protections and Debugging Restrictions must be disabled!");
        return 1;
    }

    if (!is_root()) {
        warn("yabai: scripting-addition must be uninstalled as root!\n");
        notify("scripting-addition", "must be uninstalled as root!");
        return 1;
    }

    if (!scripting_addition_is_installed()) return  0;
    if (!scripting_addition_remove())       return -1;
    return 0;
}

int scripting_addition_load(void)
{
    int result = 0;
    NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];

    if (!is_root()) {
        warn("yabai: scripting-addition must be loaded as root!\n");
        notify("scripting-addition", "must be loaded as root!");
        result = 1;
        goto out;
    }

    if (!scripting_addition_is_sip_friendly()) {
        warn("yabai: System Integrity Protection: Filesystem Protections and Debugging Restrictions must be disabled!\n");
        notify("scripting-addition", "System Integrity Protection: Filesystem Protections and Debugging Restrictions must be disabled!");
        result = 1;
        goto out;
    }

    if (!sa_platform_local()) {
        warn("yabai: scripting-addition unsupported OS build/architecture\n");
        result = 1;
        goto out;
    }

    if (scripting_addition_check() != 0) {
        result = scripting_addition_install();
        goto out;
    }

#ifdef __arm64__
    if (!scripting_addition_is_arm64e_enabled()) {
        warn("yabai: missing required nvram boot-arg '-arm64e_preview_abi'!\n");
        notify("scripting-addition", "missing required nvram boot-arg '-arm64e_preview_abi'!");
        result = 1;
        goto out;
    }
#endif

    if (!mach_loader_inject_payload()) {
        warn("yabai: scripting-addition failed to inject payload into Dock.app!\n");
        notify("scripting-addition", "failed to inject payload into Dock.app!");
        result = 1;
        goto out;
    }

    if (scripting_addition_set_socket_path()) {
        result = scripting_addition_perform_validation();
    } else {
        result = 1;
    }

out:
    [pool drain];
    return result;
}

//
// NOTE(plus): Report whether the scripting addition is actually live, without root and
// without re-injecting. We talk to the payload's socket directly (handshake opcode), so
// this reflects the real running state inside Dock -- not just whether files are installed.
// Exit 0 only when the payload answers, matches this build's OSAX_VERSION, and advertises
// full support for the current macOS. Handy because a missing/outdated SA silently sends
// window moves down the slow, blocking AX path.
//
int scripting_addition_status(void)
{
    struct passwd *pw = getpwuid(geteuid());
    if (!pw) return 1;
    snprintf(g_sa_socket_file, sizeof(g_sa_socket_file), SA_SOCKET_PATH_FMT, pw->pw_name);

    uint32_t attrib = 0;
    char version[SA_SOCKET_BUFF_LEN] = {0};

    if (!scripting_addition_request_handshake(version, &attrib)) {
        fprintf(stdout, "scripting-addition: unavailable or invalid handshake (%s)\n", g_sa_socket_file);
        return 1;
    }

    if (!string_equals(version, OSAX_VERSION)) {
        fprintf(stdout, "scripting-addition: loaded but OUTDATED (payload v%s, this build expects v%s); refusing incompatible mutations\n", version, OSAX_VERSION);
        return 1;
    }

    fprintf(stdout,"scripting-addition: payload v%s capabilities 0x%02X (required 0x%02X)\n",
            version,attrib,OSAX_ATTRIB_REQUIRED);
    const struct { uint32_t bit; const char *name; } capabilities[]={
        {OSAX_ATTRIB_DOCK_SPACES,"Dock Spaces controller"},
        {OSAX_ATTRIB_DPPM,"desktop picture manager"},
        {OSAX_ATTRIB_ADD_SPACE,"add Space"},
        {OSAX_ATTRIB_REM_SPACE,"remove Space"},
        {OSAX_ATTRIB_MOV_SPACE,"move Space"},
        {OSAX_ATTRIB_SET_WINDOW,"front window"},
        {OSAX_ATTRIB_ANIM_TIME,"animation patch (intentionally disabled)"},
        {OSAX_ATTRIB_PLATFORM,"exact platform admission"}
    };
    for(size_t i=0;i<sizeof capabilities/sizeof capabilities[0];++i)
        fprintf(stdout,"  %s: %s\n",capabilities[i].name,
                (attrib&capabilities[i].bit)?"available":"unavailable");
    if ((attrib & OSAX_ATTRIB_REQUIRED) != OSAX_ATTRIB_REQUIRED) {
        fprintf(stdout, "scripting-addition: loaded v%s but capabilities incomplete (attrib 0x%X; 0x%X required)\n", version, attrib, OSAX_ATTRIB_REQUIRED);
        return 1;
    }

    fprintf(stdout, "scripting-addition: loaded and healthy (payload v%s)\n", version);
    return 0;
}

// Old payloads do not recognize this envelope and cannot execute it.
#define sa_payload_init() unsigned char bytes[SA_SOCKET_BUFF_LEN] = {0}; size_t length = 5; sa_last_result = SA_RESULT_REFUSED
#define pack(v) do { if (sizeof(v) > sizeof(bytes)-length) return false; memcpy(bytes+length, &(v), sizeof(v)); length += sizeof(v); } while (0)
#define sa_payload_send(op) (bytes[4] = (op), scripting_addition_send_bytes(bytes, length))

static _Thread_local enum sa_result sa_last_result = SA_RESULT_REFUSED;
enum sa_result scripting_addition_last_result(void) { return sa_last_result; }

static bool scripting_addition_send_bytes(unsigned char *bytes, size_t length)
{
    sa_last_result = SA_RESULT_REFUSED;
    if (length<5 || length>SA_SOCKET_BUFF_LEN || !sa_command_valid(bytes+4,length-4)) return false;
    uint16_t body_length=(uint16_t)(length-2);
    memcpy(bytes,&body_length,2);
    bytes[2]=SA_OPCODE_ENVELOPE; bytes[3]=SA_WIRE_REVISION;
    uint64_t deadline=ipc_now_ms()+SA_OPERATION_MS;
    char version[SA_SOCKET_BUFF_LEN];
    uint32_t attributes;
    uint32_t required = sa_required_attributes(bytes[4]) | OSAX_ATTRIB_PLATFORM;
    // Discover stale versions and unsupported capabilities before sending
    // a mutation. The envelope independently prevents version races.
    if (!scripting_addition_request_handshake_until(version, &attributes, deadline) ||
        strcmp(version, OSAX_VERSION) || (attributes & required) != required) return false;
    int fd=scripting_addition_connect(deadline);
    if(fd<0) return false;
    sa_last_result=SA_RESULT_UNCONFIRMED;
    if(ipc_write_exact(fd,bytes,length,deadline)) {
        shutdown(fd,SHUT_WR);
        unsigned char ack, extra;
        if(ipc_read_exact(fd,&ack,1,deadline) && ipc_recv(fd,&extra,1,deadline)==0) {
            if(ack==SA_ACK_ACCEPTED) sa_last_result=SA_RESULT_ACCEPTED;
            else if(ack==SA_ACK_REFUSED) sa_last_result=SA_RESULT_REFUSED;
        }
    }
    socket_close(fd);
    return sa_last_result==SA_RESULT_ACCEPTED;
}

bool scripting_addition_focus_space(uint64_t sid)
{
    sa_payload_init();
    pack(sid);
    return sa_payload_send(SA_OPCODE_SPACE_FOCUS);
}

bool scripting_addition_create_space(uint64_t sid)
{
    sa_payload_init();
    pack(sid);
    return sa_payload_send(SA_OPCODE_SPACE_CREATE);
}

bool scripting_addition_destroy_space(uint64_t sid)
{
    sa_payload_init();
    pack(sid);
    return sa_payload_send(SA_OPCODE_SPACE_DESTROY);
}

bool scripting_addition_move_space_to_display(uint64_t src_sid, uint64_t dst_sid, uint64_t src_prev_sid, bool focus)
{
    sa_payload_init();
    pack(src_sid);
    pack(dst_sid);
    pack(src_prev_sid);
    pack(focus);
    return sa_payload_send(SA_OPCODE_SPACE_MOVE);
}

bool scripting_addition_move_space_after_space(uint64_t src_sid, uint64_t dst_sid, bool focus)
{
    uint64_t dummy_sid = 0;
    sa_payload_init();
    pack(src_sid);
    pack(dst_sid);
    pack(dummy_sid);
    pack(focus);
    return sa_payload_send(SA_OPCODE_SPACE_MOVE);
}

bool scripting_addition_move_window(uint32_t wid, int x, int y)
{
    sa_payload_init();
    pack(wid);
    pack(x);
    pack(y);
    return sa_payload_send(SA_OPCODE_WINDOW_MOVE);
}

bool scripting_addition_set_opacity(uint32_t wid, float opacity, float duration)
{
    sa_payload_init();
    pack(wid);
    pack(opacity);
    pack(duration);
    return sa_payload_send(duration > 0.0f ? SA_OPCODE_WINDOW_OPACITY_FADE : SA_OPCODE_WINDOW_OPACITY);
}

bool scripting_addition_set_layer(uint32_t wid, int layer)
{
    sa_payload_init();
    pack(wid);
    pack(layer);
    return sa_payload_send(SA_OPCODE_WINDOW_LAYER);
}

bool scripting_addition_set_sticky(uint32_t wid, bool sticky)
{
    sa_payload_init();
    pack(wid);
    pack(sticky);
    return sa_payload_send(SA_OPCODE_WINDOW_STICKY);
}

bool scripting_addition_set_shadow(uint32_t wid, bool shadow)
{
    sa_payload_init();
    pack(wid);
    pack(shadow);
    return sa_payload_send(SA_OPCODE_WINDOW_SHADOW);
}

bool scripting_addition_focus_window(uint32_t wid)
{
    sa_payload_init();
    pack(wid);
    return sa_payload_send(SA_OPCODE_WINDOW_FOCUS);
}

bool scripting_addition_scale_window(uint32_t wid, float x, float y, float w, float h)
{
    sa_payload_init();
    pack(wid);
    pack(x);
    pack(y);
    pack(w);
    pack(h);
    return sa_payload_send(SA_OPCODE_WINDOW_SCALE);
}

bool scripting_addition_swap_window_proxy_in(struct window_animation *animation_list, int animation_count)
{
    sa_last_result = SA_RESULT_REFUSED;
    if (!animation_list || animation_count <= 0 || animation_count > SA_SOCKET_BUFF_LEN / 4) return false;
    uint32_t dummy_wid = 0;
    sa_payload_init();
    pack(animation_count);
    for (int i = 0; i < animation_count; ++i) {
        if (__atomic_load_n(&animation_list[i].skip, __ATOMIC_RELAXED)) {
            pack(dummy_wid);
        } else {
            pack(animation_list[i].wid);
            pack(animation_list[i].proxy.id);
        }
    }
    return sa_payload_send(SA_OPCODE_WINDOW_SWAP_PROXY_IN);
}

bool scripting_addition_swap_window_proxy_out(struct window_animation *animation_list, int animation_count)
{
    sa_last_result = SA_RESULT_REFUSED;
    if (!animation_list || animation_count <= 0 || animation_count > SA_SOCKET_BUFF_LEN / 4) return false;
    uint32_t dummy_wid = 0;
    sa_payload_init();
    pack(animation_count);
    for (int i = 0; i < animation_count; ++i) {
        if (__atomic_load_n(&animation_list[i].skip, __ATOMIC_RELAXED)) {
            pack(dummy_wid);
        } else {
            pack(animation_list[i].wid);
            pack(animation_list[i].proxy.id);
        }
    }
    return sa_payload_send(SA_OPCODE_WINDOW_SWAP_PROXY_OUT);
}

bool scripting_addition_order_window(uint32_t a_wid, int order, uint32_t b_wid)
{
    sa_payload_init();
    pack(a_wid);
    pack(order);
    pack(b_wid);
    return sa_payload_send(SA_OPCODE_WINDOW_ORDER);
}

extern int g_connection;
bool scripting_addition_order_window_in(uint32_t *window_list, int window_count)
{
    sa_last_result = SA_RESULT_REFUSED;
    if (!window_list || window_count <= 0 || window_count > SA_SOCKET_BUFF_LEN / 4) return false;
    uint32_t dummy_wid = 0;
    uint8_t ordered_in = 0;

    sa_payload_init();
    pack(window_count);
    for (int i = 0; i < window_count; ++i) {
        ordered_in = 0;
        if (SLSWindowIsOrderedIn(g_connection, window_list[i], &ordered_in) != kCGErrorSuccess) return false;
        if (ordered_in) {
            pack(dummy_wid);
        } else {
            pack(window_list[i]);
        }
    }
    return sa_payload_send(SA_OPCODE_WINDOW_ORDER_IN);
}

bool scripting_addition_move_window_list_to_space(uint64_t sid, uint32_t *window_list, int window_count)
{
    sa_last_result = SA_RESULT_REFUSED;
    if (!space_transfer_valid(sid, window_list, window_count)) return false;
    sa_payload_init();
    pack(sid);
    pack(window_count);
    for (int i = 0; i < window_count; ++i) {
        pack(window_list[i]);
    }
    return sa_payload_send(SA_OPCODE_WINDOW_LIST_TO_SPACE);
}

bool scripting_addition_move_window_to_space(uint64_t sid, uint32_t wid)
{
    sa_payload_init();
    pack(sid);
    pack(wid);
    return sa_payload_send(SA_OPCODE_WINDOW_TO_SPACE);
}

#undef sa_payload_init
#undef pack
#undef sa_payload_send
