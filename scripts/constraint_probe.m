// G1 ABI experiment, built separately from yabai. No arbitrary window target.
// Only exact-build fixture modes invoke SkyLight, on windows we own.
#import <Cocoa/Cocoa.h>
#include <dlfcn.h>
#include <float.h>
#include <sys/sysctl.h>
#include <time.h>
#include <unistd.h>

_Static_assert(sizeof(CGSize) == 16 && sizeof(CGFloat) == 8, "unexpected size ABI");

struct g1_api {
    int (*connection)(void);
    CFTypeRef (*query)(int, CFArrayRef, int);
    CFTypeRef (*copy)(CFTypeRef);
    int (*count)(CFTypeRef);
    bool (*advance)(CFTypeRef);
    uint32_t (*wid)(CFTypeRef);
    void (*constraints)(CFTypeRef, CGSize *, CGSize *, CGSize *, CGSize *);
};

static BOOL available(struct g1_api api)
{
    return api.connection && api.query && api.copy && api.count &&
           api.advance && api.wid && api.constraints;
}

#ifndef G1_SYNTHETIC
static struct g1_api resolve_api(void)
{
    void *lib = dlopen("/System/Library/PrivateFrameworks/SkyLight.framework/SkyLight",
                       RTLD_LOCAL | RTLD_LAZY);
    if (!lib) return (struct g1_api){0};
    // This one-shot process retains the image until termination.
    return (struct g1_api){
        dlsym(lib, "SLSMainConnectionID"),
        dlsym(lib, "SLSWindowQueryWindows"),
        dlsym(lib, "SLSWindowQueryResultCopyWindows"),
        dlsym(lib, "SLSWindowIteratorGetCount"),
        dlsym(lib, "SLSWindowIteratorAdvance"),
        dlsym(lib, "SLSWindowIteratorGetWindowID"),
        dlsym(lib, "SLSWindowIteratorGetConstraints")
    };
}

#endif

struct guarded_size { uint64_t before; CGSize size; uint64_t after; };
static const uint64_t guard = UINT64_C(0xced2dcb18dbf1ac7);
static const double unwritten = -DBL_MAX;

static NSString *read_limits(struct g1_api api, uint32_t wid, CGSize *minimum, CGSize *maximum)
{
    if (!available(api)) return @"unsupported";
    if (!wid) return @"invalid_id";
    int cid = api.connection();
    if (cid <= 0) return @"no_connection";
    CFTypeRef query = api.query(cid, (__bridge CFArrayRef)@[@(wid)], 1);
    if (!query) return @"query_failed";
    CFTypeRef iterator = api.copy(query);
    NSString *result = @"iterator_failed";
    if (iterator) {
        if (api.count(iterator) != 1) result = @"ambiguous_count";
        else if (!api.advance(iterator)) result = @"advance_failed";
        else if (api.wid(iterator) != wid) result = @"identity_mismatch";
        else {
            struct guarded_size out[4];
            for (unsigned i = 0; i < 4; ++i)
                out[i] = (struct guarded_size){guard, {unwritten, unwritten}, guard};
            // Advanced-iterator hypothesis only. Do not retry with a shifted ABI.
            api.constraints(iterator, &out[0].size, &out[1].size, &out[2].size, &out[3].size);
            result = @"reported";
            for (unsigned i = 0; i < 4; ++i) {
                if (out[i].before != guard || out[i].after != guard) {
                    result = @"guard_changed";
                    break;
                }
                BOOL w = out[i].size.width != unwritten, h = out[i].size.height != unwritten;
                if (i == 3 ? (w || h) : (!w || !h)) {
                    result = @"unexpected_writes";
                    break;
                }
            }
            if ([result isEqual:@"reported"]) {
                *minimum = out[0].size;
                *maximum = out[1].size;
            }
        }
        CFRelease(iterator);
    }
    CFRelease(query);
    return result;
}

static NSDictionary *limit(double value, BOOL upper)
{
    NSString *state;
    if (!isfinite(value) || value < 0) state = @"invalid";
    else if (value == 0) state = @"unpublished";
    else if (upper && (value == 100000 || value == DBL_MAX)) state = @"unlimited_candidate";
    else if (value >= 100000) state = @"unknown";
    else state = @"finite";
    return @{@"state":state, @"raw":isfinite(value) ? @(value) : NSNull.null};
}

