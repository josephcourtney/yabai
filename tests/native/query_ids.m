#include "../../src/misc/socket_io.h"
#import <Carbon/Carbon.h>
static CGError fixture_active(uint32_t, CGDirectDisplayID *, uint32_t *);
CFUUIDRef fixture_uuid(CGDirectDisplayID);
static uint64_t test_time;
#define ipc_now_ms() test_time
#define CGGetActiveDisplayList fixture_active
#define CGDisplayCreateUUIDFromDisplayID fixture_uuid
#define SLSCopyManagedDisplaySpaces fixture_spaces
#define SLSCopyWindowsWithOptionsAndTags fixture_windows
#define SLSWindowQueryWindows fixture_query
#define SLSWindowQueryResultCopyWindows fixture_iterator
#define SLSWindowIteratorAdvance fixture_advance
#define SLSWindowIteratorGetParentID fixture_parent
#define SLSWindowIteratorGetWindowID fixture_id
#define SLSWindowIteratorGetAttributes fixture_attributes
#define SLSWindowIteratorGetTags fixture_tags
#define SLSWindowIteratorGetLevel fixture_level
unsigned char __src_osax_payload[1], __src_osax_loader[1];
unsigned int __src_osax_payload_len, __src_osax_loader_len;
#include "../../src/manifest.m"

enum fault {
    OK, SIGNED_HIGH, ZERO_WINDOWS, CG_FAILURE, ZERO_DISPLAYS, MANY_DISPLAYS, DUPLICATE_DISPLAY, NO_UUID,
    NO_TOPOLOGY, MISSING_DISPLAY, DUPLICATE_SPACE, BAD_SPACE, MANY_SPACES, NO_WINDOWS,
    WRONG_WINDOW_TYPE, NO_QUERY, NO_ITERATOR, SHORT_ITERATOR, LONG_ITERATOR, ZERO_ID, EXPIRE, DUPLICATE_ROW, SUBSTITUTION, BAD_NUMBER, DUPLICATE_REQUEST, MANY_WINDOWS,
};
static enum fault fault;
static const uint32_t high = UINT32_C(2147483648);
static unsigned reads, row, visits;
static bool frozen;

CGError fixture_active(uint32_t capacity, CGDirectDisplayID *ids, uint32_t *count)
{
    assert(!frozen);
    ++reads;
    if (fault == CG_FAILURE) return kCGErrorFailure;
    *count = fault == ZERO_DISPLAYS ? 0 : fault == MANY_DISPLAYS ? 33 : 2;
    if (ids) {
        assert(capacity >= *count);
        ids[0] = high;
        ids[1] = fault == DUPLICATE_DISPLAY ? high : 7;
    }
    return kCGErrorSuccess;
}

CFUUIDRef fixture_uuid(CGDirectDisplayID did)
{
    assert(!frozen);
    if (fault == NO_UUID && did == 7) return NULL;
    return CFUUIDCreateFromString(NULL, did == high
        ? CFSTR("11111111-1111-1111-1111-111111111111")
        : CFSTR("22222222-2222-2222-2222-222222222222"));
}

CFArrayRef fixture_spaces(int cid)
{
    assert(!frozen);
    ++reads;
    if (fault == NO_TOPOLOGY) return NULL;
    NSDictionary *first = @{@"Display Identifier": @"11111111-1111-1111-1111-111111111111",
        @"Spaces": @[@{@"ManagedSpaceID": @(INT64_MAX)}, @{@"id64": @3}]};
    NSArray *spaces = @[@{@"ManagedSpaceID": fault == DUPLICATE_SPACE ? @3 : fault == BAD_SPACE ? @0 : @6}];
    if (fault == MANY_SPACES) {
        NSMutableArray *large = [NSMutableArray array];
        for (unsigned i=0; i<4096; ++i) [large addObject:@{@"ManagedSpaceID": @(i+10)}];
        spaces = large;
    }
    NSDictionary *second = @{@"Display Identifier": @"22222222-2222-2222-2222-222222222222",
        @"Spaces": spaces};
    return CFRetain((CFArrayRef)(fault == MISSING_DISPLAY ? @[first] : @[second, first]));
}

CFArrayRef fixture_windows(int cid, uint32_t owner, CFArrayRef spaces, uint32_t options,
                           uint64_t *set_tags, uint64_t *clear_tags)
{
    assert(!frozen && !owner && options == 7 && !*set_tags && !*clear_tags);
    assert([(NSArray *)spaces isEqualToArray:(@[@(INT64_MAX), @3, @6])]);
    ++reads;
    if (fault == NO_WINDOWS) return NULL;
    if (fault == WRONG_WINDOW_TYPE) return CFRetain(kCFNull);
    if (fault == EXPIRE) test_time = 100;
    if (fault == SIGNED_HIGH) return CFRetain((CFArrayRef)@[@5,@(INT32_MIN),@9,@8]);
    if (fault == BAD_NUMBER) return CFRetain((CFArrayRef)@[@9,@8,@(high),@5.0]);
    if (fault == DUPLICATE_REQUEST) return CFRetain((CFArrayRef)@[@9,@8,@9,@5]);
    if (fault == MANY_WINDOWS) {
        CFMutableArrayRef array = CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks);
        for (int i=0; i<=65536; ++i) CFArrayAppendValue(array, kCFNull);
        return array;
    }
    return CFRetain((CFArrayRef)(fault == ZERO_WINDOWS ? @[] : @[@9, @8, @(high), @5]));
}

