#import <Foundation/Foundation.h>
#include <assert.h>
#include "misc/native_tab_observation.h"

// CFNumber objects stand in for AX elements. A control's number never
// encodes its WID. The immutable bindings are explicit independent input.
enum { HOST = 101, STRIP = 200, OTHER_STRIP = 201, CONTROL = 300, FILLER = 400 };
enum fault {
    NORMAL, UNSUPPORTED, NO_VALUE, BAD_ROLE, DIALOG, CHILD, DESKTOP, BAD_OWNER, FOREIGN_CONTROL,
    UNKNOWN_ORDER, HIDDEN_IN, WRONG_SPACE, NO_SERVER, MALFORMED, SHORT_PAGE, ERROR_PAGE,
    INVALID_ITEM, DUPLICATE, TWO_STRIPS, NO_STRIP, CHANGED_TABS, CHANGED_SELECTION,
    MULTI_SELECTED, MISSING_SELECTED, WRONG_WID, TOO_MANY_CHILDREN, TOO_MANY_TABS, DETACHED_STRIP, EXPIRE_LAST,
    STRIP_VALUE, VALUE_CHANGED, VALUE_FOREIGN, VALUE_BAD_TYPE, VALUE_ERROR, VALUE_SWITCH_SOURCE, COUNT_FAILED
};
static enum fault fault;
static uint64_t now_ns, started;
static unsigned calls, pages, max_take, selected_reads, tab_reads, host_reads;
static struct nt_tab_binding bindings[NT_MAX_MEMBERS];
static struct nt_member registered[NT_MAX_MEMBERS];
static struct nt_observation_job job;
static struct nt_observation_api api;

static AXUIElementRef element(int index)
{
    return (AXUIElementRef)@(index);
}

static int number(AXUIElementRef ref)
{
    return [(NSNumber *)ref intValue];
}

static uint64_t clock_now(void)
{
    return now_ns;
}

static AXError copy_value(AXUIElementRef ref, CFStringRef attr, CFTypeRef *out)
{
    ++calls;
    int id = number(ref);
    if (fault == UNSUPPORTED) return kAXErrorAttributeUnsupported;
    if (fault == NO_VALUE) return kAXErrorNoValue;
    if (fault == BAD_ROLE) {
        *out = CFRetain(kCFBooleanTrue);
        return kAXErrorSuccess;
    }
    if (CFEqual(attr, kAXValueAttribute)) {
        assert(id == STRIP && fault >= STRIP_VALUE && fault < COUNT_FAILED);
        int index = fault == VALUE_FOREIGN ? 50 : (fault == VALUE_CHANGED && selected_reads == 2);
        *out = CFRetain(fault == VALUE_BAD_TYPE ? (CFTypeRef)kCFBooleanTrue : (CFTypeRef)element(CONTROL + index));
        return fault == VALUE_ERROR ? kAXErrorCannotComplete : kAXErrorSuccess;
    }
    CFStringRef value = NULL;
    if (CFEqual(attr, kAXRoleAttribute)) {
        if (id >= FILLER || (fault == NO_STRIP && id == STRIP)) value = kAXGroupRole;
        else if (id == STRIP || id == OTHER_STRIP) value = kAXTabGroupRole;
        else value = kAXWindowRole;
    } else if (CFEqual(attr, kAXSubroleAttribute)) {
        value = fault == DIALOG && id != HOST ? kAXDialogSubrole : kAXStandardWindowSubrole;
    }
    assert(value);
    *out = CFRetain(value);
    return kAXErrorSuccess;
}

static AXError count_values(AXUIElementRef ref, CFStringRef attr, CFIndex *count)
{
    ++calls;
    if (CFEqual(attr, kAXChildrenAttribute)) {
        assert(number(ref) == HOST);
        *count = fault == TOO_MANY_CHILDREN ? NT_OBS_CHILDREN + 1 : NT_OBS_CHILDREN;
    } else if (CFEqual(attr, kAXTabsAttribute)) {
        assert(number(ref) == STRIP);
        ++tab_reads;
        *count = fault == TOO_MANY_TABS ? NT_MAX_MEMBERS + 1 : job.count;
    } else {
        assert(CFEqual(attr, kAXSelectedChildrenAttribute));
        ++selected_reads;
        if (fault == COUNT_FAILED) return kAXErrorCannotComplete;
        if (fault >= STRIP_VALUE && !(fault == VALUE_SWITCH_SOURCE && selected_reads == 2))
            return kAXErrorAttributeUnsupported;
        *count = fault == MULTI_SELECTED ? 2 : fault == MISSING_SELECTED ? 0 : 1;
    }
    return kAXErrorSuccess;
}

