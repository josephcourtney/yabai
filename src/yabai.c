#define SA_SOCKET_PATH_FMT      "/tmp/yabai-sa_%s.socket"
#define SOCKET_PATH_FMT         "/tmp/yabai_%s.socket"
#define LCFILE_PATH_FMT         "/tmp/yabai_%s.lock"

#define SCRPT_ADD_LOAD_OPT      "--load-sa"
#define SCRPT_ADD_UNINSTALL_OPT "--uninstall-sa"
#define SCRPT_ADD_CHECK_OPT     "--check-sa"
#define SERVICE_INSTALL_OPT     "--install-service"
#define SERVICE_STATUS_OPT      "--service-status"
#define SERVICE_REPLACE_OPT     "--replace"
#define SERVICE_UNINSTALL_OPT   "--uninstall-service"
#define SERVICE_START_OPT       "--start-service"
#define SERVICE_RESTART_OPT     "--restart-service"
#define SERVICE_STOP_OPT        "--stop-service"
#define CLIENT_OPT_LONG         "--message"
#define CLIENT_OPT_SHRT         "-m"
#define CONFIG_OPT_LONG         "--config"
#define CONFIG_OPT_SHRT         "-c"
#define DEBUG_VERBOSE_OPT_LONG  "--verbose"
#define DEBUG_VERBOSE_OPT_SHRT  "-V"
#define VERSION_OPT_LONG        "--version"
#define VERSION_OPT_SHRT        "-v"
#define HELP_OPT_LONG           "--help"
#define HELP_OPT_SHRT           "-h"

#define MAJOR  7
#define MINOR  1
#define PATCH 25

struct signal *g_signal_event[SIGNAL_TYPE_COUNT];
struct process_manager g_process_manager;
struct display_manager g_display_manager;
struct window_manager g_window_manager;
struct space_manager g_space_manager;
struct memory_pool g_signal_storage;
struct mouse_state g_mouse_state;
struct event_loop g_event_loop;
void *g_workspace_context;

enum mission_control_mode g_mission_control_mode;
double g_cv_host_clock_frequency;
int g_layer_normal_window_level;
int g_layer_below_window_level;
int g_layer_above_window_level;
uint8_t *g_event_bytes;

char g_sa_socket_file[MAXLEN];
char g_socket_file[MAXLEN];
char g_config_file[4096];
char g_lock_file[MAXLEN];

mach_port_t g_bs_port;
int g_connection;
bool g_verbose;
pid_t g_pid;

