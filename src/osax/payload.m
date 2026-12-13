#include <Foundation/Foundation.h>

#include <mach-o/getsect.h>
#include <mach-o/dyld.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <mach/vm_map.h>
#include <mach/vm_page_size.h>
#include <objc/message.h>
#include <objc/runtime.h>

#include <CoreGraphics/CoreGraphics.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <sys/un.h>
#include <unistd.h>
#include <netdb.h>
#include <dlfcn.h>

#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "common.h"
#include "protocol.h"
#include "platform.h"
#include "pattern_scan.h"
#include "../misc/socket_io.h"
#include <pwd.h>

#ifdef __x86_64__
#include "x64_payload.m"
#elif __arm64__
#include "arm64_payload.m"
#include <ptrauth.h>
#endif

#define HASHTABLE_IMPLEMENTATION
#include "../misc/hashtable.h"
#undef HASHTABLE_IMPLEMENTATION

#define page_align(addr) (vm_address_t)((uintptr_t)(addr) & (~(vm_page_size - 1)))
#define unpack(v) memcpy(&v, message, sizeof(v)); message += sizeof(v)
#define lerp(a, t, b) (((1.0-t)*a) + (t*b))

extern int SLSMainConnectionID(void);
extern CGError SLSGetConnectionPSN(int cid, ProcessSerialNumber *psn);
extern CGError SLSGetWindowAlpha(int cid, uint32_t wid, float *alpha);
extern CGError SLSSetWindowAlpha(int cid, uint32_t wid, float alpha);
extern OSStatus SLSMoveWindowWithGroup(int cid, uint32_t wid, CGPoint *point);
extern CGError SLSReassociateWindowsSpacesByGeometry(int cid, CFArrayRef window_list);
extern CGError SLSGetWindowOwner(int cid, uint32_t wid, int *window_cid);
extern CGError SLSSetWindowTags(int cid, uint32_t wid, uint64_t *tags, size_t tag_size);
extern CGError SLSClearWindowTags(int cid, uint32_t wid, uint64_t *tags, size_t tag_size);
extern CGError SLSGetWindowBounds(int cid, uint32_t wid, CGRect *frame);
extern CGError SLSGetWindowTransform(int cid, uint32_t wid, CGAffineTransform *t);
extern CGError SLSSetWindowTransform(int cid, uint32_t wid, CGAffineTransform t);
extern CGError SLSOrderWindow(int cid, uint32_t wid, int order, uint32_t rel_wid);
extern void SLSManagedDisplaySetCurrentSpace(int cid, CFStringRef display_ref, uint64_t sid);
extern uint64_t SLSManagedDisplayGetCurrentSpace(int cid, CFStringRef display_ref);
extern CFStringRef SLSCopyManagedDisplayForSpace(int cid, uint64_t sid);
extern CFArrayRef SLSCopyManagedDisplaySpaces(int cid);
extern void SLSMoveWindowsToManagedSpace(int cid, CFArrayRef window_list, uint64_t sid);
extern void SLSShowSpaces(int cid, CFArrayRef space_list);
extern void SLSHideSpaces(int cid, CFArrayRef space_list);
extern CFTypeRef SLSTransactionCreate(int cid);
extern CGError SLSTransactionCommit(CFTypeRef transaction, int synchronous);
extern CGError SLSTransactionOrderWindowGroup(CFTypeRef transaction, uint32_t wid, int order, uint32_t rel_wid);
extern CGError SLSTransactionSetWindowSystemAlpha(CFTypeRef transaction, uint32_t wid, float alpha);
extern CGError SLSSetWindowSubLevel(int cid, uint32_t wid, int level);

struct window_fade_context
{
    pthread_t thread;
    uint32_t wid;
    float alpha;
    float duration;
    bool skip; // protected by window_fade_lock
};

pthread_mutex_t window_fade_lock;
struct table window_fade_table;

static id dock_spaces;
static id dp_desktop_picture_manager;
static uint64_t add_space_fp;
static uint64_t remove_space_fp;
static uint64_t move_space_fp;
static uint64_t set_front_window_fp;
static uint64_t animation_time_addr;
static bool macOSSequoia;
static bool platform_admitted;

static pthread_t daemon_thread;
static int daemon_sockfd;

static void dump_class_info(Class c)
{
    const char *name = class_getName(c);
    unsigned int count = 0;

    Ivar *ivar_list = class_copyIvarList(c, &count);
    for (int i = 0; i < count; i++) {
        Ivar ivar = ivar_list[i];
        const char *ivar_name = ivar_getName(ivar);
        NSLog(@"%s ivar: %s", name, ivar_name);
    }
    if (ivar_list) free(ivar_list);

    objc_property_t *property_list = class_copyPropertyList(c, &count);
    for (int i = 0; i < count; i++) {
        objc_property_t property = property_list[i];
        const char *prop_name = property_getName(property);
        NSLog(@"%s property: %s", name, prop_name);
    }
    if (property_list) free(property_list);

    Method *method_list = class_copyMethodList(c, &count);
    for (int i = 0; i < count; i++) {
        Method method = method_list[i];
        const char *method_name = sel_getName(method_getName(method));
        NSLog(@"%s method: %s", name, method_name);
    }
    if (method_list) free(method_list);
}

static Class dump_class_info_by_name(const char *name)
{
    Class c = objc_getClass(name);
    if (c != nil) {
        dump_class_info(c);
    }
    return c;
}

static uint64_t text_start, text_end;

static bool init_text_range(uint64_t *base)
{
    const struct mach_header *header=_dyld_get_image_header(0);
    if(!header || header->magic!=MH_MAGIC_64 || header->filetype!=MH_EXECUTE) return false;
#if defined(__arm64__)
    if(header->cputype!=CPU_TYPE_ARM64) return false;
#elif defined(__x86_64__)
    if(header->cputype!=CPU_TYPE_X86_64) return false;
#endif
    const struct mach_header_64 *mh=(const struct mach_header_64 *)header;
    const struct segment_command_64 *segment=getsegbyname("__TEXT");
    const struct section_64 *section=getsectbynamefromheader_64(mh,"__TEXT","__text");
    if(!segment || !section || !(segment->initprot&VM_PROT_EXECUTE) ||
       !(segment->initprot&VM_PROT_READ) || !section->size ||
       section->addr<segment->vmaddr || section->addr-segment->vmaddr>segment->vmsize ||
       section->size>segment->vmsize-(section->addr-segment->vmaddr)) return false;
    *base=(uint64_t)(uintptr_t)header;
    uint64_t delta=section->addr-segment->vmaddr;
    if(delta>UINT64_MAX-*base || section->size>UINT64_MAX-(*base+delta)) return false;
    text_start=*base+delta; text_end=text_start+section->size;
    return true;
}

static uint64_t hex_find_seq(uint64_t start,const char *pattern)
{
    if(start<text_start || start>=text_end || !pattern) return 0;
    uint64_t available=text_end-start;
    if(available>0x1286a0) available=0x1286a0;
    size_t offset;
#if defined(__arm64__)
    if(start&3) return 0;
    size_t step=4;
#else
    size_t step=1;
#endif
    if(!sa_unique_pattern((const unsigned char *)(uintptr_t)start,(size_t)available,pattern,step,&offset)) return 0;
    return start+offset;
}

static bool readable_image_slot(uint64_t address)
{
    if(!address || address%sizeof(id)) return false;
    const struct mach_header_64 *mh=(const struct mach_header_64 *)_dyld_get_image_header(0);
    const struct segment_command_64 *text=getsegbyname("__TEXT");
    if(!text) return false;
    const char *segments[]={"__DATA","__DATA_CONST","__AUTH","__AUTH_CONST"};
    uint64_t base=(uint64_t)(uintptr_t)mh;
    for(size_t i=0;i<sizeof segments/sizeof segments[0];++i) {
        const struct segment_command_64 *seg=getsegbyname(segments[i]);
        if(!seg || !(seg->initprot&VM_PROT_READ) || seg->vmaddr<text->vmaddr ||
           seg->vmsize<sizeof(id)) continue;
        uint64_t delta=seg->vmaddr-text->vmaddr;
        if(delta>UINT64_MAX-base) continue;
        uint64_t start=base+delta;
        if(address>=start && address-start<=seg->vmsize-sizeof(id)) return true;
    }
    return false;
}

