#ifndef YABAI_NATIVE_TAB_OBSERVATION_H
#define YABAI_NATIVE_TAB_OBSERVATION_H

#include <ApplicationServices/ApplicationServices.h>
#include "native_tabs.h"
#include "reconcile_observation.h"

// Read-only worker boundary. No AX object is published in the result.
// All elements in a job are borrowed from an immutable, owner-retained snapshot.
#define NT_OBS_PAGE 8
#define NT_OBS_CHILDREN 32
#define NT_OBS_CALLS 256u

struct nt_tab_binding {
    AXUIElementRef control, window;
    struct nt_member member;
};

struct nt_observation_job {
    struct nt_scope scope;
    struct nt_group_id group;
    uint64_t revision, started_ns;
    AXUIElementRef host, strip;
    struct nt_member selected;
    unsigned count;
    const struct nt_tab_binding *bindings;
};

struct nt_server_facts {
    pid_t pid;
    enum nt_order order;
    bool top_level, normal_level;
    uint64_t sid; // zero only for positively observed empty membership
};

struct nt_observation_api {
    CFTypeID element_type;
    uint64_t (*now)(void);
    AXError (*copy)(AXUIElementRef, CFStringRef, CFTypeRef *);
    AXError (*count)(AXUIElementRef, CFStringRef, CFIndex *);
    AXError (*page)(AXUIElementRef, CFStringRef, CFIndex, CFIndex, CFArrayRef *);
    AXError (*wid)(AXUIElementRef, uint32_t *);
    AXError (*pid)(AXUIElementRef, pid_t *);
    // False on any failed, incomplete or multi-Space observation.
    bool (*server)(uint32_t, struct nt_server_facts *);
};

// Bind the platform's read functions only. The embedding worker must provide
// the same clock and WID/WindowServer witnesses used by its registration path.
static inline struct nt_observation_api nt_observation_native_api(uint64_t (*now)(void),
    AXError (*wid)(AXUIElementRef, uint32_t *), bool (*server)(uint32_t, struct nt_server_facts *))
{
    return (struct nt_observation_api){
        AXUIElementGetTypeID(), now, AXUIElementCopyAttributeValue, AXUIElementGetAttributeValueCount,
        AXUIElementCopyAttributeValues, wid, AXUIElementGetPid, server
    };
}

struct nt_observation {
    struct nt_scope scope;
    uint64_t started_ns, finished_ns;
    unsigned calls, tabs;
    AXError ax_error;
    enum nt_result status;
    struct nt_group candidate;
};

struct nt_reader {
    const struct nt_observation_api *api;
    struct nt_observation *out;
};

static inline bool nt_read_budget(struct nt_reader r)
{
    if (!reconcile_before(r.api->now(), r.out->started_ns, RECONCILE_BUDGET_NS)) {
        r.out->status = NT_EXPIRED;
        return false;
    }
    if (r.out->calls >= NT_OBS_CALLS) {
        r.out->status = NT_CAPACITY;
        return false;
    }
    ++r.out->calls;
    return true;
}

static inline bool nt_read_ok(struct nt_reader r, AXError error)
{
    r.out->ax_error = error;
    return error == kAXErrorSuccess;
}

static inline bool nt_read_element(struct nt_reader r, CFTypeRef value)
{
    return value && CFGetTypeID(value) == r.api->element_type;
}

static inline bool nt_read_string(struct nt_reader r, AXUIElementRef ref, CFStringRef key,
                                  CFStringRef expected, bool *matches)
{
    CFTypeRef value = NULL;
    if (!nt_read_budget(r)) return false;
    bool valid = nt_read_ok(r, r.api->copy(ref, key, &value)) &&
                 value && CFGetTypeID(value) == CFStringGetTypeID();
    *matches = valid && CFEqual(value, expected);
    if (value) CFRelease(value);
    return valid;
}

// Do not truncate a partial array into a complete tab set.
static inline CFArrayRef nt_read_rows(struct nt_reader r, AXUIElementRef ref, CFStringRef key,
                                       CFIndex count, CFIndex limit)
{
    if (count <= 0) return NULL;
    if (count > limit) {
        r.out->status = NT_CAPACITY;
        return NULL;
    }
    CFMutableArrayRef rows = CFArrayCreateMutable(NULL, count, &kCFTypeArrayCallBacks);
    if (!rows) return NULL;
    for (CFIndex i = 0; i < count; i += NT_OBS_PAGE) {
        CFIndex take = count - i < NT_OBS_PAGE ? count - i : NT_OBS_PAGE;
        CFArrayRef page = NULL;
        bool valid = nt_read_budget(r) && nt_read_ok(r, r.api->page(ref, key, i, take, &page)) &&
                     page && CFGetTypeID(page) == CFArrayGetTypeID() && CFArrayGetCount(page) == take;
        for (CFIndex j = 0; valid && j < take; ++j) {
            CFTypeRef item = CFArrayGetValueAtIndex(page, j);
            valid = nt_read_element(r, item);
            if (valid && CFArrayContainsValue(rows, CFRangeMake(0, CFArrayGetCount(rows)), item)) {
                valid = false;
                r.out->status = NT_CONFLICT;
            }
            if (valid) CFArrayAppendValue(rows, item);
        }
        if (page) CFRelease(page);
        if (!valid) {
            CFRelease(rows);
            return NULL;
        }
    }
    return rows;
}

