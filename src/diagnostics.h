#ifndef DIAGNOSTICS_H
#define DIAGNOSTICS_H
#include "misc/diagnostic_ring.h"
#include <time.h>
enum diag_profile { DIAG_OFF, DIAG_MINIMAL, DIAG_STANDARD, DIAG_TRACE };
enum diag_api { DIAG_CG_DISPLAYS=1, DIAG_SLS_DISPLAY_SPACES, DIAG_SLS_WINDOW_LIST,
                DIAG_SLS_WINDOW_QUERY, DIAG_SLS_WINDOW_ITERATOR, DIAG_AX_COPY, DIAG_AX_SET, DIAG_SUBSCRIPTION,
                DIAG_AX_ID, DIAG_AX_PID, DIAG_AX_SETTABLE, DIAG_AX_OBSERVE_ADD, DIAG_AX_OBSERVE_REMOVE,
                DIAG_RECONCILE_LIST, DIAG_RECONCILE_IDS, DIAG_RECONCILE_WORKER, DIAG_RECONCILE_REGISTER,
                DIAG_SLS_BOUNDS, DIAG_SLS_MEMBERSHIP, DIAG_SLS_ASSOCIATED, DIAG_SLS_OWNER,
                DIAG_SLS_WINDOW_PROPERTY, DIAG_SLS_WINDOW_DISPLAY, DIAG_SLS_RECT_DISPLAY, DIAG_TITLE_WORKER, DIAG_RECONCILE_PREPARE, DIAG_APPLICATION_OBSERVER_WORKER, DIAG_APPLICATION_RETIRE_WORKER, DIAG_WINDOW_CREATION_WORKER, DIAG_APPLICATION_INITIAL_WORKER, DIAG_LAYOUT_EFFECT_WORKER };
struct diag_span { uint64_t wall, cpu; };
static unsigned diag_profile;
static _Thread_local bool diag_owner, diag_own_request;
static uint64_t diag_revision, diag_epoch;
static struct diag_ring diag_history, diag_management_history;
static unsigned diag_current_event;
// Startup window enumeration runs on the main thread before owner activation.
static _Thread_local bool diag_management_startup;
static uint64_t diag_title_events_aggregated, diag_title_workers_aggregated;
static struct diag_incident diag_incident;
static char diag_session[33];
static uint64_t diag_suppressed_incidents;
static bool diag_timer_pending;
static uint64_t diag_tick_skipped;
static inline unsigned diag_level(void) { return __atomic_load_n(&diag_profile,__ATOMIC_RELAXED); }
static inline uint64_t diag_clock(clockid_t clock)
{
    struct timespec t;
    return clock_gettime(clock,&t)==0 ? (uint64_t)t.tv_sec*UINT64_C(1000000000)+(uint64_t)t.tv_nsec : 0;
}
static inline uint64_t diag_now(void) { return diag_clock(CLOCK_MONOTONIC); }
// Only the owner (or startup before dispatch) writes the profile.
static inline void diag_set_level(unsigned level)
{
    if (diag_incident.active) diag_incident_profile(&diag_incident,diag_now(),diag_level(),level);
    __atomic_store_n(&diag_profile,level,__ATOMIC_RELAXED);
}
static inline uint64_t diag_elapsed(uint64_t a,uint64_t b) { return a && b>=a ? b-a : 0; }
static void diag_record(unsigned kind,unsigned code,uint64_t wall,uint64_t cpu,uint64_t wait,unsigned depth,int result)
{
    if (diag_level() == DIAG_OFF) return;
    struct diag_record row={.ns=diag_now(),.revision=diag_revision,.wall_ns=wall,.cpu_ns=cpu,
        .wait_ns=wait,.kind=kind,.code=code,.depth=depth,.result=result};
    row=diag_ring_append(&diag_history,row);
    diag_incident_append(&diag_incident,row);
}
static inline void diag_record_management(uint32_t wid,uint64_t token,unsigned old_origin,
    unsigned new_origin,unsigned old_reasons,unsigned reasons,unsigned source)
{
    if ((!diag_owner && !diag_management_startup) || !diag_level()) return;
    struct diag_record row={.ns=diag_now(),.revision=diag_revision,.kind=DIAG_MANAGEMENT,
        .code=source,.window_id=wid,.window_token=token,.old_origin=old_origin,
        .new_origin=new_origin,.old_reasons=old_reasons,.reasons=reasons,
        .source=source,.trigger=diag_current_event};
    diag_ring_append(&diag_management_history,row);
    row=diag_ring_append(&diag_history,row);
    diag_incident_append(&diag_incident,row);
}
static inline struct diag_span diag_span_begin(void)
{
    if (!diag_owner || diag_level()<DIAG_STANDARD) return (struct diag_span){0};
    return (struct diag_span){diag_now(),diag_clock(CLOCK_THREAD_CPUTIME_ID)};
}
static inline void diag_span_end(struct diag_span s,unsigned code,int result)
{
    if (s.wall) diag_record(DIAG_API,code,diag_elapsed(s.wall,diag_now()),
        diag_elapsed(s.cpu,diag_clock(CLOCK_THREAD_CPUTIME_ID)),0,0,result);
}
// Value-only owner accounting. A successful API call cannot prove delivery.
struct diag_subscription {
    unsigned long long updates, rejected, incomplete;
    bool all_windows, submitted, attempted_804, attempted_808;
    int collected, request_error, error_804, error_808;
};
static struct diag_subscription diag_subscription;
static unsigned long long rule_placement_withheld;

