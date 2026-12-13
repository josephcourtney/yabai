// Compile the production adapter against deterministic, local AX and CG sources.
// No process discovery, permission query, desktop enumeration, or daemon IPC.
#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <CoreGraphics/CoreGraphics.h>
#include <assert.h>
#include <time.h>
#include <dlfcn.h>
#include <string.h>

@interface SyntheticApp : NSObject
@property pid_t processIdentifier;
@property NSApplicationActivationPolicy activationPolicy;
@property(getter=isTerminated) BOOL terminated;
@end
@implementation SyntheticApp
@end

static NSString *scenario;
static unsigned counts, pages, elements, getters, app_count, cg_calls, topologies, sample_count;
static uint64_t now = 1000000000;
static bool mode(NSString *value) { return [scenario isEqualToString:value]; }

static int test_clock(clockid_t clock, struct timespec *t)
{
    assert(clock == CLOCK_MONOTONIC);
    t->tv_sec = now / 1000000000;
    t->tv_nsec = now % 1000000000;
    ++now;
    return 0;
}

static AXUIElementRef fake_application(pid_t pid)
{
    ++app_count;
    return (AXUIElementRef)CFRetain((CFNumberRef)@(pid));
}

static AXError fake_timeout(AXUIElementRef ref, float timeout)
{
    assert(ref && timeout <= .25f);
    return kAXErrorSuccess;
}

static AXError fake_count(AXUIElementRef app, CFStringRef attribute, CFIndex *count)
{
    assert(app && CFEqual(attribute,kAXWindowsAttribute));
    ++counts;
    if (mode(@"count_error")) return kAXErrorCannotComplete;
    *count = mode(@"empty") ? 0 : mode(@"pages") ? 10 :
        mode(@"cap") ? 500 : mode(@"unstable") && counts == 2 ? 3 : 2;
    return kAXErrorSuccess;
}

static AXError fake_page(AXUIElementRef app, CFStringRef attribute, CFIndex start,
                         CFIndex count, CFArrayRef *out)
{
    assert(CFEqual(attribute,kAXWindowsAttribute));
    assert(count > 0 && count <= 8 && start % 8 == 0);
    ++pages;
    int base = [(NSNumber *)app intValue] * 100;
    NSMutableArray *list = [NSMutableArray array];
    for (int i = 0; i < count; ++i) {
        if (i == 1 && mode(@"short")) break;
        if (i == 1 && mode(@"wrong_type")) [list addObject:@"unexpected"];
        else [list addObject:@(base + start + (mode(@"duplicate") ? 0 : i))];
    }
    *out = (CFArrayRef)CFRetain((CFArrayRef)list);
    return mode(@"page_error") ? kAXErrorCannotComplete : kAXErrorSuccess;
}

static AXError fake_pid(AXUIElementRef ref, pid_t *pid)
{
    int value = [(NSNumber *)ref intValue];
    *pid = value / 100 + (mode(@"wrong_pid") && value % 100 == 1);
    return kAXErrorSuccess;
}

static AXError fake_id(AXUIElementRef ref, uint32_t *wid)
{
    ++getters;
    *wid = [(NSNumber *)ref unsignedIntValue];
    if (mode(@"reused") && getters == 2) ++*wid;
    if (mode(@"zero")) *wid = 0;
    return kAXErrorSuccess;
}

static AXError fake_attributes(AXUIElementRef ref, CFArrayRef attrs,
                               AXCopyMultipleAttributeOptions options, CFArrayRef *out)
{
    assert(ref && !options && CFArrayGetCount(attrs) == 2);
    assert(CFEqual(CFArrayGetValueAtIndex(attrs,0),kAXPositionAttribute));
    assert(CFEqual(CFArrayGetValueAtIndex(attrs,1),kAXSizeAttribute));
    ++elements;
    CGPoint point = CGPointMake(-140.25,120.5);
    CGSize size = CGSizeMake(mode(@"nan") ? NAN : 500,mode(@"zero_size") ? 0 : 640);
    AXError error = kAXErrorNoValue;
    AXValueRef p = AXValueCreate(kAXValueTypeCGPoint,&point);
    AXValueRef s = mode(@"ax_error") ? AXValueCreate(kAXValueAXErrorType,&error) :
        AXValueCreate(kAXValueTypeCGSize,&size);
    const void *values[] = {p,mode(@"wrong_value") ? p : s};
    *out = CFArrayCreate(NULL,values,2,&kCFTypeArrayCallBacks);
    CFRelease(p);
    CFRelease(s);
    if (mode(@"late")) now += 600000000;
    if (mode(@"deadline")) now += 3000000000;
    return mode(@"frame_error") ? kAXErrorCannotComplete : kAXErrorSuccess;
}

