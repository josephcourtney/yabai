#import <Foundation/Foundation.h>
#import <objc/runtime.h>
#import <objc/message.h>
#include <assert.h>
#include "protocol.h"

#define unpack(v) memcpy(&v, message, sizeof(v)); message += sizeof(v)
#define owner() assert([NSThread isMainThread])
static id dock_spaces, dp_desktop_picture_manager;
static uint64_t move_space_fp, set_front_window_fp, add_space_fp, remove_space_fp, animation_time_addr;
static bool platform_admitted, macOSSequoia;
static bool command_mode, allocation_failed, expire_in_init, unsupported, single_user;
static bool invalid_replacement, expired_after_effect, stale_current, extra_change;
static unsigned creates, destroys, owned, selectors;
static uint64_t removed, created_id;
static const uint64_t source = UINT64_C(0x10000000a), anchor = 10, other = 12;
static uint64_t current, target, now;
static unsigned hides, shows, selections, moves, pictures, inventories;
static bool same, missing, no_did, malformed, duplicate, last_user, bad_order, no_effect;
static bool fail_source, fail_focus, expire_preflight, expire_after_move, expire_after_replace;
static bool drift, omit_replacement, expire_in_queue;
static dispatch_semaphore_t in_flight;
static uint64_t ipc_now_ms(void) { return expire_in_queue && [NSThread isMainThread] ? 100 : now; }

@interface Space : NSObject { @public uint64_t sid; }
@end
@implementation Space
- (uint64_t)spid { owner(); return sid; }
@end
@interface Display : NSObject { @public id _currentSpace; }
@end
@implementation Display
@end
@interface Spaces : NSObject { @public NSArray *_displaySpaces; }
@end
static Space *a, *b, *c;
static Display *left, *right;
@implementation Spaces
- (id)currentSpaceForDisplayUUID:(NSString *)uuid
{
    owner();
    ++selectors;
    assert([uuid isEqual:@"L"]);
    return stale_current ? c : left->_currentSpace;
}
- (id)currentSpaceforDisplayUUID:(NSString *)uuid
{
    return [self currentSpaceForDisplayUUID:uuid];
}
- (NSArray *)spacesForDisplay:(NSString *)uuid
{
    owner();
    if (command_mode && removed && !no_effect) return removed == source ? @[b,c] : @[a,c];
    if (same) return @[a,b,c];
    if ([uuid isEqual:@"L"]) return omit_replacement ? @[a] : @[a,c];
    return @[b];
}
- (unsigned)displayIDForSpace:(id)obj
{
    owner();
    assert(obj == b);
    if (expire_preflight) now = 100;
    return no_did ? 0 : 7;
}
@end
@interface Pictures : NSObject
@end
@implementation Pictures
- (void)moveSpace:(id)obj toDisplay:(unsigned)did displayUUID:(NSString *)uuid
{
    owner();
    assert(obj == a && did == 7 && [uuid isEqual:(same ? @"L" : @"R")]);
    assert(inventories == 2 && moves == 1);
    ++pictures;
    if (drift) target = 99;
}
@end