static AXError copy_page(AXUIElementRef ref, CFStringRef attr, CFIndex offset, CFIndex take, CFArrayRef *out)
{
    ++calls;
    ++pages;
    assert(take > 0 && take <= NT_OBS_PAGE && offset % NT_OBS_PAGE == 0);
    if ((unsigned)take > max_take) max_take = (unsigned)take;
    if (fault == MALFORMED) {
        *out = (CFArrayRef)CFRetain(CFSTR("wrong type"));
        return kAXErrorSuccess;
    }
    CFMutableArrayRef page = CFArrayCreateMutable(NULL, take, &kCFTypeArrayCallBacks);
    for (CFIndex j = 0; j < take; ++j) {
        int index = (int)(offset + j);
        int value;
        if (CFEqual(attr, kAXChildrenAttribute)) {
            assert(number(ref) == HOST);
            value = index == 9 ? STRIP : index == 1 && fault == TWO_STRIPS ? OTHER_STRIP : FILLER + index;
            if (fault == DETACHED_STRIP && selected_reads == 2 && value == STRIP) value = OTHER_STRIP;
        } else if (CFEqual(attr, kAXTabsAttribute)) {
            value = CONTROL + index;
            if (fault == DUPLICATE && index == 8) value = CONTROL;
            if (fault == CHANGED_TABS && tab_reads == 2 && index == 1) value = CONTROL + 52;
        } else {
            assert(CFEqual(attr, kAXSelectedChildrenAttribute));
            value = CONTROL + (fault == CHANGED_SELECTION && selected_reads == 2);
        }
        if (fault == SHORT_PAGE && offset && j == 0) continue;
        CFArrayAppendValue(page, fault == INVALID_ITEM ? (CFTypeRef)CFSTR("bad") : (CFTypeRef)element(value));
    }
    *out = page;
    return fault == ERROR_PAGE ? kAXErrorCannotComplete : kAXErrorSuccess;
}

static AXError read_wid(AXUIElementRef ref, uint32_t *wid)
{
    ++calls;
    *wid = (uint32_t)number(ref);
    if (fault == WRONG_WID && *wid != HOST) ++*wid;
    return kAXErrorSuccess;
}

static AXError read_pid(AXUIElementRef ref, pid_t *pid)
{
    ++calls;
    *pid = fault == FOREIGN_CONTROL && number(ref) == CONTROL + 1 ? 9 : 8;
    return kAXErrorSuccess;
}

static bool server(uint32_t wid, struct nt_server_facts *facts)
{
    ++calls;
    bool selected = wid == HOST;
    if (selected && ++host_reads == 2 && fault == EXPIRE_LAST) now_ns = started + RECONCILE_BUDGET_NS;
    *facts = (struct nt_server_facts){
        .pid = fault == BAD_OWNER ? 9 : 8,
        .order = fault == UNKNOWN_ORDER ? NT_ORDER_UNKNOWN : selected || fault == HIDDEN_IN ? NT_ORDER_IN : NT_ORDER_OUT,
        .top_level = fault != CHILD, .normal_level = fault != DESKTOP,
        .sid = selected ? (fault == WRONG_SPACE ? 7 : job.scope.sid) : 0,
    };
    return fault != NO_SERVER;
}

static void setup(unsigned count, enum fault issue)
{
    fault = issue;
    calls = pages = max_take = selected_reads = tab_reads = host_reads = 0;
    now_ns = started = 103;
    struct nt_app app = {8, 4};
    for (unsigned i = 0; i < count; ++i) {
        unsigned wid = HOST + i;
        registered[i] = (struct nt_member){app, wid, (UINT64_C(22) << 32) | wid};
        bindings[count - i - 1] = (struct nt_tab_binding){element(CONTROL + i), element(wid), registered[i]};
    }
    job = (struct nt_observation_job){
        .scope = {UINT64_C(0x100000007), 1, 2, 3, 4, true, true, false},
        .group = {app, 77}, .started_ns = started, .host = element(HOST),
        .strip = element(STRIP), .selected = registered[0], .count = count, .bindings = bindings
    };
    api = (struct nt_observation_api){CFNumberGetTypeID(), clock_now, copy_value, count_values,
                                      copy_page, read_wid, read_pid, server};
}

static struct nt_observation observe(void)
{
    struct nt_observation result = nt_observe_tabs(&api, &job);
    assert(result.calls == calls && calls <= NT_OBS_CALLS && max_take <= NT_OBS_PAGE);
    if (result.status != NT_SELECTED) assert(!result.candidate.count && !result.candidate.selected.wid);
    return result;
}

