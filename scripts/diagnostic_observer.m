// Independent read-only observations. Never borrows AX handles from the daemon.
#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <CoreGraphics/CoreGraphics.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include <math.h>
#include <string.h>

enum { APP_SCAN_CAP = 256, APP_CAP = 8, PAGE_CAP = 8, APP_WINDOW_CAP = 32, WINDOW_CAP = 128 };
typedef AXError (*window_id_fn)(AXUIElementRef, uint32_t *);

static uint64_t now_ns(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) return 0;
    return (uint64_t)t.tv_sec * 1000000000ULL + t.tv_nsec;
}

static bool expired(uint64_t deadline)
{
    uint64_t now = now_ns();
    return !now || now >= deadline;
}

static bool finite_rect(CGRect r)
{
    return isfinite(r.origin.x) && isfinite(r.origin.y) && isfinite(r.size.width) && isfinite(r.size.height);
}

static NSArray *frame_json(CGRect r)
{
    return @[@(r.origin.x), @(r.origin.y), @(r.size.width), @(r.size.height)];
}

static bool number(CFDictionaryRef d, CFStringRef k, int *out)
{
    CFTypeRef n = CFDictionaryGetValue(d, k);
    return n && CFGetTypeID(n) == CFNumberGetTypeID() && CFNumberGetValue(n, kCFNumberIntType, out);
}

static void observe_cg(NSMutableDictionary *report, bool strict)
{
    CFArrayRef list = CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly |
        kCGWindowListExcludeDesktopElements, kCGNullWindowID);
    report[@"cg_end_ns"] = @(now_ns());
    bool available = list && CFGetTypeID(list) == CFArrayGetTypeID();
    CFIndex n = available ? CFArrayGetCount(list) : 0;
    bool partial = !available || n > 1024;
    report[@"cg_available"] = @(available);
    report[@"cg_partial"] = @(partial);
    NSMutableArray *windows = [NSMutableArray array];
    for (CFIndex i = 0; i < n && i < 1024; ++i) {
        CFDictionaryRef d = CFArrayGetValueAtIndex(list, i);
        int wid, pid, layer;
        if (!d || CFGetTypeID(d) != CFDictionaryGetTypeID() ||
            !number(d,kCGWindowNumber,&wid) || !number(d,kCGWindowOwnerPID,&pid) ||
            !number(d,kCGWindowLayer,&layer)) { partial = true; continue; }
        // A floating-point CFNumber can convert exactly to an integer.
        // Visibility mode requires the original integer type and positive IDs.
        if (strict && (CFNumberIsFloatType(CFDictionaryGetValue(d,kCGWindowNumber)) ||
            CFNumberIsFloatType(CFDictionaryGetValue(d,kCGWindowOwnerPID)) ||
            CFNumberIsFloatType(CFDictionaryGetValue(d,kCGWindowLayer)) ||
            (!layer && (wid <= 0 || pid <= 0)))) { partial = true; continue; }
        CGRect r;
        CFDictionaryRef bounds = CFDictionaryGetValue(d, kCGWindowBounds);
        if (!bounds || CFGetTypeID(bounds) != CFDictionaryGetTypeID() ||
            !CGRectMakeWithDictionaryRepresentation(bounds, &r) || !finite_rect(r)) {
            partial = true;
            continue;
        }
        [windows addObject:@{@"id":@((uint32_t)wid), @"pid":@(pid), @"layer":@(layer), @"frame":frame_json(r)}];
    }
    if (list) CFRelease(list);
    report[@"cg_incomplete"] = @(partial);
    report[@"cg_windows"] = windows;
}

#include "diagnostic_visibility.h"

static void failure(NSMutableArray *errors, CFIndex index, NSString *stage, AXError status)
{
    [errors addObject:@{@"index":@(index), @"stage":stage, @"status":@(status)}];
}

static AXError decode_value(CFTypeRef value, AXValueType type, void *out)
{
    if (!value || CFGetTypeID(value) != AXValueGetTypeID()) return kAXErrorIllegalArgument;
    AXError status;
    if (AXValueGetType(value) == kAXValueAXErrorType &&
        AXValueGetValue(value, kAXValueAXErrorType, &status) && status != kAXErrorSuccess)
        return status;
    return AXValueGetType(value) == type && AXValueGetValue(value,type,out)
        ? kAXErrorSuccess : kAXErrorIllegalArgument;
}

