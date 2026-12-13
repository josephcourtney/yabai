// Compile the production adapter against deterministic, local AX and CG sources.
// No process discovery, permission query, desktop enumeration, or daemon IPC.
#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <CoreGraphics/CoreGraphics.h>
#include <assert.h>
#include <time.h>

@interface SyntheticApp : NSObject
@property pid_t processIdentifier;
@property NSApplicationActivationPolicy activationPolicy;
@property(getter=isTerminated) BOOL terminated;
@end
@implementation SyntheticApp
@end

static NSString *scenario;
static unsigned counts, pages, elements, getters, app_count;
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
    if (mode(@"unavailable_cg")) return NULL;
    if (mode(@"wrong_list")) return (CFArrayRef)CFRetain(CFSTR("bad"));
    CFDictionaryRef bounds = CGRectCreateDictionaryRepresentation(CGRectMake(5,17,700,350));
    NSDictionary *row = @{(NSString *)kCGWindowNumber:@10100, (NSString *)kCGWindowOwnerPID:@101,
        (NSString *)kCGWindowLayer:@0, (NSString *)kCGWindowBounds:(NSDictionary *)bounds,
        (NSString *)kCGWindowName:@"private title", (NSString *)kCGWindowOwnerName:@"private owner"};
    CFRelease(bounds);
    NSArray *list = mode(@"bad_cg") ? @[row,@"malformed"] : @[row];
    return (CFArrayRef)CFRetain((CFArrayRef)list);
}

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
        NSMutableArray *apps = [NSMutableArray array];
        unsigned n = mode(@"cap") || mode(@"app_cap") ? 12 : 1;
        for (unsigned i = 0; i < n; ++i) {
            SyntheticApp *app = [[[SyntheticApp alloc] init] autorelease];
            app.processIdentifier = 101+i;
            app.activationPolicy = NSApplicationActivationPolicyRegular;
            [apps addObject:app];
        }
        NSMutableDictionary *report = [NSMutableDictionary dictionary];
        observe_cg(report);
        observe_ax(report,apps,!mode(@"untrusted"),mode(@"skipped"),
                   mode(@"unsupported") ? NULL : fake_id,now_ns());
        report[@"calls"] = @[@(app_count),@(counts),@(pages),@(elements),@(getters)];
        NSData *data = [NSJSONSerialization dataWithJSONObject:report options:0 error:NULL];
        assert(data);
        fwrite(data.bytes,1,data.length,stdout);
    }
}