static CFArrayRef fake_cg(CGWindowListOption options, CGWindowID wid)
{
    assert(options == (kCGWindowListOptionOnScreenOnly|kCGWindowListExcludeDesktopElements) && !wid);
    ++cg_calls;
    if (mode(@"vis_unavailable")) return NULL;
    if (mode(@"unavailable_cg")) return NULL;
    if (mode(@"wrong_list")) return (CFArrayRef)CFRetain(CFSTR("bad"));
    CFDictionaryRef bounds = CGRectCreateDictionaryRepresentation(CGRectMake(5,17,700,350));
    NSDictionary *row = @{(NSString *)kCGWindowNumber:@10100, (NSString *)kCGWindowOwnerPID:@101,
        (NSString *)kCGWindowLayer:@0, (NSString *)kCGWindowBounds:(NSDictionary *)bounds,
        (NSString *)kCGWindowName:@"private title", (NSString *)kCGWindowOwnerName:@"private owner"};
    CFRelease(bounds);
    NSArray *list = mode(@"bad_cg") ? @[row,@"malformed"] : @[row];
    if ([scenario hasPrefix:@"vis_"]) {
        NSMutableDictionary *first = [[row mutableCopy] autorelease];
        if (mode(@"vis_cg_drift") && cg_calls == 2) first[(id)kCGWindowOwnerPID] = @102;
        if (mode(@"vis_cg_float")) first[(id)kCGWindowNumber] = @10100.0;
        if (mode(@"vis_cg_negative")) first[(id)kCGWindowNumber] = @(-1);
        if (mode(@"vis_cg_boolean")) first[(id)kCGWindowLayer] = @NO;
        if (mode(@"vis_cg_zero")) first[(id)kCGWindowOwnerPID] = @0;
        NSMutableDictionary *ignored = [[row mutableCopy] autorelease];
        ignored[(id)kCGWindowLayer] = @3;
        ignored[(id)kCGWindowNumber] = @2;
        NSMutableArray *inputs = [NSMutableArray arrayWithObject:ignored];
        NSInteger n = mode(@"vis_cap") ? 65 : mode(@"vis_limit") ? 64 : mode(@"vis_empty") ? 0 : 1;
        for (NSInteger i=0; i<n; ++i) {
            NSMutableDictionary *item = [[first mutableCopy] autorelease];
            if (i) item[(id)kCGWindowNumber] = @(10100+i);
            [inputs addObject:item];
        }
        if (mode(@"vis_duplicate")) [inputs addObject:first];
        list = inputs;
    }
    return (CFArrayRef)CFRetain((CFArrayRef)list);
}

static NSString *primary_uuid = @"A1111111-0000-0000-0000-000000000001";
static NSString *aux_uuid = @"B2222222-0000-0000-0000-000000000002";
static int fake_connection(void) { return mode(@"vis_connection") ? 0 : 33; }

static CGError fake_active(uint32_t cap, CGDirectDisplayID *ids, uint32_t *count)
{
    assert(cap >= 2);
    ids[0] = 1;
    ids[1] = mode(@"vis_duplicate_did") ? 1 : 2;
    *count = mode(@"vis_excess") ? cap : 2;
    return mode(@"vis_active_error") ? kCGErrorFailure : kCGErrorSuccess;
}

static CFUUIDRef fake_uuid(uint32_t did)
{
    if (did == 2 && mode(@"vis_no_uuid")) return NULL;
    if (mode(@"vis_zero_uuid")) return CFUUIDCreateFromString(NULL,CFSTR("00000000-0000-0000-0000-000000000000"));
    if (mode(@"vis_bad_uuid")) return (CFUUIDRef)CFRetain(CFSTR("wrong"));
    return CFUUIDCreateFromString(NULL,(CFStringRef)(did == 1 || mode(@"vis_duplicate_uuid") ?
                                                    primary_uuid : aux_uuid));
}

