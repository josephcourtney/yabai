#ifndef SERVICE_H
#define SERVICE_H

#define _PATH_LAUNCHCTL   "/bin/launchctl"
#define _NAME_YABAI_PLIST "com.asmvik.yabai"
#define _PATH_YABAI_PLIST "%s/Library/LaunchAgents/"_NAME_YABAI_PLIST".plist"

#define _YABAI_PLIST \
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n" \
    "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n" \
    "<plist version=\"1.0\">\n" \
    "<dict>\n" \
    "    <key>Label</key>\n" \
    "    <string>"_NAME_YABAI_PLIST"</string>\n" \
    "    <key>ProgramArguments</key>\n" \
    "    <array>\n" \
    "        <string>%s</string>\n" \
    "    </array>\n" \
    "    <key>EnvironmentVariables</key>\n" \
    "    <dict>\n" \
    "        <key>PATH</key>\n" \
    "        <string>%s</string>\n" \
    "    </dict>\n" \
    "    <key>RunAtLoad</key>\n" \
    "    <true/>\n" \
    "    <key>KeepAlive</key>\n" \
    "    <dict>\n" \
    "        <key>SuccessfulExit</key>\n" \
    " 	     <false/>\n" \
    " 	     <key>Crashed</key>\n" \
    " 	     <true/>\n" \
    "    </dict>\n" \
    "    <key>StandardOutPath</key>\n" \
    "    <string>/tmp/yabai_%s.out.log</string>\n" \
    "    <key>StandardErrorPath</key>\n" \
    "    <string>/tmp/yabai_%s.err.log</string>\n" \
    "    <key>ProcessType</key>\n" \
    "    <string>Interactive</string>\n" \
    "    <key>Nice</key>\n" \
    "    <integer>-20</integer>\n" \
    "</dict>\n" \
    "</plist>"

//
// NOTE(asmvik): A launchd service has the following states:
//
//          1. Installed / Uninstalled
//          2. Active (Enable / Disable)
//          3. Bootstrapped (Load / Unload)
//          4. Running (Start / Stop)
//

static int safe_exec(char *const argv[])
{
    pid_t pid;
    if (posix_spawn(&pid, argv[0], NULL, NULL, argv, NULL)) return 1;
    int status;
    pid_t result;
    do { result = waitpid(pid, &status, 0); } while (result == -1 && errno == EINTR);
    return result == pid && WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}

static char *populate_plist_path(void)
{
    CFStringRef home_ref = (__bridge CFStringRef) NSHomeDirectoryForUser(NULL);
    char *home = home_ref ? cfstring_copy(home_ref) : NULL;

    if (!home) {
        error("yabai: unable to retrieve home directory! abort..\n");
    }

    int size = strlen(_PATH_YABAI_PLIST)-2 + strlen(home) + 1;
    char *result = malloc(size);
    if (!result) {
        error("yabai: could not allocate memory for plist path! abort..\n");
    }

    memset(result, 0, size);
    snprintf(result, size, _PATH_YABAI_PLIST, home);
    free(home);

    return result;
}

// Service identity is the absolute executable selected by the caller, not
// whichever yabai happens to be on PATH (which may be Homebrew's binary).
static bool service_self_executable(char *output, size_t capacity)
{
    char path[4096];
    uint32_t length = sizeof(path);
    if (!output || capacity < PATH_MAX ||
        _NSGetExecutablePath(path, &length) != 0) return false;
    return realpath(path, output) != NULL;
}

static bool service_same_executable(const char *left, const char *right)
{
    if (!left || !right || left[0] != '/' || right[0] != '/') return false;
    char a[4096], b[4096];
    if (realpath(left, a) && realpath(right, b)) {
        return strcmp(a, b) == 0;
    }
    // A removed binary is never silently treated as the current executable.
    return false;
}

enum service_plist_state
{
    SERVICE_PLIST_MISSING,
    SERVICE_PLIST_VALID,
    SERVICE_PLIST_INVALID
};

// Resolve the home once. Pin both components below it without following
// symlinks, even when a complete LaunchAgents directory already exists.
static int service_parent_fd(const char *path, bool create)
{
    const char *leaf = path ? strrchr(path, '/') : NULL;
    const char suffix[] = "/Library/LaunchAgents";
    size_t n = leaf ? (size_t)(leaf-path) : 0;
    if (!leaf || !leaf[1] || path[0] != '/' || n < sizeof(suffix) || n >= PATH_MAX ||
        memcmp(leaf-(sizeof(suffix)-1), suffix, sizeof(suffix)-1) != 0) {
        errno = EINVAL;
        return -1;
    }
    char home[PATH_MAX];
    n -= sizeof(suffix)-1;
    memcpy(home, path, n);
    home[n] = 0;
    int flags = O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW;
    int parent = open(home, flags);
    if (parent < 0) return -1;
    const char *parts[] = {"Library", "LaunchAgents"};
    for (int i = 0; ; ++i) {
        struct stat st;
        if (fstat(parent, &st) != 0 || st.st_uid != geteuid()) {
            close(parent);
            errno = EACCES;
            return -1;
        }
        if (i == 2) return parent;
        int child = openat(parent, parts[i], flags);
        if (child < 0 && create && errno == ENOENT &&
            (mkdirat(parent, parts[i], 0755) == 0 || errno == EEXIST))
            child = openat(parent, parts[i], flags);
        int saved = errno;
        close(parent);
        if (child < 0) { errno = saved; return -1; }
        parent = child;
    }
}