static int SLSMainConnectionID(void) { owner(); return 9; }
static CFStringRef SLSCopyManagedDisplayForSpace(int cid, uint64_t sid)
{
    owner();
    assert(cid == 9 && (sid == source || sid == anchor));
    if (missing && sid == anchor) return NULL;
    return CFRetain(sid == source || same ? CFSTR("L") : CFSTR("R"));
}
static uint64_t SLSManagedDisplayGetCurrentSpace(int cid, CFStringRef uuid)
{
    owner();
    assert(cid == 9);
    return CFEqual(uuid, CFSTR("L")) ? current : target;
}
static CFArrayRef SLSCopyManagedDisplaySpaces(int cid)
{
    owner();
    assert(cid == 9);
    ++inventories;
    if (malformed) return CFRetain((CFArrayRef)@[@{@"Display Identifier": @"L", @"Spaces": @[@"bad"]}]);
    NSDictionary *s = @{@"ManagedSpaceID": @(source), @"type": @0};
    NSDictionary *d = @{@"id64": @(anchor), @"type": @0};
    NSDictionary *r = @{@"id64": @(other), @"type": last_user ? @4 : @0};
    bool applied = moves && !no_effect;
    NSArray *l = applied ? @[r] : @[s,r];
    NSArray *t = applied ? (bad_order ? @[s,d] : @[d,s]) : @[d];
    if (duplicate) l = @[s,r,s];
    if (same) l = applied ? @[d,s,r] : @[s,d,r];
    if (command_mode) {
        if (single_user) l = @[s];
        else if (duplicate) l = @[s,s,r];
        else if (creates && !no_effect) {
            NSDictionary *added = @{@"id64": @99, @"type": @0};
            l = extra_change ? @[s,added,r,@{@"id64": @100, @"type": @0}] : @[s,d,r,added];
        } else if (removed && !no_effect) l = removed == source ? @[d,r] : @[s,r];
    }
    NSDictionary *from = @{@"Display Identifier": @"L", @"Spaces": l};
    NSDictionary *to = @{@"Display Identifier": @"R", @"Spaces": t};
    return CFRetain((CFArrayRef)(same ? @[from] : @[from,to]));
}
static void SLSShowSpaces(int cid, CFArrayRef list)
{
    owner();
    assert(cid == 9 && [(NSArray *)list isEqual:@[@(command_mode ? anchor : other)]]);
    ++shows;
}
static void SLSHideSpaces(int cid, CFArrayRef list)
{
    owner();
    assert(cid == 9 && [(NSArray *)list isEqual:@[@(moves ? anchor : source)]]);
    ++hides;
}
static void SLSManagedDisplaySetCurrentSpace(int cid, CFStringRef uuid, uint64_t sid)
{
    owner();
    ++selections;
    if (command_mode) {
        assert(cid == 9 && CFEqual(uuid, CFSTR("L")) && sid == anchor);
        if (!no_effect) current = sid;
        if (expired_after_effect) now = 100;
        return;
    }
    assert(cid == 9 && !same);
    if (CFEqual(uuid, CFSTR("L"))) {
        assert(!moves && sid == other);
        if (!fail_source) current = sid;
        if (expire_after_replace) now = 100;
    } else {
        assert(moves && pictures && sid == source);
        if (!fail_focus) target = sid;
    }
}
static void submit(id src, id dst, CFStringRef uuid, id controller, uint64_t fp)
{
    owner();
    assert(src == a && dst == b && controller == dock_spaces && fp == 1);
    assert(CFEqual(uuid, same ? CFSTR("L") : CFSTR("R")));
    assert(inventories == 1 && !moves);
    if (!same) assert(current == other && left->_currentSpace == c);
    ++moves;
    if (in_flight) {
        // The listener must be able to return while the owner is still in
        // an OS call. The worker has already destroyed its request buffer.
        assert(!dispatch_semaphore_wait(in_flight, dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC)));
        now = 100;
    }
    if (expire_after_move) now = 100;
}
@interface CreatedSpace : NSObject
@end
@implementation CreatedSpace
- (uint64_t)spid { owner(); return created_id; }
- (id)init
{
    owner();
    self = [super init];
    ++owned;
    if (expire_in_init) now = 100;
    if (allocation_failed) { [self release]; return nil; }
    return self;
}
- (void)dealloc { --owned; [super dealloc]; }
@end
static Class managed_class(const char *name)
{
    owner();
    assert(!strcmp(name, macOSSequoia ? "ManagedSpace" : "Dock.ManagedSpace"));
    return unsupported ? Nil : [CreatedSpace class];
}
static void add(id created, id controller, uint64_t fp)
{
    owner();
    assert([created isKindOfClass:[CreatedSpace class]] && controller == left && fp == 7);
    ++creates;
    [created release]; // simulate the existing private handoff
    if (expired_after_effect) now = 100;
}
static void remove_one(id space, id controller, id dock, uint64_t sid, uint64_t again)
{
    owner();
    assert(space == (sid == source ? a : b) && controller == left && dock == dock_spaces && sid == again);
    ++destroys;
    removed = sid;
    if (!no_effect && current == sid) current = invalid_replacement ? 0 : anchor;
    if (expired_after_effect) now = 100;
}
#define objc_getClass managed_class
#define asm__call_add_space add
#define asm__call_move_space submit
#include "move.inc"

static void reset(bool local, bool visible)
{
    assert(!owned);
    command_mode = allocation_failed = expire_in_init = unsupported = single_user = false;
    invalid_replacement = expired_after_effect = stale_current = extra_change = false;
    creates = destroys = selectors = removed = 0;
    created_id = 99;
    macOSSequoia = true;
    add_space_fp = 7;
    remove_space_fp = (uint64_t)(uintptr_t)remove_one;
    same = local;
    now = 0;
    hides = shows = selections = moves = pictures = inventories = 0;
    current = visible ? source : other;
    target = anchor;
    missing = no_did = malformed = duplicate = last_user = bad_order = no_effect = false;
    fail_source = fail_focus = expire_preflight = expire_after_move = expire_after_replace = false;
    drift = omit_replacement = expire_in_queue = false;
    platform_admitted = true;
    move_space_fp = 1;
    a = [[Space new] autorelease]; a->sid = source;
    b = [[Space new] autorelease]; b->sid = anchor;
    c = [[Space new] autorelease]; c->sid = other;
    left = [[Display new] autorelease]; left->_currentSpace = visible ? a : c;
    right = [[Display new] autorelease]; right->_currentSpace = b;
    Spaces *spaces = [[Spaces new] autorelease];
    spaces->_displaySpaces = local ? @[left] : @[left,right];
    dock_spaces = spaces;
    dp_desktop_picture_manager = [[Pictures new] autorelease];
    space_move_available = space_move_capable();
    assert(space_move_available && (payload_attributes() & OSAX_ATTRIB_MOV_SPACE));
}

