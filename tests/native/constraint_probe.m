#define G1_SYNTHETIC
#include "../../scripts/constraint_probe.m"
#include <assert.h>

static NSString *scenario;
static unsigned calls;
static BOOL advanced;
static BOOL variant(NSString *name) { return [scenario isEqual:name]; }
static int connection(void) { return 7; }
static CFTypeRef query(int cid, CFArrayRef ids, int count)
{
    assert(cid == 7 && count == 1 && CFArrayGetCount(ids) == 1);
    assert([((__bridge NSArray *)ids)[0] intValue] == 42);
    return variant(@"query") ? NULL : CFRetain(CFSTR("query"));
}
static CFTypeRef copy_iterator(CFTypeRef q)
{
    assert(CFEqual(q, CFSTR("query")));
    return variant(@"iterator") ? NULL : CFRetain(CFSTR("iterator"));
}
static int count(CFTypeRef it)
{
    assert(CFEqual(it, CFSTR("iterator")));
    return variant(@"duplicate") ? 2 : 1;
}
static bool advance(CFTypeRef it)
{
    assert(CFEqual(it, CFSTR("iterator")));
    advanced = !variant(@"advance");
    return advanced;
}
static uint32_t window_id(CFTypeRef it)
{
    assert(advanced && CFEqual(it, CFSTR("iterator")));
    return variant(@"wrong_id") ? 41 : 42;
}
static void constraints(CFTypeRef it, CGSize *lo, CGSize *hi, CGSize *third, CGSize *fourth)
{
    assert(advanced && CFEqual(it, CFSTR("iterator")));
    assert(!calls++);
    *lo = CGSizeMake(201, 143);
    *hi = CGSizeMake(813, 541);
    *third = CGSizeMake(333, 222);
    if (variant(@"guard")) {
        struct guarded_size *out = (void *)((char *)lo - offsetof(struct guarded_size, size));
        out->after = 0;
    }
    if (variant(@"shifted")) *fourth = *third;
    if (variant(@"partial")) hi->height = unwritten;
    if (variant(@"swapped")) { CGSize swap = *lo; *lo = *hi; *hi = swap; }
    if (variant(@"zero") || variant(@"fixed")) *lo = *hi = CGSizeZero;
    if (variant(@"invalid")) *lo = CGSizeMake(NAN, -2);
    if (variant(@"invalid")) *hi = CGSizeMake(INFINITY, 321);
    if (variant(@"sentinels")) *hi = CGSizeMake(100000, DBL_MAX);
    if (variant(@"mixed")) *hi = CGSizeMake(100001, 190);
}

int main(void)
{
    @autoreleasepool {
        NSString *layer = (__bridge NSString *)kCGWindowLayer;
        NSString *pid = (__bridge NSString *)kCGWindowOwnerPID;
        NSDictionary *background = @{layer:@20};
        NSDictionary *owned = @{layer:@0, pid:@(getpid()),
            (__bridge NSString *)kCGWindowNumber:@42, (__bridge NSString *)kCGWindowIsOnscreen:@YES};
        NSMutableDictionary *foreign = [owned mutableCopy];
        foreign[pid] = @(getpid()+1);
        assert(isolated_inventory(@[background], 0));
        assert(isolated_inventory((@[background,owned]), 42));
        assert(!isolated_inventory(@[], 0));
        assert(!isolated_inventory(@[owned], 0));
        assert(!isolated_inventory(@[owned], 41));
        assert(!isolated_inventory(@[foreign], 42));
        assert(!isolated_inventory((@[owned,owned]), 42));
        assert(!isolated_inventory(@[@{}], 0));
        assert(!isolated_inventory(@[@{layer:@YES}], 0));
        assert(!isolated_inventory(@[@{layer:@0.5}], 0));
        NSMutableDictionary *cases = [NSMutableDictionary dictionary];
        for (NSString *name in @[@"positive", @"missing", @"query", @"iterator", @"duplicate",
                                @"advance", @"wrong_id", @"guard", @"shifted", @"partial",
                                @"swapped", @"zero", @"fixed", @"invalid", @"sentinels", @"mixed"]) {
            scenario = name;
            calls = 0;
            advanced = NO;
            struct g1_api api = {connection, query, copy_iterator, count, advance, window_id, constraints};
            if (variant(@"missing")) api.constraints = NULL;
            BOOL fixed = variant(@"fixed");
            NSDictionary *row = observe(api, 42, 77, CGSizeMake(521, 337), !fixed,
                fixed ? CGSizeZero : CGSizeMake(201, 143), fixed ? CGSizeZero : CGSizeMake(813, 541));
            cases[name] = @{@"row":row, @"calls":@(calls)};
        }
        return emit(cases, 0);
    }
}
