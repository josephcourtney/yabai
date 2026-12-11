// Isolated AppKit fixture. Commands arrive only on the parent's private stdin.
// No synthetic input, global settings, private APIs or arbitrary paths.
#import <Cocoa/Cocoa.h>
#import <CoreGraphics/CoreGraphics.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static NSWindow *window;
static NSWindow *anchor; // only used by the two-window RQ scenario
static NSScreen *target;
static NSString *nonce;
static unsigned serial;
static NSWindowStyleMask base_style(void) {
    return NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable;
}
static void reply(NSDictionary *row) {
    NSData *data=[NSJSONSerialization dataWithJSONObject:row options:0 error:NULL];
    if (!data) exit(2);
    fwrite(data.bytes,1,data.length,stdout); fputc('\n',stdout); fflush(stdout);
}
static void state(NSString *command) {
    reply(@{@"command":command, @"pid":@(getpid()), @"id":@(window ? window.windowNumber : 0),
            @"title":window ? window.title : @"",
            @"resizable":@(window && (window.styleMask & NSWindowStyleMaskResizable)!=0)});
}
static void execute(NSString *command) {
    if ([command isEqualToString:@"fixed"] || [command isEqualToString:@"normal"] ||
        [command isEqualToString:@"second"]) {
        BOOL second=[command isEqualToString:@"second"];
        if (second ? (!window || anchor) : (window || anchor)) {
            reply(@{@"error":@"unexpected fixture inventory"}); return;
        }
        if(second) { anchor=window; window=nil; }
        BOOL normal=second || [command isEqualToString:@"normal"];
        NSRect b=target.visibleFrame;
        NSRect r=NSMakeRect(NSMidX(b)-180,NSMidY(b)-120,360,240);
        window=[[NSWindow alloc] initWithContentRect:r
            styleMask:base_style()|(normal?NSWindowStyleMaskResizable:0)
            backing:NSBackingStoreBuffered defer:NO screen:target];
        window.releasedWhenClosed=NO;
        window.title=[NSString stringWithFormat:@"yabai-fq-%@-%u",nonce,++serial];
        window.minSize=NSMakeSize(180,120);
        NSTextField *label=[NSTextField labelWithString:@"Yabai qualification fixture"];
        label.frame=NSMakeRect(24,100,310,28);
        [window.contentView addSubview:label];
        [window makeKeyAndOrderFront:nil];
        [NSApp activateIgnoringOtherApps:YES];
        state(command);
    } else if ([command isEqualToString:@"unlock"] || [command isEqualToString:@"lock"]) {
        if (!window) { reply(@{@"error":@"no window"}); return; }
        window.styleMask=base_style()|([command isEqualToString:@"unlock"]?NSWindowStyleMaskResizable:0);
        state(command);
    } else if ([command isEqualToString:@"close"]) {
        if (!window) { reply(@{@"error":@"no window"}); return; }
        [window close]; window=nil; state(command);
    } else if ([command isEqualToString:@"quit"]) {
        if (window) { [window close]; window=nil; }
        if (anchor) { [anchor close]; anchor=nil; }
        state(command); [NSApp terminate:nil];
    } else {
        reply(@{@"error":@"unknown command"});
    }
}
int main(int argc,char **argv) {
    @autoreleasepool {
        if (argc!=3) return 2;
        char *end=NULL; unsigned long display=strtoul(argv[1],&end,10);
        if (!end || *end || !display || display>UINT32_MAX) return 2;
        nonce=[NSString stringWithUTF8String:argv[2]];
        if (nonce.length!=32 || [nonce rangeOfCharacterFromSet:
            [[NSCharacterSet characterSetWithCharactersInString:@"0123456789abcdef"] invertedSet]].location!=NSNotFound) return 2;
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        for (NSScreen *screen in NSScreen.screens) {
            NSNumber *number=screen.deviceDescription[@"NSScreenNumber"];
            if (number.unsignedLongValue==display) target=screen;
        }
        if (!target) return 2;
        [NSApp finishLaunching];
        state(@"ready");
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0), ^{
            char line[128];
            while (fgets(line,sizeof line,stdin)) {
                @autoreleasepool {
                    size_t n=strlen(line);
                    if (!n || line[n-1]!='\n') break;
                    line[n-1]=0;
                    NSString *command=[NSString stringWithUTF8String:line];
                    dispatch_sync(dispatch_get_main_queue(), ^{ execute(command); });
                    if ([command isEqualToString:@"quit"]) return;
                }
            }
            dispatch_async(dispatch_get_main_queue(), ^{ [NSApp terminate:nil]; });
        });
        [NSApp run];
    }
    return 0;
}