static void controls(void)
{
    const struct nt_snapshot empty = {.complete = true};
    setup(NT_MAX_MEMBERS, NORMAL);
    struct nt_observation out = observe();
    assert(out.status == NT_SELECTED && out.tabs == NT_MAX_MEMBERS && pages == 18);
    assert(nt_same_member(out.candidate.selected, registered[0]));
    assert(nt_observation_decide(&out, job.scope, empty, registered, job.count, now_ns) == NT_SEED);
    assert(nt_observation_decide(&out, job.scope, empty, registered, job.count,
                                 started + RECONCILE_RESULT_AGE_NS) == NT_EXPIRED);
    assert(nt_observation_decide(&out, job.scope, empty, registered, job.count, started - 1) == NT_EXPIRED);
    struct nt_scope changed = job.scope;
    ++changed.intent;
    assert(nt_observation_decide(&out, changed, empty, registered, job.count, now_ns) == NT_STALE);
    changed = job.scope;
    ++changed.mission;
    assert(nt_observation_decide(&out, changed, empty, registered, job.count, now_ns) == NT_STALE);
    changed.enabled = false;
    assert(nt_observation_decide(&out, changed, empty, registered, job.count, now_ns) == NT_OFF);
    ++registered[1].app.incarnation;
    assert(nt_observation_decide(&out, job.scope, empty, registered, job.count, now_ns) == NT_STALE);
    --registered[1].app.incarnation;
    registered[1].event_token += UINT64_C(1) << 32;
    assert(nt_observation_decide(&out, job.scope, empty, registered, job.count, now_ns) == NT_STALE);
    setup(2, NORMAL);
    struct nt_group old = observe().candidate;
    old.selected = registered[1];
    struct nt_snapshot previous = { &old, 1, true };
    setup(2, NORMAL);
    job.revision = old.revision;
    out = observe();
    assert(nt_observation_decide(&out, job.scope, previous, registered, 2, now_ns) == NT_SWITCH);
    ++old.revision;
    assert(nt_observation_decide(&out, job.scope, previous, registered, 2, now_ns) == NT_STALE);
    setup(1, NORMAL);
    old.selected = registered[0];
    job.revision = old.revision;
    out = observe();
    assert(nt_observation_decide(&out, job.scope, previous, registered, 1, now_ns) == NT_UPDATE);
    assert(nt_observation_decide(&out, job.scope, empty, registered, 1, now_ns) == NT_STALE);
}

static void reject(void)
{
    for (int issue = UNSUPPORTED; issue <= EXPIRE_LAST; ++issue) {
        setup(10, issue);
        struct nt_observation out = observe();
        assert(out.status != NT_SELECTED);
        if (issue == UNSUPPORTED) assert(out.ax_error == kAXErrorAttributeUnsupported);
        if (issue == ERROR_PAGE) assert(out.ax_error == kAXErrorCannotComplete);
        if (issue == EXPIRE_LAST) assert(out.status == NT_EXPIRED);
    }
    setup(2, NORMAL);
    job.scope.enabled = false;
    assert(observe().status == NT_OFF && calls == 0);
    setup(2, NORMAL);
    job.scope.transition = true;
    assert(observe().status == NT_UNKNOWN && calls == 0);
    setup(2, NORMAL);
    now_ns = started + RECONCILE_BUDGET_NS;
    assert(observe().status == NT_EXPIRED && !calls);
    setup(1, NORMAL);
    assert(observe().status == NT_UNKNOWN);
    setup(2, NORMAL);
    job.bindings = NULL;
    struct nt_observation out = observe();
    assert(out.status == NT_UNKNOWN && out.tabs == 2);
    setup(2, NORMAL);
    job.strip = element(OTHER_STRIP);
    assert(observe().status == NT_UNKNOWN);
    setup(2, NORMAL);
    bindings[0].control = bindings[1].control;
    assert(observe().status == NT_CONFLICT);
    setup(2, NORMAL);
    bindings[0].member.app.incarnation++;
    assert(observe().status == NT_STALE);
    setup(2, NORMAL);
    bindings[0].window = job.host;
    assert(observe().status == NT_STALE);
    setup(2, NORMAL);
    job.count = NT_MAX_MEMBERS + 1;
    assert(observe().status == NT_CAPACITY && !calls);
}

int main(void)
{
    @autoreleasepool {
        setup(NT_MAX_MEMBERS, STRIP_VALUE);
        assert(observe().status == NT_SELECTED && selected_reads == 2 && pages == 16);
        for (int issue = VALUE_CHANGED; issue <= COUNT_FAILED; ++issue) {
            setup(2, issue);
            assert(observe().status != NT_SELECTED);
        }
        controls();
        reject();
    }
    return 0;
}
