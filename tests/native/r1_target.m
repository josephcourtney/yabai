#include <CoreGraphics/CoreGraphics.h>
#include <assert.h>
#include <math.h>
#include "misc/reconcile_observation.h"
#include "misc/registration_recovery.h"
#include "misc/qualification_recovery.h"

static struct r1_state registration_recovery;
#define SID UINT64_C(0x100000007)
static struct qualification_recovery_state qualification_recovery = {
    .pid=20, .generation=9, .sid=SID, .armed_ns=1, .suppressed_id=3,
};
static struct application {
    const void *ref;
    bool is_observing, is_hidden;
    uint64_t reconcile_generation;
} application = { &application, true, false, 9 };
static const char *issue;
#define IS(name) (!strcmp(issue,name))
#define diag_epoch 5
#define window_manager_find_window(wm,wid) NULL
#define window_manager_find_application(wm,pid) ((pid)==20 ? &application : NULL)
#define window_space(wid) SID
#define space_is_user(sid) ((sid)==SID)
#define space_is_visible(sid) (!IS("hidden"))
#define qualification_window_in_space(wid,sid) (!IS("membership"))
#define creation_server_owner(wid,pid) (!IS("owner"))
#define qualification_recovery_env(name) trace
#define CGWindowListCopyWindowInfo(options,wid) ((CFArrayRef)CFRetain(inventory))
#define CGWindowLevelForKey(key) 0
#define g_connection 87
static bool trace;
static CFArrayRef inventory;
static CFTypeRef query_ref, iterator_ref;
static unsigned queries, steps;
static CFTypeRef SLSWindowQueryWindows(int cid, CFArrayRef ids, int count)
{
    assert(cid == 87 && count == 1 && CFArrayGetCount(ids) == 1);
    int id = 0;
    assert(CFNumberGetValue(CFArrayGetValueAtIndex(ids,0), kCFNumberIntType, &id) && id == 3);
    ++queries;
    return IS("query") ? NULL : CFRetain(query_ref);
}
static CFTypeRef SLSWindowQueryResultCopyWindows(CFTypeRef query)
{
    assert(query == query_ref);
    steps = 0;
    return IS("iterator") ? NULL : CFRetain(iterator_ref);
}
static int SLSWindowIteratorGetCount(CFTypeRef iterator)
{
    assert(iterator == iterator_ref);
    return IS("empty") ? 0 : IS("multiple") ? 2 : 1;
}
static bool SLSWindowIteratorAdvance(CFTypeRef iterator)
{
    assert(iterator == iterator_ref && ++steps <= 2);
    return !IS("advance") && (steps == 1 || IS("extra"));
}
#define SLSWindowIteratorGetWindowID(iter) (IS("wrong-id") ? 4u : 3u)
#define SLSWindowIteratorGetParentID(iter) ((IS("child") || IS("both")) ? 11u : 0u)
#define SLSWindowIteratorGetLevel(iter) ((IS("level") || IS("both")) ? 8 : 0)
static bool legacy;
#define workspace_is_macos_ventura() false
#define workspace_is_macos_sonoma() false
#define workspace_is_macos_sequoia() false
#define workspace_is_macos_tahoe() false
#define workspace_is_macos_goldengate() (!legacy)
static CGError SLSGetWindowLevel(int cid, uint32_t wid, int *level)
{
    assert(legacy && cid==87 && wid==3);
    if (!IS("missing-level")) *level=-9;
    return IS("failed-level") ? kCGErrorFailure : kCGErrorSuccess;
}
#include "target.inc"

static CFArrayRef fixture(void)
{
    const void *keys[] = { kCGWindowNumber,kCGWindowOwnerPID,kCGWindowLayer,kCGWindowBounds };
    int nums[] = {3,20,0};
    const void *values[4];
    for (unsigned i=0;i<3;++i) values[i]=CFNumberCreate(NULL,kCFNumberIntType,&nums[i]);
    values[3]=CGRectCreateDictionaryRepresentation(CGRectMake(10,20,500,100));
    const void *row=CFDictionaryCreate(NULL,keys,values,4,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
    CFArrayRef list=CFArrayCreate(NULL,&row,1,&kCFTypeArrayCallBacks);
    CFRelease(row);
    for(unsigned i=0;i<4;++i) CFRelease(values[i]);
    return list;
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    issue=argv[1];
    inventory=fixture();
    query_ref=CFDataCreateMutable(NULL,0);
    iterator_ref=CFDataCreateMutable(NULL,0);
    struct r1_key key={20,3,9};
    unsigned bit = IS("valid") ? 0 : IS("hidden") ? 16 : IS("membership") ? 32 : IS("owner") ? 64 :
                   IS("child") ? 128 : IS("level") ? 256 : IS("both") ? 384 : 512;
    assert(r1_target(3,20,SID) == !bit);
    for (int i=0;i<2;++i) {
        trace=i;
        queries=0;
        memset(&registration_recovery,0,sizeof registration_recovery);
        struct r1_state *s=&registration_recovery;
        r1_scan(100);
        assert(!!r1_find(s,key) == !bit);
        assert(s->complete == (bit != 512));
        assert(s->seq == (unsigned)(trace || !bit));
        if(trace && bit) assert(s->events[0].reason == R1_QUAL_SCAN_REJECTED && s->events[0].detail == bit);
        if(!bit) assert(!r1_pick(s,100) && r1_pick(s,100+R1_SETTLE));
        assert(queries == (unsigned)(trace || !bit || bit >= 128));
        assert(CFGetRetainCount(inventory)==1 && CFGetRetainCount(query_ref)==1 && CFGetRetainCount(iterator_ref)==1);
    }
    // A previously due candidate cannot ride through a failed later scan.
    trace=false;
    memset(&registration_recovery,0,sizeof registration_recovery);
    issue="valid";
    r1_scan(100);
    issue=argv[1];
    r1_scan(100+R1_SETTLE);
    assert(!!r1_pick(&registration_recovery,100+R1_SETTLE) == !bit);
    uint32_t parent=777;
    int level=888;
    bool found=bit!=512;
    assert(window_read_properties(3,&parent,&level)==found);
    assert(parent==(found ? (bit&128 ? 11u : 0u) : 777u));
    assert(level==(found ? (bit&256 ? 8 : 0) : 888));
    legacy=true;
    parent=777; level=888;
    assert(window_read_properties(3,&parent,&level)==found);
    assert(level==(found ? -9 : 888));
    assert(parent==(found ? (bit&128 ? 11u : 0u) : 777u));
    parent=777; level=888;
    issue="missing-level";
    assert(!window_read_properties(3,&parent,&level) && parent==777 && level==888);
    issue="failed-level";
    assert(!window_read_properties(3,&parent,&level) && parent==777 && level==888);
    assert(CFGetRetainCount(query_ref)==1 && CFGetRetainCount(iterator_ref)==1);
    CFRelease(inventory);
    CFRelease(query_ref);
    CFRelease(iterator_ref);
}
