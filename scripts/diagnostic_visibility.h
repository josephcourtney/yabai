// Private to diagnostic_observer.m. Opt in explicitly. No daemon handles,
// fallback mutations, retained server objects, or inferred visibility verdicts.
enum { VIS_DISPLAYS=32, VIS_SPACES=512, VIS_WINDOWS=64 };
struct visibility_api {
    int (*connection)(void);
    CFUUIDRef (*uuid)(uint32_t);
    CFArrayRef (*topology)(int);
    uint64_t (*current)(int,CFStringRef);
    CGError (*owner)(int,uint32_t,int *);
    CGError (*pid)(int,pid_t *);
    CFArrayRef (*membership)(int,int,CFArrayRef);
    CGError (*bounds)(int,uint32_t,CGRect *);
    CGError (*screen)(int,uint32_t,CGRect *);
};

static bool visibility_load(struct visibility_api *api)
{
#define VIS_READ(field, name) do { \
    api->field = (__typeof__(api->field))dlsym(RTLD_DEFAULT,#name); \
    if (!api->field) return false; \
} while (0)
    VIS_READ(connection, SLSMainConnectionID);
    VIS_READ(uuid, CGDisplayCreateUUIDFromDisplayID);
    VIS_READ(topology, SLSCopyManagedDisplaySpaces);
    VIS_READ(current, SLSManagedDisplayGetCurrentSpace);
    VIS_READ(owner, SLSGetWindowOwner);
    VIS_READ(pid, SLSConnectionGetPID);
    VIS_READ(membership, SLSCopySpacesForWindows);
    VIS_READ(bounds, SLSGetWindowBounds);
    VIS_READ(screen, SLSGetScreenRectForWindow);
#undef VIS_READ
    return true;
}

struct visibility_clock { uint64_t last, end; bool late; };

static bool vis_ready(struct visibility_clock *clock, uint64_t row_start)
{
    uint64_t t = now_ns();
    if (!t || t < clock->last || t >= clock->end ||
        (row_start && (t < row_start || t-row_start >= UINT64_C(250000000)))) clock->late = true;
    clock->last = t;
    return !clock->late;
}

static bool vis_kind(id value, CFTypeID type)
{
    return value && CFGetTypeID((CFTypeRef)value) == type;
}

static NSArray *vis_array(CFArrayRef copied)
{
    if (!copied) return nil;
    if (CFGetTypeID(copied) == CFArrayGetTypeID()) return [(NSArray *)copied autorelease];
    CFRelease(copied);
    return nil;
}

static bool vis_integer(id value, int64_t *out)
{
    return vis_kind(value,CFNumberGetTypeID()) && !CFNumberIsFloatType((CFNumberRef)value) &&
           CFNumberGetValue((CFNumberRef)value,kCFNumberSInt64Type,out);
}

static NSNumber *vis_sid(NSDictionary *space)
{
    if (!vis_kind(space,CFDictionaryGetTypeID())) return nil;
    int64_t sid;
    if (!vis_integer(space[@"ManagedSpaceID"] ?: space[@"id64"],&sid) || sid <= 0) return nil;
    return @(sid);
}

// Require a one-to-one correspondence. Never infer an invisible Space
// from a partial display list, a UUID prefix, or a missing current Space.
static NSDictionary *vis_topology(struct visibility_api *api, int cid, struct visibility_clock *clock)
{
    CGDirectDisplayID displays[VIS_DISPLAYS+1] = {0};
    uint32_t count = 0;
    if (!vis_ready(clock,0) ||
        CGGetActiveDisplayList(VIS_DISPLAYS+1,displays,&count) != kCGErrorSuccess ||
        !count || count > VIS_DISPLAYS) return nil;
    NSMutableDictionary *active = [NSMutableDictionary dictionary];
    for (unsigned i=0; i<count; ++i) {
        if (!displays[i] || !vis_ready(clock,0)) return nil;
        for (unsigned j=0; j<i; ++j) if (displays[i]==displays[j]) return nil;
        CFUUIDRef uuid = api->uuid(displays[i]);
        if (!uuid) return nil;
        NSString *key = CFGetTypeID(uuid) == CFUUIDGetTypeID() ?
            [(NSString *)CFUUIDCreateString(NULL,uuid) autorelease] : nil;
        CFRelease(uuid);
        if (!key || [key isEqual:@"00000000-0000-0000-0000-000000000000"] || active[key]) return nil;
        active[key] = @(displays[i]);
    }
    if (!vis_ready(clock,0)) return nil;
    NSArray *rows = vis_array(api->topology(cid));
    if (rows.count != count) return nil;
    NSMutableArray *visible = [NSMutableArray array], *users = [NSMutableArray array];
    NSMutableDictionary *index = [NSMutableDictionary dictionary];
    NSMutableSet *seen = [NSMutableSet set];
    for (NSDictionary *row in rows) {
        if (!vis_kind(row,CFDictionaryGetTypeID())) return nil;
        NSString *uuid = row[@"Display Identifier"];
        NSArray *spaces = row[@"Spaces"];
        if (!vis_kind(uuid,CFStringGetTypeID()) || uuid.length != 36 ||
            !vis_kind(spaces,CFArrayGetTypeID()) || !spaces.count || spaces.count > VIS_SPACES-index.count)
            return nil;
        NSString *key = uuid.uppercaseString;
        if (!active[key] || [seen containsObject:key] || !vis_ready(clock,0)) return nil;
        [seen addObject:key];
        uint64_t current = api->current(cid,(CFStringRef)uuid);
        if (!current || current > INT64_MAX || (row[@"Current Space"] &&
            ![vis_sid(row[@"Current Space"]) isEqual:@(current)])) return nil;
        bool found = false;
        for (NSDictionary *space in spaces) {
            NSNumber *sid = vis_sid(space);
            if (!sid || index[sid]) return nil;
            int64_t type = -1;
            if (space[@"type"] && (!vis_integer(space[@"type"],&type) || type < 0)) return nil;
            if (type == 0) [users addObject:sid];
            if (sid.unsignedLongLongValue == current) found = true;
            index[sid] = @[key,active[key],@(type)];
        }
        if (!found) return nil;
        [visible addObject:@(current)];
    }
    return @{@"index":index, @"visible":visible, @"user_spaces":users};
}