static inline bool ensure_directory_exists(char *plist_path)
{
    int parent = service_parent_fd(plist_path, true);
    if (parent < 0) return false;
    close(parent);
    return true;
}

// Program, when present, overrides argv[0] in launchd. Never silently start
// a different executable or accept a string truncated at an embedded NUL.
static bool service_parse_plist(NSData *data, char *configured, size_t capacity, NSArray **args)
{
    NSDictionary *plist = [NSPropertyListSerialization propertyListWithData:data
        options:NSPropertyListImmutable format:NULL error:NULL];
    if (![plist isKindOfClass:[NSDictionary class]]) return false;
    id label = [plist objectForKey:@"Label"];
    id arguments = [plist objectForKey:@"ProgramArguments"];
    if (![label isKindOfClass:[NSString class]] ||
        ![label isEqualToString:[NSString stringWithUTF8String:_NAME_YABAI_PLIST]] ||
        ![arguments isKindOfClass:[NSArray class]] || ![arguments count]) return false;
    for (id argument in arguments) {
        if (![argument isKindOfClass:[NSString class]]) return false;
        const char *text = [argument UTF8String];
        if (!text || strlen(text) != [argument lengthOfBytesUsingEncoding:NSUTF8StringEncoding]) return false;
    }
    NSString *executable = [arguments objectAtIndex:0];
    id program = [plist objectForKey:@"Program"];
    if (program && ![executable isEqual:program]) return false;
    const char *value = [executable UTF8String];
    if (!configured || !value || value[0] != '/' || strlen(value) >= capacity) return false;
    memcpy(configured, value, strlen(value) + 1);
    if (args) *args = arguments;
    return true;
}