static id read_image_object(uint64_t address)
{
    if(!readable_image_slot(address)) return nil;
    id value=nil;
    memcpy(&value,(const void *)(uintptr_t)address,sizeof value);
    return [value retain];
}

#if __arm64__
static uint64_t decode_adrp_add(uint64_t addr)
{
    if(addr<text_start || addr>text_end || text_end-addr<8 || (addr&3)) return 0;
    uint32_t adrp,add;
    memcpy(&adrp,(const void *)(uintptr_t)addr,4);
    memcpy(&add,(const void *)(uintptr_t)(addr+4),4);
    if((adrp&0x9f000000)!=0x90000000 || (add&0xff800000)!=0x91000000 ||
       (adrp&31)!=((add>>5)&31) || (adrp&31)!=(add&31)) return 0;
    uint32_t imm=((adrp>>5)&0x7ffff)<<2 | ((adrp>>29)&3);
    int64_t pages=(imm&0x100000)?(int64_t)imm-0x200000:imm;
    int64_t delta=pages*4096;
    uint64_t page=addr&~UINT64_C(4095);
    uint64_t addend=(add>>10)&0xfff;
    if(add&(1u<<22)) addend<<=12;
    if(delta<0 && (uint64_t)(-delta)>page) return 0;
    if(delta>0 && (uint64_t)delta>UINT64_MAX-page) return 0;
    uint64_t target=delta<0?page-(uint64_t)(-delta):page+(uint64_t)delta;
    if(addend>UINT64_MAX-target) return 0;
    return target+addend;
}
#endif

static bool verify_os_version(NSOperatingSystemVersion os_version)
{
    NSLog(@"[yabai-sa] checking for macOS %ld.%ld.%ld compatibility!", os_version.majorVersion, os_version.minorVersion, os_version.patchVersion);

#ifdef __x86_64__
    if (os_version.majorVersion == 11) {
        return true; // Big Sur 11.0
    } else if (os_version.majorVersion == 12) {
        return true; // Monterey 12.0
    } else if (os_version.majorVersion == 13) {
        return true; // Ventura 13.0
    } else if (os_version.majorVersion == 14) {
        return true; // Sonoma 14.0
    } else if (os_version.majorVersion == 15) {
        macOSSequoia = true;
        return true; // Sequoia 15.0
    } else if (os_version.majorVersion == 26) {

        NSLog(@"[yabai-sa] Detected Tahoe Preview... flagging 'macOSSequoia=true.'");
        macOSSequoia = true;
        return true; // Tahoe preview
    } else if (os_version.majorVersion == 27 && os_version.minorVersion == 0) {

        NSLog(@"[yabai-sa] Detected macOS 27.0.x; using tested 27.0 scripting-addition signatures.");
        macOSSequoia = true;
        return true; // macOS 27.0.x only
    }

    NSLog(@"[yabai-sa] spaces functionality is only supported on macOS Big Sur 11.0.0+, Monterey 12.0.0+, Ventura 13.0.0+, Sonoma 14.0.0+, and Sequoia 15.0");
#elif __arm64__
    if (os_version.majorVersion == 12) {
        return true; // Monterey 12.0
    } else if (os_version.majorVersion == 13) {
        return true; // Ventura 13.0
    } else if (os_version.majorVersion == 14) {
        return true; // Sonoma 14.0
    } else if (os_version.majorVersion == 15) {
        macOSSequoia = true;
        return true; // Sequoia 15.0
    } else if (os_version.majorVersion == 26) {

        NSLog(@"[yabai-sa] Detected Tahoe Preview... flagging 'macOSSequoia=true.'");
        macOSSequoia = true;
        return true; // Tahoe preview
    } else if (os_version.majorVersion == 27 && os_version.minorVersion == 0) {

        NSLog(@"[yabai-sa] Detected macOS 27.0.x; using tested 27.0 scripting-addition signatures.");
        macOSSequoia = true;
        return true; // macOS 27.0.x only
    }

    NSLog(@"[yabai-sa] spaces functionality is only supported on macOS Monterey 12.0.0+, and Ventura 13.0.0+, Sonoma 14.0.0+, and Sequoia 15.0");
#endif

    return false;
}

#if __arm64__
// On 26A434 the generic signature also matches a mouse-event handler.
// Require an independently identified Objective-C method IMP and the exact
// observed command-dispatch context, not first-match order. Never invoke IMPs.
static uint64_t dock_binding_imp(uint64_t base)
{
    const char *image=_dyld_get_image_name(0);
    if(!image) return 0;
    unsigned count=0;
    const char **names=objc_copyClassNamesForImage(image,&count);
    if(!names || count>4096) { free(names); return 0; }
    SEL target=sel_registerName("doBindingCommand:display:");
    uint64_t result=0;
    unsigned matches=0;
    for(unsigned i=0;i<count;++i) {
        Class cls=objc_lookUpClass(names[i]);
        if(!cls) continue;
        unsigned n=0;
        Method *methods=class_copyMethodList(cls,&n);
        if(n>16384) { free(methods); free(names); return 0; }
        for(unsigned j=0;j<n;++j) {
            if(!sel_isEqual(method_getName(methods[j]),target)) continue;
            IMP imp=method_getImplementation(methods[j]);
            uint64_t addr=(uint64_t)(uintptr_t)ptrauth_strip(imp,ptrauth_key_function_pointer);
            if(addr<text_start || addr>=text_end || (addr&3)) continue;
            NSLog(@"[yabai-sa] binding method %s IMP image offset 0x%llx",
                  names[i],(unsigned long long)(addr-base));
            ++matches;
            result=addr;
        }
        free(methods);
    }
    free(names);
    if(matches!=1) {
        NSLog(@"[yabai-sa] binding method IMP count %u; refusing ambiguity",matches);
        return 0;
    }
    return result;
}

static uint64_t dock_spaces_signature(uint64_t base,NSOperatingSystemVersion version)
{
    const struct mach_header *header=_dyld_get_image_header(0);
    // Only the inspected slice is admitted. The other ARM64 slice has not
    // been semantically qualified; do not accept its different first match.
    if(!header || ((uint32_t)header->cpusubtype&UINT32_C(0x00ffffff))!=2 ||
       version.majorVersion!=27 || version.minorVersion!=0) {
        NSLog(@"[yabai-sa] dock.spaces slice/version not qualified");
        return 0;
    }
    uint64_t imp=dock_binding_imp(base);
    if(!imp || imp-base!=UINT64_C(0x30a2c) || text_end-imp<0x6c+25) {
        NSLog(@"[yabai-sa] dock.spaces binding IMP not at qualified location");
        return 0;
    }
    uint64_t candidate=imp+0x6c;
    const char *pattern=get_dock_spaces_pattern(version);
    // Check the entire admitted signature at the exact instruction boundary,
    // including the preceding discriminating command-dispatch instructions.
    size_t matched=0;
    if(!sa_dock_spaces_context((const unsigned char *)(uintptr_t)(candidate-12),12) ||
       !sa_unique_pattern((const unsigned char *)(uintptr_t)candidate,25,pattern,4,&matched) ||
       matched!=0) {
        NSLog(@"[yabai-sa] dock.spaces binding context/signature rejected");
        return 0;
    }
    uint64_t slot=decode_adrp_add(candidate);
    if(!slot || slot-base!=UINT64_C(0x409bb0) || !readable_image_slot(slot)) {
        NSLog(@"[yabai-sa] dock.spaces decoded slot rejected");
        return 0;
    }
    NSLog(@"[yabai-sa] dock.spaces binding-method witness admitted at image offset 0x%llx",
          (unsigned long long)(candidate-base));
    return candidate;
}