// Only publish positive reads. A changed PID or WindowServer ID invalidates
// the frame even when both attributes were individually readable.
static NSDictionary *observe_window(AXUIElementRef ref, pid_t pid, CFIndex index,
                                    window_id_fn get_id, uint64_t deadline, NSMutableArray *errors)
{
    uint64_t start = now_ns();
    if (!start || start >= deadline) return nil;
    if (!ref || CFGetTypeID(ref) != AXUIElementGetTypeID()) {
        failure(errors,index,@"element",kAXErrorInvalidUIElement);
        return nil;
    }
    AXError status = AXUIElementSetMessagingTimeout(ref, .15f);
    NSString *stage = @"timeout";
    uint32_t wid = 0;
    CGRect r = CGRectZero;
    for (unsigned pass = 0; pass < 2 && status == kAXErrorSuccess; ++pass) {
        if (expired(deadline)) return nil;
        pid_t owner = 0;
        stage = @"owner";
        status = AXUIElementGetPid(ref,&owner);
        if (status != kAXErrorSuccess) break;
        if (owner != pid) { status = kAXErrorInvalidUIElement; break; }
        if (expired(deadline)) return nil;
        stage = @"identity";
        uint32_t current = 0;
        status = get_id(ref,&current);
        if (status != kAXErrorSuccess) break;
        if (!current || (pass && current != wid)) { status = kAXErrorInvalidUIElement; break; }
        if (pass) break;
        wid = current;
        if (expired(deadline)) return nil;
        stage = @"frame";
        CFArrayRef values = NULL;
        NSArray *attributes = @[(NSString *)kAXPositionAttribute, (NSString *)kAXSizeAttribute];
        status = AXUIElementCopyMultipleAttributeValues(ref,(CFArrayRef)attributes,0,&values);
        if (status == kAXErrorSuccess) {
            if (!values || CFGetTypeID(values) != CFArrayGetTypeID() || CFArrayGetCount(values) != 2)
                status = kAXErrorIllegalArgument;
            else {
                stage = @"position";
                status = decode_value(CFArrayGetValueAtIndex(values,0),kAXValueTypeCGPoint,&r.origin);
                if (status == kAXErrorSuccess) {
                    stage = @"size";
                    status = decode_value(CFArrayGetValueAtIndex(values,1),kAXValueTypeCGSize,&r.size);
                }
                if (status == kAXErrorSuccess && (!finite_rect(r) || r.size.width <= 0 || r.size.height <= 0)) {
                    stage = @"geometry";
                    status = kAXErrorIllegalArgument;
                }
            }
        }
        if (values) CFRelease(values);
    }
    if (status != kAXErrorSuccess) {
        failure(errors,index,stage,status);
        return nil;
    }
    uint64_t end = now_ns();
    if (end < start || end >= deadline) return nil;
    return @{@"id":@(wid), @"pid":@(pid), @"frame":frame_json(r), @"start_ns":@(start), @"end_ns":@(end)};
}

static NSDictionary *observe_app(NSRunningApplication *app, window_id_fn get_id,
                                 uint64_t deadline, unsigned *remaining, NSMutableArray *windows)
{
    pid_t pid = app.processIdentifier;
    NSMutableArray *errors = [NSMutableArray array];
    NSMutableArray *rows = [NSMutableArray array];
    NSMutableSet *ids = [NSMutableSet set];
    CFIndex count = -1;
    AXUIElementRef ref = pid > 0 ? AXUIElementCreateApplication(pid) : NULL;
    AXError status = ref ? AXUIElementSetMessagingTimeout(ref,.15f) : kAXErrorInvalidUIElement;
    if (status == kAXErrorSuccess && !expired(deadline))
        status = AXUIElementGetAttributeValueCount(ref,kAXWindowsAttribute,&count);
    if (status == kAXErrorSuccess && count < 0) status = kAXErrorFailure;
    if (status != kAXErrorSuccess) {
        failure(errors,-1,@"count",status);
        count = -1;
    }
    CFIndex limit = MIN(count, MIN(APP_WINDOW_CAP, *remaining));
    bool unstable = false;
    for (CFIndex offset = 0; get_id && offset < limit && !expired(deadline); offset += PAGE_CAP) {
        CFIndex size = MIN(limit-offset, PAGE_CAP);
        CFArrayRef page = NULL;
        AXError page_status = AXUIElementCopyAttributeValues(ref,kAXWindowsAttribute,offset,size,&page);
        if (page_status != kAXErrorSuccess || !page || CFGetTypeID(page) != CFArrayGetTypeID() ||
            CFArrayGetCount(page) != size) {
            failure(errors,offset,@"page",page_status == kAXErrorSuccess ? kAXErrorFailure : page_status);
            if (page) CFRelease(page);
            unstable = true;
            break;
        }
        for (CFIndex i = 0; i < size && !expired(deadline); ++i) {
            --*remaining;
            NSDictionary *row = observe_window(CFArrayGetValueAtIndex(page,i),pid,offset+i,get_id,deadline,errors);
            if (!row) continue;
            if ([ids containsObject:row[@"id"]]) {
                failure(errors,offset+i,@"duplicate",kAXErrorInvalidUIElement);
                unstable = true;
                break;
            }
            [ids addObject:row[@"id"]];
            [rows addObject:row];
        }
        CFRelease(page);
        if (unstable) break;
    }
    if (get_id && count >= 0 && !unstable && !expired(deadline)) {
        CFIndex final = -1;
        AXError check = AXUIElementGetAttributeValueCount(ref,kAXWindowsAttribute,&final);
        if (check != kAXErrorSuccess || final != count) {
            failure(errors,-1,@"recount",check == kAXErrorSuccess ? kAXErrorFailure : check);
            unstable = true;
        }
    }
    if (ref) CFRelease(ref);
    if (app.terminated || app.processIdentifier != pid) {
        failure(errors,-1,@"terminated",kAXErrorInvalidUIElement);
        unstable = true;
    }
    bool late = expired(deadline);
    if (unstable || late) [rows removeAllObjects];
    [windows addObjectsFromArray:rows];
    bool complete = get_id && !late && !unstable && count >= 0 && (CFIndex)rows.count == count;
    NSString *outcome = late ? @"deadline" : !get_id ? @"unsupported" : complete ? @"complete" :
        errors.count ? @"error" : @"limit";
    return @{@"pid":@(pid), @"count":@(count), @"status":@(status), @"complete":@(complete),
             @"sampled":@(rows.count), @"errors":errors, @"outcome":outcome};
}