static CFArrayRef fake_topology(int cid)
{
    assert(cid == 33);
    ++topologies;
    if (mode(@"vis_late") || (mode(@"vis_finish_late") && topologies == 2)) now += 1000000000;
    if (mode(@"vis_unreadable")) return NULL;
    if (mode(@"vis_topology_type")) return (CFArrayRef)CFRetain(CFSTR("bad"));
    NSDictionary *first = @{@"ManagedSpaceID":@4294967297LL, @"type":@0};
    NSDictionary *second = @{@"id64":@8589934593LL, @"type":(mode(@"vis_hidden") ? @0 : @4)};
    NSMutableDictionary *hidden = [NSMutableDictionary dictionaryWithDictionary:@{@"ManagedSpaceID":@17,@"type":@0}];
    if (mode(@"vis_no_type")) [hidden removeObjectForKey:@"type"];
    if (mode(@"vis_bad_type")) hidden[@"type"] = @NO;
    if (mode(@"vis_stale_type") && topologies == 2) hidden[@"type"] = @4;
    if (mode(@"vis_bad_sid")) hidden[@"ManagedSpaceID"] = @17.0;
    if (mode(@"vis_dup_sid")) hidden[@"ManagedSpaceID"] = @8589934593LL;
    NSDictionary *a = @{@"Display Identifier":primary_uuid,@"Spaces":@[first,hidden],@"Current Space":first};
    NSMutableDictionary *b = [NSMutableDictionary dictionaryWithDictionary:
        @{@"Display Identifier":aux_uuid,@"Spaces":@[second],@"Current Space":second}];
    if (mode(@"vis_sls_dup_uuid")) b[@"Display Identifier"] = primary_uuid;
    if (mode(@"vis_sls_no_uuid")) [b removeObjectForKey:@"Display Identifier"];
    if (mode(@"vis_sls_bad_uuid")) b[@"Display Identifier"] = @"C3333333-0000-0000-0000-000000000003";
    if (mode(@"vis_bad_spaces")) b[@"Spaces"] = @[@NO];
    if (mode(@"vis_empty_spaces")) b[@"Spaces"] = @[];
    if (mode(@"vis_missing_current")) b[@"Current Space"] = first;
    NSArray *result = mode(@"vis_missing_display") ? @[a] : @[a,b];
    return (CFArrayRef)CFRetain((CFArrayRef)result);
}

static uint64_t fake_current(int cid, CFStringRef key)
{
    assert(cid == 33);
    if (mode(@"vis_stale_current") && topologies == 2) return 17;
    if (mode(@"vis_no_current")) return 0;
    return CFEqual(key,(CFStringRef)primary_uuid) ? 4294967297LL : 8589934593LL;
}

static CGError fake_owner(int cid, uint32_t wid, int *connection)
{
    assert(cid == 33 && wid >= 10100 && wid < 10164);
    ++sample_count;
    if (mode(@"vis_row_late")) now += 250000000;
    if (mode(@"vis_regressed")) now -= 100;
    *connection = mode(@"vis_owner_change") && sample_count == 2 ? 51 : 50;
    return mode(@"vis_owner_error") ? kCGErrorFailure : kCGErrorSuccess;
}

static CGError fake_owner_pid(int cid, pid_t *pid)
{
    assert(cid == 50 || cid == 51);
    *pid = mode(@"vis_pid_change") && sample_count == 2 ? 102 : 101;
    return mode(@"vis_pid_error") ? kCGErrorFailure : kCGErrorSuccess;
}

static CFArrayRef fake_members(int cid, int selector, CFArrayRef ids)
{
    assert(cid == 33 && selector == 7 && CFArrayGetCount(ids) == 1);
    if (mode(@"vis_members_unavailable")) return NULL;
    if (mode(@"vis_members_type")) return (CFArrayRef)CFRetain(CFSTR("bad"));
    NSArray *members = @[@17];
    if (mode(@"vis_members_change") && sample_count == 2) members = @[@4294967297LL];
    if (mode(@"vis_multi")) members = @[@17,@8589934593LL];
    if (mode(@"vis_members_dup")) members = @[@17,@17];
    if (mode(@"vis_members_unknown")) members = @[@16];
    if (mode(@"vis_members_zero")) members = @[@0];
    if (mode(@"vis_members_float")) members = @[@17.0];
    if (mode(@"vis_members_bool")) members = @[@YES];
    if (mode(@"vis_members_empty")) members = @[];
    return (CFArrayRef)CFRetain((CFArrayRef)members);
}

static CGError fake_bounds(int cid, uint32_t wid, CGRect *r)
{
    assert(cid == 33 && wid >= 10100);
    if (mode(@"vis_bounds_missing")) return kCGErrorSuccess;
    *r = mode(@"vis_hidden") ? CGRectMake(5,17,700,350) : CGRectMake(-12,15,1000,640);
    if (mode(@"vis_bounds_change") && sample_count == 2) r->origin.x += 1;
    if (mode(@"vis_bounds_nan")) r->size.width = NAN;
    return mode(@"vis_bounds_error") ? kCGErrorFailure : kCGErrorSuccess;
}

