// Independent bounded-scope public API observer. No AX handles from daemon.
#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <CoreGraphics/CoreGraphics.h>
#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include <math.h>
#include <string.h>
static uint64_t now_ns(void) {
    struct timespec t; if(clock_gettime(CLOCK_MONOTONIC,&t)) return 0;
    return (uint64_t)t.tv_sec*1000000000ULL+t.tv_nsec;
}
static bool number(CFDictionaryRef d,CFStringRef k,int *out) {
    CFTypeRef n=CFDictionaryGetValue(d,k);
    return n && CFGetTypeID(n)==CFNumberGetTypeID() && CFNumberGetValue(n,kCFNumberIntType,out);
}
int main(int argc,char **argv) {
    bool cg_only=argc==2 && !strcmp(argv[1],"--cg-only");
    if(argc!=1&&!cg_only) return 2;
    @autoreleasepool {
        uint64_t start=now_ns();
        bool trusted=AXIsProcessTrusted(),screen=CGPreflightScreenCaptureAccess();
        CFArrayRef list=CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly|kCGWindowListExcludeDesktopElements,kCGNullWindowID);
        uint64_t cg_end=now_ns();
        CFIndex n=list?CFArrayGetCount(list):0;
        bool partial=n>1024;
        printf("{\"schema\":1,\"start_ns\":%llu,\"cg_end_ns\":%llu,\"cg_available\":%s,\"screen_capture_allowed\":%s,\"cg_partial\":%s,\"cg_windows\":[",
            (unsigned long long)start,(unsigned long long)cg_end,list?"true":"false",screen?"true":"false",partial?"true":"false");
        bool comma=false;
        for(CFIndex i=0;i<n&&i<1024;++i) {
            CFDictionaryRef d=CFArrayGetValueAtIndex(list,i);
            int id,pid,layer;
            if(!number(d,kCGWindowNumber,&id)||!number(d,kCGWindowOwnerPID,&pid)||!number(d,kCGWindowLayer,&layer)) {partial=true;continue;}
            CGRect r; CFDictionaryRef bounds=CFDictionaryGetValue(d,kCGWindowBounds);
            if(!bounds||!CGRectMakeWithDictionaryRepresentation(bounds,&r)||!isfinite(r.origin.x)||!isfinite(r.origin.y)||!isfinite(r.size.width)||!isfinite(r.size.height)) {partial=true;continue;}
            printf("%s{\"id\":%u,\"pid\":%d,\"layer\":%d,\"frame\":[%.6f,%.6f,%.6f,%.6f]}",comma?",":"",(unsigned)id,pid,layer,r.origin.x,r.origin.y,r.size.width,r.size.height);
            comma=true;
        }
        if(list) CFRelease(list);
        printf("],\"cg_incomplete\":%s,\"ax_trusted\":%s,\"ax_apps\":[",partial?"true":"false",trusted?"true":"false");
        uint64_t ax_start=now_ns(); unsigned eligible=0,attempted=0,success=0; comma=false;
        if(!cg_only) for(NSRunningApplication *app in [[NSWorkspace sharedWorkspace] runningApplications]) {
            if(app.activationPolicy!=NSApplicationActivationPolicyRegular||app.terminated) continue;
            ++eligible;
            if(!trusted||attempted>=8||now_ns()-ax_start>=2500000000ULL) continue;
            ++attempted; long count=-1; int status=-1;
            AXUIElementRef ref=AXUIElementCreateApplication(app.processIdentifier);
            if(ref) {
                CFTypeRef result=NULL;
                status=AXUIElementSetMessagingTimeout(ref,.25f);
                if(status==kAXErrorSuccess) status=AXUIElementCopyAttributeValue(ref,kAXWindowsAttribute,&result);
                if(status==kAXErrorSuccess && result && CFGetTypeID(result)==CFArrayGetTypeID()) {count=CFArrayGetCount(result);++success;}
                if(result) CFRelease(result); CFRelease(ref);
            }
            printf("%s{\"pid\":%d,\"count\":%ld,\"status\":%d}",comma?",":"",app.processIdentifier,count,status);
            comma=true;
        }
        printf("],\"ax_skipped\":%s,\"ax_eligible\":%u,\"ax_attempted\":%u,\"ax_success\":%u,\"sls\":\"unobservable\",\"end_ns\":%llu}\n",
            cg_only?"true":"false",eligible,attempted,success,(unsigned long long)now_ns());
    }
    return 0;
}
