// Read-only public macOS observations for C0/O0. No new permission requests,
// screenshots, titles, paths, process names, or window identifiers are emitted.
#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <CoreGraphics/CoreGraphics.h>
#include <mach/mach_time.h>
#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>

static double elapsed_ms(uint64_t start)
{
    mach_timebase_info_data_t info;
    mach_timebase_info(&info);
    return (double)(mach_absolute_time() - start) * info.numer / info.denom / 1e6;
}

int main(void)
{
    @autoreleasepool {
        bool screen = CGPreflightScreenCaptureAccess();
        bool trusted = AXIsProcessTrusted();
        uint64_t start = mach_absolute_time();
        CFArrayRef list = CGWindowListCopyWindowInfo(
            kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements,
            kCGNullWindowID);
        double cg_ms = elapsed_ms(start);
        long cg_count = list ? CFArrayGetCount(list) : 0, normal = 0;
        bool cg_available = list != NULL;
        for (CFIndex i = 0; i < cg_count; ++i) {
            CFDictionaryRef row = CFArrayGetValueAtIndex(list, i);
            CFNumberRef value = CFDictionaryGetValue(row, kCGWindowLayer);
            int layer;
            if (value && CFNumberGetValue(value, kCFNumberIntType, &layer) && layer == 0) ++normal;
        }
        if (list) CFRelease(list);
        NSArray<NSRunningApplication *> *apps = [[NSWorkspace sharedWorkspace] runningApplications];
        long eligible = 0, attempted = 0, success = 0, windows = 0;
        start = mach_absolute_time();
        for (NSRunningApplication *app in apps) {
            if (app.activationPolicy != NSApplicationActivationPolicyRegular || app.terminated) continue;
            ++eligible;
            if (!trusted || attempted >= 8 || elapsed_ms(start) >= 2500) continue;
            ++attempted;
            AXUIElementRef ref = AXUIElementCreateApplication(app.processIdentifier);
            if (!ref) continue;
            CFTypeRef result = NULL;
            AXError timeout = AXUIElementSetMessagingTimeout(ref, 0.25f);
            if (timeout == kAXErrorSuccess &&
                AXUIElementCopyAttributeValue(ref, kAXWindowsAttribute, &result) == kAXErrorSuccess &&
                result && CFGetTypeID(result) == CFArrayGetTypeID()) {
                ++success;
                windows += CFArrayGetCount((CFArrayRef)result);
            }
            if (result) CFRelease(result);
            CFRelease(ref);
        }
        printf("{\"schema\":1,\"cg_available\":%s,\"screen_capture_allowed\":%s,"
               "\"ax_trusted\":%s,\"cg_records\":%ld,\"cg_normal\":%ld,\"cg_ms\":%.6f,"
               "\"ax_apps_total\":%ld,\"ax_attempted\":%ld,\"ax_success\":%ld,"
               "\"ax_windows\":%ld,\"ax_ms\":%.6f}\n",
               cg_available ? "true" : "false", screen ? "true" : "false", trusted ? "true" : "false",
               cg_count, normal, cg_ms, eligible, attempted, success, windows, elapsed_ms(start));
    }
    return 0;
}
