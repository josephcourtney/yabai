// Fixture-only native UI adapter. No window-manager internals or system setting changes.
#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <CoreGraphics/CoreGraphics.h>
#include <errno.h>
#include <math.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <unistd.h>
#include <time.h>

// AX->CG ID bridge, already used by yabai. CG inventory is independently sampled.
extern AXError _AXUIElementGetWindow(AXUIElementRef, uint32_t *);
static volatile sig_atomic_t interrupted;
static void interrupt_handler(int sig) { (void)sig; interrupted=1; }
static int fail(const char *reason) { fprintf(stderr,"%s\n",reason); return 1; }
static bool parse_positive(const char *s,uint32_t *out) {
    char *end=NULL; errno=0; unsigned long v=strtoul(s,&end,10);
    if(errno || !s[0] || !end || *end || !v || v>UINT32_MAX || s[0]<'0' || s[0]>'9') return false;
    *out=(uint32_t)v; return true;
}
static id attr(AXUIElementRef el,CFStringRef name) {
    CFTypeRef value=NULL;
    if(AXUIElementCopyAttributeValue(el,name,&value)!=kAXErrorSuccess) {
        if(value) CFRelease(value); return nil;
    }
    return CFBridgingRelease(value);
}
static NSString *strattr(AXUIElementRef el,CFStringRef name) {
    id v=attr(el,name); return [v isKindOfClass:[NSString class]]?v:@"";
}
static NSArray *arrattr(AXUIElementRef el,CFStringRef name) {
    id v=attr(el,name); return [v isKindOfClass:[NSArray class]]?v:nil;
}
static bool axelement(id v) { return v && CFGetTypeID((__bridge CFTypeRef)v)==AXUIElementGetTypeID(); }
static uint32_t axid(AXUIElementRef el) {
    uint32_t wid=0; return _AXUIElementGetWindow(el,&wid)==kAXErrorSuccess?wid:0;
}
static bool frame(AXUIElementRef el,CGRect *r) {
    id p=attr(el,kAXPositionAttribute),s=attr(el,kAXSizeAttribute);
    if(!p || !s || CFGetTypeID((__bridge CFTypeRef)p)!=AXValueGetTypeID() ||
       CFGetTypeID((__bridge CFTypeRef)s)!=AXValueGetTypeID()) return false;
    if(!AXValueGetValue((__bridge AXValueRef)p,kAXValueTypeCGPoint,&r->origin) ||
       !AXValueGetValue((__bridge AXValueRef)s,kAXValueTypeCGSize,&r->size)) return false;
    return isfinite(r->origin.x)&&isfinite(r->origin.y)&&isfinite(r->size.width)&&
           isfinite(r->size.height)&&r->size.width>0&&r->size.height>0;
}
static NSArray *rectjson(CGRect r) { return @[@(r.origin.x),@(r.origin.y),@(r.size.width),@(r.size.height)]; }
static bool front(pid_t pid) { return NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier==pid; }
static bool cgrect(NSDictionary *d,CGRect *r) {
    id b=d[(__bridge NSString *)kCGWindowBounds];
    if(![b isKindOfClass:NSDictionary.class]) return false;
    for (NSString *key in @[@"X",@"Y",@"Width",@"Height"]) {
        id value=b[key];
        if(!value || CFGetTypeID((__bridge CFTypeRef)value)!=CFNumberGetTypeID()) return false;
    }
    return CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)b,r) &&
        isfinite(r->origin.x)&&isfinite(r->origin.y)&&isfinite(r->size.width)&&
        isfinite(r->size.height)&&r->size.width>=0&&r->size.height>=0;
}

static bool cgint(id value,int64_t low,int64_t high) {
    if(!value || CFGetTypeID((__bridge CFTypeRef)value)!=CFNumberGetTypeID()) return false;
    CFNumberRef number=(__bridge CFNumberRef)value;
    int64_t result=0;
    return !CFNumberIsFloatType(number) && CFNumberGetValue(number,kCFNumberSInt64Type,&result) &&
        result>=low && result<=high;
}

