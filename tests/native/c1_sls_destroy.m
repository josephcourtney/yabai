#include <CoreFoundation/CoreFoundation.h>
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
struct window { uint32_t id, *id_ptr; uint64_t event_token; };
static struct window current = { 0xfedcba98, &current.id, UINT64_C(0x12345678fedcba98) };
static CFTypeRef query, iterator;
static int count, retired, queries;
static bool advance, missing;
#define g_connection 8
#define debug(...) ((void)0)
#define EVENT_HANDLER(type) void EVENT_HANDLER_##type(void *context,int param1)
#define window_manager_find_window(wm,key) ((key)==current.id ? &current : NULL)
static EVENT_HANDLER(WINDOW_DESTROYED)
{
    assert((uintptr_t)context==current.event_token);
    ++retired;
}
static CFTypeRef SLSWindowQueryWindows(int cid, CFArrayRef array, int n)
{
    int32_t id;
    assert(cid==8 && n==1 && CFArrayGetCount(array)==1);
    assert(CFNumberGetValue(CFArrayGetValueAtIndex(array,0),kCFNumberSInt32Type,&id));
    assert((uint32_t)id==current.id);
    ++queries;
    return missing ? NULL : CFRetain(query);
}
static CFTypeRef SLSWindowQueryResultCopyWindows(CFTypeRef ref)
{
    assert(ref==query);
    return iterator ? CFRetain(iterator) : NULL;
}
static int SLSWindowIteratorGetCount(CFTypeRef ref) { assert(ref==iterator); return count; }
static bool SLSWindowIteratorAdvance(CFTypeRef ref) { assert(ref==iterator); return advance; }
#include "destroy.inc"
static void inject(void) { EVENT_HANDLER_SLS_WINDOW_DESTROYED((void *)(uintptr_t)current.id,0); }
int main(void)
{
    query=CFArrayCreateMutable(NULL,0,NULL);
    iterator=CFArrayCreateMutable(NULL,0,NULL);
    count=1; inject(); assert(!retired);
    count=-1; inject(); assert(!retired);
    count=0; advance=true; inject(); assert(!retired);
    advance=false; missing=true; inject(); assert(!retired);
    missing=false;
    assert(CFGetRetainCount(iterator)==1);
    CFRelease(iterator); iterator=NULL; inject(); assert(!retired);
    iterator=CFArrayCreateMutable(NULL,0,NULL);
    current.id_ptr=NULL; inject(); assert(!retired);
    current.id_ptr=&current.id;
    EVENT_HANDLER_SLS_WINDOW_DESTROYED((void *)1,0);
    assert(!retired && queries==5);
    inject();
    assert(retired==1 && queries==6);
    assert(CFGetRetainCount(query)==1 && CFGetRetainCount(iterator)==1);
    CFRelease(query); CFRelease(iterator);
}