static NSDictionary *axis(double lower, double upper, double observed)
{
    NSDictionary *lo = limit(lower, NO), *hi = limit(upper, YES);
    BOOL minKnown = [lo[@"state"] isEqual:@"finite"];
    BOOL maxKnown = [hi[@"state"] isEqual:@"finite"];
    NSString *comparison = @"unknown";
    if ([lo[@"state"] isEqual:@"invalid"] || [hi[@"state"] isEqual:@"invalid"])
        comparison = @"invalid";
    else if (minKnown && maxKnown && lower > upper) comparison = @"conflict";
    else if (observed > 0 && isfinite(observed)) {
        if ((minKnown && observed < lower) || (maxKnown && observed > upper))
            comparison = @"outside_reported_bounds";
        else if (minKnown && maxKnown) comparison = @"within_reported_bounds";
    }
    return @{@"minimum":lo, @"maximum":hi, @"observed_comparison":comparison};
}

static NSDictionary *observe(struct g1_api api, uint32_t wid, unsigned revision,
                             CGSize frame, BOOL resizable, CGSize expectedMin, CGSize expectedMax)
{
    CGSize lo = {0}, hi = {0};
    uint64_t start = clock_gettime_nsec_np(CLOCK_MONOTONIC);
    NSString *state = read_limits(api, wid, &lo, &hi);
    uint64_t end = clock_gettime_nsec_np(CLOCK_MONOTONIC);
    BOOL read = [state isEqual:@"reported"];
    BOOL validFrame = isfinite(frame.width) && isfinite(frame.height) && frame.width > 0 && frame.height > 0;
    BOOL match = read && validFrame && CGSizeEqualToSize(lo, expectedMin) && CGSizeEqualToSize(hi, expectedMax);
    id size = validFrame ? @[@(frame.width), @(frame.height)] : NSNull.null;
    return @{@"wid":@(wid), @"revision":@(revision), @"started_ns":@(start), @"ended_ns":@(end),
             @"state":state, @"matches_control":@(match), @"observed_size":size,
             @"fixed_size":resizable ? NSNull.null : size,
             @"expected_min":@[@(expectedMin.width), @(expectedMin.height)],
             @"expected_max":@[@(expectedMax.width), @(expectedMax.height)],
             @"width":read ? axis(lo.width, hi.width, frame.width) : NSNull.null,
             @"height":read ? axis(lo.height, hi.height, frame.height) : NSNull.null};
}

static int emit(NSDictionary *object, int status)
{
    NSData *data = [NSJSONSerialization dataWithJSONObject:object options:0 error:NULL];
    if (!data || fwrite(data.bytes, 1, data.length, stdout) != data.length ||
        putchar('\n') == EOF || fflush(stdout)) return 2;
    return status;
}

static BOOL isolated_inventory(id list, uint32_t expected)
{
    if (![list isKindOfClass:NSArray.class] || ![list count] || [list count] > 4096) return NO;
    BOOL found = NO;
    for (id entry in list) {
        if (![entry isKindOfClass:NSDictionary.class]) return NO;
        NSNumber *layer = entry[(__bridge NSString *)kCGWindowLayer];
        if (![layer isKindOfClass:NSNumber.class] ||
            CFGetTypeID((__bridge CFTypeRef)layer) != CFNumberGetTypeID() ||
            ![layer isEqual:@(layer.intValue)]) return NO;
        if (![layer isEqual:@0]) continue;
        if (!expected || found ||
            ![entry[(__bridge NSString *)kCGWindowOwnerPID] isEqual:@(getpid())] ||
            ![entry[(__bridge NSString *)kCGWindowNumber] isEqual:@(expected)] ||
            ![entry[(__bridge NSString *)kCGWindowIsOnscreen] isEqual:@YES]) return NO;
        found = YES;
    }
    return found == (expected != 0);
}

#ifndef G1_SYNTHETIC
// Require an empty ordinary desktop, or exactly our one visible control.
static BOOL isolated(uint32_t expected)
{
    if (NSScreen.screens.count != 1) return NO;
    id list = CFBridgingRelease(CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly |
        kCGWindowListExcludeDesktopElements, kCGNullWindowID));
    return isolated_inventory(list, expected);
}

static BOOL visible_control(NSWindow *window, NSRect frame, uint32_t wid)
{
    return window.ignoresMouseEvents && NSEqualRects(window.frame, frame) &&
           NSContainsRect(NSScreen.mainScreen.visibleFrame, frame) && isolated(wid);
}