static bool dock_spaces_object_valid(id object)
{
    if(!object) return false;
    Class cls=object_getClass(object);
    if(!cls || !class_getInstanceVariable(cls,"_displaySpaces") ||
       !class_getInstanceMethod(cls,@selector(spacesForDisplay:)) ||
       !class_getInstanceMethod(cls,@selector(currentSpaceForDisplayUUID:))) {
        NSLog(@"[yabai-sa] dock.spaces object lacks required class metadata");
        return false;
    }
    NSLog(@"[yabai-sa] dock.spaces object class %s validated",class_getName(cls));
    return true;
}
#endif

// The listener reads the startup snapshot. Only the main queue may inspect
// live controller contents, and it rechecks these dependencies before use.
static bool space_move_available;

static bool space_move_object_ivar(Class cls, const char *name)
{
    Ivar ivar = class_getInstanceVariable(cls, name);
    const char *encoding = ivar ? ivar_getTypeEncoding(ivar) : NULL;
    return encoding && encoding[0] == '@';
}

static bool space_move_capable(void)
{
    if (!platform_admitted || !move_space_fp || !dock_spaces || !dp_desktop_picture_manager) return false;
    Class spaces = object_getClass(dock_spaces);
    Class pictures = object_getClass(dp_desktop_picture_manager);
    return spaces && pictures && space_move_object_ivar(spaces, "_displaySpaces") &&
           class_getInstanceMethod(spaces, @selector(spacesForDisplay:)) &&
           class_getInstanceMethod(spaces, @selector(displayIDForSpace:)) &&
           class_getInstanceMethod(pictures, @selector(moveSpace:toDisplay:displayUUID:));
}

static void init_instances()
{
    NSOperatingSystemVersion os_version = [[NSProcessInfo processInfo] operatingSystemVersion];
    if (!sa_platform_local() || !verify_os_version(os_version)) {
        NSLog(@"[yabai-sa] unsupported exact build/architecture; private operations disabled");
        return;
    }

    uint64_t baseaddr;
    if(!init_text_range(&baseaddr)) return;
    platform_admitted=true;

#if __arm64__
    uint64_t dock_spaces_addr = dock_spaces_signature(baseaddr,os_version);
#else
    uint64_t dock_spaces_addr = hex_find_seq(baseaddr + get_dock_spaces_offset(os_version), get_dock_spaces_pattern(os_version));
#endif
    if (dock_spaces_addr == 0) {
        dock_spaces = nil;
        NSLog(@"[yabai-sa] could not locate pointer to dock.spaces! spaces functionality will not work!");
    } else {
#ifdef __x86_64__
        uint32_t dock_spaces_offset = *(int32_t *)dock_spaces_addr;
        NSLog(@"[yabai-sa] (0x%llx) dock.spaces found at address 0x%llX (0x%llx)", baseaddr, dock_spaces_addr, dock_spaces_addr - baseaddr);
        dock_spaces = read_image_object(dock_spaces_addr + (int32_t)dock_spaces_offset + 0x4);
#elif __arm64__
        uint64_t dock_spaces_offset = decode_adrp_add(dock_spaces_addr);
        NSLog(@"[yabai-sa] (0x%llx) dock.spaces found at address 0x%llX (0x%llx)", baseaddr, dock_spaces_offset, dock_spaces_offset - baseaddr);
        dock_spaces = read_image_object(dock_spaces_offset);
        if(!dock_spaces_object_valid(dock_spaces)) {
            [dock_spaces release];
            dock_spaces=nil;
        }
#endif
    }

    uint64_t dppm_addr = hex_find_seq(baseaddr + get_dppm_offset(os_version), get_dppm_pattern(os_version));
    if (dppm_addr == 0) {
        dp_desktop_picture_manager = nil;
        NSLog(@"[yabai-sa] could not locate pointer to dppm! moving spaces will not work!");
    } else {
#ifdef __x86_64__
        uint32_t dppm_offset = *(int32_t *)dppm_addr;
        NSLog(@"[yabai-sa] (0x%llx) dppm found at address 0x%llX (0x%llx)", baseaddr, dppm_addr, dppm_addr - baseaddr);
        dp_desktop_picture_manager = read_image_object(dppm_addr + (int32_t)dppm_offset + 0x4);
#elif __arm64__
        uint64_t dppm_offset = decode_adrp_add(dppm_addr);
        NSLog(@"[yabai-sa] (0x%llx) dppm found at address 0x%llX (0x%llx)", baseaddr, dppm_offset, dppm_offset - baseaddr);
        dp_desktop_picture_manager = read_image_object(dppm_offset);
#endif

        //
        // @hack
        //
        // NOTE(asmvik): For whatever reason, in Sonoma, DPDesktopPictureManager is initialized and swapped
        // to an alternate storage location instead of where it used to be stored in previous macOS versions..
        //
        // This alternate storage location resides 8-bytes before the usual location, so we simply do
        // the subtract to arrive at the correct location in cases where the usual location is null.
        //

#ifdef __x86_64__
        if (dp_desktop_picture_manager == nil) {
            dp_desktop_picture_manager = read_image_object(dppm_addr + (int32_t)dppm_offset + 0x4 - 0x8);
        }
#elif __arm64__
        if (dp_desktop_picture_manager == nil) {
            if (dppm_offset >= 8) dp_desktop_picture_manager = read_image_object(dppm_offset - 8);
        }
#endif
    }

    uint64_t add_space_addr = hex_find_seq(baseaddr + get_add_space_offset(os_version), get_add_space_pattern(os_version));
    if (add_space_addr == 0x0) {
        NSLog(@"[yabai-sa] failed to get pointer to addSpace function..");
        add_space_fp = 0;
    } else {
        NSLog(@"[yabai-sa] (0x%llx) addSpace found at address 0x%llX (0x%llx)", baseaddr, add_space_addr, add_space_addr - baseaddr);
#ifdef __x86_64__
        add_space_fp = add_space_addr;
#elif __arm64__
        add_space_fp = (uint64_t) ptrauth_sign_unauthenticated((void *) add_space_addr, ptrauth_key_asia, 0);
#endif
    }

    uint64_t remove_space_addr = hex_find_seq(baseaddr + get_remove_space_offset(os_version), get_remove_space_pattern(os_version));
    if (remove_space_addr == 0x0) {
        NSLog(@"[yabai-sa] failed to get pointer to removeSpace function..");
        remove_space_fp = 0;
    } else {
        NSLog(@"[yabai-sa] (0x%llx) removeSpace found at address 0x%llX (0x%llx)", baseaddr, remove_space_addr, remove_space_addr - baseaddr);
#ifdef __x86_64__
        remove_space_fp = remove_space_addr;
#elif __arm64__
        remove_space_fp = (uint64_t) ptrauth_sign_unauthenticated((void *) remove_space_addr, ptrauth_key_asia, 0);
#endif
    }

    uint64_t move_space_addr = hex_find_seq(baseaddr + get_move_space_offset(os_version), get_move_space_pattern(os_version));
    if (move_space_addr == 0x0) {
        NSLog(@"[yabai-sa] failed to get pointer to moveSpace function..");
        move_space_fp = 0;
    } else {
        NSLog(@"[yabai-sa] (0x%llx) moveSpace found at address 0x%llX (0x%llx)", baseaddr, move_space_addr, move_space_addr - baseaddr);
#ifdef __x86_64__
        move_space_fp = move_space_addr;
#elif __arm64__
        move_space_fp = (uint64_t) ptrauth_sign_unauthenticated((void *) move_space_addr, ptrauth_key_asia, 0);
#endif
    }

    space_move_available = space_move_capable();

    uint64_t set_front_window_addr = hex_find_seq(baseaddr + get_set_front_window_offset(os_version), get_set_front_window_pattern(os_version));
    if (set_front_window_addr == 0x0) {
        NSLog(@"[yabai-sa] failed to get pointer to setFrontWindow function..");
        set_front_window_fp = 0;
    } else {
        NSLog(@"[yabai-sa] (0x%llx) setFrontWindow found at address 0x%llX (0x%llx)", baseaddr, set_front_window_addr, set_front_window_addr - baseaddr);
#ifdef __x86_64__
        set_front_window_fp = set_front_window_addr;
#elif __arm64__
        set_front_window_fp = (uint64_t) ptrauth_sign_unauthenticated((void *) set_front_window_addr, ptrauth_key_asia, 0);
#endif
    }

    uint64_t animation_candidate=hex_find_seq(baseaddr+get_fix_animation_offset(os_version),get_fix_animation_pattern(os_version));
    // A unique signature does not establish safe executable modification.
    // Preserve native animation and do not advertise an unqualified patch.
    animation_time_addr=0;
    if(animation_candidate) NSLog(@"[yabai-sa] animation patch candidate found; patch disabled pending qualification");

}