static enum service_plist_state service_read_plist(const char *path, char *configured,
                                                   size_t capacity, struct stat *identity, NSArray **args)
{
    if (configured && capacity) configured[0] = 0;
    if (!path) return SERVICE_PLIST_INVALID;
    const char *leaf = strrchr(path, '/');
    int fd;
    if (leaf && !strcmp(leaf+1, _NAME_YABAI_PLIST ".plist")) {
        int parent = service_parent_fd(path, false);
        if (parent < 0) return errno == ENOENT ? SERVICE_PLIST_MISSING : SERVICE_PLIST_INVALID;
        fd = openat(parent, leaf+1, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
        int saved = errno;
        close(parent);
        errno = saved;
    } else {
        fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    }
    if (fd < 0) return errno == ENOENT ? SERVICE_PLIST_MISSING : SERVICE_PLIST_INVALID;
    struct stat st;
    bool valid = fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == geteuid() &&
                 st.st_nlink == 1 && st.st_size > 0 && st.st_size <= 1024*1024;
    if (valid) {
        NSMutableData *data = [NSMutableData dataWithLength:(NSUInteger)st.st_size];
        size_t offset = 0;
        while (data && offset < (size_t)st.st_size) {
            ssize_t count = read(fd, (char *)[data mutableBytes]+offset, (size_t)st.st_size-offset);
            if (count < 0 && errno == EINTR) continue;
            if (count <= 0) break;
            offset += count;
        }
        valid = offset == (size_t)st.st_size && service_parse_plist(data, configured, capacity, args);
    }
    close(fd);
    if (valid && identity) *identity = st;
    return valid ? SERVICE_PLIST_VALID : SERVICE_PLIST_INVALID;
}

static enum service_plist_state service_read_plist_executable(const char *path,
                                                              char *configured,
                                                              size_t capacity)
{
    return service_read_plist(path, configured, capacity, NULL, NULL);
}

enum service_job_state { SERVICE_JOB_UNKNOWN, SERVICE_JOB_ABSENT, SERVICE_JOB_LOADED };
#define SERVICE_PRINT_LIMIT (128u*1024u)

// launchctl(1) explicitly makes no stability guarantee for print output.
// Refuse unrecognized diagnostics, malformed PID lines and truncated jobs.
static enum service_job_state service_parse_job(char *text, int code, const char *label, pid_t *pid)
{
    if (pid) *pid = 0;
    char expected[256];
    if (code == 113) {
        const char bad_request[] = "Bad request.\n";
        if (!strncmp(text, bad_request, sizeof(bad_request)-1)) text += sizeof(bad_request)-1;
        int n = snprintf(expected, sizeof(expected),
                         "Could not find service \"%s\" in domain for user gui: %u", label, (unsigned)getuid());
        if (n > 0 && n < (int)sizeof(expected) && !strncmp(text, expected, n) &&
            text[n+strspn(text+n,"\r\n")] == 0) return SERVICE_JOB_ABSENT;
        return SERVICE_JOB_UNKNOWN;
    }
    if (code != 0) return SERVICE_JOB_UNKNOWN;
    int n = snprintf(expected, sizeof(expected), "gui/%u/%s = {", (unsigned)getuid(), label);
    if (n <= 0 || n >= (int)sizeof(expected) || strcmp(strsep(&text,"\n"), expected))
        return SERVICE_JOB_UNKNOWN;

    pid_t found = 0;
    bool state_seen = false, running = false;
    size_t indent = 0;
    while (text) {
        char *line = strsep(&text, "\n");
        if (!*line) continue;
        if (!strcmp(line,"}")) {
            if (!state_seen || running != (found > 0) || (text && text[strspn(text,"\r\n")]))
                return SERVICE_JOB_UNKNOWN;
            if (pid) *pid = found;
            return SERVICE_JOB_LOADED;
        }
        size_t spaces = strspn(line, " \t");
        if (!indent) indent = spaces;
        if (!spaces || spaces < indent) return SERVICE_JOB_UNKNOWN;
        if (spaces > indent) continue;
        line += spaces;
        if (!strncmp(line, "state = ", 8)) {
            if (state_seen || !line[8]) return SERVICE_JOB_UNKNOWN;
            state_seen = true;
            running = !strcmp(line+8, "running");
            if (!running && strcmp(line+8, "not running") && strcmp(line+8, "spawn scheduled") &&
                strcmp(line+8, "waiting") && strcmp(line+8, "exited")) return SERVICE_JOB_UNKNOWN;
        } else if (!strncmp(line, "pid = ", 6)) {
            if (found || line[6] < '1' || line[6] > '9') return SERVICE_JOB_UNKNOWN;
            char *end;
            errno = 0;
            long value = strtol(line+6, &end, 10);
            if (errno || value > INT_MAX || end[strspn(end," \t\r")]) return SERVICE_JOB_UNKNOWN;
            found = (pid_t)value;
        }
    }
    return SERVICE_JOB_UNKNOWN;
}

// Signal only our unreaped inspection child. Never wait indefinitely even
// after a timeout if the OS has not yet completed termination.
static void service_cancel_print(pid_t pid)
{
    int status;
    pid_t child;
    int retries = 3;
    do { child = waitpid(pid, &status, WNOHANG); } while (child < 0 && errno == EINTR && --retries);
    if (child != 0) return;
    if (kill(pid, SIGKILL) != 0 && errno != ESRCH) return;
    for (int i = 0; i < 50; ++i) {
        pid_t result = waitpid(pid, &status, WNOHANG);
        if (result == pid || (result < 0 && errno != EINTR)) return;
        usleep(1000);
    }
}

static int service_read_print(pid_t pid, int fd, char *output, uint64_t deadline)
{
    size_t used = 0;
    bool eof = false;
    for (;;) {
        uint64_t now = ipc_now_ms();
        if (now >= deadline) break;
        if (!eof) {
            ssize_t n = read(fd, output + used, SERVICE_PRINT_LIMIT + 1 - used);
            if (n > 0) {
                if (memchr(output + used, 0, n)) break;
                used += n;
                if (used > SERVICE_PRINT_LIMIT) break;
                continue;
            }
            if (n < 0) {
                if (errno == EINTR) continue;
                if (errno != EAGAIN && errno != EWOULDBLOCK) break;
                struct pollfd p = { .fd = fd, .events = POLLIN };
                int ready = poll(&p, 1, (int)(deadline-now));
                if (ready < 0 && errno == EINTR) continue;
                if (ready <= 0 || (p.revents & (POLLERR | POLLNVAL))) break;
                continue;
            }
            eof = true;
            output[used] = 0;
        }
        int status;
        pid_t finished = waitpid(pid, &status, WNOHANG);
        if (finished == pid)
            return WIFEXITED(status) && ipc_now_ms() < deadline ? WEXITSTATUS(status) : -1;
        if (finished < 0 && errno != EINTR) return -1;
        usleep(1000);
    }
    service_cancel_print(pid);
    return -1;
}

static enum service_job_state service_inspect_job(const char *label, pid_t *pid, uint64_t deadline)
{
    if (pid) *pid = 0;
    uint64_t now = ipc_now_ms();
    if (now >= deadline) return SERVICE_JOB_UNKNOWN;
    if (deadline-now > 2000) deadline = now+2000;
    char target[192];
    int n = snprintf(target, sizeof(target), "gui/%u/%s", (unsigned)getuid(), label);
    if (n <= 0 || n >= (int)sizeof(target)) return SERVICE_JOB_UNKNOWN;
    char *output = malloc(SERVICE_PRINT_LIMIT+1);
    if (!output) return SERVICE_JOB_UNKNOWN;
    enum service_job_state state = SERVICE_JOB_UNKNOWN;
    int fds[2];
    if (pipe(fds)) { free(output); return state; }
    posix_spawn_file_actions_t actions;
    if (fcntl(fds[0], F_SETFL, O_NONBLOCK) == 0 && !posix_spawn_file_actions_init(&actions)) {
        char *argv[] = { _PATH_LAUNCHCTL, "print", target, NULL };
        char *env[] = { "LC_ALL=C", NULL };
        pid_t child;
        bool started = !posix_spawn_file_actions_addclose(&actions, fds[0]) &&
            !posix_spawn_file_actions_adddup2(&actions, fds[1], STDOUT_FILENO) &&
            !posix_spawn_file_actions_adddup2(&actions, fds[1], STDERR_FILENO) &&
            (fds[1] <= STDERR_FILENO || !posix_spawn_file_actions_addclose(&actions, fds[1])) &&
            ipc_now_ms() < deadline && !posix_spawn(&child, argv[0], &actions, NULL, argv, env);
        posix_spawn_file_actions_destroy(&actions);
        close(fds[1]);
        if (started) {
            int code = service_read_print(child, fds[0], output, deadline);
            if (code >= 0) state = service_parse_job(output, code, label, pid);
        }
    } else {
        close(fds[1]);
    }
    close(fds[0]);
    free(output);
    return state;
}

static enum service_job_state service_launchd_job(const char *label, pid_t *pid)
{
    return service_inspect_job(label, pid, UINT64_MAX);
}

static bool service_message_socket_reachable(pid_t expected, uint64_t deadline)
{
    struct passwd *pw = getpwuid(geteuid());
    if (!pw || !pw->pw_name || expected <= 0) return false;
    char path[sizeof(((struct sockaddr_un *)0)->sun_path)];
    int length = snprintf(path, sizeof(path), "/tmp/yabai_%s.socket", pw->pw_name);
    if (length <= 0 || length >= (int)sizeof(path)) return false;
    int fd = ipc_connect(path, deadline);
    if (fd < 0) return false;
    pid_t peer = 0;
    socklen_t size = sizeof(peer);
    bool reachable = ipc_peer_is(fd, geteuid()) &&
                     getsockopt(fd, SOL_LOCAL, LOCAL_PEERPID, &peer, &size) == 0 &&
                     size == sizeof(peer) && peer == expected;
    close(fd);
    return reachable;
}

// A successful launchctl bootstrap is not a ready yabai daemon: the
// message listener starts only after window-manager initialization.
static bool service_readiness_is_healthy(bool loaded, pid_t pid,
                                         bool running_matches, bool socket_ready)
{
    return loaded && pid > 0 && running_matches && socket_ready;
}

static int service_wait_for_ready(pid_t previous_pid)
{
    char invoked[4096] = {0};
    if (!service_self_executable(invoked, sizeof(invoked))) {
        warn("yabai: could not determine executable while waiting for service readiness\n");
        return 1;
    }

    // Do not report successful startup until launchd's actual process is
    // this executable AND its message listener accepts connections.
    // A slow first login or Dock startup may need several seconds.
    uint64_t deadline = ipc_now_ms() + 30000;
    while (ipc_now_ms() < deadline) {
        pid_t pid = 0;
        bool loaded = service_inspect_job(_NAME_YABAI_PLIST, &pid, deadline) == SERVICE_JOB_LOADED;
        char running[PROC_PIDPATHINFO_MAXSIZE] = {0};
        bool running_matches = loaded && pid > 0 && pid != previous_pid &&
                               proc_pidpath(pid, running, sizeof(running)) > 0 &&
                               service_same_executable(running, invoked);
        bool socket_ready = running_matches && service_message_socket_reachable(pid, deadline);
        uint64_t now = ipc_now_ms();
        if (now >= deadline) break;
        if (service_readiness_is_healthy(loaded, pid, running_matches, socket_ready)) return 0;
        usleep((useconds_t)(deadline-now > 500 ? 500 : deadline-now)*1000);
    }

    warn("yabai: launchd accepted the service, but the matching daemon's "
         "message socket did not become ready within 30 seconds; "
         "check --service-status and the yabai service logs\n");
    return 1;
}

static int service_status(void)
{
    NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
    char *path = populate_plist_path();
    char configured[4096] = {0}, invoked[4096] = {0};
    bool have_invoked = service_self_executable(invoked, sizeof(invoked));
    NSArray *arguments = nil;
    enum service_plist_state state = service_read_plist(
        path, configured, sizeof(configured), NULL, &arguments);
    pid_t pid = 0;
    enum service_job_state job = service_launchd_job(_NAME_YABAI_PLIST, &pid);
    bool loaded = job == SERVICE_JOB_LOADED;
    char running[PROC_PIDPATHINFO_MAXSIZE] = {0};
    bool have_running = pid > 0 && proc_pidpath(pid, running, sizeof(running)) > 0;
    bool matching = state == SERVICE_PLIST_VALID && have_invoked &&
                    service_same_executable(configured, invoked);
    bool running_matches = have_running && have_invoked &&
                            service_same_executable(running, invoked);
    bool socket_ready = loaded && pid > 0 && service_message_socket_reachable(pid, ipc_now_ms()+1000);

    fprintf(stdout, "service: %s\n", _NAME_YABAI_PLIST);
    fprintf(stdout, "plist: %s\n", path);
    fprintf(stdout, "installed: %s\n",
            state == SERVICE_PLIST_MISSING ? "no" :
            state == SERVICE_PLIST_VALID ? "yes" : "invalid");
    fprintf(stdout, "configured-executable: %s\n",
            state == SERVICE_PLIST_VALID ? configured : "(unavailable)");

    const char *configured_config = "(default; no --config argument)";
    if (state == SERVICE_PLIST_VALID) {
        for (NSUInteger i = 1; i + 1 < [arguments count]; ++i) {
            id argument = [arguments objectAtIndex:i];
            if ([argument isKindOfClass:[NSString class]] &&
                ([argument isEqualToString:@"--config"] ||
                 [argument isEqualToString:@"-c"])) {
                id value = [arguments objectAtIndex:i+1];
                if ([value isKindOfClass:[NSString class]]) {
                    configured_config = [value UTF8String];
                    break;
                }
            }
        }
    }
    fprintf(stdout, "config-argument: %s\n", configured_config);
    fprintf(stdout, "invoked-executable: %s\n",
            have_invoked ? invoked : "(unavailable)");
    fprintf(stdout, "executable-match: %s\n", matching ? "yes" : "no");
    fprintf(stdout, "bootstrapped: %s\n", loaded ? "yes" : job == SERVICE_JOB_ABSENT ? "no" : "unknown");
    fprintf(stdout, "pid: %d\n", (int)pid);
    fprintf(stdout, "running-executable: %s\n",
            have_running ? running : "(unavailable)");
    fprintf(stdout, "running-executable-match: %s\n",
            running_matches ? "yes" : "no");
    fprintf(stdout, "message-socket: %s\n", socket_ready ? "reachable" : "unreachable");

    const char *other_labels[] = {"com.koekeishiya.yabai", "homebrew.mxcl.yabai"};
    bool conflict = false;
    for (int i = 0; i < (int)(sizeof(other_labels)/sizeof(other_labels[0])); ++i) {
        enum service_job_state other = service_launchd_job(other_labels[i], NULL);
        if (other != SERVICE_JOB_ABSENT) {
            fprintf(stdout, "competing-service: %s%s\n", other_labels[i],
                    other == SERVICE_JOB_UNKNOWN ? " (unknown)" : "");
            conflict = true;
        }
    }
    int result = state == SERVICE_PLIST_VALID && matching && !conflict &&
                 service_readiness_is_healthy(loaded, pid, running_matches, socket_ready) ? 0 : 1;
    free(path);
    [pool drain];
    return result;
}

// Escape substituted strings so PATH and executable paths containing XML
// metacharacters cannot produce an invalid or misleading launchd plist.
static char *service_xml_escape(const char *value)
{
    size_t length = strlen(value);
    size_t extra = 0;
    for (const char *p = value; *p; ++p) {
        switch (*p) {
        case '&': extra += 4; break;
        case '<': case '>': extra += 3; break;
        case '"': case '\'': extra += 5; break;
        }
    }
    if (length > SIZE_MAX - extra - 1) error("yabai: XML attribute too long\n");
    char *output = malloc(length + extra + 1);
    if (!output) error("yabai: XML escape allocation failed\n");
    char *cursor = output;
    for (const char *p = value; *p; ++p) {
        const char *encoded = NULL;
        switch (*p) {
        case '&': encoded = "&amp;"; break;
        case '<': encoded = "&lt;"; break;
        case '>': encoded = "&gt;"; break;
        case '"': encoded = "&quot;"; break;
        case '\'': encoded = "&apos;"; break;
        }
        if (encoded) {
            size_t count = strlen(encoded);
            memcpy(cursor, encoded, count);
            cursor += count;
        } else {
            *cursor++ = *p;
        }
    }
    *cursor = '\0';
    return output;
}

static char *populate_plist(int *length)
{
    struct passwd *pw = getpwuid(geteuid());
    if (!pw || !pw->pw_name) error("yabai: account name unavailable! abort..\n");
    const char *user = pw->pw_name;

    char *path_env = getenv("PATH");
    if (!path_env) {
        error("yabai: 'env PATH' not set! abort..\n");
    }

    char exe_path[4096];
    if (!service_self_executable(exe_path, sizeof(exe_path))) {
        error("yabai: unable to resolve absolute path of executable!\n");
    }

    char *escaped_exe = service_xml_escape(exe_path);
    char *escaped_path = service_xml_escape(path_env);
    char *escaped_user = service_xml_escape(user);
    size_t size = strlen(_YABAI_PLIST)-8 + strlen(escaped_exe) +
                  strlen(escaped_path) + 2*strlen(escaped_user) + 1;
    if (size > INT_MAX) error("yabai: service plist is too large\n");
    char *result = malloc(size);
    if (!result) error("yabai: could not allocate memory for plist contents!\n");

    int written = snprintf(result, size, _YABAI_PLIST,
                           escaped_exe, escaped_path, escaped_user, escaped_user);
    free(escaped_exe);
    free(escaped_path);
    free(escaped_user);
    if (written < 0 || (size_t)written >= size) {
        free(result);
        error("yabai: service plist formatting failed\n");
    }
    *length = written;
    return result;
}

static bool service_same_file(const struct stat *before, const struct stat *now)
{
    return S_ISREG(now->st_mode) && now->st_nlink == 1 && now->st_uid == geteuid() &&
           before->st_dev == now->st_dev && before->st_ino == now->st_ino &&
           before->st_size == now->st_size && before->st_ctimespec.tv_sec == now->st_ctimespec.tv_sec &&
           before->st_ctimespec.tv_nsec == now->st_ctimespec.tv_nsec;
}

static int service_install_internal(const char *path, const char *current, const struct stat *replace)
{
    int length = 0;
    char *contents = populate_plist(&length);
    char parsed[4096];
    NSData *data = [NSData dataWithBytes:contents length:length];
    if (!data || !service_parse_plist(data, parsed, sizeof(parsed), NULL) || strcmp(current, parsed)) {
        free(contents);
        warn("yabai: generated plist is invalid or the executable changed; refusing to install\n");
        return 1;
    }

    // Keep all writes relative to one verified directory descriptor. A file
    // appearing after a missing-plist check must never turn into a replacement.
    int parent = service_parent_fd(path, !replace);
    if (parent < 0) { free(contents); return 1; }
    const char *leaf = strrchr(path, '/')+1;
    char temporary[64];
    snprintf(temporary, sizeof(temporary), ".yabai-%08x%08x.tmp", arc4random(), arc4random());
    int fd = openat(parent, temporary, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) { close(parent); free(contents); return 1; }
    int result = 0;
    size_t written = 0;
    while (written < (size_t)length) {
        ssize_t count = write(fd, contents + written, (size_t)length - written);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) { result = 1; break; }
        written += (size_t)count;
    }
    // Compare staged bytes against the already parsed plist before publication.
    char buffer[4096];
    for (size_t offset = 0; !result && offset < written; ) {
        size_t n = written-offset < sizeof(buffer) ? written-offset : sizeof(buffer);
        ssize_t count = pread(fd, buffer, n, (off_t)offset);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0 || memcmp(buffer, contents+offset, (size_t)count)) { result = 1; break; }
        offset += count;
    }
    struct stat staged, observed;
    if (!result && (fchmod(fd, 0644) != 0 || fsync(fd) != 0 || fstat(fd, &staged) != 0 ||
                    staged.st_size != length)) result = 1;
    if (close(fd) != 0) result = 1;
    if (!result && (fstatat(parent, temporary, &observed, AT_SYMLINK_NOFOLLOW) != 0 ||
                    !service_same_file(&staged, &observed))) result = 1;
    if (!result && replace && (fstatat(parent, leaf, &observed, AT_SYMLINK_NOFOLLOW) != 0 ||
                               !service_same_file(replace, &observed))) result = 1;
    if (!result && renameatx_np(parent, temporary, parent, leaf, replace ? 0 : RENAME_EXCL) != 0) result = 1;
    if (result) unlinkat(parent, temporary, 0);
    close(parent);
    free(contents);
    return result;
}

