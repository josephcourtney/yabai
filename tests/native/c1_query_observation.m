#include <stdint.h>
#include <stdbool.h>
static uint64_t fixture_active_space(void);
static uint32_t *fixture_list(uint64_t *, int, int, int *, bool, bool *);
static int fixture_name(int, void *, uint32_t);
unsigned char __src_osax_payload[1], __src_osax_loader[1];
unsigned int __src_osax_payload_len, __src_osax_loader_len;
#include "manifest.m"
#undef SLSGetWindowOwner
#undef SLSGetWindowBounds

enum failure {
    GOOD, OWNER_FAIL, NO_OWNER, PID_FAIL, NO_PID, NEGATIVE_PID,
    NAME_FAIL, EMPTY_NAME, OVERSIZE_NAME, BOUNDS_FAIL, BAD_AX_ALPHA, BAD_SLS_ALPHA,
    OWNER_MISSING, PID_MISSING, BOUNDS_MISSING, BOUNDS_PARTIAL,
    AX_ALPHA_FAIL, SLS_ALPHA_FAIL, AX_ALPHA_EMPTY, SLS_ALPHA_EMPTY, AX_ROW_FAIL, SLS_ROW_FAIL
};
static enum failure fault;
static struct application app = {.pid=311, .name="Tracked"};
static struct window tracked = {.id=41, .id_ptr=&tracked.id, .application=&app};
static CGRect bounds;
static unsigned owners, pids, names, frames, alphas, missed;

static uint64_t fixture_active_space(void) { return 73; }
static uint32_t *fixture_list(uint64_t *spaces, int n, int cid, int *count, bool minimized, bool *complete)
{
    *complete=true;
    assert(n == 1 && *spaces == 73 && cid == 0 && minimized);
    static uint32_t ids[] = {41,42};
    *count = 2;
    return ids;
}

CGError SLSGetWindowOwner(int cid, uint32_t wid, int *connection)
{
    assert(wid == 42);
    ++owners;
    if (fault == OWNER_MISSING) return kCGErrorSuccess;
    *connection = fault == NO_OWNER ? 0 : 17;
    return fault == OWNER_FAIL ? kCGErrorFailure : kCGErrorSuccess;
}

CGError SLSConnectionGetPID(int cid, pid_t *pid)
{
    ++pids;
    if (fault == PID_MISSING) return kCGErrorSuccess;
    *pid = fault == NO_PID ? 0 : fault == NEGATIVE_PID ? -1 : 312;
    return fault == PID_FAIL ? kCGErrorFailure : kCGErrorSuccess;
}

static int fixture_name(int pid, void *buffer, uint32_t size)
{
    ++names;
    if (fault == NAME_FAIL) return 0;
    if (fault == EMPTY_NAME) { *(char *)buffer = 0; return 1; }
    if (fault == OVERSIZE_NAME) return size;
    return snprintf(buffer,size,"Other \"雪\"");
}

CGError SLSGetWindowBounds(int cid, uint32_t wid, CGRect *result)
{
    assert(wid == 42);
    ++frames;
    if (fault == BOUNDS_MISSING) return kCGErrorSuccess;
    if (fault == BOUNDS_PARTIAL) { result->origin = CGPointZero; return kCGErrorSuccess; }
    *result = bounds;
    return fault == BOUNDS_FAIL ? kCGErrorFailure : kCGErrorSuccess;
}

CGError SLSGetWindowAlpha(int cid, uint32_t wid, float *out)
{
    ++alphas;
    if (fault==(wid==41 ? AX_ALPHA_EMPTY : SLS_ALPHA_EMPTY)) return kCGErrorSuccess;
    *out = wid == 41 ? (fault == BAD_AX_ALPHA ? NAN : .75f) : (fault == BAD_SLS_ALPHA ? INFINITY : 0);
    return fault==(wid==41 ? AX_ALPHA_FAIL : SLS_ALPHA_FAIL) ? kCGErrorFailure : kCGErrorSuccess;
}

static unsigned row_queries, steps;
static uint32_t row_id;
CFTypeRef SLSWindowQueryWindows(int cid, CFArrayRef ids, int count)
{
    assert(count==1 && CFArrayGetCount(ids)==1);
    assert(CFNumberGetValue(CFArrayGetValueAtIndex(ids,0),kCFNumberIntType,&row_id));
    assert(row_id==41 || row_id==42);
    ++row_queries;
    return fault==(row_id==41 ? AX_ROW_FAIL : SLS_ROW_FAIL) ? NULL : CFRetain(ids);
}
CFTypeRef SLSWindowQueryResultCopyWindows(CFTypeRef query) { steps=0; return CFRetain(query); }
int SLSWindowIteratorGetCount(CFTypeRef it) { return 1; }
bool SLSWindowIteratorAdvance(CFTypeRef it) { return ++steps==1; }
uint32_t SLSWindowIteratorGetWindowID(CFTypeRef it) { return row_id; }
uint32_t SLSWindowIteratorGetParentID(CFTypeRef it) { assert(row_id==42); return 0; }
int SLSWindowIteratorGetLevel(CFTypeRef it) { return row_id==41 ? -2 : 0; }

