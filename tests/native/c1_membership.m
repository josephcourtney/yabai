#import <Carbon/Carbon.h>
CGDirectDisplayID fixture_display_id(CFUUIDRef);
#define CGDisplayGetDisplayIDFromUUID fixture_display_id
#define SLSManagedDisplayGetCurrentSpace fixture_current
unsigned char __src_osax_payload[1], __src_osax_loader[1];
unsigned int __src_osax_payload_len, __src_osax_loader_len;
#include "../../src/manifest.m"
#undef SLSCopySpacesForWindows
#undef SLSCopyBestManagedDisplayForRect
#undef SLSGetWindowBounds
#undef SLSCopyManagedDisplayForWindow

static const uint32_t wid = UINT32_C(0xfedcba98);
static CFStringRef good_uuid = CFSTR("01234567-89AB-cdef-0123-456789ABCDEF");
static CFTypeRef direct, best;
static CFTypeRef inventory;
static CGRect rect;
static CGError status;
static uint64_t active;
static unsigned membership_reads, uuid_reads, bounds_reads, best_reads, current_reads, resolutions;

CGDirectDisplayID fixture_display_id(CFUUIDRef uuid)
{
    ++resolutions;
    CFUUIDRef expected = CFUUIDCreateFromString(NULL, good_uuid);
    assert(uuid && CFEqual(uuid, expected));
    CFRelease(expected);
    return UINT32_MAX;
}

CFStringRef SLSCopyManagedDisplayForWindow(int cid, uint32_t id)
{
    assert(id == wid);
    ++uuid_reads;
    return direct ? CFRetain(direct) : NULL;
}

CGError SLSGetWindowBounds(int cid, uint32_t id, CGRect *result)
{
    ++bounds_reads;
    assert(id == wid);
    if (status == kCGErrorSuccess) *result = rect;
    return status;
}

CFStringRef SLSCopyBestManagedDisplayForRect(int cid, CGRect bounds)
{
    ++best_reads;
    assert(CGRectEqualToRect(bounds,rect));
    return best ? CFRetain(best) : NULL;
}

uint64_t fixture_current(int cid, CFStringRef display)
{
    ++current_reads;
    assert(CFEqual(display,good_uuid));
    return active;
}

CFArrayRef SLSCopySpacesForWindows(int cid, int selector, CFArrayRef ids)
{
    ++membership_reads;
    assert(selector == 7 && CFArrayGetCount(ids) == 1);
    int32_t id;
    assert(CFNumberGetValue(CFArrayGetValueAtIndex(ids, 0),kCFNumberSInt32Type,&id));
    assert((uint32_t)id == wid);
    return inventory ? CFRetain(inventory) : NULL;
}

static void failed_observation(CFTypeRef raw)
{
    inventory = raw;
    int count = 0;
    unsigned before = uuid_reads;
    uint64_t used = g_temp_storage.used;
    assert(!window_space_list(wid,&count) && count == -1);
    assert(!qualification_recovery_membership(false,true,true,count,true));
    assert(!window_single_space(wid));
    assert(!window_space(wid));
    assert(!window_is_sticky(wid));
    assert(uuid_reads == before && used == g_temp_storage.used);
}