enum service_install_decision
{
    SERVICE_INSTALL_NOOP,
    SERVICE_INSTALL_WRITE,
    SERVICE_INSTALL_REJECT_INVALID,
    SERVICE_INSTALL_REJECT_MISMATCH,
    SERVICE_INSTALL_REJECT_LOADED
};

static enum service_install_decision service_install_decide(
    enum service_plist_state state, bool executable_matches,
    bool replace, bool loaded)
{
    if (state == SERVICE_PLIST_INVALID) return SERVICE_INSTALL_REJECT_INVALID;
    if (state == SERVICE_PLIST_VALID && executable_matches) return SERVICE_INSTALL_NOOP;
    if (state == SERVICE_PLIST_VALID && !replace) return SERVICE_INSTALL_REJECT_MISMATCH;
    if (loaded) return SERVICE_INSTALL_REJECT_LOADED;
    return SERVICE_INSTALL_WRITE;
}

static int service_install(bool replace)
{
    NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
    char *path = populate_plist_path();
    char configured[4096] = {0}, current[4096] = {0};
    struct stat original;
    enum service_plist_state state = service_read_plist(
        path, configured, sizeof(configured), &original, NULL);
    if (!service_self_executable(current, sizeof(current))) {
        warn("yabai: cannot resolve this executable; refusing service installation\n");
        free(path); [pool drain]; return 1;
    }

    bool same = state == SERVICE_PLIST_VALID &&
                service_same_executable(configured, current);
    enum service_job_state job = service_launchd_job(_NAME_YABAI_PLIST, NULL);
    if (job == SERVICE_JOB_UNKNOWN) {
        warn("yabai: cannot establish launchd job status; refusing installation\n");
        free(path); [pool drain]; return 1;
    }
    enum service_install_decision decision = service_install_decide(
        state, same, replace, job == SERVICE_JOB_LOADED);
    switch (decision) {
    case SERVICE_INSTALL_NOOP:
        printf("yabai: service already installed for %s\n", current);
        free(path); [pool drain]; return 0;
    case SERVICE_INSTALL_REJECT_INVALID:
        warn("yabai: '%s' is malformed, a symlink, or uses another label; refusing to overwrite\n", path);
        free(path); [pool drain]; return 1;
    case SERVICE_INSTALL_REJECT_MISMATCH:
        warn("yabai: service executable mismatch\n  installed: %s\n  invoked:   %s\n"
             "Use --install-service --replace to update it explicitly\n",
             configured, current);
        free(path); [pool drain]; return 1;
    case SERVICE_INSTALL_REJECT_LOADED:
        warn("yabai: service is loaded; run --stop-service before installation/replacement\n");
        free(path); [pool drain]; return 1;
    case SERVICE_INSTALL_WRITE:
        break;
    }

    int result = service_install_internal(path, current, state == SERVICE_PLIST_VALID ? &original : NULL);
    if (!result) {
        printf("yabai: %s service for %s\n",
               state == SERVICE_PLIST_MISSING ? "installed" : "replaced", current);
    } else {
        warn("yabai: failed to write service plist '%s'\n", path);
    }
    free(path);
    [pool drain];
    return result;
}