static inline id get_ivar_value(id instance, const char *name)
{
    id result = nil;
    object_getInstanceVariable(instance, name, (void **) &result);
    return result;
}

static inline void set_ivar_value(id instance, const char *name, id value)
{
    object_setInstanceVariable(instance, name, value);
}

static inline uint64_t get_space_id(id space)
{
    return ((uint64_t (*)(id, SEL)) objc_msgSend)(space, @selector(spid));
}

static inline id space_for_display_with_id(CFStringRef display_uuid, uint64_t space_id)
{
    if (!display_uuid) return nil;
    NSArray *spaces_for_display = ((NSArray *(*)(id, SEL, CFStringRef)) objc_msgSend)(dock_spaces, @selector(spacesForDisplay:), display_uuid);
    for (id space in spaces_for_display) {
        if (space_id == get_space_id(space)) {
            return space;
        }
    }
    return nil;
}

static inline id display_space_for_display_uuid(CFStringRef display_uuid)
{
    id result = nil;

    NSArray *display_spaces = get_ivar_value(dock_spaces, "_displaySpaces");
    if (!display_uuid) return nil;
    if (display_spaces != nil) {
        for (id display_space in display_spaces) {
            id display_source_space = get_ivar_value(display_space, "_currentSpace");
            uint64_t sid = get_space_id(display_source_space);
            CFStringRef uuid = SLSCopyManagedDisplayForSpace(SLSMainConnectionID(), sid);
            bool match = uuid && CFEqual(uuid, display_uuid);
            if (uuid) CFRelease(uuid);
            if (match) {
                result = display_space;
                break;
            }
        }
    }

    return result;
}

static inline id display_space_for_space_with_id(uint64_t space_id)
{
    NSArray *display_spaces = get_ivar_value(dock_spaces, "_displaySpaces");
    if (display_spaces != nil) {
        for (id display_space in display_spaces) {
            id display_source_space = get_ivar_value(display_space, "_currentSpace");
            if (get_space_id(display_source_space) == space_id) {
                return display_space;
            }
        }
    }
    return nil;
}

struct space_move_request {
    uint64_t source, after, replacement;
    uint8_t focus;
};

static bool space_move_number(id number, int64_t *value)
{
    return [number isKindOfClass:[NSNumber class]] &&
           CFGetTypeID((CFTypeRef)number) == CFNumberGetTypeID() &&
           !CFNumberIsFloatType((CFNumberRef)number) &&
           CFNumberGetValue((CFNumberRef)number, kCFNumberSInt64Type, value);
}

// Observe the source and anchor exactly once, and require a remaining user
// Space for cross-display moves. Read back adjacency after the native call.
static bool space_move_inventory(struct space_move_request move, CFStringRef from, CFStringRef to, bool applied)
{
    NSArray *displays = [(NSArray *)SLSCopyManagedDisplaySpaces(SLSMainConnectionID()) autorelease];
    if (![displays isKindOfClass:[NSArray class]] || displays.count > 128) return false;
    bool same = CFEqual(from, to), saw_from = false, saw_to = false;
    bool found = false, anchor = false, replacement = false, remaining = false;
    NSUInteger budget = 4096;
    for (NSDictionary *display in displays) {
        if (![display isKindOfClass:[NSDictionary class]]) return false;
        NSString *uuid = display[@"Display Identifier"];
        if (![uuid isKindOfClass:[NSString class]]) return false;
        bool src = [uuid isEqualToString:(NSString *)from], dst = [uuid isEqualToString:(NSString *)to];
        if (!src && !dst) continue;
        if ((src && saw_from) || (dst && saw_to)) return false;
        saw_from |= src;
        saw_to |= dst;
        NSArray *spaces = display[@"Spaces"];
        if (![spaces isKindOfClass:[NSArray class]] || spaces.count > budget) return false;
        budget -= spaces.count;
        uint64_t previous = 0;
        for (NSDictionary *space in spaces) {
            int64_t value, type;
            if (![space isKindOfClass:[NSDictionary class]] ||
                !space_move_number(space[@"ManagedSpaceID"] ?: space[@"id64"], &value) || value <= 0 ||
                !space_move_number(space[@"type"], &type)) return false;
            uint64_t sid = (uint64_t)value;
            if (sid == move.source) {
                if (found || type != 0 ||
                    (applied ? (!dst || previous != move.after) : !src)) return false;
                found = true;
            } else if (src && type == 0) remaining = true;
            if (sid == move.after) {
                if (!dst || anchor || type != 0) return false;
                anchor = true;
            }
            if (sid == move.replacement) {
                if (!src || replacement || type != 0) return false;
                replacement = true;
            }
            previous = sid;
        }
    }
    return saw_from && saw_to && found && anchor && (same || remaining) && (!move.replacement || replacement);
}

static id space_move_object(CFStringRef uuid, uint64_t sid)
{
    NSArray *spaces = ((NSArray *(*)(id, SEL, CFStringRef))objc_msgSend)(dock_spaces, @selector(spacesForDisplay:), uuid);
    if (![spaces isKindOfClass:[NSArray class]] || spaces.count > 4096) return nil;
    id match = nil;
    for (id space in spaces) {
        if (!class_getInstanceMethod(object_getClass(space), @selector(spid))) return nil;
        if (get_space_id(space) != sid) continue;
        if (match) return nil;
        match = space;
    }
    return match;
}

static id space_move_display(uint64_t current)
{
    NSArray *displays = get_ivar_value(dock_spaces, "_displaySpaces");
    if (!current || ![displays isKindOfClass:[NSArray class]] || displays.count > 128) return nil;
    id match = nil;
    for (id display in displays) {
        if (!space_move_object_ivar(object_getClass(display), "_currentSpace")) return nil;
        id space = get_ivar_value(display, "_currentSpace");
        if (!space || !class_getInstanceMethod(object_getClass(space), @selector(spid))) return nil;
        if (get_space_id(space) != current) continue;
        if (match) return nil;
        match = display;
    }
    return match;
}