static inline CFArrayRef nt_read_array(struct nt_reader r, AXUIElementRef ref, CFStringRef key, CFIndex limit)
{
    CFIndex count = 0;
    if (!nt_read_budget(r) || !nt_read_ok(r, r.api->count(ref, key, &count))) return NULL;
    return nt_read_rows(r, ref, key, count, limit);
}

// AppKit may publish the selected control as the strip value. This is
// evidence of selection only. Member window bindings remain independent.
static inline CFArrayRef nt_read_selection(struct nt_reader r, AXUIElementRef strip, bool *via_value)
{
    CFIndex count = 0;
    if (!nt_read_budget(r)) return NULL;
    AXError err = r.api->count(strip, kAXSelectedChildrenAttribute, &count);
    *via_value = err == kAXErrorAttributeUnsupported;
    if (!*via_value) {
        if (!nt_read_ok(r, err)) return NULL;
        return nt_read_rows(r, strip, kAXSelectedChildrenAttribute, count, 1);
    }
    if (!nt_read_budget(r)) return NULL;
    CFTypeRef value = NULL;
    bool valid = nt_read_ok(r, r.api->copy(strip, kAXValueAttribute, &value)) && nt_read_element(r, value);
    CFArrayRef result = valid ? CFArrayCreate(NULL, &value, 1, &kCFTypeArrayCallBacks) : NULL;
    if (value) CFRelease(value);
    return result;
}

static inline bool nt_read_owner(struct nt_reader r, AXUIElementRef ref, pid_t expected)
{
    pid_t pid = 0;
    if (!nt_read_element(r, ref) || !nt_read_budget(r) || !nt_read_ok(r, r.api->pid(ref, &pid))) return false;
    if (pid != expected) r.out->status = NT_STALE;
    return pid == expected;
}

static inline bool nt_read_window(struct nt_reader r, AXUIElementRef ref, struct nt_member member,
                                  bool selected)
{
    uint32_t wid = 0;
    if (!nt_read_owner(r, ref, member.app.pid) || !nt_read_budget(r) ||
        !nt_read_ok(r, r.api->wid(ref, &wid))) return false;
    if (wid != member.wid) {
        r.out->status = NT_STALE;
        return false;
    }
    bool matches;
    if (!nt_read_string(r, ref, kAXRoleAttribute, kAXWindowRole, &matches) || !matches ||
        !nt_read_string(r, ref, kAXSubroleAttribute, kAXStandardWindowSubrole, &matches) || !matches)
        return false;
    struct nt_server_facts facts = {0};
    if (!nt_read_budget(r) || !r.api->server(wid, &facts)) return false;
    if (facts.pid != member.app.pid) {
        r.out->status = NT_STALE;
        return false;
    }
    if (!facts.top_level || !facts.normal_level) return false;
    return selected ? facts.order == NT_ORDER_IN && facts.sid == r.out->scope.sid :
                      facts.order == NT_ORDER_OUT && !facts.sid;
}