static int service_uninstall(void)
{
    char *yabai_plist_path = populate_plist_path();

    if (!file_exists(yabai_plist_path)) {
        error("yabai: service file '%s' is not installed! abort..\n", yabai_plist_path);
    }

    return unlink(yabai_plist_path) == 0 ? 0 : 1;
}

static int service_start(void)
{
    if (service_launchd_job("com.koekeishiya.yabai", NULL) != SERVICE_JOB_ABSENT ||
        service_launchd_job("homebrew.mxcl.yabai", NULL) != SERVICE_JOB_ABSENT) {
        warn("yabai: unable to rule out a competing yabai launchd job; refusing startup\n");
        return 1;
    }
    // Keep the historical auto-install behavior, but never start a plist
    // pointing at a different yabai binary without explicit replacement.
    if (service_install(false) != 0) return 1;
    char *yabai_plist_path = populate_plist_path();

    char service_target[MAXLEN];
    snprintf(service_target, sizeof(service_target), "gui/%d/%s", getuid(), _NAME_YABAI_PLIST);

    char domain_target[MAXLEN];
    snprintf(domain_target, sizeof(domain_target), "gui/%d", getuid());

    //
    // NOTE(asmvik): Check if service is bootstrapped
    //

    enum service_job_state job = service_launchd_job(_NAME_YABAI_PLIST, NULL);
    if (job == SERVICE_JOB_UNKNOWN) {
        warn("yabai: cannot establish launchd job status; no service action taken\n");
        free(yabai_plist_path);
        return 1;
    }

    if (job == SERVICE_JOB_ABSENT) {

        //
        // NOTE(asmvik): Service is not bootstrapped and could be disabled.
        // There is no way to query if the service is disabled, and we cannot
        // bootstrap a disabled service. Try to enable the service. This will be
        // a no-op if the service is already enabled.
        //

        const char *const args[] = { _PATH_LAUNCHCTL, "enable", service_target, NULL };
        int result_code = safe_exec((char *const*)args);
        if (result_code) { free(yabai_plist_path); return result_code; }

        //
        // NOTE(asmvik): Bootstrap service into the target domain.
        // This will also start the program **iff* RunAtLoad is set to true.
        //

        const char *const args2[] = { _PATH_LAUNCHCTL, "bootstrap", domain_target, yabai_plist_path, NULL };
        int result = safe_exec((char *const*)args2);
        free(yabai_plist_path);
        return result ? result : service_wait_for_ready(0);
    } else {

        //
        // NOTE(asmvik): The service has already been bootstrapped.
        // Tell the bootstrapped service to launch immediately; it is an
        // error to bootstrap a service that has already been bootstrapped.
        //

        const char *const args[] = { _PATH_LAUNCHCTL, "kickstart", service_target, NULL };
        int result = safe_exec((char *const*)args);
        free(yabai_plist_path);
        return result ? result : service_wait_for_ready(0);
    }
}

