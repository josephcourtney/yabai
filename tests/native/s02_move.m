#import <Foundation/Foundation.h>
#import <objc/runtime.h>
#import <objc/message.h>
#include <assert.h>
#include "protocol.h"

#define unpack(v) memcpy(&v, message, sizeof(v)); message += sizeof(v)
#define owner() assert([NSThread isMainThread])
static id dock_spaces, dp_desktop_picture_manager;
static uint64_t move_space_fp, set_front_window_fp, add_space_fp, remove_space_fp, animation_time_addr;
static bool platform_admitted;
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
- (NSArray *)spacesForDisplay:(NSString *)uuid
{
    owner();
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
    NSDictionary *from = @{@"Display Identifier": @"L", @"Spaces": l};
    NSDictionary *to = @{@"Display Identifier": @"R", @"Spaces": t};
    return CFRetain((CFArrayRef)(same ? @[from] : @[from,to]));
}
static void SLSShowSpaces(int cid, CFArrayRef list)
{
    owner();
    assert(cid == 9 && [(NSArray *)list isEqual:@[@(other)]]);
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
#define asm__call_move_space submit
#include "move.inc"

static void reset(bool local, bool visible)
{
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
        assert(result == SA_ACK_UNCONFIRMED && __atomic_load_n(&space_move_pending, __ATOMIC_ACQUIRE));
        assert(run(other, 1) == SA_ACK_REFUSED);
        now = 100;
        while (__atomic_load_n(&space_move_pending, __ATOMIC_ACQUIRE))
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, true);
        assert(!moves && !inventories);
    } else {
        while (!moves) CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, true);
        assert(result == SA_ACK_UNCONFIRMED && moves == 1 && !pictures && selections == 1);
        assert(!__atomic_load_n(&space_move_pending, __ATOMIC_ACQUIRE));
    }
    in_flight = NULL;
    dispatch_release(done);
}

int main(void)
{
    @autoreleasepool {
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
