// No calls into the real driver entry point, AX services or WindowServer.
#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <CoreGraphics/CoreGraphics.h>
#include <assert.h>
static id inventory;
static CFArrayRef inventory_copy(void) CF_RETURNS_RETAINED;
static CFArrayRef inventory_copy(void) {
    return inventory ? (CFArrayRef)CFBridgingRetain(inventory) : NULL;
}
static AXError synthetic_pid(AXUIElementRef el,pid_t *pid) {
    uint32_t n=[(__bridge NSNumber *)el unsignedIntValue];
    *pid=n==20 ? 99 : 42;
    return n==21 ? kAXErrorCannotComplete : kAXErrorSuccess;
}
AXError synthetic_id(AXUIElementRef el,uint32_t *wid) {
    *wid=[(__bridge NSNumber *)el unsignedIntValue];
    return *wid==22 ? kAXErrorFailure : kAXErrorSuccess;
}
#define _AXUIElementGetWindow synthetic_id
#define AXUIElementGetTypeID CFNumberGetTypeID
#define AXUIElementGetPid synthetic_pid
#define main unused_driver_entry
#define CGWindowListCopyWindowInfo(options,window) inventory_copy()
#include "../../scripts/qualification_ui_driver.m"
#undef CGWindowListCopyWindowInfo
#undef main

int main(void) {
    @autoreleasepool {
        char *args[]={"fixture","select","42","9","tab"};
        assert(valid_window_action(@"select",5,args));
        assert(valid_window_action(@"new-window",4,args));
        assert(valid_window_action(@"inspect",3,args));
        assert(!valid_window_action(@"select",4,args));
        assert(!valid_window_action(@"unsupported",5,args));
        assert(!valid_window_action(@"inspect",4,args));
        args[4]="";
        assert(!valid_window_action(@"navigate",5,args));
        assert(([findwindow(@[@9,@10],42,9) isEqual:@9]));
        for(id peer in @[@9,@20,@21,@22,@0,@"wrong type"]) {
            assert((!findwindow(@[@9,peer],42,9)));
        }
        CGPoint point=CGPointMake(5,10);
        NSString *bounds=(__bridge NSString *)kCGWindowBounds;
        NSString *layer=(__bridge NSString *)kCGWindowLayer;
        NSString *number=(__bridge NSString *)kCGWindowNumber;
        NSString *owner=(__bridge NSString *)kCGWindowOwnerPID;
        NSDictionary *target=@{number:@9,owner:@42,layer:@0,
            bounds:CFBridgingRelease(CGRectCreateDictionaryRepresentation(CGRectMake(-1,0,30,20)))};
        inventory=@[target];
        assert(point_owned(point,42,9));
        assert(!point_owned(point,42,10));
        NSDictionary *unknown=@{number:@10,owner:@52,layer:@0};
        inventory=@[unknown,target];
        assert(!point_owned(point,42,9));
        inventory=@[target,target];
        assert(!point_owned(point,42,9));
        for (NSString *key in @[bounds,layer,number,owner]) {
            for(id invalid in @[[NSNull null],@YES,@"0",@1.5]) {
                NSMutableDictionary *row=[target mutableCopy];
                row[key]=invalid;
                inventory=@[row];
                assert(!cglist());
            }
        }
        inventory=@"invalid";
        assert(!cglist());
        inventory=nil;
        assert(!cglist());
        inventory=@[];
        assert(cglist() && !point_owned(point,42,9));
        NSMutableArray *huge=[NSMutableArray array];
        for(int i=0;i<4097;i++) [huge addObject:target];
        inventory=huge;
        assert(!cglist());
    }
}