static unsigned char run(uint64_t replacement, uint8_t focus)
{
    char bytes[26] = { SA_OPCODE_SPACE_MOVE };
    memcpy(bytes + 1, &source, 8);
    memcpy(bytes + 9, &anchor, 8);
    memcpy(bytes + 17, &replacement, 8);
    bytes[25] = focus;
    unsigned char result = perform(bytes, 100);
    memset(bytes, 0xff, sizeof(bytes));
    if (result == SA_ACK_REFUSED) assert(!hides && !shows && !selections && !moves && !pictures);
    return result;
}

static void worker_case(bool expire)
{
    reset(false, true);
    expire_in_queue = expire;
    __block int result = -1;
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
        @autoreleasepool {
            result = run(other, 1);
            dispatch_semaphore_signal(done);
        }
    });
    while (dispatch_semaphore_wait(done, DISPATCH_TIME_NOW))
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, true);
    dispatch_release(done);
    if (expire) {
        assert(result == SA_ACK_REFUSED && !inventories && !selections && !moves);
        return;
    }
    assert(result == SA_ACK_ACCEPTED && selections == 2 && pictures == 1);
    assert(shows == 1 && hides == 2 && current == other && target == source);
    assert(left->_currentSpace == c && right->_currentSpace == a);
}

static unsigned char command(enum sa_opcode op, uint64_t sid)
{
    char bytes[9] = { op };
    memcpy(bytes + 1, &sid, sizeof(sid));
    unsigned char result = perform(bytes, 100);
    memset(bytes, 0xff, sizeof(bytes));
    return result;
}

static void timeout_case(bool started)
{
    reset(false, true);
    now = started ? 0 : 95;
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    in_flight = started ? done : NULL;
    __block int result = -1;
    dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
        @autoreleasepool {
            result = run(other, 1);
            dispatch_semaphore_signal(done);
        }
    });
    if (!started) {
        // Hold the queue past the listener deadline. No second request can
        // displace the pending one and the late block must never start.
        assert(!dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC)));
        assert(result == SA_ACK_UNCONFIRMED && __atomic_load_n(&space_command_pending, __ATOMIC_ACQUIRE));
        assert(run(other, 1) == SA_ACK_UNCONFIRMED);
        assert(command(SA_OPCODE_SPACE_FOCUS, anchor) == SA_ACK_UNCONFIRMED);
        assert(command(SA_OPCODE_SPACE_CREATE, source) == SA_ACK_UNCONFIRMED);
        assert(command(SA_OPCODE_SPACE_DESTROY, source) == SA_ACK_UNCONFIRMED);
        assert(!creates && !destroys && !shows && !hides && !selections);
        now = 100;
        while (__atomic_load_n(&space_command_pending, __ATOMIC_ACQUIRE))
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, true);
        assert(!moves && !inventories);
    } else {
        while (!moves) CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, true);
        assert(result == SA_ACK_UNCONFIRMED && moves == 1 && !pictures && selections == 1);
        assert(!__atomic_load_n(&space_command_pending, __ATOMIC_ACQUIRE));
    }
    in_flight = NULL;
    dispatch_release(done);
}

static void reset_command(void)
{
    reset(true, true);
    command_mode = true;
}