// An AX tab's AXWindow is its containing window. Never derive a hidden WID
// from that attribute, tab position, title, ordered-out state or app identity.
static inline struct nt_observation nt_observe_tabs(const struct nt_observation_api *api,
                                                     const struct nt_observation_job *job)
{
    struct nt_observation out = { .status = NT_UNKNOWN };
    if (!job) return out;
    out.scope = job->scope;
    out.started_ns = job->started_ns;
    enum nt_result scope = nt_check_scope(job->scope, job->scope);
    if (scope != NT_UNCHANGED) { out.status = scope; return out; }
    if (!api || !api->element_type || !api->now || !api->copy || !api->count || !api->page ||
        !api->wid || !api->pid || !api->server || !nt_valid_member(job->selected) ||
        !nt_same_app(job->selected.app, job->group.app) || !job->group.serial) return out;
    if (job->count > NT_MAX_MEMBERS || job->revision == UINT64_MAX) {
        out.status = NT_CAPACITY;
        return out;
    }
    struct nt_reader r = { api, &out };
    struct nt_group group = { .id = job->group, .sid = job->scope.sid,
                              .revision = job->revision + 1, .selected = job->selected };
    CFArrayRef children = NULL, tabs = NULL, selection = NULL, check = NULL;
    AXUIElementRef strip = NULL;
    if (!nt_read_window(r, job->host, job->selected, true)) goto done;
    children = nt_read_array(r, job->host, kAXChildrenAttribute, NT_OBS_CHILDREN);
    if (!children) goto done;
    for (CFIndex i = 0; i < CFArrayGetCount(children); ++i) {
        AXUIElementRef child = (AXUIElementRef)CFArrayGetValueAtIndex(children, i);
        bool matches;
        if (!nt_read_string(r, child, kAXRoleAttribute, kAXTabGroupRole, &matches)) goto done;
        if (!matches) continue;
        if (strip) { out.status = NT_CONFLICT; goto done; }
        strip = child;
    }
    if (!strip || !nt_read_owner(r, strip, job->group.app.pid)) goto done;
    tabs = nt_read_array(r, strip, kAXTabsAttribute, NT_MAX_MEMBERS);
    if (!tabs) goto done;
    out.tabs = (unsigned)CFArrayGetCount(tabs);
    if (out.tabs != job->count || !job->bindings || !nt_read_element(r, job->strip) ||
        !CFEqual(job->strip, strip) || (out.tabs < 2 && !job->revision)) goto done;
    bool via_value = false, recheck_value = false;
    selection = nt_read_selection(r, strip, &via_value);
    if (!selection) goto done;
    for (unsigned i = 0; i < out.tabs; ++i) {
        AXUIElementRef tab = (AXUIElementRef)CFArrayGetValueAtIndex(tabs, i);
        if (!nt_read_owner(r, tab, job->group.app.pid)) goto done;
        const struct nt_tab_binding *binding = NULL;
        for (unsigned j = 0; j < job->count; ++j) {
            const struct nt_tab_binding *b = &job->bindings[j];
            if (!nt_read_element(r, b->control) || !CFEqual(b->control, tab)) continue;
            if (binding) { out.status = NT_CONFLICT; goto done; }
            binding = b;
        }
        if (!binding || !nt_valid_member(binding->member)) goto done;
        bool selected = CFEqual(tab, CFArrayGetValueAtIndex(selection, 0));
        if (!nt_same_app(binding->member.app, job->group.app) ||
            selected != nt_same_member(binding->member, job->selected)) {
            out.status = NT_STALE;
            goto done;
        }
        if (selected) {
            if (!nt_read_element(r, binding->window) || !CFEqual(binding->window, job->host)) goto done;
        } else if (!nt_read_window(r, binding->window, binding->member, false)) goto done;
        group.members[group.count++] = binding->member;
    }
    enum nt_result valid = nt_validate_group(&group);
    if (valid != NT_UNCHANGED) { out.status = valid; goto done; }
    check = nt_read_array(r, strip, kAXTabsAttribute, NT_MAX_MEMBERS);
    if (!check || !CFEqual(check, tabs)) goto done;
    CFRelease(check);
    check = nt_read_selection(r, strip, &recheck_value);
    if (!check || via_value != recheck_value || !CFEqual(check, selection)) goto done;
    CFRelease(check);
    check = nt_read_array(r, job->host, kAXChildrenAttribute, NT_OBS_CHILDREN);
    if (!check || !CFEqual(check, children) || !nt_read_window(r, job->host, job->selected, true)) goto done;
    out.status = NT_SELECTED;
done:
    if (check) CFRelease(check);
    if (selection) CFRelease(selection);
    if (tabs) CFRelease(tabs);
    if (children) CFRelease(children);
    out.finished_ns = api->now();
    if (!reconcile_before(out.finished_ns, out.started_ns, RECONCILE_BUDGET_NS)) out.status = NT_EXPIRED;
    if (out.status == NT_SELECTED) out.candidate = group;
    return out;
}

// Owner revalidates a compact set of current registrations for these bindings.
// This decision has no registration, placement, scheduling or focus effects.
static inline enum nt_result nt_observation_decide(const struct nt_observation *out, struct nt_scope live,
                                                   struct nt_snapshot current, const struct nt_member *registered,
                                                   unsigned count, uint64_t now_ns)
{
    if (!live.enabled) return NT_OFF;
    if (!out) return NT_UNKNOWN;
    if (out->status != NT_SELECTED) return out->status;
    if (!reconcile_before(out->finished_ns, out->started_ns, RECONCILE_BUDGET_NS) ||
        now_ns < out->finished_ns || !reconcile_before(now_ns, out->started_ns, RECONCILE_RESULT_AGE_NS))
        return NT_EXPIRED;
    const struct nt_group *g = &out->candidate;
    if (!registered || count != g->count || count > NT_MAX_MEMBERS) return NT_STALE;
    for (unsigned i = 0; i < count; ++i) {
        unsigned hits = 0;
        for (unsigned j = 0; j < count; ++j)
            if (nt_same_member(g->members[i], registered[j])) ++hits;
        if (hits != 1) return NT_STALE;
    }
    return nt_change(current, live, out->scope, g->revision - 1, g, NT_COMPLETE_SELECTED_IN);
}

#endif