static bool vis_rect(CGRect r)
{
    return finite_rect(r) && !CGRectIsInfinite(r) && r.size.width > 0 && r.size.height > 0;
}

static NSDictionary *vis_sample(struct visibility_api *api, int cid, NSDictionary *index,
                                NSDictionary *cg, struct visibility_clock *clock, uint64_t start)
{
    uint32_t wid = [cg[@"id"] unsignedIntValue];
    pid_t pid = [cg[@"pid"] intValue], owner = 0;
    int connection = 0;
    if (!vis_ready(clock,start) || api->owner(cid,wid,&connection) != kCGErrorSuccess || !connection ||
        !vis_ready(clock,start) || api->pid(connection,&owner) != kCGErrorSuccess || owner != pid ||
        !vis_ready(clock,start)) return nil;
    NSArray *members = vis_array(api->membership(cid,7,(CFArrayRef)@[ @(wid) ]));
    if (!members.count || members.count > index.count) return nil;
    NSMutableArray *ids = [NSMutableArray array];
    for (id value in members) {
        int64_t sid;
        if (!vis_integer(value,&sid) || sid <= 0 || !index[@(sid)] || [ids containsObject:@(sid)]) return nil;
        [ids addObject:@(sid)];
    }
    CGRect natural = CGRectMake(NAN,NAN,NAN,NAN), screen = natural;
    if (!vis_ready(clock,start) || api->bounds(cid,wid,&natural) != kCGErrorSuccess || !vis_rect(natural) ||
        !vis_ready(clock,start) || api->screen(cid,wid,&screen) != kCGErrorSuccess || !vis_rect(screen) ||
        !vis_ready(clock,start)) return nil;
    // Compare the connection locally as well as PID. Never publish it.
    return @{@"connection":@(connection), @"row":@{@"id":@(wid), @"pid":@(pid), @"spaces":ids,
             @"bounds":frame_json(natural), @"screen":frame_json(screen)}};
}

static NSArray *vis_normal(NSDictionary *report)
{
    if (![report[@"cg_available"] boolValue] || [report[@"cg_incomplete"] boolValue]) return nil;
    NSMutableArray *rows = [NSMutableArray array];
    NSMutableSet *seen = [NSMutableSet set];
    for (NSDictionary *w in report[@"cg_windows"]) {
        if ([w[@"layer"] intValue]) continue;
        NSArray *frame = w[@"frame"];
        if (rows.count >= VIS_WINDOWS || [seen containsObject:w[@"id"]] ||
            [frame[2] doubleValue] <= 0 || [frame[3] doubleValue] <= 0) return nil;
        [seen addObject:w[@"id"]];
        [rows addObject:w];
    }
    return rows;
}

static void observe_visibility(NSMutableDictionary *report)
{
    uint64_t start = now_ns();
    struct visibility_clock clock = { start,start+UINT64_C(1000000000),!start };
    struct visibility_api api = {0};
    NSString *outcome = @"unobservable";
    NSDictionary *topology = nil;
    NSMutableArray *samples = [NSMutableArray array], *windows = [NSMutableArray array];
    uint64_t row_start[VIS_WINDOWS];
    if (!visibility_load(&api)) { outcome = @"unsupported"; goto finish; }
    if (![report[@"cg_available"] boolValue] || !vis_ready(&clock,0)) goto finish;
    int cid = api.connection();
    if (!cid) goto finish;
    NSArray *seed = vis_normal(report);
    if (!seed) { outcome = @"partial"; goto finish; }
    topology = vis_topology(&api,cid,&clock);
    if (!topology) goto finish;
    outcome = @"partial";
    for (NSUInteger i=0; i<seed.count; ++i) {
        row_start[i] = clock.last;
        NSDictionary *sample = vis_sample(&api,cid,topology[@"index"],seed[i],&clock,row_start[i]);
        if (!sample) goto finish;
        [samples addObject:sample];
    }
    if (!vis_ready(&clock,0)) goto finish;
    NSMutableDictionary *repeat = [NSMutableDictionary dictionary];
    observe_cg(repeat,true);
    if (![seed isEqual:vis_normal(repeat)]) goto finish;
    for (NSUInteger i=0; i<seed.count; ++i) {
        NSDictionary *sample = vis_sample(&api,cid,topology[@"index"],seed[i],&clock,row_start[i]);
        if (![samples[i] isEqual:sample]) goto finish;
        [windows addObject:sample[@"row"]];
    }
    if (![topology isEqual:vis_topology(&api,cid,&clock)]) goto finish;
    outcome = @"complete";
finish:
    if (!vis_ready(&clock,0)) outcome = @"deadline";
    bool complete = [outcome isEqual:@"complete"];
    report[@"visibility"] = @{@"outcome":outcome, @"start_ns":@(start), @"end_ns":@(clock.last),
        @"visible":complete ? topology[@"visible"] : @[],
        @"user_spaces":complete ? topology[@"user_spaces"] : @[], @"windows":complete ? windows : @[]};
}
