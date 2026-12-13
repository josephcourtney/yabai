#import <Foundation/Foundation.h>
#import <objc/runtime.h>
#import <objc/message.h>
#include <assert.h>
#include "misc/space_transfer.h"
#include "osax/protocol.h"
struct window_animation;
#include "sa.h"

enum { kCGErrorSuccess = 0 };
typedef int CGError;
struct window { uint32_t id; };
static uint64_t sid64 = UINT64_C(0x100000011), membership, now;
static uint32_t ids[SPACE_TRANSFER_MAX_WINDOWS + 1];
static int g_connection, n, handshakes, writes, bridges, directs, setups, moves, cleanups;
static int connect_fd, ack, trailing, setup_error, move_error, cleanup_error;
static bool diag_owner, in_mc, marker, user_space, fullscreen, workaround;
static bool stale, handshake_failed, expired, vanished, write_failed, lost, nil_operation, no_number;
static uint32_t attributes;
static Class bridge_class;
static const char *build;

static void check_array(CFArrayRef array)
{
    assert(CFArrayGetCount(array) == n);
    for (int i = 0; i < n; ++i) {
        int32_t value;
        assert(CFNumberGetValue(CFArrayGetValueAtIndex(array, i), kCFNumberSInt32Type, &value));
        assert((uint32_t)value == ids[i]);
    }
}
@interface TestOperation : NSObject
@end
@implementation TestOperation
- (id)initWithWindows:(id)windows spaceID:(uint64_t)sid
{
    assert(sid == sid64);
    check_array((CFArrayRef)windows);
    if (nil_operation) { [self release]; return nil; }
    return [super init];
}
@end

static int64_t submit(void *operation)
{
    assert([(id)operation isKindOfClass:[TestOperation class]]);
    ++bridges;
    return -1; // undocumented return cannot authorize a retry
}
static int64_t (*SLSPerformAsynchronousBridgedWindowManagementOperation)(void *);
static int read_build(const char *name, char *bytes, size_t *length, void *unused, size_t size)
{
    assert(!strcmp(name, "kern.osversion") && !unused && !size);
    if (!build) return -1;
    assert(*length >= strlen(build) + 1);
    strcpy(bytes, build);
    *length = strlen(build) + 1;
    return 0;
}
static bool mission_control_is_active(void) { return in_mc; }
static bool mission_control_space_known(uint64_t sid) { assert(sid == sid64 && diag_owner); return marker; }
static uint32_t space_display_id(uint64_t sid) { assert(sid == sid64); return !(vanished && handshakes); }
static bool space_is_user(uint64_t sid) { assert(sid == sid64); return user_space; }
static bool space_is_fullscreen(uint64_t sid) { assert(sid == sid64); return fullscreen; }
static uint64_t window_single_space(uint32_t wid) { assert(wid == ids[0]); return membership; }
static bool workspace_use_macos_space_workaround(void) { return workaround; }
static void SLSMoveWindowsToManagedSpace(int cid, CFArrayRef list, uint64_t sid)
{
    assert(!cid && sid == sid64);
    ++directs;
    check_array(list);
}
static CGError SLSSpaceSetCompatID(int cid, uint64_t sid, int workspace)
{
    assert(!cid && sid == sid64);
    if (!workspace) { ++cleanups; return cleanup_error; }
    assert(workspace == 0x79616265);
    ++setups;
    return setup_error;
}
static CGError SLSSetWindowListWorkspace(int cid, uint32_t *list, int count, int workspace)
{
    assert(!cid && count == n && !memcmp(list, ids, n * sizeof(*ids)));
    assert(workspace == 0x79616265 && setups == 1 && !cleanups);
    ++moves;
    return move_error;
}
static uint64_t ipc_now_ms(void) { return now; }
static bool scripting_addition_request_handshake_until(char *version, uint32_t *bits, uint64_t deadline)
{
    assert(deadline == now + SA_OPERATION_MS);
    ++handshakes;
    if (expired) now = deadline;
    if (handshake_failed || expired) return false;
    strcpy(version, stale ? "2.1.31" : OSAX_VERSION);
    *bits = attributes;
    return true;
}
static int scripting_addition_connect(uint64_t deadline) { assert(now < deadline); return connect_fd; }
static bool ipc_write_exact(int fd, unsigned char *bytes, size_t length, uint64_t deadline)
{
    ++writes;
    assert(fd == 44 && deadline > now && length == 17 + sizeof(*ids) * n);
    uint16_t size;
    memcpy(&size, bytes, 2);
    assert(size == length - 2 && bytes[2] == SA_OPCODE_ENVELOPE && bytes[3] == SA_WIRE_REVISION);
    assert(bytes[4] == SA_OPCODE_WINDOW_LIST_TO_SPACE && sa_u64(bytes + 5) == sid64);
    assert(sa_u32(bytes + 13) == (uint32_t)n && !memcmp(bytes + 17, ids, n * sizeof(*ids)));
    return !write_failed;
}
static bool ipc_read_exact(int fd, unsigned char *byte, int length, uint64_t deadline)
{
    assert(fd == 44 && deadline > now && length == 1);
    *byte = ack;
    return !lost;
}
static int ipc_recv(int fd, unsigned char *byte, int length, uint64_t deadline)
{
    assert(fd == 44 && deadline > now && length == 1 && byte);
    return trailing;
}
static void socket_close(int fd) { assert(fd == 44); }
#define shutdown(fd,how) ((void)0)
#define sysctlbyname read_build
#define debug(...) ((void)0)
#define objc_getClass(name) bridge_class
#define CFNumberCreate(...) (no_number ? NULL : CFNumberCreate(__VA_ARGS__))
#include "executor.inc"