static void command_worker(enum sa_opcode op, bool timeout)
{
    reset_command();
    now = timeout ? 95 : 0;
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    __block int result = -1;
    dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
        @autoreleasepool {
            result = command(op, op == SA_OPCODE_SPACE_FOCUS ? anchor : source);
            dispatch_semaphore_signal(done);
        }
    });
    if (timeout) {
        assert(!dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC)));
        assert(result == SA_ACK_UNCONFIRMED && __atomic_load_n(&space_command_pending, __ATOMIC_ACQUIRE));
        assert(run(0, 1) == SA_ACK_UNCONFIRMED);
        now = 100;
        while (__atomic_load_n(&space_command_pending, __ATOMIC_ACQUIRE))
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, true);
        assert(!moves && !inventories && !creates && !destroys && !selections && !selectors);
    } else {
        while (dispatch_semaphore_wait(done, DISPATCH_TIME_NOW))
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, true);
        assert(result == SA_ACK_ACCEPTED && !__atomic_load_n(&space_command_pending, __ATOMIC_ACQUIRE));
        if (op == SA_OPCODE_SPACE_FOCUS) {
            assert(selectors == 1 && shows == 1 && hides == 1 && selections == 1);
            assert(left->_currentSpace == b && current == anchor);
        } else if (op == SA_OPCODE_SPACE_CREATE) {
            assert(creates == 1 && !owned && inventories == 2 && current == source);
        } else {
            assert(destroys == 1 && inventories == 2 && current == anchor && left->_currentSpace == b);
        }
    }
    dispatch_release(done);
}

static void command_cases(void)
{
    enum sa_opcode commands[] = {SA_OPCODE_SPACE_FOCUS, SA_OPCODE_SPACE_CREATE, SA_OPCODE_SPACE_DESTROY};
    for (int i = 0; i < 3; ++i) {
        enum sa_opcode op = commands[i];
        uint64_t sid = op == SA_OPCODE_SPACE_FOCUS ? anchor : source;
        command_worker(op, true);
        command_worker(op, false);
        reset_command(); now = 100;
        assert(command(op, sid) == SA_ACK_REFUSED && !inventories && !selectors);
        reset_command(); no_effect = true;
        assert(command(op, sid) == SA_ACK_UNCONFIRMED && creates + destroys + selections == 1);
        assert(left->_currentSpace == a);
        reset_command(); expired_after_effect = true;
        assert(command(op, sid) == SA_ACK_UNCONFIRMED && creates + destroys + selections == 1);
        reset_command(); left->_currentSpace = nil;
        assert(command(op, sid) == SA_ACK_UNCONFIRMED && !creates && !destroys && !shows);
    }

    reset_command();
    assert(command(SA_OPCODE_SPACE_FOCUS, source) == SA_ACK_ACCEPTED && !shows && !hides && !selections);
    reset_command(); stale_current = true;
    assert(command(SA_OPCODE_SPACE_FOCUS, anchor) == SA_ACK_UNCONFIRMED && !shows);
    reset_command(); missing = true;
    assert(command(SA_OPCODE_SPACE_FOCUS, anchor) == SA_ACK_UNCONFIRMED && !shows);
    reset_command(); macOSSequoia = false;
    assert(command(SA_OPCODE_SPACE_FOCUS, anchor) == SA_ACK_ACCEPTED && selectors == 1);

    reset_command(); unsupported = true;
    assert(command(SA_OPCODE_SPACE_CREATE, source) == SA_ACK_REFUSED && !creates);
    reset_command(); expire_in_init = true;
    assert(command(SA_OPCODE_SPACE_CREATE, source) == SA_ACK_REFUSED && !creates && !owned);
    reset_command(); allocation_failed = true;
    assert(command(SA_OPCODE_SPACE_CREATE, source) == SA_ACK_REFUSED && !creates && !owned);
    reset_command(); created_id = 0;
    assert(command(SA_OPCODE_SPACE_CREATE, source) == SA_ACK_UNCONFIRMED && creates == 1 && !owned);
    reset_command(); created_id = 98;
    assert(command(SA_OPCODE_SPACE_CREATE, source) == SA_ACK_UNCONFIRMED && creates == 1 && !owned);
    reset_command(); created_id = source;
    assert(command(SA_OPCODE_SPACE_CREATE, source) == SA_ACK_UNCONFIRMED && creates == 1 && !owned);
    reset_command(); extra_change = true;
    assert(command(SA_OPCODE_SPACE_CREATE, source) == SA_ACK_UNCONFIRMED && creates == 1);
    reset_command(); add_space_fp = 0;
    assert(command(SA_OPCODE_SPACE_CREATE, source) == SA_ACK_REFUSED && !creates);
    reset_command(); malformed = true;
    assert(command(SA_OPCODE_SPACE_CREATE, source) == SA_ACK_REFUSED && !creates);
    reset_command(); macOSSequoia = false;
    assert(command(SA_OPCODE_SPACE_CREATE, source) == SA_ACK_ACCEPTED && creates == 1);

    reset_command(); single_user = true;
    assert(command(SA_OPCODE_SPACE_DESTROY, source) == SA_ACK_REFUSED && !destroys);
    reset_command(); remove_space_fp = 0;
    assert(command(SA_OPCODE_SPACE_DESTROY, source) == SA_ACK_REFUSED && !destroys);
    reset_command(); duplicate = true;
    assert(command(SA_OPCODE_SPACE_DESTROY, source) == SA_ACK_REFUSED && !destroys);
    reset_command(); invalid_replacement = true;
    assert(command(SA_OPCODE_SPACE_DESTROY, source) == SA_ACK_UNCONFIRMED && destroys == 1);
    assert(left->_currentSpace == a);
    reset_command();
    assert(command(SA_OPCODE_SPACE_DESTROY, anchor) == SA_ACK_ACCEPTED && destroys == 1);
    assert(left->_currentSpace == a && current == source);
}