static unsigned char space_move_on_main(struct space_move_request move, uint64_t deadline)
{
    if (![NSThread isMainThread] || ipc_now_ms() >= deadline || !space_move_capable() ||
        !move.source || !move.after || move.source == move.after || move.focus > 1 ||
        move.replacement == move.source || move.replacement == move.after) return SA_ACK_REFUSED;

    int cid = SLSMainConnectionID();
    CFStringRef from = (CFStringRef)[(id)SLSCopyManagedDisplayForSpace(cid, move.source) autorelease];
    CFStringRef to = (CFStringRef)[(id)SLSCopyManagedDisplayForSpace(cid, move.after) autorelease];
    if (!from || !to || CFGetTypeID(from) != CFStringGetTypeID() || CFGetTypeID(to) != CFStringGetTypeID() ||
        !space_move_inventory(move, from, to, false)) return SA_ACK_REFUSED;

    bool same = CFEqual(from, to);
    uint64_t current = SLSManagedDisplayGetCurrentSpace(cid, from);
    uint64_t target = SLSManagedDisplayGetCurrentSpace(cid, to);
    if ((move.focus && current != move.source) || (!same && target != move.after) ||
        (!!move.replacement != (!same && current == move.source))) return SA_ACK_REFUSED;

    id source = space_move_object(from, move.source);
    id anchor = space_move_object(to, move.after);
    id src_display = space_move_display(current);
    id dst_display = space_move_display(target);
    id replacement = move.replacement ? space_move_object(from, move.replacement) : nil;
    if (!source || !anchor || !src_display || !dst_display ||
        (current != move.source && !space_move_object(from, current)) ||
        ((src_display == dst_display) != same) || (move.replacement && !replacement)) return SA_ACK_REFUSED;
    unsigned did = ((unsigned (*)(id, SEL, id))objc_msgSend)(dock_spaces, @selector(displayIDForSpace:), anchor);
    if (!did || SLSManagedDisplayGetCurrentSpace(cid, from) != current ||
        SLSManagedDisplayGetCurrentSpace(cid, to) != target || ipc_now_ms() >= deadline) return SA_ACK_REFUSED;

    // The move can invalidate borrowed controller objects. Hold these references
    // through the owner-side autorelease pool and never write a nil current Space.
    [[source retain] autorelease];
    [[anchor retain] autorelease];
    [[dst_display retain] autorelease];
    if (replacement) {
        NSArray *ns_source_space = @[ @(move.source) ];
        NSArray *ns_dest_space = @[ @(move.replacement) ];
        SLSShowSpaces(cid, (CFArrayRef)ns_dest_space);
        SLSHideSpaces(cid, (CFArrayRef)ns_source_space);
        SLSManagedDisplaySetCurrentSpace(cid, from, move.replacement);
        if (SLSManagedDisplayGetCurrentSpace(cid, from) != move.replacement) return SA_ACK_UNCONFIRMED;
        set_ivar_value(src_display, "_currentSpace", [replacement retain]);
    }
    if (ipc_now_ms() >= deadline) return replacement ? SA_ACK_UNCONFIRMED : SA_ACK_REFUSED;

    asm__call_move_space(source, anchor, to, dock_spaces, move_space_fp);
    if (ipc_now_ms() >= deadline || !space_move_inventory(move, from, to, true) ||
        SLSManagedDisplayGetCurrentSpace(cid, from) != (move.replacement ?: current) ||
        ipc_now_ms() >= deadline)
        return SA_ACK_UNCONFIRMED;
    ((void (*)(id, SEL, id, unsigned, CFStringRef))objc_msgSend)(dp_desktop_picture_manager,
        @selector(moveSpace:toDisplay:displayUUID:), source, did, to);

    if (!same && move.focus) {
        if (ipc_now_ms() >= deadline || SLSManagedDisplayGetCurrentSpace(cid, to) != target ||
            space_move_display(target) != dst_display || ipc_now_ms() >= deadline) return SA_ACK_UNCONFIRMED;
        NSArray *ns_dest_monitor_space = @[ @(target) ];
        SLSHideSpaces(cid, (CFArrayRef)ns_dest_monitor_space);
        SLSManagedDisplaySetCurrentSpace(cid, to, move.source);
        if (SLSManagedDisplayGetCurrentSpace(cid, to) != move.source) return SA_ACK_UNCONFIRMED;
        set_ivar_value(dst_display, "_currentSpace", [source retain]);
    }
    return ipc_now_ms() < deadline ? SA_ACK_ACCEPTED : SA_ACK_UNCONFIRMED;
}

// A timed-out block can remain queued or in progress. Keep its slot until
// the owner drains it, and never capture the connection's request buffer.
static bool space_move_pending;

static unsigned char payload_main_request(bool *pending, uint64_t deadline, unsigned char (^handler)(void))
{
    uint64_t now = ipc_now_ms();
    if (now >= deadline || deadline - now > SA_OPERATION_MS ||
        __atomic_exchange_n(pending, true, __ATOMIC_ACQ_REL)) return SA_ACK_REFUSED;
    dispatch_time_t timeout = dispatch_time(DISPATCH_TIME_NOW, (int64_t)(deadline - now) * NSEC_PER_MSEC);
    __block unsigned char result = SA_ACK_REFUSED;
    dispatch_block_t work = dispatch_block_create(0, ^{
        @autoreleasepool {
            if (ipc_now_ms() < deadline) result = handler();
        }
        __atomic_store_n(pending, false, __ATOMIC_RELEASE);
    });
    if (!work) {
        __atomic_store_n(pending, false, __ATOMIC_RELEASE);
        return SA_ACK_REFUSED;
    }
    bool completed = true;
    if ([NSThread isMainThread]) work();
    else {
        dispatch_async(dispatch_get_main_queue(), work);
        completed = dispatch_block_wait(work, timeout) == 0;
    }
    Block_release(work);
    return completed ? result : SA_ACK_UNCONFIRMED;
}

static unsigned char do_space_move(char *message, uint64_t deadline)
{
    if (!space_move_available) return SA_ACK_REFUSED;
    struct space_move_request move;
    unpack(move.source);
    unpack(move.after);
    unpack(move.replacement);
    unpack(move.focus);
    return payload_main_request(&space_move_pending, deadline, ^{
        return space_move_on_main(move, deadline);
    });
}

typedef void (*remove_space_call)(id space, id display_space, id dock_spaces, uint64_t space_id1, uint64_t space_id2);
static bool do_space_destroy(char *message)
{
    if (dock_spaces == nil || remove_space_fp == 0) return false;

    uint64_t space_id;
    unpack(space_id);

    CFStringRef display_uuid = SLSCopyManagedDisplayForSpace(SLSMainConnectionID(), space_id);
    if (!display_uuid) return false;
    uint64_t active_space_id = SLSManagedDisplayGetCurrentSpace(SLSMainConnectionID(), display_uuid);

    id space = space_for_display_with_id(display_uuid, space_id);
    id display_space = display_space_for_display_uuid(display_uuid);
    if (!space || !display_space) { CFRelease(display_uuid); return false; }

    dispatch_sync(dispatch_get_main_queue(), ^{
        ((remove_space_call) remove_space_fp)(space, display_space, dock_spaces, space_id, space_id);
    });

    if (active_space_id == space_id) {
        uint64_t dest_space_id = SLSManagedDisplayGetCurrentSpace(SLSMainConnectionID(), display_uuid);
        id dest_space = space_for_display_with_id(display_uuid, dest_space_id);
        set_ivar_value(display_space, "_currentSpace", [dest_space retain]);
    }

    CFRelease(display_uuid);
    return true;
}

static bool do_space_create(char *message)
{
    if (dock_spaces == nil || add_space_fp == 0) return false;

    uint64_t space_id;
    unpack(space_id);

    CFStringRef __block display_uuid = SLSCopyManagedDisplayForSpace(SLSMainConnectionID(), space_id);
    if (!display_uuid) return false;
    __block bool ok = false;
    dispatch_sync(dispatch_get_main_queue(), ^{
        id new_space = macOSSequoia
                     ? [[objc_getClass("ManagedSpace") alloc] init]
                     : [[objc_getClass("Dock.ManagedSpace") alloc] init];
        id display_space = display_space_for_display_uuid(display_uuid);
        if (new_space && display_space) { asm__call_add_space(new_space, display_space, add_space_fp); ok = true; }
        CFRelease(display_uuid);
    });
    return ok;
}