// Only mouse state labels refer to immutable string literals.
struct diag_status {
    struct diag_subscription subscription;
    unsigned long long border_send_failures, rule_placement_withheld;
    char session[sizeof diag_session];
    int daemon_pid;
    unsigned long long space_gestures_submitted;
    unsigned long long space_gestures_confirmed;
    unsigned long long space_gestures_expired;
    unsigned long long space_gestures_refused;
    unsigned long long mc_exit_unconfirmed;
    unsigned long long mc_recovered_exits;
    unsigned profile;
    const char * mouse_tap_state;
    unsigned mouse_tap_mask;
    unsigned mouse_tap_failures;
    unsigned long long mouse_tap_retry_at_ns;
    unsigned long long mouse_tap_retry_refusals;
    unsigned long long mouse_tap_stale_samples;
    unsigned long long revision;
    unsigned long long epoch;
    unsigned long long sequence;
    unsigned long long overwritten;
    unsigned long long incident;
    bool incident_complete;
    unsigned long long suppressed_incidents;
    unsigned long long queue_high_water;
    unsigned long long rejected_motion;
    unsigned long long rejected_ipc;
    unsigned long long coalesced_motion;
    unsigned long long critical_overflow;
    bool overload_history_available;
    uint64_t overload_history;
    unsigned long long diagnostic_tick_skipped;
    unsigned long long reconciliation_submitted;
    unsigned long long reconciliation_completed;
    unsigned long long reconciliation_stale;
    unsigned long long reconciliation_deadline;
    unsigned long long reconciliation_errors;
    unsigned long long reconciliation_partial;
    unsigned long long reconciliation_registration_attempts;
    unsigned long long reconciliation_registration_prepared;
    unsigned long long reconciliation_registration_prepare_failed;
    unsigned long long reconciliation_registration_prepare_stale;
    unsigned long long reconciliation_registered;
    unsigned long long reconciliation_registration_failed;
    unsigned long long reconciliation_ordinary_deferred;
    unsigned long long title_observations_submitted;
    unsigned long long title_observations_completed;
    unsigned long long title_observations_applied;
    unsigned long long title_observations_superseded;
    unsigned long long title_observations_expired;
    unsigned long long title_observations_failed;
    unsigned long long title_observations_gone;
    unsigned long long title_observations_allocation_failed;
    unsigned long long application_observers_submitted;
    unsigned long long application_observers_completed;
    unsigned long long application_observers_admitted;
    unsigned long long application_observers_failed;
    unsigned long long application_observers_stale;
    unsigned long long application_observers_deferred;
    unsigned long long application_observers_retire_submitted;
    unsigned long long application_observers_retire_completed;
    unsigned long long application_observers_retire_inline;
    unsigned long long initial_discovery_submitted;
    unsigned long long initial_discovery_completed;
    unsigned long long initial_discovery_applied;
    unsigned long long initial_discovery_fallback;
    unsigned long long initial_discovery_windows;
    unsigned long long initial_discovery_collection_failed;
    unsigned long long initial_discovery_stale;
    unsigned long long initial_discovery_inventory_mismatch;
    unsigned long long window_creation_submitted;
    unsigned long long window_creation_completed;
    unsigned long long window_creation_applied;
    unsigned long long window_creation_fallback;
    unsigned long long window_creation_discarded;
    unsigned long long window_creation_inline;
    unsigned long long window_creation_registration_failed;
    unsigned long long window_creation_collection_failed;
    unsigned long long window_creation_revision_stale;
    unsigned long long window_creation_context_stale;
    unsigned long long window_creation_identity_failed;
    unsigned long long window_creation_identity_inline;
    unsigned long long layout_effects_submitted;
    unsigned long long layout_effects_completed;
    unsigned long long layout_effects_stale;
    unsigned long long layout_effects_matched;
    unsigned long long layout_effects_diverged;
    unsigned long long layout_effects_unobservable;
    unsigned long long layout_effects_write_errors;
    int qualification_recovery_pid;
    unsigned long long qualification_recovery_generation;
    unsigned long long qualification_recovery_sid;
    unsigned long long qualification_recovery_armed_ns;
    unsigned qualification_recovery_suppressed_id;
    unsigned qualification_recovery_suppressed_count;
    unsigned long long qualification_recovery_suppressed_ns;
    unsigned qualification_recovery_recovered_id;
    unsigned long long qualification_recovery_recovered_ns;
    unsigned long long qualification_recovery_retired_ns;
};
static void diag_status_capture(struct diag_status *status);
static void diag_status_write(FILE *rsp, const struct diag_status *status);
struct diag_history_reply {
    char session[sizeof diag_session];
    bool management, resume;
    uint64_t after, title_events, title_workers;
    struct diag_page page;
    struct diag_record rows[];
};
static void diag_history_capture(struct diag_history_reply *reply);
static void diag_history_write(FILE *rsp, const struct diag_history_reply *reply);
enum diag_report_kind { DIAG_REPORT_CHECK, DIAG_REPORT_REGISTRATION, DIAG_REPORT_INCIDENT };
struct diag_report;
static struct diag_report *diag_report_allocate(enum diag_report_kind kind);
static void diag_report_capture(struct diag_report *report);
static void diag_report_write(FILE *rsp, const struct diag_report *report);
struct diag_snapshot;
static struct diag_snapshot *diag_snapshot_allocate(void);
static void diag_capture(struct diag_snapshot *s);
static void diag_snapshot_write(FILE *rsp, const struct diag_snapshot *s);
static void diag_command(FILE *rsp,char *message);
static void diag_periodic(void);
static void diag_trigger(unsigned type);
static bool diag_mark(void);
static void diag_init(void);
static inline AXError diag_ax_copy(AXUIElementRef ref, CFStringRef attr, CFTypeRef *value)
{
    struct diag_span s=diag_span_begin();
    AXError e=AXUIElementCopyAttributeValue(ref,attr,value);
    diag_span_end(s,DIAG_AX_COPY,e);
    return e;
}
static inline AXError diag_ax_set(AXUIElementRef ref, CFStringRef attr, CFTypeRef value)
{
    struct diag_span s=diag_span_begin();
    AXError e=AXUIElementSetAttributeValue(ref,attr,value);
    diag_span_end(s,DIAG_AX_SET,e);
    return e;
}
// Interpose only within the unity translation unit, after system declarations.
// The wrapper bodies precede these macros, so each invokes the actual API.
static inline AXError diag_ax_id(AXUIElementRef ref,uint32_t *id)
{
    struct diag_span s=diag_span_begin();
    AXError e=_AXUIElementGetWindow(ref,id);
    diag_span_end(s,DIAG_AX_ID,e);
    return e;
}
static inline AXError diag_ax_pid(AXUIElementRef ref,pid_t *pid)
{
    struct diag_span s=diag_span_begin();
    AXError e=AXUIElementGetPid(ref,pid);
    diag_span_end(s,DIAG_AX_PID,e);
    return e;
}
static inline AXError diag_ax_settable(AXUIElementRef ref,CFStringRef attr,Boolean *value)
{
    struct diag_span s=diag_span_begin();
    AXError e=AXUIElementIsAttributeSettable(ref,attr,value);
    diag_span_end(s,DIAG_AX_SETTABLE,e);
    return e;
}
static inline AXError diag_ax_observe_add(AXObserverRef observer,AXUIElementRef ref,CFStringRef notification,void *context)
{
    struct diag_span s=diag_span_begin();
    AXError e=AXObserverAddNotification(observer,ref,notification,context);
    diag_span_end(s,DIAG_AX_OBSERVE_ADD,e);
    return e;
}
static inline AXError diag_ax_observe_remove(AXObserverRef observer,AXUIElementRef ref,CFStringRef notification)
{
    struct diag_span s=diag_span_begin();
    AXError e=AXObserverRemoveNotification(observer,ref,notification);
    diag_span_end(s,DIAG_AX_OBSERVE_REMOVE,e);
    return e;
}
#define AXUIElementCopyAttributeValue diag_ax_copy
#define AXUIElementSetAttributeValue diag_ax_set
#define _AXUIElementGetWindow diag_ax_id
#define AXUIElementGetPid diag_ax_pid
#define AXUIElementIsAttributeSettable diag_ax_settable
#define AXObserverAddNotification diag_ax_observe_add
#define AXObserverRemoveNotification diag_ax_observe_remove
static inline CGError diag_sls_bounds(int cid,uint32_t wid,CGRect *frame)
{
    struct diag_span s=diag_span_begin();
    CGError value_result=SLSGetWindowBounds(cid,wid,frame);
    diag_span_end(s,DIAG_SLS_BOUNDS,value_result);
    return value_result;
}
static inline CFArrayRef diag_sls_membership(int cid,int selector,CFArrayRef list)
{
    struct diag_span s=diag_span_begin();
    CFArrayRef value_result=SLSCopySpacesForWindows(cid,selector,list);
    diag_span_end(s,DIAG_SLS_MEMBERSHIP,value_result?0:1);
    return value_result;
}
static inline CFArrayRef diag_sls_associated(int cid,uint32_t wid)
{
    struct diag_span s=diag_span_begin();
    CFArrayRef value_result=SLSCopyAssociatedWindows(cid,wid);
    diag_span_end(s,DIAG_SLS_ASSOCIATED,value_result?0:1);
    return value_result;
}
static inline CGError diag_sls_owner(int cid,uint32_t wid,int *owner)
{
    struct diag_span s=diag_span_begin();
    CGError value_result=SLSGetWindowOwner(cid,wid,owner);
    diag_span_end(s,DIAG_SLS_OWNER,value_result);
    return value_result;
}
static inline CGError diag_sls_property(int cid,uint32_t wid,CFStringRef property,CFTypeRef *value)
{
    struct diag_span s=diag_span_begin();
    CGError value_result=SLSCopyWindowProperty(cid,wid,property,value);
    diag_span_end(s,DIAG_SLS_WINDOW_PROPERTY,value_result);
    return value_result;
}
static inline CFStringRef diag_sls_window_display(int cid,uint32_t wid)
{
    struct diag_span s=diag_span_begin();
    CFStringRef value_result=SLSCopyManagedDisplayForWindow(cid,wid);
    diag_span_end(s,DIAG_SLS_WINDOW_DISPLAY,value_result?0:1);
    return value_result;
}
static inline CFStringRef diag_sls_rect_display(int cid,CGRect rect)
{
    struct diag_span s=diag_span_begin();
    CFStringRef value_result=SLSCopyBestManagedDisplayForRect(cid,rect);
    diag_span_end(s,DIAG_SLS_RECT_DISPLAY,value_result?0:1);
    return value_result;
}
#define SLSGetWindowBounds diag_sls_bounds
#define SLSCopySpacesForWindows diag_sls_membership
#define SLSCopyAssociatedWindows diag_sls_associated
#define SLSGetWindowOwner diag_sls_owner
#define SLSCopyWindowProperty diag_sls_property
#define SLSCopyManagedDisplayForWindow diag_sls_window_display
#define SLSCopyBestManagedDisplayForRect diag_sls_rect_display
#endif