static int service_restart(void)
{
    if (service_launchd_job("com.koekeishiya.yabai", NULL) != SERVICE_JOB_ABSENT ||
        service_launchd_job("homebrew.mxcl.yabai", NULL) != SERVICE_JOB_ABSENT) {
        warn("yabai: unable to rule out a competing yabai launchd job; refusing restart\n");
        return 1;
    }
    char *yabai_plist_path = populate_plist_path();
    char configured[4096] = {0}, invoked[4096] = {0};
    NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
    bool valid = service_read_plist_executable(
        yabai_plist_path, configured, sizeof(configured)) == SERVICE_PLIST_VALID &&
        service_self_executable(invoked, sizeof(invoked)) &&
        service_same_executable(configured, invoked);
    [pool drain];
    if (!valid) {
        warn("yabai: service is missing, invalid, or configured for another binary; "
             "check --service-status\n");
        free(yabai_plist_path);
        return 1;
    }

    char service_target[MAXLEN];
    snprintf(service_target, sizeof(service_target), "gui/%d/%s", getuid(), _NAME_YABAI_PLIST);

    pid_t previous_pid = 0;
    char running[PROC_PIDPATHINFO_MAXSIZE] = {0};
    if (service_launchd_job(_NAME_YABAI_PLIST, &previous_pid) != SERVICE_JOB_LOADED ||
        (previous_pid > 0 && (proc_pidpath(previous_pid, running, sizeof(running)) <= 0 ||
                              !service_same_executable(running, invoked)))) {
        warn("yabai: service job unavailable or running executable mismatch; check --service-status\n");
        free(yabai_plist_path);
        return 1;
    }
    const char *const args[] = { _PATH_LAUNCHCTL, "kickstart", "-k", service_target, NULL };
    int result = safe_exec((char *const*)args);
    free(yabai_plist_path);
    return result ? result : service_wait_for_ready(previous_pid);
}