CFTypeRef fixture_query(int cid, CFArrayRef windows, int count)
{
    assert(count == 4);
    return fault == NO_QUERY ? NULL : CFRetain(windows);
}

CFTypeRef fixture_iterator(CFTypeRef query)
{
    row = 0;
    visits = fault == SHORT_ITERATOR ? 3 : fault == LONG_ITERATOR ? 5 : 4;
    return fault == NO_ITERATOR ? NULL : CFRetain(query);
}

bool fixture_advance(CFTypeRef it) { return ++row <= visits; }
uint32_t fixture_parent(CFTypeRef it) { return row <= 2; }
uint32_t fixture_id(CFTypeRef it)
{
    if (row==2 && fault==DUPLICATE_ROW) return 9;
    if (row==2 && fault==SUBSTITUTION) return 333;
    return row == 1 ? 9 : row == 2 ? 8 : row == 3 ? high : fault == ZERO_ID ? 0 : 5;
}
uint64_t fixture_tags(CFTypeRef it) { return 1; }
uint64_t fixture_attributes(CFTypeRef it) { return 2; }
int fixture_level(CFTypeRef it) { return 0; }

// Original display and Space traversals from d01ddbc5.
static bool display_manager_query_displays(FILE *rsp, uint64_t flags)
{
    TIME_FUNCTION;

    int count;
    uint32_t *display_list = display_manager_active_display_list(&count);
    if (!display_list) return false;

    fprintf(rsp, "[");
    for (int i = 0; i < count; ++i) {
        display_serialize(rsp, display_list[i], flags);
        fprintf(rsp, "%c", i < count - 1 ? ',' : ']');
    }
    fprintf(rsp, "\n");

    return true;
}

static bool space_manager_query_spaces_for_displays(FILE *rsp, uint64_t flags)
{
    TIME_FUNCTION;

    int display_count;
    uint32_t *display_list = display_manager_active_display_list(&display_count);
    if (!display_list) return false;

    fprintf(rsp, "[");
    for (int i = 0; i < display_count; ++i) {
        int space_count;
        uint64_t *space_list = display_space_list(display_list[i], &space_count);
        if (!space_list) continue;

        for (int j = 0; j < space_count; ++j) {
            struct view *view = space_manager_query_view(&g_space_manager, space_list[j]);
            if (!view) continue;

            view_serialize(rsp, view, flags);
            if (j < space_count - 1) fprintf(rsp, ",");
        }

        fprintf(rsp, "%c", i < display_count - 1 ? ',' : ']');
    }
    fprintf(rsp, "\n");

    return true;
}

// Original traversal from abc5af27, retained solely as an independent
// compatibility reference for the checked all-display inventory.
static void window_manager_query_windows_for_spaces(FILE *rsp, uint64_t *space_list, int space_count, uint64_t flags)
{
    int window_count = 0;
    uint32_t *window_list = space_window_list_for_connection(space_list, space_count, 0, &window_count, true);

    fprintf(rsp, "[");
    for (int i = 0; i < window_count; ++i) {
        struct window *window = window_manager_find_window(&g_window_manager, window_list[i]);
        if (window) window_serialize(rsp, window, flags); else window_nonax_serialize(rsp, window_list[i], flags);
        if (i < window_count - 1) fprintf(rsp, ",");
    }
    fprintf(rsp, "]\n");
}

static void window_manager_query_windows_for_displays(FILE *rsp, uint64_t flags)
{
    int display_count = 0;
    uint32_t *display_list = display_manager_active_display_list(&display_count);

    int space_count = 0;
    uint64_t *space_list = NULL;

    for (int i = 0; i < display_count; ++i) {
        int count;
        uint64_t *list = display_space_list(display_list[i], &count);
        if (!list) continue;

        //
        // NOTE(asmvik): display_space_list(..) uses a linear allocator,
        // and so we only need to track the beginning of the first list along
        // with the total number of spaces that have been allocated.
        //

        if (!space_list) space_list = list;
        space_count += count;
    }

    window_manager_query_windows_for_spaces(rsp, space_list, space_count, flags);
}