static void membership(void)
{
    int count = 0;
    assert(!window_space_list(0,&count) && count == -1 && !window_space_list(wid,NULL));
    assert(!window_single_space(0) && !window_space(0) && !window_is_sticky(0));
    assert(!membership_reads && !uuid_reads);

    direct = good_uuid;
    active = 73;
    failed_observation(NULL);
    failed_observation(CFSTR("not an array"));
    failed_observation(kCFNull);
    for (NSArray *invalid in @[@[@0], @[@(-1)], @[@YES], @[@3.0], @[@0.25], @[@(NAN)],
                               @[@"7"], @[@7, @7], @[@7, @8, @7], @[@7, NSNull.null]]) {
        failed_observation((CFTypeRef)invalid);
    }
    inventory = (CFArrayRef)@[];
    assert(!window_space_list(wid,&count) && !count);
    assert(qualification_recovery_membership(false,true,true,count,true));
    assert(!window_single_space(wid) && !window_is_sticky(wid) && !uuid_reads);
    assert(window_space(wid) == active && uuid_reads == 1 && current_reads == 1);
    active = UINT64_MAX;
    assert(!window_space(wid));

    int8_t id = 9;
    CFNumberRef small = CFNumberCreate(NULL,kCFNumberSInt8Type,&id);
    CFArrayRef singleton = (CFArrayRef)@[(NSNumber *)small];
    CFRelease(small);
    inventory = singleton;
    memset(g_temp_storage.memory,0xff,128);
    assert(window_space(wid) == 9 && !window_is_sticky(wid) && !g_temp_storage.used);
    assert(window_single_space(wid) == 9);
    inventory = (CFArrayRef)@[@(INT64_MAX)];
    assert(window_single_space(wid) == INT64_MAX);
    inventory = (CFArrayRef)@[@(INT64_MAX), @3, @(UINT64_C(4294967297))];
    uint64_t *list = window_space_list(wid,&count);
    assert(list && count == 3 && list[0] == INT64_MAX && list[1] == 3 && list[2] == UINT64_C(4294967297));
    assert(!window_single_space(wid) && window_space(wid) == INT64_MAX && window_is_sticky(wid));

    NSMutableArray *many = [NSMutableArray array];
    for (int i=1; i<=4096; ++i) [many addObject:@(i)];
    inventory = (CFArrayRef)many;
    list = window_space_list(wid,&count);
    assert(list && count == 4096 && list[4095] == 4096);
    [many addObject:@4097];
    failed_observation(inventory);

    ts_reset();
    ts_alloc_unaligned(g_temp_storage.size - 7);
    inventory = singleton;
    uint64_t used = g_temp_storage.used;
    assert(!window_space_list(wid,&count) && count == -1);
    assert(window_single_space(wid) == 9 && window_space(wid) == 9 && !window_is_sticky(wid));
    assert(used == g_temp_storage.used);
    ts_reset();
}

static void displays(void)
{
    assert(!window_display_uuid(0) && !window_display_id(0));
    direct = good_uuid;
    assert(window_display_id(wid) == UINT32_MAX && resolutions == 1 && !bounds_reads && !best_reads);
    best = good_uuid;
    for (id bad in @[@7, NSNull.null, @"", @"not-a-uuid", @"Z1234567-89AB-cdef-0123-456789ABCDEF",
                     @"01234567089AB-cdef-0123-456789ABCDEF"]) {
        direct = (CFTypeRef)bad;
        assert(!window_display_id(wid));
    }
    assert(!bounds_reads && resolutions == 1);
    direct = NULL;
    status = kCGErrorFailure;
    assert(!window_display_uuid(wid) && bounds_reads == 1 && !best_reads);
    status = kCGErrorSuccess;
    CGRect invalid[] = {CGRectZero, CGRectNull, CGRectInfinite, CGRectMake(NAN,0,1,1),
        CGRectMake(0,-INFINITY,1,1), CGRectMake(0,0,-1,1), CGRectMake(0,0,1,0),
        CGRectMake(0,0,INFINITY,4), CGRectMake(0,0,2,NAN), CGRectMake(DBL_MAX,0,DBL_MAX,2)};
    for (int i=0; i<array_count(invalid); ++i) {
        rect = invalid[i];
        assert(!window_display_uuid(wid) && !best_reads);
    }
    rect = CGRectMake(-1900,-200,550,450);
    best = kCFNull;
    assert(!window_display_id(wid));
    best = NULL;
    assert(!window_display_id(wid));
    best = good_uuid;
    assert(window_display_id(wid) == UINT32_MAX && resolutions == 2 && best_reads == 3);
}

int main(void)
{
    @autoreleasepool {
        inventory = (CFArrayRef)@[@9];
        int count;
        assert(window_space(wid) == 9 && window_single_space(wid) == 9 && !window_is_sticky(wid));
        assert(!window_space_list(wid,&count) && count == -1);
        membership_reads = 0;
        assert(ts_init(1024*1024));
        membership();
        displays();
    }
}