static CGError fake_screen(int cid, uint32_t wid, CGRect *r)
{
    assert(cid == 33 && wid >= 10100);
    *r = CGRectMake(5,17,700,350);
    if (mode(@"vis_screen_change") && sample_count == 2) r->size.height += 1;
    if (mode(@"vis_screen_zero")) r->size.width = 0;
    if (mode(@"vis_screen_late") || (mode(@"vis_second_late") && sample_count == 2)) now += 250000000;
    return mode(@"vis_screen_error") ? kCGErrorFailure : kCGErrorSuccess;
}

static void *fake_symbol(void *handle, const char *name)
{
    assert(handle == RTLD_DEFAULT);
    if (!strcmp(name,"_AXUIElementGetWindow")) return fake_id;
    if (!strcmp(name,"SLSMainConnectionID")) return fake_connection;
    if (!strcmp(name,"CGDisplayCreateUUIDFromDisplayID")) return fake_uuid;
    if (!strcmp(name,"SLSCopyManagedDisplaySpaces")) return fake_topology;
    if (!strcmp(name,"SLSManagedDisplayGetCurrentSpace")) return fake_current;
    if (!strcmp(name,"SLSGetWindowOwner")) return fake_owner;
    if (!strcmp(name,"SLSConnectionGetPID")) return fake_owner_pid;
    if (!strcmp(name,"SLSCopySpacesForWindows")) return fake_members;
    if (!strcmp(name,"SLSGetWindowBounds")) return fake_bounds;
    if (!strcmp(name,"SLSGetScreenRectForWindow")) return mode(@"vis_unsupported") ? NULL : fake_screen;
    abort();
}

@interface SyntheticWorkspace : NSObject
+ (instancetype)sharedWorkspace;
- (NSArray *)runningApplications;
@end
@implementation SyntheticWorkspace
+ (instancetype)sharedWorkspace { return [[[self alloc] init] autorelease]; }
- (NSArray *)runningApplications
{
    SyntheticApp *app = [[[SyntheticApp alloc] init] autorelease];
    app.processIdentifier = 101;
    app.activationPolicy = NSApplicationActivationPolicyRegular;
    return @[app];
}
@end
#define NSWorkspace SyntheticWorkspace
#define AXIsProcessTrusted() true
#define CGPreflightScreenCaptureAccess() true
#define dlsym fake_symbol
#define CGGetActiveDisplayList fake_active
#define main unused_observer_main
#define clock_gettime test_clock
#define AXUIElementCreateApplication fake_application
#define AXUIElementSetMessagingTimeout fake_timeout
#define AXUIElementGetAttributeValueCount fake_count
#define AXUIElementCopyAttributeValues fake_page
#define AXUIElementGetPid fake_pid
#define AXUIElementGetTypeID CFNumberGetTypeID
#define AXUIElementCopyMultipleAttributeValues fake_attributes
#define CGWindowListCopyWindowInfo fake_cg
#include "../../scripts/diagnostic_observer.m"
#undef main

int main(int argc, char **argv)
{
    assert(argc == 2);
    @autoreleasepool {
        scenario = [NSString stringWithUTF8String:argv[1]];
        if ([scenario hasPrefix:@"cli_"]) {
            char *arguments[] = {"fixture","--visibility","--cg-only",NULL};
            if (mode(@"cli_both")) return unused_observer_main(3,arguments);
            if (mode(@"cli_cg")) arguments[1] = "--cg-only";
            if (mode(@"cli_visibility")) scenario = @"vis_hidden";
            return unused_observer_main(mode(@"cli_default") ? 1 : 2,arguments);
        }
        NSMutableArray *apps = [NSMutableArray array];
        unsigned n = mode(@"cap") || mode(@"app_cap") ? 12 : 1;
        for (unsigned i = 0; i < n; ++i) {
            SyntheticApp *app = [[[SyntheticApp alloc] init] autorelease];
            app.processIdentifier = 101+i;
            app.activationPolicy = NSApplicationActivationPolicyRegular;
            [apps addObject:app];
        }
        NSMutableDictionary *report = [NSMutableDictionary dictionary];
        bool visibility = [scenario hasPrefix:@"vis_"];
        observe_cg(report,visibility);
        if (visibility) {
            observe_visibility(report);
            report[@"sample_counts"] = @[@(cg_calls),@(topologies),@(sample_count)];
        }
        observe_ax(report,apps,!mode(@"untrusted"),mode(@"skipped"),
                   mode(@"unsupported") ? NULL : fake_id,now_ns());
        report[@"calls"] = @[@(app_count),@(counts),@(pages),@(elements),@(getters)];
        NSData *data = [NSJSONSerialization dataWithJSONObject:report options:0 error:NULL];
        assert(data);
        fwrite(data.bytes,1,data.length,stdout);
    }
}