static int service_stop(void)
{
    char *yabai_plist_path = populate_plist_path();
    if (!file_exists(yabai_plist_path)) {
        error("yabai: service file '%s' is not installed! abort..\n", yabai_plist_path);
    }

    char service_target[MAXLEN];
    snprintf(service_target, sizeof(service_target), "gui/%d/%s", getuid(), _NAME_YABAI_PLIST);

    char domain_target[MAXLEN];
    snprintf(domain_target, sizeof(domain_target), "gui/%d", getuid());

    //
    // NOTE(asmvik): Check if service is bootstrapped
    //

    enum service_job_state job = service_launchd_job(_NAME_YABAI_PLIST, NULL);
    if (job == SERVICE_JOB_UNKNOWN) {
        warn("yabai: cannot establish launchd job status; no service action taken\n");
        free(yabai_plist_path);
        return 1;
    }

    if (job == SERVICE_JOB_ABSENT) {

        //
        // NOTE(asmvik): Service is not bootstrapped, but the program
        // could still be running an instance that was started **while the service
        // was bootstrapped**, so we tell it to stop said service.
        //

        const char *const args[] = { _PATH_LAUNCHCTL, "kill", "SIGTERM", service_target, NULL };
        free(yabai_plist_path);
        return safe_exec((char *const*)args);
    } else {

        //
        // NOTE(asmvik): Service is bootstrapped; we stop a potentially
        // running instance of the program and unload the service, making it
        // not trigger automatically in the future.
        //
        // This is NOT the same as disabling the service, which will prevent
        // it from being boostrapped in the future (without explicitly re-enabling
        // it first).
        //

        const char *const args[] = { _PATH_LAUNCHCTL, "bootout", domain_target, yabai_plist_path, NULL };
        int result_code = safe_exec((char *const*)args);
        if (result_code) { free(yabai_plist_path); return result_code; }

        const char *const args2[] = { _PATH_LAUNCHCTL, "disable", service_target, NULL };
        free(yabai_plist_path);
        return safe_exec((char *const*)args2);
    }
}

#endif