static bool cli_profile_enabled;
static uint64_t cli_profile_entry;
static int client_send_message(int argc, char **argv)
{
    uint64_t start=cli_profile_enabled?diag_now():0;
    uint64_t cpu=cli_profile_enabled?diag_clock(CLOCK_THREAD_CPUTIME_ID):0;
    if (argc <= 1) { fprintf(stderr, "yabai-msg: no arguments\n"); return EXIT_FAILURE; }
    uint64_t deadline = ipc_now_ms() + IPC_CLIENT_MS;
    char directory[64], socket_file[sizeof(((struct sockaddr_un *)0)->sun_path)];
    if (!runtime_directory_path(directory,sizeof directory)) return EXIT_FAILURE;
    enum ipc_client_route route=ipc_client_path(directory,socket_file,sizeof socket_file);
    if (route==IPC_ROUTE_REFUSED) {
        fprintf(stderr,"yabai-msg: unsafe or unavailable runtime endpoint\n");
        return EXIT_FAILURE;
    }
    if (route==IPC_ROUTE_LEGACY) {
        struct passwd *pw = getpwuid(geteuid());
        if (!pw || !pw->pw_name || !*pw->pw_name) return EXIT_FAILURE;
        int length=snprintf(socket_file,sizeof socket_file,SOCKET_PATH_FMT,pw->pw_name);
        if (length<=0 || (size_t)length>=sizeof socket_file) return EXIT_FAILURE;
    }
    size_t n = 1 + sizeof(IPC_V2_TOKEN);
    for (int i = 1; i < argc; ++i) {
        size_t len = strlen(argv[i]);
        if (len >= IPC_REQUEST_LIMIT - n) return EXIT_FAILURE;
        n += len + 1;
    }
    char *body = calloc(n, 1);
    if (!body) return EXIT_FAILURE;
    memcpy(body, IPC_V2_TOKEN, sizeof(IPC_V2_TOKEN));
    size_t off = sizeof(IPC_V2_TOKEN);
    for (int i = 1; i < argc; ++i) {
        size_t len = strlen(argv[i]);
        memcpy(body + off, argv[i], len);
        off += len + 1;
    }
    if (!ipc_legacy_frame_valid(body + sizeof(IPC_V2_TOKEN), n - sizeof(IPC_V2_TOKEN))) { free(body); return EXIT_FAILURE; }
    uint64_t prepared=cli_profile_enabled?diag_now():0;
    int fd = ipc_connect(socket_file, deadline);
    uint64_t connected=cli_profile_enabled?diag_now():0;
    int32_t length = (int32_t)n;
    if (fd < 0 || !ipc_peer_is(fd, geteuid()) ||
        !ipc_write_exact(fd, &length, sizeof(length), deadline) ||
        !ipc_write_exact(fd, body, n, deadline)) {
        free(body);
        if (fd >= 0) socket_close(fd);
        fprintf(stderr, "yabai-msg: connection or request failed\n");
        return EXIT_FAILURE;
    }
    free(body);
    shutdown(fd, SHUT_WR);
    uint64_t sent=cli_profile_enabled?diag_now():0;
    char *reply = malloc(IPC_REPLY_LIMIT + 1);
    if (!reply) { socket_close(fd); return EXIT_FAILURE; }
    size_t size = 0;
    bool received = ipc_reply_frame_read(fd, reply, IPC_REPLY_LIMIT, &size, deadline);
    uint64_t received_at=cli_profile_enabled?diag_now():0;
    socket_close(fd);
    if (!received) {
        free(reply);
        fprintf(stderr, "yabai-msg: incomplete, oversized, incompatible or timed-out reply; operation may have applied\n");
        return EXIT_FAILURE;
    }
    // Failure markers are independent of transport chunk boundaries.
    FILE *output = stdout;
    int result = EXIT_SUCCESS;
    for (size_t i = 0, start = 0; i <= size; ++i) {
        if (i == size || reply[i] == FAILURE_MESSAGE[0]) {
            if (i > start) fwrite(reply + start, 1, i - start, output);
            if (i < size) { output = stderr; result = EXIT_FAILURE; }
            start = i + 1;
        }
    }
    free(reply);
    if(cli_profile_enabled) {
        fflush(stdout); fflush(stderr);
        uint64_t end=diag_now();
        fprintf(stderr,"YABAI_IPC_PROFILE {\"schema\":1,\"entry_to_client_ns\":%llu,\"prepare_ns\":%llu,\"connect_ns\":%llu,\"send_ns\":%llu,\"receive_ns\":%llu,\"output_ns\":%llu,\"client_wall_ns\":%llu,\"client_cpu_ns\":%llu}\n",
            (unsigned long long)diag_elapsed(cli_profile_entry,start),(unsigned long long)diag_elapsed(start,prepared),
            (unsigned long long)diag_elapsed(prepared,connected),(unsigned long long)diag_elapsed(connected,sent),
            (unsigned long long)diag_elapsed(sent,received_at),(unsigned long long)diag_elapsed(received_at,end),
            (unsigned long long)diag_elapsed(start,end),(unsigned long long)diag_elapsed(cpu,diag_clock(CLOCK_THREAD_CPUTIME_ID)));
    }
    return result;
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
static inline bool configure_settings_and_acquire_lock(void)
{
    struct passwd *pw = getpwuid(geteuid());
    if (!pw) return false;
    const char *user = pw->pw_name;

    snprintf(g_sa_socket_file, sizeof(g_sa_socket_file), SA_SOCKET_PATH_FMT, user);
    snprintf(g_socket_file, sizeof(g_socket_file), SOCKET_PATH_FMT, user);
    snprintf(g_lock_file, sizeof(g_lock_file), LCFILE_PATH_FMT, user);

    NSApplicationLoad();
    g_pid = getpid();
    g_event_bytes = malloc(0x100);
    memset(g_event_bytes, 0, 0x100);
    g_connection = SLSMainConnectionID();
    g_cv_host_clock_frequency   = CVGetHostClockFrequency();
    g_layer_normal_window_level = CGWindowLevelForKey(LAYER_NORMAL);
    g_layer_below_window_level  = CGWindowLevelForKey(LAYER_BELOW);
    g_layer_above_window_level  = CGWindowLevelForKey(LAYER_ABOVE);
    CGSGetConnectionPortById    = macho_find_symbol("/System/Library/PrivateFrameworks/SkyLight.framework/Versions/A/SkyLight", "_CGSGetConnectionPortById");
    SLSPerformAsynchronousBridgedWindowManagementOperation = macho_find_symbol("/System/Library/PrivateFrameworks/SkyLight.framework/Versions/A/SkyLight", "__ZL54SLSPerformAsynchronousBridgedWindowManagementOperationP47SLSAsynchronousBridgedWindowManagementOperation");

    signal(SIGCHLD, SIG_IGN);
    signal(SIGPIPE, SIG_IGN);
    CGSetLocalEventsSuppressionInterval(0.0f);
    CGEnableEventStateCombining(false);
    mouse_state_init(&g_mouse_state);
    task_get_special_port(mach_task_self(), TASK_BOOTSTRAP_PORT, &g_bs_port);

#if 0
    hook_nsobject_autorelease();
    hook_autoreleasepool_drain();
    hook_autoreleasepool_release();
#endif

    int handle = open(g_lock_file, O_CREAT | O_WRONLY | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (handle == -1) {
        error("yabai: could not create lock-file! abort..\n");
    }

    struct stat lock_stat;
    if (fstat(handle, &lock_stat) != 0 || !S_ISREG(lock_stat.st_mode) ||
        lock_stat.st_uid != geteuid() || (lock_stat.st_mode & 077) || lock_stat.st_nlink != 1) {
        close(handle); return false;
    }
    struct flock lockfd = {
        .l_start  = 0,
        .l_len    = 0,
        .l_pid    = g_pid,
        .l_type   = F_WRLCK,
        .l_whence = SEEK_SET
    };

    return fcntl(handle, F_SETLK, &lockfd) != -1;
}
#pragma clang diagnostic pop

static void parse_arguments(int argc, char **argv)
{
    if ((string_equals(argv[1], HELP_OPT_LONG)) ||
        (string_equals(argv[1], HELP_OPT_SHRT))) {
        fprintf(stdout, "Usage: yabai [option]\n"
                        "Options:\n"
                        "    --load-sa              Install and load the scripting-addition.\n"
                        "    --uninstall-sa         Uninstall the scripting-addition.\n"
                        "    --check-sa             Report whether the scripting-addition is loaded and healthy.\n"
                        "    --install-service      Install the matching launchd service (idempotent).\n"
                        "    --install-service --replace  Replace a stopped, differently configured service.\n"
                        "    --service-status       Report service configuration and runtime health.\n"
                        "    --uninstall-service    Remove launchd service file from disk.\n"
                        "    --start-service        Enable, load, and start the launchd service.\n"
                        "    --restart-service      Attempts to restart the service instance.\n"
                        "    --stop-service         Stops a running instance of the service.\n"
                        "    --message, -m <msg>    Send message to a running instance of yabai.\n"
                        "    --config, -c <config>  Use the specified configuration file.\n"
                        "    --qualification-ax-check  Check Accessibility without prompting and exit.\n"
                        "    --diagnostic          Enable passive runtime diagnostics.\n"
                        "    --ipc-profile -m ...  Report client phase timing to stderr.\n"
                        "    --verbose, -V          Output debug information to stdout.\n"
                        "    --version, -v          Print version to stdout and exit.\n"
                        "    --help, -h             Print options to stdout and exit.\n"
                        "Type `man yabai` for more information, or visit: "
                        "https://github.com/asmvik/yabai/blob/v%d.%d.%d/doc/yabai.asciidoc\n", MAJOR, MINOR, PATCH);
        exit(EXIT_SUCCESS);
    }

    if ((string_equals(argv[1], VERSION_OPT_LONG)) ||
        (string_equals(argv[1], VERSION_OPT_SHRT))) {
        fprintf(stdout, "yabai-v%d.%d.%d\n", MAJOR, MINOR, PATCH);
        exit(EXIT_SUCCESS);
    }

    if ((string_equals(argv[1], CLIENT_OPT_LONG)) ||
        (string_equals(argv[1], CLIENT_OPT_SHRT))) {
        exit(client_send_message(argc-1, argv+1));
    }

    if (string_equals(argv[1], SCRPT_ADD_UNINSTALL_OPT)) {
        exit(scripting_addition_uninstall());
    }

    if (string_equals(argv[1], SCRPT_ADD_LOAD_OPT)) {
        exit(scripting_addition_load());
    }

    if (string_equals(argv[1], SCRPT_ADD_CHECK_OPT)) {
        exit(scripting_addition_status());
    }

    if (string_equals(argv[1], SERVICE_INSTALL_OPT)) {
        if (argc == 2) exit(service_install(false));
        if (argc == 3 && string_equals(argv[2], SERVICE_REPLACE_OPT)) {
            exit(service_install(true));
        }
        error("yabai: usage: --install-service [--replace]\n");
    }

    if (string_equals(argv[1], SERVICE_STATUS_OPT)) {
        if (argc != 2) error("yabai: usage: --service-status\n");
        exit(service_status());
    }

    if (string_equals(argv[1], SERVICE_UNINSTALL_OPT)) {
        exit(service_uninstall());
    }

    if (string_equals(argv[1], SERVICE_START_OPT)) {
        exit(service_start());
    }

    if (string_equals(argv[1], SERVICE_RESTART_OPT)) {
        exit(service_restart());
    }

    if (string_equals(argv[1], SERVICE_STOP_OPT)) {
        exit(service_stop());
    }

    for (int i = 1; i < argc; ++i) {
        char *opt = argv[i];

        if ((string_equals(opt, DEBUG_VERBOSE_OPT_LONG)) ||
            (string_equals(opt, DEBUG_VERBOSE_OPT_SHRT))) {
            g_verbose = true;
        } else if (string_equals(opt, "--diagnostic")) {
            diag_set_level(DIAG_STANDARD);
        } else if ((string_equals(opt, CONFIG_OPT_LONG)) ||
                   (string_equals(opt, CONFIG_OPT_SHRT))) {
            char *val = i < argc - 1 ? argv[++i] : NULL;
            if (!val) error("yabai: option '%s|%s' requires an argument!\n", CONFIG_OPT_LONG, CONFIG_OPT_SHRT);
            snprintf(g_config_file, sizeof(g_config_file), "%s", val);
        } else {
            error("yabai: '%s' is not a valid option!\n", opt);
        }
    }
}

#ifndef TESTS
// Qualification-only allowlisted startup progress; never emit window titles,
// application names, configuration paths, or raw API arguments.
static void startup_stage(const char *stage)
{
    const char *enabled=getenv("YABAI_QUAL_STARTUP_TRACE");
    if (enabled && string_equals(enabled,"1")) {
        fprintf(stderr,"YABAI_STARTUP_STAGE %s\n",stage);
        fflush(stderr);
    }
}

static bool startup_accessibility(void)
{
    const char *quiet = getenv("YABAI_QUAL_NO_PROMPT");
    if (quiet && string_equals(quiet,"1")) return AXIsProcessTrusted();
    return ax_privilege();
}

int main(int argc, char **argv)
{
    if (argc > 1 && string_equals(argv[1],"--qualification-ax-check")) {
        if (argc != 2) return EXIT_FAILURE;
        bool trusted = AXIsProcessTrusted();
        puts(trusted ? "trusted" : "unavailable");
        return trusted ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if(argc>3 && string_equals(argv[1],"--ipc-profile") && string_equals(argv[2],"-m")) {
        cli_profile_entry=diag_now(); cli_profile_enabled=true;
        return client_send_message(argc-2,argv+2);
    }
    if (argc > 1) {
        parse_arguments(argc, argv);
    }

    startup_stage("root_check");
    if (is_root()) {
        require("yabai: running as root is not allowed! abort..\n");
    }

    startup_stage("accessibility_check");
    if (!startup_accessibility()) {
        require("yabai: could not access accessibility features! abort..\n");
    }

    startup_stage("space_mode_check");
    if (!(SLSGetSpaceManagementMode(SLSMainConnectionID()) == 1)) {
        require("yabai: 'display has separate spaces' is disabled! abort..\n");
    }

    startup_stage("storage_init");
    if (!ts_init(MEGABYTES(8))) {
        error("yabai: could not allocate temporary storage! abort..\n");
    }

    if (!memory_pool_init(&g_signal_storage, KILOBYTES(256))) {
        error("yabai: could not allocate event signal storage! abort..\n");
    }

    startup_stage("lock");
    if (!configure_settings_and_acquire_lock()) {
        error("yabai: could not acquire lock-file! abort..\n");
    }

    char runtime_directory[64];
    if (runtime_directory_path(runtime_directory,sizeof runtime_directory))
        g_event_loop.overload = event_overload_open(runtime_directory);
    startup_stage("event_loop_init");
    if (!event_loop_begin(&g_event_loop)) {
        error("yabai: could not start event loop! abort..\n");
    }

    startup_stage("workspace_init");
    if (!workspace_event_handler_begin(&g_workspace_context)) {
        error("yabai: could not start workspace context! abort..\n");
    }

    startup_stage("process_manager_init");
    if (!process_manager_begin(&g_process_manager)) {
        error("yabai: could not start process manager! abort..\n");
    }

    startup_stage("display_manager_init");
    if (!display_manager_begin(&g_display_manager)) {
        error("yabai: could not start display manager! abort..\n");
    }

    startup_stage("mouse_handler_init");
    // The AX watchdog remains active even when there is no mouse tap.
    mouse_watch_accessibility();
    mouse_handler_begin(&g_mouse_state, MOUSE_EVENT_MASK);

    if (workspace_is_macos_monterey() ||
        workspace_is_macos_ventura() ||
        workspace_is_macos_sonoma() ||
        workspace_is_macos_sequoia() ||
        (workspace_is_macos_tahoe() || workspace_is_macos_goldengate())) {
        mission_control_observe();

        if (workspace_is_macos_ventura() ||
            workspace_is_macos_sonoma() ||
            workspace_is_macos_sequoia() ||
            (workspace_is_macos_tahoe() || workspace_is_macos_goldengate())) {
            connection_register_notification(1327);
            connection_register_notification(1328);
        }
    } else {
        connection_register_notification(1204);
    }

    // Modern macOS normally uses Dock AX for Mission Control. Probe the
    // legacy WindowServer event as a diagnostic fallback: newer Dock builds
    // may no longer deliver the AX Expose notifications to external clients.
    // The connection callback logs 1204 but does not enter Mission Control
    // on these OS versions until its meaning is confirmed by qualification.
    if (workspace_is_macos_monterey() || workspace_is_macos_ventura() ||
        workspace_is_macos_sonoma() || workspace_is_macos_sequoia() ||
        workspace_is_macos_tahoe() || workspace_is_macos_goldengate()) {
        CGError mc_registration = connection_register_notification(1204);
        debug("MC_TRACE SLS register legacy_enter_1204 status=%d\n", mc_registration);
    }

    diag_subscription.error_808 = connection_register_notification(808);
    diag_subscription.attempted_808 = true;
    connection_register_notification(1202);

    if (workspace_is_macos_sequoia() || workspace_is_macos_tahoe() || workspace_is_macos_goldengate()) {
        diag_subscription.error_804 = connection_register_notification(804);
        diag_subscription.attempted_804 = true;
    }

    startup_stage("window_manager_init");
    window_manager_init(&g_window_manager);
    bool manage;
    if (read_config_manage_setting(g_config_file, sizeof(g_config_file), &manage)) {
        g_window_manager.manage = manage;
    }
    startup_stage("space_manager_begin");
    space_manager_begin(&g_space_manager);
    startup_stage("window_manager_begin");
    diag_management_startup = true;
    window_manager_begin(&g_space_manager, &g_window_manager);
    diag_management_startup = false;

    if (workspace_is_macos_sequoia() || workspace_is_macos_tahoe() || workspace_is_macos_goldengate()) {
        update_window_notifications();
    }

    startup_stage("message_loop_begin");
    if (!message_loop_begin(g_socket_file)) {
        error("yabai: could not start message loop! abort..\n");
    }

    startup_stage("diagnostics_init");
    diag_init();
    startup_stage("event_loop_activate");
    event_loop_activate(&g_event_loop);
    startup_stage("config_exec");
    exec_config_file(g_config_file, sizeof(g_config_file));

    startup_stage("run_loop");
    [NSApp run];

    return 0;
}
#endif

PROFILER_END_TRANSLATION_UNIT