static void observe_ax(NSMutableDictionary *report, NSArray *apps, bool trusted,
                       bool skipped, window_id_fn get_id, uint64_t start)
{
    uint64_t deadline = start + UINT64_C(2500000000);
    unsigned eligible = 0, success = 0, remaining = WINDOW_CAP;
    NSMutableArray *attempts = [NSMutableArray array], *windows = [NSMutableArray array];
    bool partial = !apps || apps.count > APP_SCAN_CAP;
    for (NSUInteger i = 0; !skipped && i < MIN(apps.count,APP_SCAN_CAP); ++i) {
        NSRunningApplication *app = apps[i];
        if (app.activationPolicy != NSApplicationActivationPolicyRegular || app.terminated) continue;
        ++eligible;
        if (!trusted || !start || attempts.count >= APP_CAP || !remaining || expired(deadline)) continue;
        uint64_t app_deadline = now_ns() + UINT64_C(500000000);
        NSDictionary *row = observe_app(app,get_id,MIN(deadline,app_deadline),&remaining,windows);
        [attempts addObject:row];
        if ([row[@"status"] intValue] == kAXErrorSuccess) ++success;
        if (![row[@"complete"] boolValue]) partial = true;
    }
    bool late = !start || expired(deadline);
    partial |= attempts.count != eligible || !get_id || !trusted || skipped || late;
    report[@"ax_scope"] = @"regular_running_applications";
    report[@"ax_start_ns"] = @(start);
    report[@"ax_trusted"] = @(trusted);
    report[@"ax_skipped"] = @(skipped);
    report[@"ax_id_available"] = @((bool)(get_id != NULL));
    report[@"ax_partial"] = @(partial);
    report[@"ax_outcome"] = skipped ? @"skipped" : !trusted ? @"untrusted" : !get_id ? @"unsupported" :
        late ? @"deadline" : partial ? @"partial" : @"complete";
    report[@"ax_eligible"] = @(eligible);
    report[@"ax_attempted"] = @(attempts.count);
    report[@"ax_success"] = @(success);
    report[@"ax_apps"] = attempts;
    report[@"ax_windows"] = windows;
}

int main(int argc, char **argv)
{
    bool cg_only = argc == 2 && !strcmp(argv[1],"--cg-only");
    bool visibility = argc == 2 && !strcmp(argv[1],"--visibility");
    if (argc != 1 && !cg_only && !visibility) return 2;
    @autoreleasepool {
        NSMutableDictionary *report = [NSMutableDictionary dictionary];
        report[@"schema"] = @1;
        report[@"start_ns"] = @(now_ns());
        bool trusted = AXIsProcessTrusted();
        report[@"screen_capture_allowed"] = @((bool)CGPreflightScreenCaptureAccess());
        observe_cg(report,visibility);
        if (visibility) observe_visibility(report);
        uint64_t start = now_ns();
        window_id_fn get_id = (window_id_fn)dlsym(RTLD_DEFAULT,"_AXUIElementGetWindow");
        NSArray *apps = cg_only ? nil : [[NSWorkspace sharedWorkspace] runningApplications];
        observe_ax(report,apps,trusted,cg_only,get_id,start);
        report[@"sls"] = @"unobservable";
        report[@"end_ns"] = @(now_ns());
        NSData *json = [NSJSONSerialization dataWithJSONObject:report options:0 error:NULL];
        if (!json || fwrite(json.bytes,1,json.length,stdout) != json.length || putchar('\n') == EOF) return 1;
    }
    return 0;
}