static void reset(void)
{
    n = 3;
    for (unsigned i = 0; i < sizeof(ids)/sizeof(ids[0]); ++i) ids[i] = UINT32_MAX - i;
    handshakes = writes = bridges = directs = setups = moves = cleanups = 0;
    setup_error = move_error = cleanup_error = trailing = 0;
    now = membership = 0;
    ack = SA_ACK_ACCEPTED;
    connect_fd = 44;
    diag_owner = user_space = workaround = true;
    in_mc = marker = fullscreen = stale = handshake_failed = expired = vanished = false;
    lost = write_failed = nil_operation = no_number = false;
    bridge_class = [TestOperation class];
    SLSPerformAsynchronousBridgedWindowManagementOperation = submit;
    attributes = OSAX_ATTRIB_PLATFORM; // MOV_SPACE concerns moving a Space itself
    build = "26A434";
}

static enum space_transfer_result run(void)
{
    return space_manager_move_window_list_to_space(sid64, ids, n);
}

static void quiet(void)
{
    assert(!writes && !bridges && !directs && !setups && !moves && !cleanups);
}

int main(void)
{
    @autoreleasepool {
        reset();
        assert(SPACE_TRANSFER_MAX_WINDOWS == 1019);
        assert(space_manager_move_window_list_to_space(0, ids, n) == SPACE_TRANSFER_REFUSED);
        assert(space_manager_move_window_list_to_space(sid64, NULL, n) == SPACE_TRANSFER_REFUSED);
        n = 0; assert(run() == SPACE_TRANSFER_REFUSED);
        n = -1; assert(run() == SPACE_TRANSFER_REFUSED);
        n = 1020; assert(run() == SPACE_TRANSFER_REFUSED);
        assert(!scripting_addition_move_window_list_to_space(sid64, ids, n));
        n = 3;
        ids[2] = ids[0]; assert(run() == SPACE_TRANSFER_REFUSED);
        ids[2] = 0; assert(run() == SPACE_TRANSFER_REFUSED);
        ids[2] = 99;
        in_mc = true; assert(run() == SPACE_TRANSFER_REFUSED);
        in_mc = false; marker = true; assert(run() == SPACE_TRANSFER_REFUSED);
        marker = false; user_space = false; assert(run() == SPACE_TRANSFER_REFUSED);
        quiet(); assert(!handshakes);

        reset();
        n = SPACE_TRANSFER_MAX_WINDOWS;
        assert(run() == SPACE_TRANSFER_ACCEPTED);
        assert(handshakes == 1 && writes == 1 && !bridges && !setups && !directs);
        assert(ids[0] == UINT32_MAX && ids[n-1] == UINT32_MAX - (uint32_t)n + 1);
        reset();
        struct window w = { ids[0] };
        n = 1; user_space = false; fullscreen = true;
        assert(space_manager_move_window_list_to_space(sid64, &w.id, 1) == SPACE_TRANSFER_ACCEPTED);
        assert(writes == 1 && !bridges && !moves);
        assert(!space_manager_confirm_window_on_space(sid64, w.id));
        membership = sid64;
        assert(space_manager_confirm_window_on_space(sid64, w.id));

        for (int i = 0; i < 6; ++i) {
            reset();
            if (i == 0) write_failed = true;
            if (i == 1) lost = true;
            if (i == 2) ack = SA_ACK_UNCONFIRMED;
            if (i == 3) ack = 0xff;
            if (i == 4) trailing = 1;
            if (i == 5) { ack = SA_ACK_REFUSED; trailing = -1; }
            assert(run() == SPACE_TRANSFER_UNCONFIRMED);
            assert(writes == 1 && !bridges && !setups && !directs);
        }
        for (int i = 0; i < 5; ++i) {
            reset();
            if (i == 0) stale = true;
            if (i == 1) attributes = OSAX_ATTRIB_MOV_SPACE;
            if (i == 2) handshake_failed = true;
            if (i == 3) connect_fd = -1;
            if (i == 4) ack = SA_ACK_REFUSED;
            assert(run() == SPACE_TRANSFER_UNCONFIRMED);
            assert(writes == (i == 4) && bridges == 1 && !setups && !directs);
        }
        reset(); expired = true; assert(run() == SPACE_TRANSFER_REFUSED); quiet();
        reset(); stale = vanished = true; assert(run() == SPACE_TRANSFER_REFUSED); quiet();
        reset(); stale = nil_operation = true; assert(run() == SPACE_TRANSFER_REFUSED); quiet();
        reset(); stale = no_number = true; assert(run() == SPACE_TRANSFER_REFUSED); quiet();
        reset(); stale = true; build = "26C5047f";
        assert(run() == SPACE_TRANSFER_UNCONFIRMED && bridges == 1 && !moves);
        reset(); stale = true; build = "26C5047e";
        assert(run() == SPACE_TRANSFER_ACCEPTED && !bridges && moves == 1 && cleanups == 1);
        reset(); workaround = false; SLSPerformAsynchronousBridgedWindowManagementOperation = NULL;
        assert(run() == SPACE_TRANSFER_ACCEPTED && !handshakes && directs == 1 && !moves);
        for (int i = 0; i < 5; ++i) {
            reset(); stale = true;
            bridge_class = i == 0 ? Nil : [NSObject class];
            if (i == 1) setup_error = 1;
            if (i == 2 || i == 4) move_error = 1;
            if (i >= 3) cleanup_error = 1;
            enum space_transfer_result expected = i == 0 ? SPACE_TRANSFER_ACCEPTED :
                i == 1 ? SPACE_TRANSFER_REFUSED : i == 2 ? SPACE_TRANSFER_UNCONFIRMED : SPACE_TRANSFER_PARTIAL;
            assert(run() == expected && !bridges && !directs && !writes && setups == 1);
            assert(moves == (i != 1) && cleanups == moves);
        }
    }
}