// Space controller objects are Dock-owned. Keep lookup and mutation on its main thread.
static bool do_space_focus(char *message)
{
    if (![NSThread isMainThread] || dock_spaces == nil) return false;

    uint64_t dest_space_id;
    unpack(dest_space_id);

    bool ok = false;
    if (dest_space_id) {
        CFStringRef dest_display = SLSCopyManagedDisplayForSpace(SLSMainConnectionID(), dest_space_id);
        if (!dest_display) return false;
        id source_space = macOSSequoia
                        ? ((id (*)(id, SEL, CFStringRef)) objc_msgSend)(dock_spaces, @selector(currentSpaceForDisplayUUID:), dest_display)
                        : ((id (*)(id, SEL, CFStringRef)) objc_msgSend)(dock_spaces, @selector(currentSpaceforDisplayUUID:), dest_display);
        uint64_t source_space_id = get_space_id(source_space);
        // Do not begin a transition from inconsistent Dock/WindowServer state.
        if (!source_space_id ||
            SLSManagedDisplayGetCurrentSpace(SLSMainConnectionID(),dest_display)!=source_space_id) {
            CFRelease(dest_display);
            return false;
        }

        if (source_space_id == dest_space_id) ok = true;
        else if (source_space_id) {
            id dest_space = space_for_display_with_id(dest_display, dest_space_id);
            if (dest_space != nil) {
                id display_space = display_space_for_space_with_id(source_space_id);
                if (display_space != nil) {
                    NSArray *ns_source_space = @[ @(source_space_id) ];
                    NSArray *ns_dest_space = @[ @(dest_space_id) ];
                    SLSShowSpaces(SLSMainConnectionID(), (__bridge CFArrayRef) ns_dest_space);
                    SLSHideSpaces(SLSMainConnectionID(), (__bridge CFArrayRef) ns_source_space);
                    SLSManagedDisplaySetCurrentSpace(SLSMainConnectionID(), dest_display, dest_space_id);
                    set_ivar_value(display_space, "_currentSpace", [dest_space retain]);
                    // This is a readback of the WindowServer effect, not proof
                    // that yabai has processed its asynchronous notification.
                    ok = SLSManagedDisplayGetCurrentSpace(SLSMainConnectionID(),dest_display)==dest_space_id;
                }
            }
        }

        CFRelease(dest_display);
    }
    return ok;
}

static bool do_window_scale(char *message)
{
    uint32_t wid;
    unpack(wid);
    if (!wid) return false;

    CGRect frame = {};
    if (SLSGetWindowBounds(SLSMainConnectionID(), wid, &frame)!=kCGErrorSuccess ||
        !isfinite(frame.size.width) || !isfinite(frame.size.height) ||
        frame.size.width<=0 || frame.size.height<=0) return false;
    CGAffineTransform original_transform = CGAffineTransformMakeTranslation(-frame.origin.x, -frame.origin.y);

    CGAffineTransform current_transform;
    if(SLSGetWindowTransform(SLSMainConnectionID(), wid, &current_transform)!=kCGErrorSuccess) return false;

    if (CGAffineTransformEqualToTransform(current_transform, original_transform)) {
        float dx, dy, dw, dh;
        unpack(dx);
        unpack(dy);
        unpack(dw);
        unpack(dh);

        double target_width = dw / 4.0;
        double target_height = target_width / (frame.size.width/frame.size.height);
        if (!isfinite(target_height) || target_width<1 || target_height<1) return false;

        float x_scale = frame.size.width/target_width;
        float y_scale = frame.size.height/target_height;

        CGFloat transformed_x = -(dx+dw) + (frame.size.width * (1/x_scale));
        CGFloat transformed_y = -dy;

        CGAffineTransform scale = CGAffineTransformConcat(CGAffineTransformIdentity, CGAffineTransformMakeScale(x_scale, y_scale));
        CGAffineTransform transform = CGAffineTransformTranslate(scale, transformed_x, transformed_y);
        return SLSSetWindowTransform(SLSMainConnectionID(), wid, transform) == kCGErrorSuccess;
    } else {
        return SLSSetWindowTransform(SLSMainConnectionID(), wid, original_transform) == kCGErrorSuccess;
    }
}

static bool do_window_move(char *message)
{
    uint32_t wid;
    unpack(wid);
    if (!wid) return false;

    int x, y;
    unpack(x);
    unpack(y);

    CGPoint point = CGPointMake(x, y);
    if (SLSMoveWindowWithGroup(SLSMainConnectionID(), wid, &point) != 0) return false;

    NSArray *window_list = @[ @(wid) ];
    bool ok = SLSReassociateWindowsSpacesByGeometry(SLSMainConnectionID(), (__bridge CFArrayRef) window_list) == kCGErrorSuccess;

    return ok;
}

static bool do_window_opacity(char *message)
{
    uint32_t wid;
    unpack(wid);
    if (!wid) return false;

    float alpha;
    unpack(alpha);

    pthread_mutex_lock(&window_fade_lock);
    struct window_fade_context *context = table_find(&window_fade_table, &wid);

    if (context) {
        context->alpha = alpha;
        context->duration = 0.0f;

        context->skip = true;
        pthread_mutex_unlock(&window_fade_lock);
    } else {
        bool ok = SLSSetWindowAlpha(SLSMainConnectionID(), wid, alpha) == kCGErrorSuccess;
        pthread_mutex_unlock(&window_fade_lock);
        return ok;
    }
    return true;
}

static void *window_fade_thread_proc(void *data)
{
    struct window_fade_context *context=data;
    for (;;) {
        pthread_mutex_lock(&window_fade_lock);
        context->skip=false;
        float end_alpha=context->alpha;
        float duration=context->duration;
        pthread_mutex_unlock(&window_fade_lock);

        float start_alpha=end_alpha;
        if(SLSGetWindowAlpha(SLSMainConnectionID(),context->wid,&start_alpha)!=kCGErrorSuccess)
            start_alpha=end_alpha;
        int frame_count=(int)(duration*1000.0f/8.0f)+1;
        for(int frame=1;frame<=frame_count;++frame) {
            pthread_mutex_lock(&window_fade_lock);
            bool changed=context->skip;
            pthread_mutex_unlock(&window_fade_lock);
            if(changed) break;
            float t=(float)frame/frame_count;
            SLSSetWindowAlpha(SLSMainConnectionID(),context->wid,lerp(start_alpha,t,end_alpha));
            if(frame<frame_count) usleep(8000);
        }
        pthread_mutex_lock(&window_fade_lock);
        if(!context->skip) {
            table_remove(&window_fade_table,&context->wid);
            pthread_mutex_unlock(&window_fade_lock);
            free(context);
            return NULL;
        }
        pthread_mutex_unlock(&window_fade_lock);
    }
}

static bool do_window_opacity_fade(char *message)
{
    uint32_t wid;
    unpack(wid);
    if (!wid) return false;

    float alpha, duration;
    unpack(alpha);
    unpack(duration);

    pthread_mutex_lock(&window_fade_lock);
    struct window_fade_context *context = table_find(&window_fade_table, &wid);

    if (context) {
        context->alpha = alpha;
        context->duration = duration;

        context->skip = true;
        pthread_mutex_unlock(&window_fade_lock);
    } else {
        if (window_fade_table.count >= 128) { pthread_mutex_unlock(&window_fade_lock); return false; }
        context = malloc(sizeof(struct window_fade_context));
        if (!context) { pthread_mutex_unlock(&window_fade_lock); return false; }
        context->wid = wid;
        context->alpha = alpha;
        context->duration = duration;
        context->skip = false;

        table_add(&window_fade_table, &wid, context);
        pthread_t thread;
        if (pthread_create(&thread, NULL, &window_fade_thread_proc, context) != 0) {
            table_remove(&window_fade_table, &wid);
            free(context);
            pthread_mutex_unlock(&window_fade_lock);
            return false;
        }
        pthread_detach(thread);
        pthread_mutex_unlock(&window_fade_lock);
    }
    return true;
}