static void query(const char *fields, bool valid, bool emit)
{
    ts_reset();
    row_queries = owners = pids = names = frames = alphas = 0;
    char body[128];
    int n = snprintf(body, sizeof body, "query%c--windows%c%s%c--space%c", 0, 0, fields, 0, 0);
    assert(n > 0 && (size_t)n < sizeof body);
    struct message_request r = {.body=body};
    message_format_reply(&r);
    if (!valid && (!r.failure || !ts_json_failed)) {
        fprintf(stderr, "Unexpected query success for %s, failure %d\n", fields, fault);
        ++missed;
    }
    if (valid) {
        assert(!r.failure && !r.overflow && !ts_json_failed && r.size && r.reply[0] == '[');
        if (emit) assert(fwrite(r.reply,1,r.size,stdout) == r.size);
    }
    free(r.reply);
}

int main(void)
{
    assert(ts_init(1024*1024));
    table_init(&g_window_manager.window, 8, hash_wm, compare_wm);
    table_add(&g_window_manager.window, &tracked.id, &tracked);
    query("app", true, false);
    for (fault=OWNER_FAIL; fault<=OVERSIZE_NAME; ++fault) {
        query("app", false, false);
        if (!missed) {
            assert(owners == 1 && pids == (fault > NO_OWNER) && names == (fault > NEGATIVE_PID));
        }
        if (fault <= NEGATIVE_PID) query("pid", false, false);
    }
    fault = OWNER_MISSING;
    query("pid", false, false);
    assert(!pids);
    fault = PID_MISSING;
    query("app", false, false);
    assert(!names);
    fault = BOUNDS_FAIL;
    query("frame", false, false);
    fault = BOUNDS_MISSING;
    query("frame", false, false);
    fault = BOUNDS_PARTIAL;
    query("frame", false, false);
    fault = GOOD;
    CGRect invalid[] = {CGRectNull, CGRectInfinite, CGRectMake(NAN,0,1,1), CGRectMake(0,INFINITY,1,1),
        CGRectMake(0,0,NAN,1), CGRectMake(0,0,1,-INFINITY), CGRectMake(2,2,-1,3), CGRectMake(1,1,0,-1)};
    for (int i=0; i<array_count(invalid); ++i) {
        tracked.frame = invalid[i];
        bounds = CGRectZero;
        query("frame", false, false);
        tracked.frame = CGRectZero;
        bounds = invalid[i];
        query("frame", false, false);
    }
    fault = BAD_AX_ALPHA;
    query("opacity", false, false);
    fault = BAD_SLS_ALPHA;
    query("opacity", false, false);
    for (fault=AX_ALPHA_FAIL; fault<=SLS_ALPHA_EMPTY; ++fault) query("opacity",false,false);
    for (fault=AX_ROW_FAIL; fault<=SLS_ROW_FAIL; ++fault) {
        query("level",false,false);
        query("layer",false,false);
        query("root-window",fault==AX_ROW_FAIL,false);
        assert(row_queries==1 && row_id==42);
    }
    tracked.frame = CGRectNull;
    ts_json_failed = false;
    window_serialize(stdout,&tracked,WINDOW_PROPERTY_FRAME);
    assert(!ts_json_failed);
    ts_json_failed = true;
    window_serialize(stdout,&tracked,WINDOW_PROPERTY_FRAME);
    assert(ts_json_failed);
    fault = OWNER_FAIL;
    query("id", true, false);
    assert(!owners && !pids && !names && !frames && !alphas && !row_queries);
    fault = NAME_FAIL;
    query("pid", true, false);
    assert(owners == 1 && pids == 1 && !names && !frames && !alphas && !row_queries);
    fault = GOOD;
    bounds = CGRectZero;
    tracked.frame = CGRectMake(-100.5,0,320,0);
    query("id,pid,app,frame,opacity,root-window,level", true, true);
    assert(row_queries==2);
    assert(owners == 1 && pids == 1 && names == 1 && frames == 1 && alphas == 2);
    if (missed) fprintf(stderr,"Missed %u failed observations\n",missed);
    return !!missed;
}