static NSArray *cglist(void) {
    id list=CFBridgingRelease(CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly|
        kCGWindowListExcludeDesktopElements,kCGNullWindowID));
    if(![list isKindOfClass:NSArray.class] || [list count]>4096) return nil;
    NSMutableSet *seen=[NSMutableSet set];
    for(id row in list) {
        if(![row isKindOfClass:NSDictionary.class]) return nil;
        id number=row[(__bridge NSString *)kCGWindowNumber];
        id owner=row[(__bridge NSString *)kCGWindowOwnerName];
        id alpha=row[(__bridge NSString *)kCGWindowAlpha];
        CGRect bounds;
        if(!cgint(number,1,UINT32_MAX) || [seen containsObject:number] ||
           !cgint(row[(__bridge NSString *)kCGWindowOwnerPID],1,INT32_MAX) ||
           !cgint(row[(__bridge NSString *)kCGWindowLayer],INT32_MIN,INT32_MAX) ||
           (owner && ![owner isKindOfClass:NSString.class]) ||
           (alpha && (CFGetTypeID((__bridge CFTypeRef)alpha)!=CFNumberGetTypeID() ||
                      !isfinite([alpha doubleValue]))) || !cgrect(row,&bounds)) return nil;
        [seen addObject:number];
    }
    return list;
}
static bool dock_overlay(int owner,int layer) {
    if(owner<=0 || layer!=20) return false;
    NSRunningApplication *running=[NSRunningApplication runningApplicationWithProcessIdentifier:owner];
    return running && !running.terminated &&
        [running.bundleIdentifier isEqualToString:@"com.apple.dock"] &&
        [running.executableURL.path isEqualToString:@"/System/Library/CoreServices/Dock.app/Contents/MacOS/Dock"];
}
// Require the top ordinary window to be the fixture. Only the observed
// layer-20 Dock rectangle can be considered a potential noninteractive
// compositor overlay, and only with the separate system-wide AX hit below.
static bool point_owned(CGPoint p,pid_t pid,uint32_t wid) {
    unsigned overlays=0;
    for(NSDictionary *d in cglist()) {
        CGRect r;
        if(!cgrect(d,&r)) return false;
        if(!CGRectContainsPoint(r,p)) continue;
        int owner=[d[(__bridge NSString *)kCGWindowOwnerPID] intValue];
        unsigned number=[d[(__bridge NSString *)kCGWindowNumber] unsignedIntValue];
        int layer=[d[(__bridge NSString *)kCGWindowLayer] intValue];
        if(owner==pid && number==wid && layer==0) return true;
        if(overlays<8 && dock_overlay(owner,layer)) {
            ++overlays;
            fprintf(stderr,"potential Dock overlay: point=(%.1f,%.1f) owner=%d/%u layer=%d frame=(%.1f,%.1f,%.1f,%.1f)\n",
                    p.x,p.y,owner,number,layer,r.origin.x,r.origin.y,r.size.width,r.size.height);
            continue;
        }
        fprintf(stderr,"hit refused: point=(%.1f,%.1f) expected=%d/%u top=%d/%u layer=%d alpha=%.3f\n",
                p.x,p.y,pid,wid,owner,number,layer,
                [d[(__bridge NSString *)kCGWindowAlpha] doubleValue]);
        return false;
    }
    fprintf(stderr,"hit refused: no matching onscreen CG window at (%.1f,%.1f)\n",p.x,p.y);
    return false;
}
// System-wide, not application-scoped: do not ask Zen what is at a point
// while ignoring other applications. Require the exact target AX ancestor,
// every traversed element owned by the fixture PID, and the exact AX window.
static bool ax_hit_matches(CGPoint p,pid_t pid,uint32_t wid,AXUIElementRef target) {
    AXUIElementRef system=AXUIElementCreateSystemWide(),hit=NULL;
    if(!system) return false;
    AXUIElementSetMessagingTimeout(system,.20f);
    AXError status=AXUIElementCopyElementAtPosition(system,(float)p.x,(float)p.y,&hit);
    CFRelease(system);
    if(status!=kAXErrorSuccess || !hit) {
        if(hit) CFRelease(hit);
        fprintf(stderr,"AX hit refused: point=(%.1f,%.1f) status=%d\n",p.x,p.y,(int)status);
        return false;
    }
    id v=CFBridgingRelease(hit);
    bool matched=false;
    NSMutableSet *seen=[NSMutableSet set];
    for(unsigned depth=0;depth<24 && !interrupted && axelement(v);++depth) {
        if([seen containsObject:v]) break;
        [seen addObject:v];
        AXUIElementRef e=(__bridge AXUIElementRef)v;
        pid_t owner=0;
        if(AXUIElementGetPid(e,&owner)!=kAXErrorSuccess || owner!=pid) {
            fprintf(stderr,"AX hit refused: point=(%.1f,%.1f) owner=%d expected=%d\n",p.x,p.y,owner,pid);
            return false;
        }
        if(CFEqual(e,target)) matched=true;
        if([strattr(e,kAXRoleAttribute) isEqualToString:@"AXWindow"]) {
            bool ok=matched && axid(e)==wid;
            fprintf(stderr,"AX hit: point=(%.1f,%.1f) exact_ancestor=%d window=%u expected=%u accepted=%d\n",
                    p.x,p.y,(int)matched,axid(e),wid,(int)ok);
            return ok;
        }
        v=attr(e,kAXParentAttribute);
    }
    fprintf(stderr,"AX hit refused: exact target/window ancestry not established\n");
    return false;
}
static int printjson(id obj) {
    NSData *d=[NSJSONSerialization dataWithJSONObject:obj options:0 error:NULL];
    if(!d) return fail("JSON encoding failed");
    fwrite(d.bytes,1,d.length,stdout); fputc('\n',stdout); return 0;
}
static uint32_t focused(AXUIElementRef app) {
    id w=attr(app,kAXFocusedWindowAttribute);
    return axelement(w)?axid((__bridge AXUIElementRef)w):0;
}
static bool owned_window(id v,pid_t pid) {
    pid_t owner=0;
    return axelement(v) && AXUIElementGetPid((__bridge AXUIElementRef)v,&owner)==kAXErrorSuccess &&
        owner==pid;
}
static id findwindow(NSArray *wins,pid_t pid,uint32_t wid) {
    id found=nil;
    for(id v in wins) {
        if(!owned_window(v,pid)) return nil;
        uint32_t candidate=axid((__bridge AXUIElementRef)v);
        if(!candidate) return nil;
        if(candidate!=wid) continue;
        if(found) return nil; found=v;
    }
    return found;
}
static bool focuswindow(pid_t pid,AXUIElementRef app,AXUIElementRef win,uint32_t wid) {
    NSRunningApplication *running=[NSRunningApplication runningApplicationWithProcessIdentifier:pid];
    if(!running || running.terminated) return false;
    // Do not request activation when the exact window is already focused.
    if(front(pid)&&focused(app)==wid) return true;
    [running activateWithOptions:0];
    AXError raised=AXUIElementPerformAction(win,kAXRaiseAction);
    for(int i=0;i<20&&!interrupted;++i) {
        if(front(pid)&&focused(app)==wid) return true;
        usleep(50000);
    }
    fprintf(stderr,"focus refused: pid=%d window=%u front=%d focused=%u raise=%d\n",
            pid,wid,(int)front(pid),focused(app),(int)raised);
    return false;
}
// Resolve one of two exact English File commands in the isolated process.
// No synthetic Cmd-N/Cmd-T or retry of an ambiguous invocation.
static bool fixture_file_command(pid_t pid,AXUIElementRef app,uint32_t wid,NSString *command) {
    if(![command isEqualToString:@"New Window"] && ![command isEqualToString:@"New Tab"]) return false;
    fprintf(stderr,"File command: %s\n",command.UTF8String);
    id bar=attr(app,kAXMenuBarAttribute);
    if(!axelement(bar)) { fprintf(stderr,"File command: AX menu bar unavailable\n"); return false; }
    NSArray *items=arrattr((__bridge AXUIElementRef)bar,kAXChildrenAttribute);
    if(!items || items.count>64) { fprintf(stderr,"File command: menu bar inventory unavailable or exceeds cap\n"); return false; }
    NSMutableArray *files=[NSMutableArray array];
    for(id v in items) if(axelement(v)) {
        AXUIElementRef e=(__bridge AXUIElementRef)v;
        if([strattr(e,kAXRoleAttribute) isEqualToString:@"AXMenuBarItem"] &&
           [strattr(e,kAXTitleAttribute) isEqualToString:@"File"]) [files addObject:v];
    }
    if(files.count!=1) { fprintf(stderr,"File command: File menu matches=%lu\n",(unsigned long)files.count); return false; }
    NSArray *menus=arrattr((__bridge AXUIElementRef)files[0],kAXChildrenAttribute);
    if(menus.count!=1 || !axelement(menus[0])) { fprintf(stderr,"File command: File menu not uniquely resolved\n"); return false; }
    AXUIElementRef menu=(__bridge AXUIElementRef)menus[0];
    if(![strattr(menu,kAXRoleAttribute) isEqualToString:@"AXMenu"]) { fprintf(stderr,"File command: invalid menu role\n"); return false; }
    NSArray *commands=arrattr(menu,kAXChildrenAttribute);
    if(!commands || commands.count>128) { fprintf(stderr,"File command: File command inventory unavailable or exceeds cap\n"); return false; }
    NSMutableArray *matches=[NSMutableArray array];
    for(id v in commands) if(axelement(v)) {
        AXUIElementRef e=(__bridge AXUIElementRef)v;
        if([strattr(e,kAXRoleAttribute) isEqualToString:@"AXMenuItem"] &&
           [strattr(e,kAXTitleAttribute) isEqualToString:command]) [matches addObject:v];
    }
    if(matches.count!=1) { fprintf(stderr,"File command: exact item matches=%lu\n",(unsigned long)matches.count); return false; }
    AXUIElementRef item=(__bridge AXUIElementRef)matches[0];
    id enabled=attr(item,kAXEnabledAttribute);
    if(![enabled isKindOfClass:[NSNumber class]] || ![enabled boolValue] ||
       interrupted || !front(pid) || focused(app)!=wid) {
        fprintf(stderr,"File command: disabled command or focus changed\n"); return false;
    }
    CFArrayRef actions=NULL;
    AXError listed=AXUIElementCopyActionNames(item,&actions);
    bool press=listed==kAXErrorSuccess && actions &&
        CFArrayContainsValue(actions,CFRangeMake(0,CFArrayGetCount(actions)),kAXPressAction);
    if(actions) CFRelease(actions);
    if(!press || interrupted || !front(pid) || focused(app)!=wid) {
        fprintf(stderr,"File command: AXPress unavailable or focus changed (%d)\n",(int)listed);
        return false;
    }
    AXError result=AXUIElementPerformAction(item,kAXPressAction);
    fprintf(stderr,"File > %s AXPress=%d\n",command.UTF8String,(int)result);
    return result==kAXErrorSuccess;
}
static bool new_window_menu(pid_t pid,AXUIElementRef app,uint32_t wid) {
    return fixture_file_command(pid,app,wid,@"New Window");
}
static bool key(pid_t pid,CGKeyCode code,CGEventFlags flags) {
    if(interrupted||!front(pid)) { fprintf(stderr,"keyboard: refused code=%u interrupted=%d front=%d\n",(unsigned)code,(int)interrupted,(int)front(pid)); return false; }
    CGEventRef down=CGEventCreateKeyboardEvent(NULL,code,true),up=CGEventCreateKeyboardEvent(NULL,code,false);
    if(!down||!up) { if(down) CFRelease(down); if(up) CFRelease(up); fprintf(stderr,"keyboard: event allocation failed code=%u\n",(unsigned)code); return false; }
    CGEventSetFlags(down,flags); CGEventSetFlags(up,flags);
    CGEventPostToPid(pid,down); CGEventPostToPid(pid,up);
    CFRelease(down); CFRelease(up); return true;
}
static uint64_t ui_now(void) {
    struct timespec t;
    if(clock_gettime(CLOCK_MONOTONIC,&t)) return 0;
    return (uint64_t)t.tv_sec*1000000000ULL+(uint64_t)t.tv_nsec;
}
static bool ui_before(uint64_t deadline) {
    uint64_t now=ui_now();
    return now && now<deadline && !interrupted;
}
// Exact focused element must belong to the fixture window's chrome,
// not a field in web content. No guessed address-bar coordinates.
static id focused_chrome_field(AXUIElementRef app,pid_t pid,uint32_t wid) {
    if(!front(pid)||focused(app)!=wid) return nil;
    id field=attr(app,kAXFocusedUIElementAttribute);
    if(!axelement(field)) return nil;
    NSString *role=strattr((__bridge AXUIElementRef)field,kAXRoleAttribute);
    if(![role isEqualToString:@"AXTextField"] && ![role isEqualToString:@"AXComboBox"]) return nil;
    NSMutableSet *seen=[NSMutableSet set];
    id current=field;
    for(unsigned i=0;i<24&&axelement(current);++i) {
        if([seen containsObject:current]) return nil;
        [seen addObject:current];
        AXUIElementRef e=(__bridge AXUIElementRef)current;
        pid_t owner=0;
        if(AXUIElementGetPid(e,&owner)!=kAXErrorSuccess || owner!=pid) return nil;
        NSString *r=strattr(e,kAXRoleAttribute);
        if([r isEqualToString:@"AXWebArea"]) return nil;
        if([r isEqualToString:@"AXWindow"]) return axid(e)==wid?field:nil;
        current=attr(e,kAXParentAttribute);
    }
    return nil;
}
static bool same_ax(id a,id b) {
    return axelement(a)&&axelement(b)&&CFEqual((__bridge CFTypeRef)a,(__bridge CFTypeRef)b);
}
static bool field_has_fixture_url(id field,NSString *url) {
    NSString *value=strattr((__bridge AXUIElementRef)field,kAXValueAttribute);
    // Deliberately require the exact typed value before submitting Return.
    return [value isEqualToString:url];
}
// Report the predicate, not arbitrary address-field contents. Prefix/suffix
// lengths distinguish representation and input failures without logging text.
static void navigation_witness(AXUIElementRef app,pid_t pid,uint32_t wid,id original,NSString *url,bool verified) {
    bool is_front=front(pid);
    uint32_t active=focused(app);
    id current=focused_chrome_field(app,pid,wid);
    bool same=same_ax(original,current);
    CFTypeRef raw=NULL;
    AXError status=kAXErrorInvalidUIElement;
    if(current) status=AXUIElementCopyAttributeValue((__bridge AXUIElementRef)current,kAXValueAttribute,&raw);
    id observed=CFBridgingRelease(raw);
    NSString *value=status==kAXErrorSuccess&&[observed isKindOfClass:[NSString class]]?observed:nil;
    NSUInteger prefix=0,suffix=0;
    if(value) {
        NSUInteger limit=MIN(value.length,url.length);
        while(prefix<limit&&[value characterAtIndex:prefix]==[url characterAtIndex:prefix]) ++prefix;
        while(suffix<limit&&[value characterAtIndex:value.length-1-suffix]==[url characterAtIndex:url.length-1-suffix]) ++suffix;
    }
    NSDictionary *witness=@{@"front":@(is_front),@"expected_window":@(wid),@"focused_window":@(active),
        @"focused_chrome_field_present":@(current!=nil),@"same_ax_identity":@(same),
        @"previous_exact_verification":@(verified),@"ax_value_status":@(status),
        @"value_is_string":@(value!=nil),@"value_length":@(value.length),@"expected_length":@(url.length),
        @"matching_prefix_length":@(prefix),@"matching_suffix_length":@(suffix),
        @"exact_value":@([value isEqualToString:url]),
        @"value_without_scheme_prefix":@([value isEqualToString:[url substringFromIndex:7]]),
        @"role":current?strattr((__bridge AXUIElementRef)current,kAXRoleAttribute):@"",
        @"description":current?strattr((__bridge AXUIElementRef)current,kAXDescriptionAttribute):@""};
    NSData *data=[NSJSONSerialization dataWithJSONObject:witness options:0 error:NULL];
    if(data) fprintf(stderr,"NAVIGATION_WITNESS %s\n",[[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding].UTF8String);
}
static bool navigate(pid_t pid,AXUIElementRef app,uint32_t wid,NSString *url,id existing_field) {
    if(![url hasPrefix:@"file:///"] || url.length>4096 || !url.length) {
        fprintf(stderr,"navigate: invalid fixture URL\n"); return false;
    }
    if(interrupted||!front(pid)||focused(app)!=wid) {
        fprintf(stderr,"navigate: initial focus refused expected=%u observed=%u front=%d\n",wid,focused(app),(int)front(pid)); return false;
    }
    // New-tab overlay already owns focus; Cmd-L could dismiss it or navigate the old tab.
    if(!existing_field&&!key(pid,37,kCGEventFlagMaskCommand)) { fprintf(stderr,"navigate: Cmd-L submission failed\n"); return false; }
    // Cmd-L can replace the new window's initially focused field. Wait for
    // stable ownership before typing. Never resubmit after a failed input.
    id field=nil,candidate=nil;
    uint64_t since=0;
    uint64_t deadline=ui_now()+1500000000ULL;
    while(ui_before(deadline)&&front(pid)&&focused(app)==wid) {
        id current=focused_chrome_field(app,pid,wid);
        if(existing_field&&!same_ax(existing_field,current)) return false;
        uint64_t now=ui_now();
        if(!now||now>=deadline) return false;
        if(!same_ax(candidate,current)) {
            candidate=current;
            since=now;
        } else if(current&&now>=since&&now-since>=250000000ULL) {
            field=current;
            break;
        }
        usleep(50000);
    }
    if(!field) {
        fprintf(stderr,"navigate: no stable focused fixture chrome text field\n"); return false;
    }
    fprintf(stderr,"navigate: focused chrome field verified\n");
    UniChar *chars=calloc(url.length,sizeof(*chars)); if(!chars) { fprintf(stderr,"navigate: Unicode buffer allocation failed\n"); return false; }
    [url getCharacters:chars range:NSMakeRange(0,url.length)];
    bool ok=true;
    for(NSUInteger offset=0;offset<url.length&&ok;offset+=16) {
        if(interrupted||!front(pid)||focused(app)!=wid ||
           !same_ax(field,focused_chrome_field(app,pid,wid))) {
            fprintf(stderr,"navigate: focus changed during URL input offset=%lu\n",(unsigned long)offset);
            navigation_witness(app,pid,wid,field,url,false); ok=false; break;
        }
        NSUInteger count=MIN((NSUInteger)16,url.length-offset);
        CGEventRef d=CGEventCreateKeyboardEvent(NULL,0,true),u=CGEventCreateKeyboardEvent(NULL,0,false);
        ok=d&&u;
        if(!ok) fprintf(stderr,"navigate: Unicode event allocation failed offset=%lu\n",(unsigned long)offset);
        if(ok) {
            CGEventKeyboardSetUnicodeString(d,count,chars+offset);
            CGEventKeyboardSetUnicodeString(u,count,chars+offset);
            CGEventPostToPid(pid,d); CGEventPostToPid(pid,u);
        }
        if(d) CFRelease(d); if(u) CFRelease(u);
    }
    free(chars);
    if(!ok) return false;
    deadline=ui_now()+1500000000ULL;
    bool value_verified=false;
    while(ui_before(deadline)&&front(pid)&&focused(app)==wid) {
        if(!same_ax(field,focused_chrome_field(app,pid,wid))) break;
        if(field_has_fixture_url(field,url)) { value_verified=true; break; }
        usleep(50000);
    }
    if(!value_verified || interrupted || !front(pid) || focused(app)!=wid ||
       !same_ax(field,focused_chrome_field(app,pid,wid)) || !field_has_fixture_url(field,url)) {
        fprintf(stderr,"navigate: exact URL/focus not verified; Return withheld\n");
        navigation_witness(app,pid,wid,field,url,value_verified);
        return false;
    }
    fprintf(stderr,"navigate: exact fixture URL verified\n");
    bool submitted=key(pid,36,0);
    fprintf(stderr,"navigate: Return submitted=%d\n",(int)submitted);
    return submitted;
}
// Inspect selected semantic tab controls only; not arbitrary buttons or
// labels. Require the previous selected element to survive creation, and
// exactly one distinct selected tab. Never infer selection from a title.
static NSDictionary *selected_tabs(AXUIElementRef win,uint64_t deadline) {
    NSMutableArray *todo=[NSMutableArray arrayWithObject:@[(__bridge id)win,@0]];
    NSMutableSet *seen=[NSMutableSet set];
    NSMutableArray *tabs=[NSMutableArray array],*selected=[NSMutableArray array];
    unsigned n=0;
    while(todo.count) {
        if(!ui_before(deadline)||++n>512) return nil;
        NSArray *entry=todo.lastObject; [todo removeLastObject];
        id v=entry[0]; unsigned depth=[entry[1] unsignedIntValue];
        if(!axelement(v)||[seen containsObject:v]) continue;
        [seen addObject:v];
        AXUIElementRef el=(__bridge AXUIElementRef)v;
        NSString *role=strattr(el,kAXRoleAttribute);
        if(!role.length) return nil;
        if([role isEqualToString:@"AXWebArea"]) continue;
        if([@[@"AXRadioButton",@"AXTabButton",@"AXTab"] containsObject:role]) {
            id state=attr(el,kAXSelectedAttribute);
            if(![state isKindOfClass:[NSNumber class]] && [role isEqualToString:@"AXRadioButton"])
                state=attr(el,kAXValueAttribute);
            if([state isKindOfClass:[NSNumber class]] &&
               ([state doubleValue]==0.0||[state doubleValue]==1.0)) {
                [tabs addObject:v];
                if([state boolValue]) [selected addObject:v];
                continue;
            }
        }
        NSArray *children=arrattr(el,kAXChildrenAttribute);
        if(depth>=18) { if(children.count) return nil; continue; }
        if(children.count>512||todo.count+children.count>1024) return nil;
        for(id child in children.reverseObjectEnumerator) [todo addObject:@[child,@(depth+1)]];
    }
    if(!ui_before(deadline)) return nil;
    return @{@"tabs":tabs,@"selected":selected};
}
static bool contains_ax(NSArray *elements,id target) {
    for(id el in elements) if(same_ax(el,target)) return true;
    return false;
}
// Bounded, read-only chrome evidence. Never traverse web content or log field values.
static NSDictionary *chrome_snapshot(AXUIElementRef app,AXUIElementRef win,pid_t pid,uint32_t wid) {
    uint64_t deadline=ui_now()+3000000000ULL;
    NSMutableArray *todo=[NSMutableArray arrayWithObject:@[(__bridge id)win,@0,@(-1)]];
    NSMutableSet *seen=[NSMutableSet set];
    NSMutableArray *nodes=[NSMutableArray array];
    id focus=attr(app,kAXFocusedUIElementAttribute);
    bool complete=true;
    while(todo.count) {
        if(!ui_before(deadline)||nodes.count>=512) { complete=false; break; }
        NSArray *entry=todo.lastObject; [todo removeLastObject];
        id v=entry[0]; unsigned depth=[entry[1] unsignedIntValue];
        if(!axelement(v)||[seen containsObject:v]) continue;
        [seen addObject:v];
        AXUIElementRef el=(__bridge AXUIElementRef)v;
        pid_t owner=0;
        if(AXUIElementGetPid(el,&owner)!=kAXErrorSuccess||owner!=pid) { complete=false; continue; }
        NSString *role=strattr(el,kAXRoleAttribute);
        if(!role.length) { complete=false; continue; }
        NSMutableDictionary *node=[@{@"role":role,@"parent":entry[2],@"depth":@(depth),
          @"focused":@(same_ax(v,focus)),@"title":strattr(el,kAXTitleAttribute),
          @"description":strattr(el,kAXDescriptionAttribute)} mutableCopy];
        id sel=attr(el,kAXSelectedAttribute);
        if([sel isKindOfClass:[NSNumber class]]) node[@"selected"]=sel;
        CGRect r; if(frame(el,&r)) node[@"frame"]=rectjson(r);
        NSUInteger index=nodes.count; [nodes addObject:node];
        if([role isEqualToString:@"AXWebArea"]) continue;
        NSArray *children=arrattr(el,kAXChildrenAttribute);
        if((depth>=18&&children.count)||children.count>512||todo.count+children.count>1024) { complete=false; continue; }
        for(id child in children.reverseObjectEnumerator) [todo addObject:@[child,@(depth+1),@(index)]];
    }
    return @{@"pid":@(pid),@"window":@(wid),@"front":@(front(pid)),@"focused_window":@(focused(app)),
             @"complete":@(complete&&ui_before(deadline)),@"nodes":nodes};
}
static void log_chrome(AXUIElementRef app,AXUIElementRef win,pid_t pid,uint32_t wid,const char *stage) {
    NSDictionary *snapshot=chrome_snapshot(app,win,pid,wid);
    NSData *data=[NSJSONSerialization dataWithJSONObject:snapshot options:0 error:NULL];
    if(data) fprintf(stderr,"CHROME_%s %s\n",stage,[[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding].UTF8String);
}
// Recognize the observed Zen floating search UI, not just any address field.
// Require an owned focused combo box, a Navigation toolbar ancestor, and an
// AXList in that toolbar (the suggestion panel). The pre-stimulus focus must
// not already be this field. No coordinates are used as an input target.
static id new_tab_overlay(AXUIElementRef app,AXUIElementRef win,pid_t pid,uint32_t wid,id prior) {
    id field=focused_chrome_field(app,pid,wid);
    if(!field||same_ax(field,prior)) return nil;
    AXUIElementRef el=(__bridge AXUIElementRef)field;
    if(![strattr(el,kAXRoleAttribute) isEqualToString:@"AXComboBox"]||
       ![strattr(el,kAXDescriptionAttribute) isEqualToString:@"Search..."]) return nil;
    CGRect fr,wr;
    if(!frame(el,&fr)||!frame(win,&wr)||!CGRectContainsRect(wr,fr)) return nil;
    // Distinguish the floating search box from the ordinary sidebar address bar.
    if(CGRectGetMidX(fr)<wr.origin.x+wr.size.width*.25||
       CGRectGetMidX(fr)>wr.origin.x+wr.size.width*.75||
       CGRectGetMidY(fr)<wr.origin.y+wr.size.height*.15||
       CGRectGetMidY(fr)>wr.origin.y+wr.size.height*.85) return nil;
    NSDictionary *snapshot=chrome_snapshot(app,win,pid,wid);
    if(![snapshot[@"complete"] boolValue]) return nil;
    NSArray *nodes=snapshot[@"nodes"];
    NSInteger toolbar=-1;
    for(NSUInteger i=0;i<nodes.count;++i) {
        NSDictionary *n=nodes[i];
        if(![n[@"focused"] boolValue]||![n[@"role"] isEqualToString:@"AXComboBox"]) continue;
        NSInteger p=[n[@"parent"] integerValue];
        while(p>=0&&p<(NSInteger)i) {
            NSDictionary *parent=nodes[(NSUInteger)p];
            if([parent[@"role"] isEqualToString:@"AXToolbar"]&&
               [parent[@"description"] isEqualToString:@"Navigation"]) { toolbar=p; break; }
            p=[parent[@"parent"] integerValue];
        }
    }
    if(toolbar<0) return nil;
    for(NSUInteger i=(NSUInteger)toolbar+1;i<nodes.count;++i) {
        NSDictionary *n=nodes[i];
        if(![n[@"role"] isEqualToString:@"AXList"]) continue;
        NSInteger p=[n[@"parent"] integerValue];
        while(p>=0&&p<(NSInteger)i) {
            if(p==toolbar) return same_ax(field,focused_chrome_field(app,pid,wid))?field:nil;
            p=[nodes[(NSUInteger)p][@"parent"] integerValue];
        }
    }
    return nil;
}
static bool old_tabs_preserved(NSArray *old_tabs,NSArray *titles,NSArray *tabs) {
    if(titles.count!=old_tabs.count) return false;
    for(NSUInteger i=0;i<old_tabs.count;++i) {
        id old=old_tabs[i];
        if(!contains_ax(tabs,old)||
           ![strattr((__bridge AXUIElementRef)old,kAXTitleAttribute) isEqualToString:titles[i]]) return false;
    }
    return true;
}
static bool new_tab_menu(pid_t pid,AXUIElementRef app,AXUIElementRef win,uint32_t wid,NSString *url,bool keyboard) {
    if(![url hasPrefix:@"file:///"] || url.length>4096 || !url.length) {
        fprintf(stderr,"new-tab: invalid fixture URL\n"); return false;
    }
    // Gecko can publish only the AppKit shell until a client reads the
    // application role. Request no UI setting and never repeat a stimulus.
    if(interrupted||!front(pid)||focused(app)!=wid||
       ![strattr(app,kAXRoleAttribute) isEqualToString:(__bridge NSString *)kAXApplicationRole]) {
        fprintf(stderr,"new-tab: application role or focus unavailable\n");
        return false;
    }
    uint64_t ready_until=ui_now()+3000000000ULL;
    NSDictionary *before=nil;
    for(int attempt=0;attempt<8&&ui_before(ready_until);++attempt) {
        if(!front(pid)||focused(app)!=wid) return false;
        before=selected_tabs(win,ready_until);
        if(!before||[before[@"tabs"] count]) break;
        if(attempt<7) usleep(100000);
    }
    NSArray *old_tabs=before[@"tabs"],*old_selected=before[@"selected"];
    if(!before||old_selected.count!=1||!front(pid)||focused(app)!=wid) {
        fprintf(stderr,"new-tab: initial semantic tab selection unavailable traversal=%s tabs=%lu count=%lu\n",
                before?"returned":"failed",(unsigned long)old_tabs.count,(unsigned long)old_selected.count);
        if(!interrupted&&front(pid)&&focused(app)==wid) log_chrome(app,win,pid,wid,"BEFORE");
        return false;
    }
    id previous=old_selected[0], prior=attr(app,kAXFocusedUIElementAttribute);
    NSMutableArray *titles=[NSMutableArray array];
    for(id old in old_tabs) {
        NSString *title=strattr((__bridge AXUIElementRef)old,kAXTitleAttribute);
        if(![title hasPrefix:@"yabai-qual-"]) { fprintf(stderr,"new-tab: nonfixture tab title\n"); return false; }
        [titles addObject:title];
    }
    fprintf(stderr,"new-tab: before tabs=%lu selected=1\n",(unsigned long)old_tabs.count);
    log_chrome(app,win,pid,wid,"BEFORE");
    if(interrupted||!front(pid)||focused(app)!=wid) return false;
    NSDictionary *pre=selected_tabs(win,ui_now()+3000000000ULL);
    if([pre[@"tabs"] count]!=old_tabs.count||[pre[@"selected"] count]!=1||
       !same_ax(pre[@"selected"][0],previous)||!old_tabs_preserved(old_tabs,titles,pre[@"tabs"])) return false;
    // Exactly one explicitly selected stimulus, never a fallback after mutation.
    if(keyboard ? !key(pid,17,kCGEventFlagMaskCommand) : !fixture_file_command(pid,app,wid,@"New Tab")) return false;
    uint64_t deadline=ui_now()+4000000000ULL;
    bool submitted=false, overlay_seen=false;
    for(unsigned i=0;i<12&&ui_before(deadline);++i) {
        if(!front(pid)||interrupted) return false;
        uint32_t observed=focused(app);
        if(observed&&observed!=wid) return false;
        if(observed==wid) {
            NSDictionary *after=selected_tabs(win,deadline);
            NSArray *tabs=after[@"tabs"],*selected=after[@"selected"];
            if(after&&selected.count==1&&old_tabs_preserved(old_tabs,titles,tabs)) {
                if(tabs.count==old_tabs.count+1&&!contains_ax(old_tabs,selected[0])) {
                    fprintf(stderr,"new-tab: distinct newly selected tab verified before URL\n");
                    log_chrome(app,win,pid,wid,"AFTER");
                    NSDictionary *confirm=selected_tabs(win,ui_now()+3000000000ULL);
                    if([confirm[@"tabs"] count]!=old_tabs.count+1||[confirm[@"selected"] count]!=1||
                       !same_ax(confirm[@"selected"][0],selected[0])||!old_tabs_preserved(old_tabs,titles,confirm[@"tabs"])) return false;
                    submitted=navigate(pid,app,wid,url,nil); break;
                }
                if(tabs.count==old_tabs.count&&same_ax(selected[0],previous)) {
                    id field=new_tab_overlay(app,win,pid,wid,prior);
                    if(field) {
                        overlay_seen=true;
                        log_chrome(app,win,pid,wid,"AFTER");
                        NSDictionary *confirm=selected_tabs(win,ui_now()+3000000000ULL);
                        if([confirm[@"tabs"] count]!=old_tabs.count||[confirm[@"selected"] count]!=1||
                           !same_ax(confirm[@"selected"][0],previous)||!old_tabs_preserved(old_tabs,titles,confirm[@"tabs"])||
                           !same_ax(field,new_tab_overlay(app,win,pid,wid,prior))) return false;
                        id value=attr((__bridge AXUIElementRef)field,kAXValueAttribute);
                        if(![value isKindOfClass:[NSString class]]||[value length]!=0) {
                            fprintf(stderr,"new-tab: overlay value not empty; input withheld\n"); return false;
                        }
                        fprintf(stderr,"new-tab: deferred search overlay verified\n");
                        submitted=navigate(pid,app,wid,url,field); break;
                    }
                }
            }
            fprintf(stderr,"new-tab: selection observation tabs=%lu selected=%lu complete=%d\n",
                (unsigned long)tabs.count,(unsigned long)selected.count,after!=nil);
        }
        usleep(50000);
    }
    if(!submitted) {
        if(!overlay_seen&&front(pid)&&focused(app)==wid) log_chrome(app,win,pid,wid,"AFTER");
        fprintf(stderr,"new-tab: URL not submitted; no mutation replay\n");
        return false;
    }
    // A submitted Return is not success. Witness the new selected identity and
    // preservation of every old tab/title. The runner also verifies page title.
    deadline=ui_now()+6000000000ULL;
    while(ui_before(deadline)&&front(pid)&&focused(app)==wid) {
        NSDictionary *after=selected_tabs(win,deadline);
        NSArray *tabs=after[@"tabs"],*selected=after[@"selected"];
        if(after&&tabs.count==old_tabs.count+1&&selected.count==1&&
           !contains_ax(old_tabs,selected[0])&&old_tabs_preserved(old_tabs,titles,tabs)) {
            log_chrome(app,win,pid,wid,"FINAL");
            fprintf(stderr,"new-tab: distinct newly selected tab verified after URL\n");
            return true;
        }
        usleep(50000);
    }
    if(front(pid)&&focused(app)==wid) log_chrome(app,win,pid,wid,"FINAL");
    fprintf(stderr,"new-tab: post-submit tab preservation/selection not witnessed\n");
    return false;
}
static bool tabrole(NSString *role) {
    return [@[@"AXTabButton",@"AXRadioButton",@"AXButton",@"AXTab",@"AXRow",@"AXCell"] containsObject:role];
}
static id findtab(AXUIElementRef win,NSString *title,bool *complete) {
    // Inspect only chrome; never descend into web content. Require one
    // visible, geometrically identified match, not a guessed sidebar row.
    NSMutableArray *todo=[NSMutableArray arrayWithObject:@[(__bridge id)win,@0]];
    NSMutableSet *seen=[NSMutableSet set]; NSMutableArray *matches=[NSMutableArray array];
    unsigned n=0; *complete=true;
    while(todo.count) {
        NSArray *entry=todo.lastObject; [todo removeLastObject];
        id v=entry[0]; unsigned depth=[entry[1] unsignedIntValue];
        if(!axelement(v)||[seen containsObject:v]) continue;
        if(++n>512 || interrupted) { *complete=false; break; }
        [seen addObject:v];
        AXUIElementRef el=(__bridge AXUIElementRef)v;
        NSString *role=strattr(el,kAXRoleAttribute);
        if([role isEqualToString:@"AXWebArea"]) continue;
        if(tabrole(role)) {
            NSString *t=strattr(el,kAXTitleAttribute),*d=strattr(el,kAXDescriptionAttribute);
            CGRect r;
            if(([t isEqualToString:title]||[d isEqualToString:title])&&frame(el,&r)) {
                [matches addObject:v];
                // A matching container can have nested identical title labels.
                continue;
            }
        }
        NSArray *children=arrattr(el,kAXChildrenAttribute);
        if(depth>=18) { if(children.count) *complete=false; continue; }
        if(children.count>512 || todo.count+children.count>1024) { *complete=false; break; }
        for(id child in children.reverseObjectEnumerator) [todo addObject:@[child,@(depth+1)]];
    }
    if(!*complete||matches.count!=1)
        fprintf(stderr,"AX chrome traversal: visited=%u complete=%d matching_tabs=%lu\n",
            n,(int)*complete,(unsigned long)matches.count);
    return *complete&&matches.count==1?matches[0]:nil;
}
// Only choose a semantic action advertised by the uniquely matched AX tab.
// If a press was attempted, do not retry with another stimulus.
static bool tab_press(AXUIElementRef tab,bool *attempted) {
    *attempted=false;
    CFArrayRef names=NULL;
    AXError listed=AXUIElementCopyActionNames(tab,&names);
    if(listed!=kAXErrorSuccess || !names) {
        if(names) CFRelease(names);
        fprintf(stderr,"tab AX actions unavailable: %d\n",(int)listed);
        return false;
    }
    bool press=CFArrayContainsValue(names,CFRangeMake(0,CFArrayGetCount(names)),kAXPressAction);
    CFRelease(names);
    if(!press) {
        fprintf(stderr,"tab does not advertise AXPress\n");
        return false;
    }
    *attempted=true;
    AXError result=AXUIElementPerformAction(tab,kAXPressAction);
    fprintf(stderr,"tab AXPress: %d\n",(int)result);
    return result==kAXErrorSuccess;
}
static bool mouse(CGEventType type,CGPoint p) {
    CGEventRef e=CGEventCreateMouseEvent(NULL,type,p,kCGMouseButtonLeft);
    if(!e) return false; CGEventPost(kCGHIDEventTap,e); CFRelease(e); return true;
}
// Reserve a release before pressing. No early exit from an active drag
// may leave the button down, including allocation failure or interruption.
static CGEventRef press_left(CGPoint p) {
    CGEventRef up=CGEventCreateMouseEvent(NULL,kCGEventLeftMouseUp,p,kCGMouseButtonLeft);
    if(!up) return NULL;
    if(interrupted||!mouse(kCGEventLeftMouseDown,p)) { CFRelease(up); return NULL; }
    return up;
}
static bool release_left(CGEventRef reserved,CGPoint p) {
    bool fresh=mouse(kCGEventLeftMouseUp,p);
    if(!fresh) {
        CGEventSetLocation(reserved,p);
        CGEventPost(kCGHIDEventTap,reserved);
        fprintf(stderr,"mouse: emergency release posted; trial invalid\n");
    }
    CFRelease(reserved);
    return fresh;
}
static bool pointer_at(CGPoint target) {
    CGEventRef ev=CGEventCreate(NULL);
    if(!ev) return false;
    CGPoint actual=CGEventGetLocation(ev);
    CFRelease(ev);
    bool ok=hypot(actual.x-target.x,actual.y-target.y)<=1.0;
    fprintf(stderr,"drag: pointer=(%.2f,%.2f) matched=%d\n",actual.x,actual.y,(int)ok);
    return ok;
}
static bool drag(pid_t pid,uint32_t wid,AXUIElementRef app,AXUIElementRef tab_element,AXUIElementRef win_element,CGRect tab,CGRect win) {
    CGPoint a=CGPointMake(CGRectGetMidX(tab),CGRectGetMidY(tab));
    // Leave the tab strip, but stay in the verified fixture's own window.
    // Browser-specific tear-off semantics are qualified by the runner.
    CGPoint b=CGPointMake(win.origin.x+win.size.width*.80,win.origin.y+win.size.height*.70);
    fprintf(stderr,"drag: tab=(%.1f,%.1f,%.1f,%.1f) window=(%.1f,%.1f,%.1f,%.1f)\n",
            tab.origin.x,tab.origin.y,tab.size.width,tab.size.height,
            win.origin.x,win.origin.y,win.size.width,win.size.height);
    if(hypot(a.x-b.x,a.y-b.y)<80 || !front(pid) || interrupted) {
        fprintf(stderr,"drag refused: distance, foreground or interruption\n");
        return false;
    }
    if(!point_owned(a,pid,wid)||!point_owned(b,pid,wid) ||
       !ax_hit_matches(a,pid,wid,tab_element)||!ax_hit_matches(b,pid,wid,win_element)) return false;
    if(!mouse(kCGEventMouseMoved,a)) return false;
    usleep(100000);
    // Hover may reveal a different overlay or change the focused element.
    if(interrupted || !pointer_at(a) || !front(pid) || focused(app)!=wid ||
       !point_owned(a,pid,wid)||!ax_hit_matches(a,pid,wid,tab_element)) return false;
    CGEventRef up=press_left(a);
    if(!up) return false;
    usleep(120000);
    CGPoint last=a; bool ok=true;
    for(int i=1;i<=32;++i) {
        if(interrupted||!front(pid)) { ok=false; break; }
        // Begin within the tab before crossing into the page. A linear
        // first step previously jumped almost 30 points on the guest.
        double t=(double)i/32;
        t=t*t*(3-2*t);
        CGPoint p=CGPointMake(a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t);
        if(!mouse(kCGEventLeftMouseDragged,p)) { ok=false; break; }
        last=p; usleep(18000);
    }
    if(ok&&!interrupted) usleep(100000);
    bool reached=ok&&!interrupted&&front(pid)&&pointer_at(b);
    bool released=release_left(up,last);
    return reached&&released&&!interrupted;
}
// Independent navigation stimulus: one standard macOS Mission Control shortcut.
// Do not use the candidate's private gesture path or post multiple transitions.
static int space_step(const char *direction) {
    if(!AXIsProcessTrusted()||!CGPreflightPostEventAccess()||interrupted)
        return fail("Space shortcut permission unavailable");
    uint32_t count=0;
    if(CGGetActiveDisplayList(0,NULL,&count)!=kCGErrorSuccess||count!=1)
        return fail("keyboard Space navigation requires one active display");
    CGKeyCode code;
    if(!strcmp(direction,"left")) code=123;
    else if(!strcmp(direction,"right")) code=124;
    else return fail("invalid Space direction");
    CGEventRef down=CGEventCreateKeyboardEvent(NULL,code,true);
    CGEventRef up=CGEventCreateKeyboardEvent(NULL,code,false);
    if(!down||!up) {
        if(down) CFRelease(down);
        if(up) CFRelease(up);
        return fail("Space shortcut allocation failed");
    }
    CGEventSetFlags(down,kCGEventFlagMaskControl);
    CGEventSetFlags(up,kCGEventFlagMaskControl);
    CGEventPost(kCGHIDEventTap,down);
    CGEventPost(kCGHIDEventTap,up);
    CFRelease(down); CFRelease(up);
    return printjson(@{@"submitted":@YES});
}
static bool valid_window_action(NSString *action,int argc,char **argv) {
    if(argc==3) return [action isEqualToString:@"inspect"];
    if(argc==4) return [@[@"inspect-chrome",@"new-window",@"close"] containsObject:action];
    if(argc!=5 || !argv[4][0] || ![NSString stringWithUTF8String:argv[4]]) return false;
    return [@[@"navigate",@"new-tab",@"new-tab-keyboard",@"select",@"detach"] containsObject:action];
}

int main(int argc,char **argv) {
    @autoreleasepool {
        signal(SIGINT,interrupt_handler); signal(SIGTERM,interrupt_handler);
        if(argc==2&&!strcmp(argv[1],"probe"))
            return printjson(@{@"ax_trusted":@(AXIsProcessTrusted()),@"event_post_allowed":@(CGPreflightPostEventAccess())});
        if(argc==3&&!strcmp(argv[1],"space-step"))
            return space_step(argv[2]);
        if(argc==2&&!strcmp(argv[1],"desktop")) {
            // Independent fixture-only guard: no private Space API, no mutation.
            uint32_t count=0;
            NSArray *list=cglist();
            if(!list||CGGetActiveDisplayList(0,NULL,&count)!=kCGErrorSuccess)
                return fail("desktop inventory unavailable");
            if(count==0||count>32) return fail("display inventory exceeds bounds");
            CGDirectDisplayID ids[32]; uint32_t actual=0;
            if(CGGetActiveDisplayList(count,ids,&actual)!=kCGErrorSuccess||actual!=count)
                return fail("display inventory changed");
            NSMutableArray *displays=[NSMutableArray array];
            for(uint32_t i=0;i<actual;++i) {
                if(CGDisplayIsInMirrorSet(ids[i])) return fail("mirrored displays unsupported for fixture isolation");
                [displays addObject:@{@"id":@(ids[i]),@"bounds":rectjson(CGDisplayBounds(ids[i]))}];
            }
            CGEventRef ev=CGEventCreate(NULL);
            if(!ev) return fail("pointer location unavailable");
            CGPoint pointer=CGEventGetLocation(ev); CFRelease(ev);
            NSMutableArray *ordinary=[NSMutableArray array];
            for(NSDictionary *d in list) {
                if([d[(__bridge NSString *)kCGWindowLayer] intValue]!=0) continue;
                CGRect r;
                if(!cgrect(d,&r)) return fail("desktop window geometry unavailable");
                [ordinary addObject:@{@"id":d[(__bridge NSString *)kCGWindowNumber],
                    @"pid":d[(__bridge NSString *)kCGWindowOwnerPID],@"frame":rectjson(r),
                    @"owner":d[(__bridge NSString *)kCGWindowOwnerName]?:@"",
                    @"alpha":d[(__bridge NSString *)kCGWindowAlpha]?:@(-1)}];
            }
            return printjson(@{@"display_count":@(count),@"displays":displays,@"windows":ordinary,
                @"pointer":@[@(pointer.x),@(pointer.y)]});
        }
        uint32_t rawpid=0,wid=0;
        if(argc<3||!parse_positive(argv[2],&rawpid)||rawpid>INT32_MAX) return fail("invalid pid");
        NSString *action=[NSString stringWithUTF8String:argv[1]];
        if(!action||!valid_window_action(action,argc,argv)||interrupted) return fail("invalid fixture action");
        pid_t pid=(pid_t)rawpid;
        NSRunningApplication *running=[NSRunningApplication runningApplicationWithProcessIdentifier:pid];
        if(!AXIsProcessTrusted()||!running||running.terminated) return fail("AX trust or fixture process unavailable");
        AXUIElementRef app=AXUIElementCreateApplication(pid);
        if(!app) return fail("AX application unavailable");
        AXUIElementSetMessagingTimeout(app,.20f);
        CFTypeRef raw_windows=NULL;
        AXError inventory_status=AXUIElementCopyAttributeValue(app,kAXWindowsAttribute,&raw_windows);
        if(inventory_status!=kAXErrorSuccess) {
            if(raw_windows) CFRelease(raw_windows);
            CFRelease(app);
            fprintf(stderr,"AX window inventory error=%d\n",(int)inventory_status);
            // Only inspect (read-only) can advertise a transient failure.
            return argc==3&&!strcmp(argv[1],"inspect")&&inventory_status==kAXErrorCannotComplete?75:1;
        }
        if(!raw_windows||CFGetTypeID(raw_windows)!=CFArrayGetTypeID()) {
            if(raw_windows) CFRelease(raw_windows);
            CFRelease(app); return fail("AX window inventory has invalid type");
        }
        NSArray *wins=CFBridgingRelease(raw_windows);
        if(wins.count>64) { CFRelease(app); return fail("AX window inventory exceeds cap"); }
        if([action isEqualToString:@"inspect"]&&argc==3) {
            NSMutableArray *ax=[NSMutableArray array],*cg=[NSMutableArray array];
            bool complete=true;
            for(id v in wins) {
                if(!owned_window(v,pid)) {complete=false;continue;}
                AXUIElementRef el=(__bridge AXUIElementRef)v;
                uint32_t idnum=axid(el); CGRect r;
                if(!idnum||!frame(el,&r)) {complete=false;continue;}
                Boolean movable=false,resizable=false;
                AXError move_status=AXUIElementIsAttributeSettable(el,kAXPositionAttribute,&movable);
                AXError resize_status=AXUIElementIsAttributeSettable(el,kAXSizeAttribute,&resizable);
                [ax addObject:@{@"id":@(idnum),@"title":strattr(el,kAXTitleAttribute),@"frame":rectjson(r),
                    @"role":strattr(el,kAXRoleAttribute),@"subrole":strattr(el,kAXSubroleAttribute),
                    @"move_settable":(movable ? @YES : @NO),@"resize_settable":(resizable ? @YES : @NO),
                    @"move_status":@((int)move_status),@"resize_status":@((int)resize_status)}];
            }
            NSArray *list=cglist(); if(!list) complete=false;
            for(NSDictionary *d in list) {
                if([d[(__bridge NSString *)kCGWindowOwnerPID] intValue]!=pid ||
                   [d[(__bridge NSString *)kCGWindowLayer] intValue]!=0) continue;
                CGRect r;
                if(!cgrect(d,&r)) {complete=false;continue;}
                [cg addObject:@{@"id":d[(__bridge NSString *)kCGWindowNumber],@"frame":rectjson(r)}];
            }
            uint32_t fw=focused(app); CFRelease(app);
            return printjson(@{@"complete":@(complete),@"pid":@(pid),@"front":@(front(pid)),@"focused":@(fw),@"ax":ax,@"cg":cg});
        }
        if(argc<4||!parse_positive(argv[3],&wid)||!CGPreflightPostEventAccess()) {
            CFRelease(app);return fail("invalid action/window or event posting unavailable");
        }
        id v=findwindow(wins,pid,wid);
        if(!v) { CFRelease(app);return fail("fixture AX window not uniquely found"); }
        AXUIElementRef win=(__bridge AXUIElementRef)v;
        if([action isEqualToString:@"inspect-chrome"]&&argc==4) {
            NSDictionary *snapshot=chrome_snapshot(app,win,pid,wid);
            CFRelease(app); return printjson(snapshot);
        }
        bool ok=!interrupted&&focuswindow(pid,app,win,wid);
        if(ok&&[action isEqualToString:@"new-window"]&&argc==4) ok=new_window_menu(pid,app,wid);
        else if(ok&&[action isEqualToString:@"navigate"]&&argc==5) {
            ok=navigate(pid,app,wid,[NSString stringWithUTF8String:argv[4]],nil);
            if(!ok&&front(pid)&&focused(app)==wid) log_chrome(app,win,pid,wid,"FINAL");
        }
        else if(ok&&([action isEqualToString:@"new-tab"]||[action isEqualToString:@"new-tab-keyboard"])&&argc==5) {
            ok=new_tab_menu(pid,app,win,wid,[NSString stringWithUTF8String:argv[4]],[action isEqualToString:@"new-tab-keyboard"]);
        } else if(ok&&([action isEqualToString:@"select"]||[action isEqualToString:@"detach"])&&argc==5) {
            bool complete=false;
            id tab=findtab(win,[NSString stringWithUTF8String:argv[4]],&complete);
            CGRect tr,wr;
            ok=tab&&complete&&frame((__bridge AXUIElementRef)tab,&tr)&&frame(win,&wr)&&front(pid)&&focused(app)==wid;
            if(!ok) fprintf(stderr,"tab match unavailable, ambiguous, incomplete or not focused\n");
            if(ok) {
                if(!CGRectContainsRect(wr,tr)) {
                    fprintf(stderr,"tab frame not contained in exact fixture window\n");
                    CFRelease(app);
                    return fail("fixture tab frame refused");
                }
                fprintf(stderr,"matched tab: role=%s frame=(%.1f,%.1f,%.1f,%.1f)\n",
                        strattr((__bridge AXUIElementRef)tab,kAXRoleAttribute).UTF8String,
                        tr.origin.x,tr.origin.y,tr.size.width,tr.size.height);
                if([action isEqualToString:@"detach"]) {
                    ok=drag(pid,wid,app,(__bridge AXUIElementRef)tab,win,tr,wr);
                    if(!ok) fprintf(stderr,"guarded drag refused or interrupted\n");
                }
                else {
                    bool attempted=false;
                    // AXPress is scoped to this verified tab, without global
                    // pointer input. The runner separately verifies its title.
                    ok=!interrupted&&front(pid)&&focused(app)==wid;
                    if(ok) {
                        ok=tab_press((__bridge AXUIElementRef)tab,&attempted);
                        if(!attempted && !interrupted && front(pid) && focused(app)==wid) {
                            CGPoint p=CGPointMake(CGRectGetMidX(tr),CGRectGetMidY(tr));
                            fprintf(stderr,"select: guarded mouse fallback\n");
                            ok=point_owned(p,pid,wid)&&ax_hit_matches(p,pid,wid,(__bridge AXUIElementRef)tab)&&
                               mouse(kCGEventMouseMoved,p)&&!interrupted&&front(pid)&&focused(app)==wid&&
                               point_owned(p,pid,wid)&&ax_hit_matches(p,pid,wid,(__bridge AXUIElementRef)tab);
                            CGEventRef up=ok?press_left(p):NULL;
                            ok=up&&release_left(up,p)&&!interrupted;
                        }
                    }
                }
            }
        } else if(ok&&[action isEqualToString:@"close"]&&argc==4) {
            id button=attr(win,kAXCloseButtonAttribute);
            ok=!interrupted&&owned_window(button,pid)&&front(pid)&&focused(app)==wid&&AXUIElementPerformAction((__bridge AXUIElementRef)button,kAXPressAction)==kAXErrorSuccess;
        } else ok=false;
        CFRelease(app);
        return ok?printjson(@{@"submitted":@YES}):fail("fixture action refused or unsupported");
    }
}