static bool do_window_layer(char *message)
{
    uint32_t wid;
    unpack(wid);
    if (!wid) return false;

    int layer;
    unpack(layer);

    return SLSSetWindowSubLevel(SLSMainConnectionID(), wid, CGWindowLevelForKey(layer)) == kCGErrorSuccess;
}

static bool do_window_sticky(char *message)
{
    uint32_t wid;
    unpack(wid);
    if (!wid) return false;

    bool value;
    unpack(value);

    uint64_t tags = (1 << 11);
    if (value == 1) {
        return SLSSetWindowTags(SLSMainConnectionID(), wid, &tags, 64) == kCGErrorSuccess;
    } else {
        return SLSClearWindowTags(SLSMainConnectionID(), wid, &tags, 64) == kCGErrorSuccess;
    }
}

typedef void (*focus_window_call)(ProcessSerialNumber psn, uint32_t wid);
static bool do_window_focus(char *message)
{
    if (set_front_window_fp == 0) return false;

    int window_connection = 0;
    ProcessSerialNumber window_psn = {0};

    uint32_t wid;
    unpack(wid);

    // A stale window ID must not leave an uninitialized connection or PSN
    // in the Dock-injected focus callback.
    if (SLSGetWindowOwner(SLSMainConnectionID(), wid, &window_connection) != kCGErrorSuccess ||
        window_connection <= 0) return false;
    if (SLSGetConnectionPSN(window_connection, &window_psn) != kCGErrorSuccess) return false;

    ((focus_window_call) set_front_window_fp)(window_psn, wid);
    return true;
}

static bool do_window_shadow(char *message)
{
    uint32_t wid;
    unpack(wid);
    if (!wid) return false;

    bool value;
    unpack(value);

    uint64_t tags = (1 << 3);
    if (value == 1) {
        return SLSClearWindowTags(SLSMainConnectionID(), wid, &tags, 64) == kCGErrorSuccess;
    } else {
        return SLSSetWindowTags(SLSMainConnectionID(), wid, &tags, 64) == kCGErrorSuccess;
    }
}

static bool do_window_swap_proxy_in(char *message)
{
    int count = 0;
    unpack(count);
    if (!count) return false;

    CFTypeRef transaction = SLSTransactionCreate(SLSMainConnectionID());
    if (!transaction) return false;
    bool ok = true;
    for (int i = 0; i < count; ++i) {
        uint32_t wid;
        unpack(wid);
        if (!wid) continue;

        uint32_t proxy_wid;
        unpack(proxy_wid);

        if (SLSTransactionOrderWindowGroup(transaction, proxy_wid, 1, wid) != kCGErrorSuccess) ok = false;
        if (SLSTransactionSetWindowSystemAlpha(transaction, wid, 0) != kCGErrorSuccess) ok = false;
    }
    if (SLSTransactionCommit(transaction, 0) != kCGErrorSuccess) ok = false;
    CFRelease(transaction);
    return ok;
}

static bool do_window_swap_proxy_out(char *message)
{
    int count = 0;
    unpack(count);
    if (!count) return false;

    CFTypeRef transaction = SLSTransactionCreate(SLSMainConnectionID());
    if (!transaction) return false;
    bool ok = true;
    for (int i = 0; i < count; ++i) {
        uint32_t wid;
        unpack(wid);
        if (!wid) continue;

        uint32_t proxy_wid;
        unpack(proxy_wid);

        if (SLSTransactionSetWindowSystemAlpha(transaction, wid, 1.0f) != kCGErrorSuccess) ok = false;
        if (SLSTransactionOrderWindowGroup(transaction, proxy_wid, 0, wid) != kCGErrorSuccess) ok = false;
    }
    if (SLSTransactionCommit(transaction, 0) != kCGErrorSuccess) ok = false;
    CFRelease(transaction);
    return ok;
}

static bool do_window_order(char *message)
{
    uint32_t a_wid;
    unpack(a_wid);
    if (!a_wid) return false;

    int order;
    unpack(order);

    uint32_t b_wid;
    unpack(b_wid);

    return SLSOrderWindow(SLSMainConnectionID(), a_wid, order, b_wid) == kCGErrorSuccess;
}

static bool do_window_order_in(char *message)
{
    int count = 0;
    unpack(count);
    if (!count) return false;

    CFTypeRef transaction = SLSTransactionCreate(SLSMainConnectionID());
    if (!transaction) return false;
    bool ok = true;
    for (int i = 0; i < count; ++i) {
        uint32_t wid;
        unpack(wid);
        if (!wid) continue;

        if (SLSTransactionOrderWindowGroup(transaction, wid, 1, 0) != kCGErrorSuccess) ok = false;
    }
    if (SLSTransactionCommit(transaction, 0) != kCGErrorSuccess) ok = false;
    CFRelease(transaction);
    return ok;
}

static inline CFArrayRef cfarray_of_cfnumbers(void *values, size_t size, int count, CFNumberType type)
{
    CFNumberRef temp[count];

    for (int i = 0; i < count; ++i) {
        temp[i] = CFNumberCreate(NULL, type, ((char *)values) + (size * i));
        if(!temp[i]) { for(int j=0;j<i;++j) CFRelease(temp[j]); return NULL; }
    }

    CFArrayRef result = CFArrayCreate(NULL, (const void **)temp, count, &kCFTypeArrayCallBacks);

    for (int i = 0; i < count; ++i) {
        CFRelease(temp[i]);
    }

    return result;
}

static bool payload_space_exists(uint64_t sid)
{
    CFStringRef uuid=SLSCopyManagedDisplayForSpace(SLSMainConnectionID(),sid);
    if(!uuid) return false;
    CFRelease(uuid);
    return true;
}

static bool payload_window_exists(uint32_t wid)
{
    int owner=0;
    return wid && SLSGetWindowOwner(SLSMainConnectionID(),wid,&owner)==kCGErrorSuccess && owner>0;
}

static bool do_window_list_move_to_space(char *message)
{
    uint64_t sid; unpack(sid);
    int count; unpack(count);
    if(count<=0 || count>SA_SOCKET_BUFF_LEN/4 || !payload_space_exists(sid)) return false;
    uint32_t ids[SA_SOCKET_BUFF_LEN/4];
    memcpy(ids,message,(size_t)count*sizeof(uint32_t));
    for(int i=0;i<count;++i) if(!payload_window_exists(ids[i])) return false;
    CFArrayRef list=cfarray_of_cfnumbers(ids,sizeof(uint32_t),count,kCFNumberSInt32Type);
    if(!list) return false;
    SLSMoveWindowsToManagedSpace(SLSMainConnectionID(),list,sid);
    CFRelease(list);
    return true; // dispatched; membership is checked separately in C3
}

static bool do_window_move_to_space(char *message)
{
    uint64_t sid; unpack(sid);
    uint32_t wid; unpack(wid);
    if(!payload_space_exists(sid) || !payload_window_exists(wid)) return false;
    CFArrayRef list=cfarray_of_cfnumbers(&wid,sizeof(uint32_t),1,kCFNumberSInt32Type);
    if(!list) return false;
    SLSMoveWindowsToManagedSpace(SLSMainConnectionID(),list,sid);
    CFRelease(list);
    return true;
}

static uint32_t payload_attributes(void)
{
    uint32_t attrib = platform_admitted ? OSAX_ATTRIB_PLATFORM : 0;

    if (dock_spaces != nil)                attrib |= OSAX_ATTRIB_DOCK_SPACES;
    if (dp_desktop_picture_manager != nil) attrib |= OSAX_ATTRIB_DPPM;
    if (add_space_fp)                      attrib |= OSAX_ATTRIB_ADD_SPACE;
    if (remove_space_fp)                   attrib |= OSAX_ATTRIB_REM_SPACE;
    if (space_move_available)              attrib |= OSAX_ATTRIB_MOV_SPACE;
    if (set_front_window_fp)               attrib |= OSAX_ATTRIB_SET_WINDOW;
    if (animation_time_addr)               attrib |= OSAX_ATTRIB_ANIM_TIME;

    return attrib;
}