int main(void)
{
    @autoreleasepool {
        command_cases();
        timeout_case(false);
        timeout_case(true);
        worker_case(false);
        worker_case(true);
        reset(false, true);
        assert(run(other, 0) == SA_ACK_ACCEPTED && selections == 1 && pictures == 1);
        assert(current == other && target == anchor);
        reset(false, false);
        assert(run(0, 0) == SA_ACK_ACCEPTED && !selections && pictures == 1);
        reset(true, true);
        assert(run(0, 1) == SA_ACK_ACCEPTED && !selections && pictures == 1);
        reset(true, false);
        assert(run(0, 0) == SA_ACK_ACCEPTED && !selections && pictures == 1);

        reset(true, false);
        assert(run(other, 0) == SA_ACK_REFUSED);
        assert(run(0, 1) == SA_ACK_REFUSED);
        reset(false, false);
        assert(run(other, 0) == SA_ACK_REFUSED);
        assert(run(0, 1) == SA_ACK_REFUSED);
        last_user = true;
        assert(run(0, 0) == SA_ACK_REFUSED);
        reset(false, true);
        assert(run(0, 1) == SA_ACK_REFUSED);
        assert(run(0, 0) == SA_ACK_REFUSED);
        assert(run(source, 1) == SA_ACK_REFUSED);
        assert(run(anchor, 1) == SA_ACK_REFUSED);
        assert(run(44, 1) == SA_ACK_REFUSED);
        assert(run(other, 2) == SA_ACK_REFUSED);

#define REFUSE(change) do { reset(false, true); change; assert(run(other, 1) == SA_ACK_REFUSED); } while (0)
        REFUSE(now = 100);
        REFUSE(expire_preflight = true);
        REFUSE(missing = true);
        REFUSE(malformed = true);
        REFUSE(duplicate = true);
        REFUSE(last_user = true);
        REFUSE(omit_replacement = true);
        REFUSE(target = 99);
        REFUSE(left->_currentSpace = nil);
        REFUSE(left->_currentSpace = c);
        REFUSE(right->_currentSpace = [NSNull null]);
        REFUSE(no_did = true);
        REFUSE(move_space_fp = 0);
        REFUSE(platform_admitted = false);
        REFUSE(dock_spaces = [NSNull null]);
        REFUSE(dp_desktop_picture_manager = [NSNull null]);
        assert(!space_move_capable());
        space_move_available = space_move_capable();
        assert(!(payload_attributes() & OSAX_ATTRIB_MOV_SPACE));

        reset(false, true); fail_source = true;
        assert(run(other, 1) == SA_ACK_UNCONFIRMED && selections == 1 && !moves && !pictures);
        assert(left->_currentSpace == a);
        reset(false, true); expire_after_replace = true;
        assert(run(other, 1) == SA_ACK_UNCONFIRMED && selections == 1 && !moves && !pictures);
        assert(left->_currentSpace == c);
        reset(false, true); expire_after_move = true;
        assert(run(other, 1) == SA_ACK_UNCONFIRMED && moves == 1 && !pictures && selections == 1);
        reset(false, true); no_effect = true;
        assert(run(other, 1) == SA_ACK_UNCONFIRMED && moves == 1 && !pictures && selections == 1);
        reset(true, true); no_effect = true;
        assert(run(0, 1) == SA_ACK_UNCONFIRMED && moves == 1 && !pictures && !selections);
        reset(false, true); bad_order = true;
        assert(run(other, 1) == SA_ACK_UNCONFIRMED && moves == 1 && !pictures && selections == 1);
        reset(false, true); drift = true;
        assert(run(other, 1) == SA_ACK_UNCONFIRMED && moves == 1 && pictures == 1 && selections == 1);
        reset(false, true); fail_focus = true;
        assert(run(other, 1) == SA_ACK_UNCONFIRMED && moves == 1 && pictures == 1 && selections == 2);
        assert(right->_currentSpace == b);
    }
}