static BOOL verify_fixture(struct g1_api api, NSMutableArray *rows, BOOL deferred, BOOL visible)
{
    [NSApplication sharedApplication];
    if (![NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory]) return NO;
    // Two distinct, asymmetric controls, then an independent fixed frame.
    // No activation, input, external target or AX writes.
    for (unsigned i = 0; i < 3; ++i) {
        if (visible && !isolated(0)) return NO;
        BOOL canResize = i != 2;
        NSWindow *window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 521, 337)
            styleMask:NSWindowStyleMaskTitled | (canResize ? NSWindowStyleMaskResizable : 0)
            backing:NSBackingStoreBuffered defer:NO];
        if (!window) return NO;
        window.releasedWhenClosed = NO;
        CGSize lo = CGSizeZero, hi = CGSizeZero;
        if (canResize) {
            lo = i ? CGSizeMake(243, 175) : CGSizeMake(201, 143);
            hi = i ? CGSizeMake(723, 612) : CGSizeMake(813, 541);
            window.minSize = lo;
            window.maxSize = hi;
        }
        NSInteger wid = window.windowNumber;
        NSRect centered = NSZeroRect;
        if (visible) {
            window.ignoresMouseEvents = YES;
            [window center];
            centered = window.frame;
            if (!NSContainsRect(NSScreen.mainScreen.visibleFrame, window.frame) || !isolated(0)) {
                [window close];
                return NO;
            }
            [window orderFront:nil];
        }
        uint64_t elapsed = 0;
        if (deferred) {
            // Single read after an AppKit run-loop interval, never a retry
            // of a mismatched observation. Keep the helper alarm in force.
            uint64_t start = clock_gettime_nsec_np(CLOCK_MONOTONIC);
            __block BOOL serviced = NO;
            CFRunLoopPerformBlock(CFRunLoopGetCurrent(), kCFRunLoopDefaultMode, ^{ serviced = YES; });
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.25, false);
            uint64_t end = clock_gettime_nsec_np(CLOCK_MONOTONIC);
            if (!serviced || !start || end <= start || end-start < 200000000ULL) {
                [window close];
                return NO;
            }
            elapsed = end-start;
        }
        BOOL valid = wid > 0 && wid <= UINT32_MAX && window.visible == visible && wid == window.windowNumber &&
            (!visible || visible_control(window, centered, (uint32_t)wid)) &&
            ((window.styleMask & NSWindowStyleMaskResizable) != 0) == canResize &&
            (!canResize || (CGSizeEqualToSize(window.minSize, lo) && CGSizeEqualToSize(window.maxSize, hi)));
        if (valid) {
            CGSize frame = window.frame.size;
            NSMutableDictionary *sample = [observe(api, (uint32_t)wid, i+1, frame, canResize, lo, hi) mutableCopy];
            sample[@"run_loop_ns"] = @(elapsed);
            sample[@"visible"] = @(visible);
            [rows addObject:sample];
            valid = [sample[@"matches_control"] boolValue] && wid == window.windowNumber &&
                    CGSizeEqualToSize(frame, window.frame.size) && window.visible == visible &&
                    (!visible || visible_control(window, centered, (uint32_t)wid));
        }
        [window close];
        if (!valid || (visible && !isolated(0))) return NO;
    }
    return YES;
}

int main(int argc, char **argv)
{
    @autoreleasepool {
        BOOL visible = argc == 3 && !strcmp(argv[1], "--verify-visible-fixture");
        BOOL deferred = visible || (argc == 3 && !strcmp(argv[1], "--verify-deferred-fixture"));
        BOOL fixture = deferred || (argc == 3 && !strcmp(argv[1], "--verify-fixture"));
        if (!fixture && !(argc == 2 && !strcmp(argv[1], "--capabilities"))) return 2;
        char build[64] = {0};
        size_t length = sizeof build;
        if (sysctlbyname("kern.osversion", build, &length, NULL, 0) || !build[0] ||
            !length || length > sizeof build || build[length-1]) return 2;
        if (fixture && strcmp(argv[2], build)) return 2;
        alarm(5);
        struct g1_api api = resolve_api();
        NSMutableArray *rows = [NSMutableArray array];
        BOOL supported = available(api);
        BOOL matched = fixture && supported && verify_fixture(api, rows, deferred, visible);
        NSString *state = !supported ? @"unsupported" : !fixture ? @"unverified" :
                          matched ? @"fixture_matched" : @"inconclusive";
        return emit(@{@"schema":@1, @"source":@"SLSWindowIteratorGetConstraints",
                      @"os_build":@(build),
#if defined(__arm64__)
                      @"architecture":@"arm64",
#else
                      @"architecture":@"x86_64",
#endif
                      @"symbol_present":@((BOOL)(api.constraints != NULL)), @"dependencies_present":@(supported),
                      @"abi":state, @"observations":rows}, fixture && !matched ? 1 : 0);
    }
}
#endif