static void compare(enum query_id_kind kind, const char *expected, unsigned calls)
{
    size_t length = 0, rendered = 0;
    char *old = NULL, *reply = NULL;
    FILE *out = open_memstream(&old, &length);
    assert(out);
    switch (kind) {
    case QUERY_IDS_WINDOWS: window_manager_query_windows_for_displays(out, WINDOW_PROPERTY_ID); break;
    case QUERY_IDS_SPACES: assert(space_manager_query_spaces_for_displays(out, SPACE_PROPERTY_ID)); break;
    case QUERY_IDS_DISPLAYS: assert(display_manager_query_displays(out, DISPLAY_PROPERTY_ID)); break;
    }
    assert(!fclose(out) && !strcmp(old, expected));
    ts_reset();
    reads = 0;
    struct query_ids *snapshot = query_ids_capture(kind, 100);
    assert(snapshot && snapshot->kind == kind && reads == calls);
    frozen = true;
    memset(g_temp_storage.memory, 0xa5, g_temp_storage.used);
    ts_reset();
    out = open_memstream(&reply, &rendered);
    assert(out && !query_ids_serialize(out, snapshot, test_time));
    assert(query_ids_serialize(out, snapshot, 100) && !fclose(out));
    assert(length == rendered && !memcmp(old, reply, length));
    free(snapshot);
    free(old);
    free(reply);
    frozen = false;
}

static int broken_write(void *cookie, const char *bytes, int size)
{
    errno = EIO;
    return -1;
}

static int delayed_write(void *cookie, const char *bytes, int size)
{
    test_time = 100;
    return size;
}

static void worker_limits(void)
{
    struct query_ids *snapshot = malloc(sizeof(*snapshot) + QUERY_IDS_MAX_WINDOWS * sizeof(uint64_t));
    assert(snapshot);
    snapshot->kind = QUERY_IDS_WINDOWS;
    snapshot->count = QUERY_IDS_MAX_WINDOWS;
    for (unsigned i=0; i<snapshot->count; ++i) snapshot->values[i] = high + i;
    size_t size = 0;
    char *reply = NULL;
    FILE *stream = open_memstream(&reply, &size);
    assert(stream && query_ids_serialize(stream, snapshot, 100));
    ++snapshot->count;
    assert(!query_ids_serialize(stream, snapshot, 100));
    --snapshot->count;
    assert(!fclose(stream) && size == 3 + QUERY_IDS_MAX_WINDOWS * strlen("{\n\t\"id\":-2147483648\n},") - 1);
    free(reply);
    stream = funopen(NULL, NULL, broken_write, NULL, NULL);
    assert(stream && !setvbuf(stream, NULL, _IONBF, 0));
    assert(!query_ids_serialize(stream, snapshot, 100));
    fclose(stream);
    stream = funopen(NULL, NULL, delayed_write, NULL, NULL);
    assert(stream && !setvbuf(stream, NULL, _IONBF, 0));
    assert(!query_ids_serialize(stream, snapshot, 100));
    fclose(stream);
    free(snapshot);
    test_time = 0;
}

int main(void)
{
    @autoreleasepool {
        assert(ts_init(1024*1024));
        worker_limits();
        table_init(&g_window_manager.window, 8, hash_wm, compare_wm);
        table_init(&g_space_manager.view, 8, hash_view, compare_view);
        struct window known = {.id=9, .flags=WINDOW_MINIMIZE};
        table_add(&g_window_manager.window, &known.id, &known);
        struct view views[] = {{.sid=INT64_MAX}, {.sid=3}, {.sid=6}};
        for (unsigned i=0; i<3; ++i) table_add(&g_space_manager.view, &views[i].sid, views+i);
        compare(QUERY_IDS_DISPLAYS, "[{\n\t\"id\":-2147483648\n},{\n\t\"id\":7\n}]\n", 1);
        compare(QUERY_IDS_SPACES, "[{\n\t\"id\":9223372036854775807\n},{\n\t\"id\":3\n},{\n\t\"id\":6\n}]\n", 2);
        compare(QUERY_IDS_WINDOWS, "[{\n\t\"id\":9\n},{\n\t\"id\":-2147483648\n},{\n\t\"id\":5\n}]\n", 3);
        fault = SIGNED_HIGH;
        compare(QUERY_IDS_WINDOWS, "[{\n\t\"id\":9\n},{\n\t\"id\":-2147483648\n},{\n\t\"id\":5\n}]\n", 3);
        fault = ZERO_WINDOWS;
        compare(QUERY_IDS_WINDOWS, "[]\n", 3);

        reads = 0;
        assert(!query_ids_capture(QUERY_IDS_WINDOWS, 0) && !query_ids_capture(99, 100) && !reads);
        for (fault=CG_FAILURE; fault<=MANY_WINDOWS; ++fault) {
            ts_reset();
            test_time = 0;
            assert(!query_ids_capture(QUERY_IDS_WINDOWS, 100));
        }
        fault = OK;
        ts_reset();
        ts_alloc_unaligned(g_temp_storage.size - 8);
        assert(!query_ids_capture(QUERY_IDS_WINDOWS, 100));
    }
}