static void do_handshake(int sockfd, uint64_t deadline)
{
    uint32_t attrib = payload_attributes();
    char bytes[BUFSIZ] = {};
    int version_length = strlen(OSAX_VERSION);
    int attrib_length = sizeof(uint32_t);
    int bytes_length = version_length + 1 + attrib_length;

    memcpy(bytes, OSAX_VERSION, version_length);
    memcpy(bytes + version_length + 1, &attrib, attrib_length);
    bytes[version_length] = '\0';
    bytes[bytes_length] = '\n';

    ipc_write_exact(sockfd, bytes, bytes_length+1, deadline);
}

static unsigned char handle_message(char *message,uint64_t deadline)
{
    enum sa_opcode op = *message++;
    switch (op) {
    case SA_OPCODE_SPACE_FOCUS: {
        __block unsigned char result=SA_ACK_REFUSED;
        dispatch_sync(dispatch_get_main_queue(), ^{
            // A queued operation whose deadline expired must not begin.
            @autoreleasepool {
                if(ipc_now_ms()<deadline)
                    result=do_space_focus(message)?SA_ACK_ACCEPTED:SA_ACK_UNCONFIRMED;
            }
        });
        return result;
    }
    case SA_OPCODE_SPACE_CREATE: {
        return do_space_create(message) ? SA_ACK_ACCEPTED : SA_ACK_UNCONFIRMED;
    }
    case SA_OPCODE_SPACE_DESTROY: {
        return do_space_destroy(message) ? SA_ACK_ACCEPTED : SA_ACK_UNCONFIRMED;
    }
    case SA_OPCODE_SPACE_MOVE: {
        return do_space_move(message, deadline);
    }
    case SA_OPCODE_WINDOW_MOVE: {
        return do_window_move(message) ? SA_ACK_ACCEPTED : SA_ACK_UNCONFIRMED;
    }
    case SA_OPCODE_WINDOW_OPACITY: {
        return do_window_opacity(message) ? SA_ACK_ACCEPTED : SA_ACK_UNCONFIRMED;
    }
    case SA_OPCODE_WINDOW_OPACITY_FADE: {
        return do_window_opacity_fade(message) ? SA_ACK_ACCEPTED : SA_ACK_UNCONFIRMED;
    }
    case SA_OPCODE_WINDOW_LAYER: {
        return do_window_layer(message) ? SA_ACK_ACCEPTED : SA_ACK_UNCONFIRMED;
    }
    case SA_OPCODE_WINDOW_STICKY: {
        return do_window_sticky(message) ? SA_ACK_ACCEPTED : SA_ACK_UNCONFIRMED;
    }
    case SA_OPCODE_WINDOW_SHADOW: {
        return do_window_shadow(message) ? SA_ACK_ACCEPTED : SA_ACK_UNCONFIRMED;
    }
    case SA_OPCODE_WINDOW_FOCUS: {
        return do_window_focus(message) ? SA_ACK_ACCEPTED : SA_ACK_UNCONFIRMED;
    }
    case SA_OPCODE_WINDOW_SCALE: {
        return do_window_scale(message) ? SA_ACK_ACCEPTED : SA_ACK_UNCONFIRMED;
    }
    case SA_OPCODE_WINDOW_SWAP_PROXY_IN: {
        return do_window_swap_proxy_in(message) ? SA_ACK_ACCEPTED : SA_ACK_UNCONFIRMED;
    }
    case SA_OPCODE_WINDOW_SWAP_PROXY_OUT: {
        return do_window_swap_proxy_out(message) ? SA_ACK_ACCEPTED : SA_ACK_UNCONFIRMED;
    }
    case SA_OPCODE_WINDOW_ORDER: {
        return do_window_order(message) ? SA_ACK_ACCEPTED : SA_ACK_UNCONFIRMED;
    }
    case SA_OPCODE_WINDOW_ORDER_IN: {
        return do_window_order_in(message) ? SA_ACK_ACCEPTED : SA_ACK_UNCONFIRMED;
    }
    case SA_OPCODE_WINDOW_LIST_TO_SPACE: {
        return do_window_list_move_to_space(message) ? SA_ACK_ACCEPTED : SA_ACK_UNCONFIRMED;
    }
    case SA_OPCODE_WINDOW_TO_SPACE: {
        return do_window_move_to_space(message) ? SA_ACK_ACCEPTED : SA_ACK_UNCONFIRMED;
    }
    default: return SA_ACK_REFUSED;
    }
    // Accepted means the validated handler returned, not verified convergence.
    return SA_ACK_ACCEPTED;
}

static void payload_serve(int fd)
{
    if(!ipc_prepare_socket(fd)) return;
    uid_t uid; gid_t group;
    if(getpeereid(fd,&uid,&group)!=0 || (uid!=geteuid() && uid!=0)) return;
    uint64_t deadline=ipc_now_ms()+SA_OPERATION_MS;
    uint16_t size;
    unsigned char body[SA_SOCKET_BUFF_LEN];
    if(!ipc_read_exact(fd,&size,2,deadline) || !size || size>sizeof body-2 ||
       !ipc_read_exact(fd,body,size,deadline)) return;
    if(size==1 && body[0]==SA_OPCODE_HANDSHAKE) { do_handshake(fd,deadline); return; }
    unsigned char result=SA_ACK_REFUSED;
    if(uid==geteuid() && size>=3 && body[0]==SA_OPCODE_ENVELOPE &&
       body[1]==SA_WIRE_REVISION && sa_command_valid(body+2,size-2)) {
        char extra;
        if (ipc_recv(fd,&extra,1,deadline)!=0) return;
        uint32_t required=sa_required_attributes(body[2]) | OSAX_ATTRIB_PLATFORM;
        if((payload_attributes()&required)==required && ipc_now_ms()<deadline) {
            // Do not acknowledge before draining the handler's autoreleased
            // objects. A failed connection is unconfirmed at the client.
            @autoreleasepool { result=handle_message((char *)body+2,deadline); }
        }
    }
    ipc_write_exact(fd,&result,1,deadline);
}

static void *handle_connection(void *unused)
{
    (void)unused;
    for (;;) {
        int fd=accept(daemon_sockfd,NULL,NULL);
        if(fd<0) { if(errno!=EINTR) usleep(10000); continue; }
        @autoreleasepool { payload_serve(fd); }
        shutdown(fd,SHUT_RDWR);
        close(fd);
    }
    return NULL;
}

static TABLE_HASH_FUNC(hash_wid)
{
    return *(uint32_t *) key;
}

static TABLE_COMPARE_FUNC(compare_wid)
{
    return *(uint32_t *) key_a == *(uint32_t *) key_b;
}

static bool start_daemon(char *socket_path)
{
    daemon_sockfd=ipc_listen(socket_path,16);
    if(daemon_sockfd<0) return false;
    init_instances();
    pthread_mutex_init(&window_fade_lock,NULL);
    table_init(&window_fade_table,150,hash_wid,compare_wid);
    if(pthread_create(&daemon_thread,NULL,&handle_connection,NULL)!=0) {
        close(daemon_sockfd); unlink(socket_path); return false;
    }
    return true;
}

__attribute__((constructor))
void load_payload(void)
{
    NSLog(@"[yabai-sa] loaded payload..");

    struct passwd *pw = getpwuid(geteuid());
    if (!pw || !geteuid()) return;
    const char *user = pw->pw_name;

    char socket_file[255];
    snprintf(socket_file, sizeof(socket_file), SA_SOCKET_PATH_FMT, user);

    if (start_daemon(socket_file)) {
        NSLog(@"[yabai-sa] now listening..");
    } else {
        NSLog(@"[yabai-sa] failed to spawn thread..");
    }
}
