extern struct event_loop g_event_loop;
extern struct process_manager g_process_manager;
extern struct display_manager g_display_manager;
extern struct space_manager g_space_manager;
extern struct window_manager g_window_manager;
extern struct mouse_state g_mouse_state;
static void mouse_cancel_gesture(struct mouse_state *state);

// A preview is a provisional gesture. Aborting it must also disable the
// mouse resize action so subsequent drag events cannot fall through to AX
// resizing before the physical mouse button is released.
static void mouse_abort_bsp_preview_gesture(struct mouse_state *state)
{
    if (!state->preview_resize_active) return;
    bsp_resize_preview_cancel();
    state->preview_resize_active = false;
    state->current_action = MOUSE_MODE_NONE;
    state->window = NULL;
    state->live_resized = false;
    state->resize_applied = false;
}

// Live BSP resize owns all tiles in the dragged window's view, not just the
// grabbed tile. AX moved/resized notifications for neighbors must not launch
// competing layout flushes while the gesture is in progress.
static bool mouse_live_resize_controls_view(struct view *candidate)
{
    if (!candidate || !g_mouse_state.window ||
        g_mouse_state.preview_resize_active ||
        !g_mouse_state.bsp_live_resize ||
        g_mouse_state.current_action != MOUSE_MODE_RESIZE) return false;
    struct view *active = window_manager_find_managed_window(&g_window_manager, g_mouse_state.window);
    return active && active == candidate && active->layout == VIEW_BSP;
}
extern enum mission_control_mode g_mission_control_mode;

// Mission Control can report "exit" before WindowServer finishes moving
// windows between managed Spaces. Retrying reconciliation on the event-loop
// thread closes that race without polling or retile work during Mission Control.
// A new Mission Control session invalidates callbacks from an earlier one.
static uint32_t g_mission_control_reconcile_generation;
static uint64_t g_reconcile_metadata_revision;
#include "misc/creation_revision.h"
static struct creation_title_history creation_titles;

static bool mission_control_mode_needs_space_reconcile(enum mission_control_mode mode)
{
    return mode == MISSION_CONTROL_MODE_SHOW ||
           mode == MISSION_CONTROL_MODE_SHOW_ALL_WINDOWS;
}

static bool mission_control_reconcile_retry_allowed(uint32_t scheduled_generation,
                                                    uint32_t current_generation,
                                                    bool mission_control_active)
{
    return scheduled_generation == current_generation && !mission_control_active;
}

static void mission_control_schedule_space_reconcile(uint32_t generation)
{
    // The immediate exit pass may observe stale Space membership. Bound the
    // follow-up checks to 1.2s, using the normal event loop for all AX work.
    static const int delays_ms[] = { 150, 450, 1200 };
    for (int i = 0; i < (int)array_count(delays_ms); ++i) {
        int delay = delays_ms[i];
        int pass = i + 1;
        debug("MC_TRACE schedule generation=%u pass=%d delay_ms=%d\n", generation, pass, delay);
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW,
                                     (int64_t)delay * NSEC_PER_MSEC),
                       dispatch_get_main_queue(), ^{
            event_loop_post(&g_event_loop, MISSION_CONTROL_RECONCILE,
                            (void *)(uintptr_t)generation, pass);
        });
    }
}
extern int g_connection;
extern void *g_workspace_context;
extern int g_layer_normal_window_level;
extern int g_layer_below_window_level;
void window_reconciliation_tick(void);
static bool window_reconciliation_activate(struct application *app);
volatile bool __pending_window_focus;
volatile bool __pending_gesture;
static uint64_t horizontal_swipe_ns;
volatile uint64_t __last_gesture_time;
volatile uint64_t __last_cmd_tab_time;

// Keep the usual notification update allocation-free, but grow rather than
// overflow its stack buffer if more windows are ever tracked.
static bool window_notification_append(uint32_t **list, int *count, int *capacity,
                                       bool *heap_allocated, uint32_t window_id)
{
    if (*count >= *capacity) {
        // Do not overflow a signed int when doubling the capacity.
        if (*capacity > 0x3fffffff) return false;
        int new_capacity = *capacity * 2;
        size_t bytes = (size_t) new_capacity * sizeof(uint32_t);
        uint32_t *expanded = *heap_allocated ? realloc(*list, bytes) : malloc(bytes);
        if (!expanded) return false;

        if (!*heap_allocated) memcpy(expanded, *list, (size_t) *count * sizeof(uint32_t));
        *list = expanded;
        *capacity = new_capacity;
        *heap_allocated = true;
    }

    (*list)[(*count)++] = window_id;
    return true;
}

static void update_window_notifications(void)
{
    int window_count = 0;
    uint32_t local_window_list[1024] = {0};
    uint32_t *window_list = local_window_list;
    int window_capacity = (int) array_count(local_window_list);
    bool heap_allocated = false;
    bool complete = true;

    bool all_windows = workspace_is_macos_sequoia() || workspace_is_macos_tahoe() || workspace_is_macos_goldengate();
    if (all_windows) {
        // NOTE(asmvik): Subscribe to all windows because of window_destroyed (and ordered) notifications
        table_for (struct window *window, g_window_manager.window, {
            if (complete && !window_notification_append(&window_list, &window_count,
                                                         &window_capacity, &heap_allocated, window->id)) {
                complete = false;
            }
        })
    } else {
        // NOTE(asmvik): Subscribe to windows that have a feedback_border because of window_ordered notifications
        table_for (struct window_node *node, g_window_manager.insert_feedback, {
            if (complete && !window_notification_append(&window_list, &window_count,
                                                         &window_capacity, &heap_allocated, node->window_order[0])) {
                complete = false;
            }
        })
    }

    if (diag_subscription.updates < UINT64_MAX) ++diag_subscription.updates;
    diag_subscription.all_windows = all_windows;
    diag_subscription.collected = window_count;
    diag_subscription.submitted = complete;
    // Do not subscribe with a truncated list after allocation failure.
    if (complete) {
        struct diag_span diagnostic_span=diag_span_begin();
        CGError err = SLSRequestNotificationsForWindows(g_connection, window_list, window_count);
        diag_span_end(diagnostic_span,DIAG_SUBSCRIPTION,err);
        diag_subscription.request_error = err;
        if (err && diag_subscription.rejected < UINT64_MAX) ++diag_subscription.rejected;
        if (err != kCGErrorSuccess) {
            fprintf(stderr, "yabai: window notification subscription failed (count=%d, error=%d)\n",
                    window_count, (int)err);
        }

        // The private API reportedly rejects 1024+ windows on some versions;
        // the actual limit is unverified. Report the risk without silently
        // dropping windows or changing subscription semantics.
        static bool warned_large_subscription = false;
        if (window_count >= 1024 && !warned_large_subscription) {
            fprintf(stderr, "yabai: window notification subscription for %d windows is unverified; check event delivery\n",
                    window_count);
            warned_large_subscription = true;
        } else if (window_count < 1024) {
            warned_large_subscription = false;
        }
    } else {
        if (diag_subscription.incomplete < UINT64_MAX) ++diag_subscription.incomplete;
        fprintf(stderr, "yabai: unable to allocate window-notification list\n");
    }

    if (heap_allocated) free(window_list);
}

// Recover a missing/stale display or Space notification only when live
// menu-bar display, visible Space and actual front-window identity agree.
// Use the normal event handlers so layout, signals and epoch remain coherent.
static bool focus_reconcile_pending;
static void focus_reconcile_window(struct window *window)
{
    if(focus_reconcile_pending || g_mission_control_mode ||
       !window->is_eligible || window_check_flag(window,WINDOW_MINIMIZE)) return;
    uint32_t did=window_display_id(window->id);
    if(!did) return;
    uint64_t sid=display_space_id(did);
    if(!sid || (did==g_display_manager.current_display_id && sid==g_space_manager.current_space_id)) return;
    if(display_manager_active_display_id()!=did || space_display_id(sid)!=did ||
       window_single_space(window->id)!=sid || !space_is_visible(sid) ||
       !application_is_frontmost(window->application) ||
       application_focused_window(window->application)!=window->id) return;
    focus_reconcile_pending=true;
    event_loop_post(&g_event_loop,did==g_display_manager.current_display_id?SPACE_CHANGED:DISPLAY_CHANGED,NULL,0);
}

static void window_did_receive_focus(struct window_manager *wm, struct mouse_state *ms, struct window *window)
{
    struct window *focused_window = window_manager_find_window(wm, wm->focused_window_id);
    if (focused_window && focused_window != window) {
        uint64_t prior_sid = window_space(focused_window->id);
        if (prior_sid && prior_sid == window_space(window->id))
            window_manager_set_window_opacity(wm, focused_window, g_window_manager.normal_window_opacity);
    }

    window_manager_set_window_opacity(wm, window, wm->active_window_opacity);

    if (wm->focused_window_id != window->id) {
        // Do not warp the cursor for transient PiP, dialog, or other ineligible focus.
        // Both ends of a genuine window focus transition must be eligible.
        bool entering_eligible = window->is_eligible;
        bool leaving_eligible = !focused_window || focused_window->is_eligible;
        if (ms->ffm_window_id != window->id && entering_eligible && leaving_eligible) {
            window_manager_center_mouse(wm, window);
        }

        wm->last_window_id = wm->focused_window_id;
    }

    wm->focused_window_id = window->id;
    wm->focused_window_psn = window->application->psn;
    ms->ffm_window_id = 0;
    focus_reconcile_window(window);

    struct view *view = window_manager_find_managed_window(&g_window_manager, window);
    if (!view) return;

    struct window_node *node = view_find_window_node(view, window->id);
    if (!node || node->window_count <= 1) return;

    for (int i = 0; i < node->window_count; ++i) {
        if (node->window_order[i] != window->id) continue;

        memmove(node->window_order + 1, node->window_order, sizeof(uint32_t) * i);
        node->window_order[0] = window->id;
        if (i > 0) insert_feedback_rekey(node);

        break;
    }
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-parameter"
// The owner issues exclusively detached observer jobs; a retained process
// witnesses the incarnation. Workers never access registered model objects.
#define APPLICATION_OBSERVER_CAP 64
#define APPLICATION_INITIAL_CAP 16
#include "misc/reconcile_observation.h"
struct application_initial_window {
    AXUIElementRef ref;
    uint32_t id;
    struct window_ax_observation observation;
};
struct application_observer_job {
    struct process *process;
    struct application *application;
    uint64_t started,wall,cpu;
    bool ready;
    bool initial_requested,initial_complete;
    uint64_t initial_started,initial_wall,initial_cpu,initial_revision,initial_epoch;
    unsigned initial_count;
    struct application_initial_window initial[APPLICATION_INITIAL_CAP];
};
static struct application_observer_job *application_observer_pending[APPLICATION_OBSERVER_CAP];
static dispatch_queue_t application_observer_worker,application_retire_worker;
static unsigned application_retire_pending;
#include "misc/qualification_recovery.h"
static struct qualification_recovery_state qualification_recovery;
struct application_retire_result {
    pid_t pid;
    uint64_t generation,wall,cpu;
};
static uint64_t application_observer_submitted,application_observer_completed,
    application_observer_admitted,application_observer_failed,application_observer_stale,
    application_observer_deferred,application_retire_submitted,application_retire_completed,
    application_retire_inline;
static uint64_t application_initial_submitted,application_initial_completed,
    application_initial_applied,application_initial_fallback,application_initial_windows,
    application_initial_collection_failed,application_initial_stale,application_initial_inventory_mismatch;
static bool creation_server_owner(uint32_t id,pid_t expected);
static uint32_t *window_manager_existing_application_window_list(struct application *application,int *window_count);

static void application_initial_dispose(struct application_observer_job *job)
{
    for(unsigned i=0;i<job->initial_count;++i) {
        window_ax_observation_dispose(&job->initial[i].observation);
        CFRelease(job->initial[i].ref);
    }
    job->initial_count=0;
}

static void application_initial_observe(struct application_observer_job *job)
{
    uint64_t started=diag_now(),cpu=diag_clock(CLOCK_THREAD_CPUTIME_ID);
    AXUIElementRef app=NULL;
    CFArrayRef list=NULL;
    CFIndex count=0;
    if(__atomic_load_n(&job->process->terminated,__ATOMIC_ACQUIRE) ||
       !reconcile_before(started,job->initial_started,RECONCILE_BUDGET_NS)) goto done;
    // Do not mutate the observer-owned AX element's timeout.
    app=AXUIElementCreateApplication(job->application->pid);
    if(!app || AXUIElementSetMessagingTimeout(app,.15f)!=kAXErrorSuccess ||
       AXUIElementGetAttributeValueCount(app,kAXWindowsAttribute,&count)!=kAXErrorSuccess ||
       count<1 || count>APPLICATION_INITIAL_CAP ||
       !reconcile_before(diag_now(),job->initial_started,RECONCILE_BUDGET_NS)) goto done;
    if(AXUIElementCopyAttributeValues(app,kAXWindowsAttribute,0,count,&list)!=kAXErrorSuccess ||
       !list || CFGetTypeID(list)!=CFArrayGetTypeID() || CFArrayGetCount(list)!=count) goto done;
    for(CFIndex i=0;i<count;++i) {
        if(!reconcile_before(diag_now(),job->initial_started,RECONCILE_BUDGET_NS) ||
           __atomic_load_n(&job->process->terminated,__ATOMIC_ACQUIRE)) goto done;
        AXUIElementRef ref=(AXUIElementRef)CFArrayGetValueAtIndex(list,i);
        uint32_t id=0;
        if(!ref || CFGetTypeID(ref)!=AXUIElementGetTypeID() ||
           _AXUIElementGetWindow(ref,&id)!=kAXErrorSuccess || !id) goto done;
        for(unsigned j=0;j<job->initial_count;++j) if(job->initial[j].id==id) goto done;
        struct application_initial_window *w=&job->initial[job->initial_count++];
        w->ref=(AXUIElementRef)CFRetain(ref); w->id=id;
        if(!window_ax_observation_collect(ref,job->application->ref,id,job->application->pid,
            job->initial_started,&w->observation)) goto done;
    }
    // A partial list is never admitted as a complete initial inventory.
    job->initial_complete=reconcile_before(diag_now(),job->initial_started,RECONCILE_BUDGET_NS);
done:
    if(list) CFRelease(list);
    if(app) CFRelease(app);
    job->initial_wall=diag_elapsed(started,diag_now());
    job->initial_cpu=diag_elapsed(cpu,diag_clock(CLOCK_THREAD_CPUTIME_ID));
    event_loop_post(&g_event_loop,APPLICATION_OBSERVER_RESULT,job,0);
}

static bool application_initial_accept(struct application_observer_job *job)
{
    struct application *app=job->application;
    if(!job->initial_complete) {
        ++application_initial_collection_failed; return false;
    }
    // The completion dispatch itself increments the global revision once.
    if(g_reconcile_metadata_revision-job->initial_revision!=1 ||
       job->initial_epoch!=diag_epoch || g_mission_control_mode ||
       app->is_hidden || buf_len(g_window_manager.rules) ||
       (!job->process->present_at_startup && g_window_manager.window_origin_mode!=WINDOW_ORIGIN_DEFAULT) ||
       !reconcile_before(diag_now(),job->initial_started,RECONCILE_RESULT_AGE_NS)) {
        ++application_initial_stale; return false;
    }
    int count=0;
    uint32_t *ids=window_manager_existing_application_window_list(app,&count);
    // Inventory and per-window ownership checks can each cross the deadline.
    if(!reconcile_before(diag_now(),job->initial_started,RECONCILE_RESULT_AGE_NS)) {
        ++application_initial_stale; return false;
    }
    if(!ids || count!=(int)job->initial_count) {
        ++application_initial_inventory_mismatch; return false;
    }
    for(unsigned i=0;i<job->initial_count;++i) {
        uint32_t id=job->initial[i].id;
        unsigned hits=0;
        for(int j=0;j<count;++j) if(ids[j]==id) ++hits;
        if(hits!=1 || window_manager_find_window(&g_window_manager,id) ||
           !creation_server_owner(id,app->pid)) {
            ++application_initial_inventory_mismatch; return false;
        }
        if(!reconcile_before(diag_now(),job->initial_started,RECONCILE_RESULT_AGE_NS)) {
            ++application_initial_stale; return false;
        }
    }
    return true;
}


static void r1_application_rejected(struct application *app)
{
    struct r1_key key={app->pid,0,app->reconcile_generation};
    r1_note(&registration_recovery,key,0,diag_now(),R1_APP_REJECTED,
        app->observer_create_status,app->observer_success_mask);
    for(unsigned i=0;i<array_count(ax_application_notification);++i)
        if((app->observer_attempted_mask & (1u<<i)) &&
           !(app->observer_success_mask & (1u<<i)))
            r1_note(&registration_recovery,key,0,diag_now(),R1_APP_NOTIFY_ERROR,
                app->observer_notification_status[i],i);
}
static void application_launch_retry(struct process *process)
{
    if(__atomic_exchange_n(&process->observer_retry_pending,true,__ATOMIC_ACQ_REL)) return;
    process_retain(process);
    unsigned attempt=process->observer_retry_attempts;
    if(attempt<UINT_MAX) ++process->observer_retry_attempts;
    uint64_t delay=attempt>=10?R1_MAX_DELAY:UINT64_C(100000000)<<attempt;
    if(delay>R1_MAX_DELAY) delay=R1_MAX_DELAY;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)delay),dispatch_get_main_queue(), ^{
        __atomic_store_n(&process->observer_retry_pending,false,__ATOMIC_RELEASE);
        if (!__atomic_load_n(&process->terminated,__ATOMIC_ACQUIRE))
            event_loop_post(&g_event_loop,APPLICATION_LAUNCHED,process,0);
        process_destroy(process);
    });
}

static void application_retire(struct application *application)
{
    application_detach_observer(application);
    if (!application_retire_worker)
        application_retire_worker=dispatch_queue_create("yabai.application.retire",DISPATCH_QUEUE_SERIAL);
    struct application_retire_result *timing=application_retire_worker &&
        application_retire_pending<APPLICATION_OBSERVER_CAP?calloc(1,sizeof(*timing)):NULL;
    if (!timing) {
        ++application_retire_inline;
        application_dispose_observer(application);
        application_destroy(application);
        return;
    }
    timing->pid=application->pid;
    timing->generation=application->reconcile_generation;
    ++application_retire_pending;
    ++application_retire_submitted;
    dispatch_async(application_retire_worker,^{
        uint64_t started=diag_now(),cpu=diag_clock(CLOCK_THREAD_CPUTIME_ID);
        application_dispose_observer(application);
        application_destroy(application);
        timing->wall=diag_elapsed(started,diag_now());
        timing->cpu=diag_elapsed(cpu,diag_clock(CLOCK_THREAD_CPUTIME_ID));
        event_loop_post(&g_event_loop,APPLICATION_OBSERVER_RETIRED,timing,0);
    });
}

static EVENT_HANDLER(APPLICATION_OBSERVER_RETIRED)
{
    struct application_retire_result *timing=context;
    assert(application_retire_pending && timing);
    --application_retire_pending;
    ++application_retire_completed;
    qualification_recovery_record_retired(&qualification_recovery,timing->pid,timing->generation,diag_now());
    if(diag_level()) diag_record(DIAG_API,DIAG_APPLICATION_RETIRE_WORKER,timing->wall,timing->cpu,0,0,0);
    free(timing);
}

static void application_admit(struct process *process,struct application *application,
    struct application_observer_job *job);

static void application_observer_submit(struct process *process)
{
    unsigned slot=APPLICATION_OBSERVER_CAP;
    for(unsigned i=0;i<APPLICATION_OBSERVER_CAP;++i) {
        if(application_observer_pending[i] && application_observer_pending[i]->process==process) return;
        if(!application_observer_pending[i] && slot==APPLICATION_OBSERVER_CAP) slot=i;
    }
    if(!application_observer_worker)
        application_observer_worker=dispatch_queue_create("yabai.application.observe",DISPATCH_QUEUE_SERIAL);
    struct application_observer_job *job=slot<APPLICATION_OBSERVER_CAP && application_observer_worker?calloc(1,sizeof(*job)):NULL;
    if(!job) {
        ++application_observer_deferred;
        application_launch_retry(process);
        return;
    }
    process_retain(process);
    job->process=process;
    job->application=application_create(process);
    job->started=diag_now();
    application_observer_pending[slot]=job;
    ++application_observer_submitted;
    dispatch_async(application_observer_worker,^{
        uint64_t started=diag_now(),cpu=diag_clock(CLOCK_THREAD_CPUTIME_ID);
        if(!__atomic_load_n(&job->process->terminated,__ATOMIC_ACQUIRE))
            job->ready=application_prepare_observer(job->application);
        if(!job->ready) application_dispose_observer(job->application);
        job->wall=diag_elapsed(started,diag_now());
        job->cpu=diag_elapsed(cpu,diag_clock(CLOCK_THREAD_CPUTIME_ID));
        event_loop_post(&g_event_loop,APPLICATION_OBSERVER_RESULT,job,0);
    });
}

static EVENT_HANDLER(APPLICATION_OBSERVER_RESULT)
{
    struct application_observer_job *job=context;
    struct process *process=job->process;
    struct application *application=job->application;
    unsigned slot=APPLICATION_OBSERVER_CAP;
    for(unsigned i=0;i<APPLICATION_OBSERVER_CAP;++i)
        if(application_observer_pending[i]==job) { slot=i; break; }
    if(slot==APPLICATION_OBSERVER_CAP) abort();
    bool current=!__atomic_load_n(&process->terminated,__ATOMIC_ACQUIRE) &&
        !window_manager_find_application(&g_window_manager,process->pid) &&
        psn_equals(&process->psn,&application->psn) && process->pid==application->pid;
    if(!job->initial_requested) {
        if(diag_level()) diag_record(DIAG_API,DIAG_APPLICATION_OBSERVER_WORKER,job->wall,job->cpu,
            diag_elapsed(job->started,diag_now()),0,!current?2:job->ready?0:1);
        if(current && job->ready && !application_is_hidden(application) &&
           !buf_len(g_window_manager.rules) &&
           (process->present_at_startup || g_window_manager.window_origin_mode==WINDOW_ORIGIN_DEFAULT) &&
           !g_mission_control_mode) {
            job->initial_requested=true;
            job->initial_started=diag_now();
            job->initial_revision=g_reconcile_metadata_revision;
            job->initial_epoch=diag_epoch;
            ++application_initial_submitted;
            dispatch_async(application_observer_worker,^{ application_initial_observe(job); });
            return;
        }
    } else {
        ++application_initial_completed;
        if(diag_level()) diag_record(DIAG_API,DIAG_APPLICATION_INITIAL_WORKER,job->initial_wall,job->initial_cpu,
            diag_elapsed(job->initial_started,diag_now()),0,!current?2:job->initial_complete?0:1);
    }
    application_observer_pending[slot]=NULL;
    ++application_observer_completed;
    if(current && job->ready) {
        ++application_observer_admitted;
        process->observer_retry_attempts=0;
        application->is_hidden=application_is_hidden(application);
        application->observer_async=true;
        application_attach_observer(application);
        application_admit(process,application,job);
    } else {
        bool retry=current && application->ax_retry;
        if(!current) ++application_observer_stale;
        else { ++application_observer_failed; r1_application_rejected(application); }
        application_retire(application);
        if(retry) application_launch_retry(process);
    }
    application_initial_dispose(job);
    process_destroy(process);
    free(job);
}

static EVENT_HANDLER(APPLICATION_LAUNCHED)
{
    struct process *process = context;

    if (__atomic_load_n(&process->terminated, __ATOMIC_RELAXED)) {
        debug("%s: %s (%d) terminated during launch\n", __FUNCTION__, process->name, process->pid);
        window_manager_remove_lost_front_switched_event(&g_window_manager, process->pid);
        return;
    }

    if (!__atomic_load_n(&process->ns_application, __ATOMIC_RELAXED)) {
        debug("%s: %s (%d) missing ns_application. fetching..\n", __FUNCTION__, process->name, process->pid);
        __atomic_store_n(&process->ns_application, workspace_application_create_running_ns_application(process), __ATOMIC_RELEASE);

        if (!__atomic_load_n(&process->ns_application, __ATOMIC_RELAXED)) {
            debug("%s: %s (%d) unable to fetch ns_application..\n", __FUNCTION__, process->name, process->pid);

            // Hold the original process across the delay. A new incarnation
            // must never inherit a stale launch or its startup provenance.
            application_launch_retry(process);
            return;
        }
    }

    if (!workspace_application_is_finished_launching(process)) {
        debug("%s: %s (%d) is not finished launching, subscribing to finishedLaunching changes\n", __FUNCTION__, process->name, process->pid);
        workspace_application_observe_finished_launching(g_workspace_context, process);

        //
        // NOTE(asmvik): Do this again in case of race-conditions between the previous check and key-value observation subscription.
        // Not actually sure if this can happen in practice..
        //

        if (workspace_application_is_finished_launching(process)) {
            @try {
                NSRunningApplication *application = __atomic_load_n(&process->ns_application, __ATOMIC_RELAXED);
                if (application && [application observationInfo]) {
                    [application removeObserver:g_workspace_context forKeyPath:@"finishedLaunching" context:process_observer_token(process)];
                }
            } @catch (NSException * __unused exception) {}
        } else { return; }
    }

    if (!workspace_application_is_observable(process)) {
        debug("%s: %s (%d) is not observable, subscribing to activationPolicy changes\n", __FUNCTION__, process->name, process->pid);
        workspace_application_observe_activation_policy(g_workspace_context, process);

        //
        // NOTE(asmvik): Do this again in case of race-conditions between the previous check and key-value observation subscription.
        // Not actually sure if this can happen in practice..
        //

        if (workspace_application_is_observable(process)) {
            @try {
                NSRunningApplication *application = __atomic_load_n(&process->ns_application, __ATOMIC_RELAXED);
                if (application && [application observationInfo]) {
                    [application removeObserver:g_workspace_context forKeyPath:@"activationPolicy" context:process_observer_token(process)];
                }
            } @catch (NSException * __unused exception) {}
        } else { return; }
    }

    //
    // NOTE(asmvik): If we somehow receive a duplicate launched event due to the subscription-timing-mess above,
    // simply ignore the event..
    //

    if (!window_manager_find_application(&g_window_manager,process->pid))
        application_observer_submit(process);
}

// Sample focus/cursor once per launch batch. Neither is evidence about the
// location of an existing window, even after an observer retry.
static uint64_t admission_configured_space(enum admission_cause cause)
{
    if (!admission_is_creation(cause)) return 0;
    if (g_window_manager.window_origin_mode == WINDOW_ORIGIN_FOCUSED) return g_space_manager.current_space_id;
    if (g_window_manager.window_origin_mode == WINDOW_ORIGIN_CURSOR) return space_manager_cursor_space();
    return 0;
}

static struct view *admission_insert(struct window *window, uint64_t sid, uint32_t insertion_point,
                                     bool batch, bool recovered);

static struct view *admission_place(struct window *window, uint64_t configured_sid,
                                    uint32_t insertion_point, bool batch)
{
    if (!window_manager_should_manage_window(window) ||
        window_manager_find_managed_window(&g_window_manager, window)) return NULL;

    bool recovered = !admission_is_creation(window->admission_cause);
    uint64_t sid = recovered ? window_single_space(window->id) :
        g_window_manager.window_origin_mode == WINDOW_ORIGIN_DEFAULT ? window_space(window->id) : configured_sid;
    return admission_insert(window, sid, insertion_point, batch, recovered);
}

static struct view *admission_insert(struct window *window, uint64_t sid, uint32_t insertion_point,
                                     bool batch, bool recovered)
{
    if (!sid) {
        debug("admission: no confirmed Space for window %u\n", window->id);
        return NULL;
    }
    struct view *view = space_manager_find_view(&g_space_manager, sid);
    if (!view || view->layout == VIEW_FLOAT) return NULL;

    // A recovered window may be on another display. Recompute its invalid
    // view before insertion and flush the whole dirty view once when visible.
    bool full = recovered && (view_is_invalid(view) || view_is_dirty(view));
    if (full && view_is_invalid(view) && space_is_visible(sid)) view_update(view);

    struct window_node *node = view_add_window_node_with_insertion_point(view, window, insertion_point);
    if (!node || !window_manager_add_managed_window(&g_window_manager, window, view)) {
        if (node) view_remove_window_node(view, window);
        debug("admission: failed to insert window %u on Space %llu\n", window->id, sid);
        return NULL;
    }
    window_manager_adjust_layer(window, LAYER_BELOW);
    if (batch || !space_is_visible(sid)) view_set_flag(view, VIEW_IS_DIRTY);
    else if (full) view_flush(view);
    else window_node_flush(node);
    return view;
}

static void application_admit(struct process *process,struct application *application,
    struct application_observer_job *job)
{
    if (window_manager_find_lost_front_switched_event(&g_window_manager, process->pid)) {
        // A delayed admission may outlive the original activation.
        if(application_is_frontmost(application))
            event_loop_post(&g_event_loop, APPLICATION_FRONT_SWITCHED, process, SPACE_FOCUS_REPLAY);
        window_manager_remove_lost_front_switched_event(&g_window_manager, process->pid);
    }

    debug("%s: %s (%d)\n", __FUNCTION__, process->name, process->pid);
    window_manager_add_application(&g_window_manager, application);
    enum admission_cause cause = process->present_at_startup ? ADMISSION_DELAYED_STARTUP : ADMISSION_LAUNCH;
    if (cause == ADMISSION_LAUNCH) event_signal_push(SIGNAL_APPLICATION_LAUNCHED, application);

    int window_count=0;
    struct window **window_list=NULL;
    if(job->initial_requested && application_initial_accept(job)) {
        ++application_initial_applied;
        window_list=ts_alloc_list(struct window *,job->initial_count);
        for(unsigned i=0;i<job->initial_count;++i) {
            struct application_initial_window *candidate=&job->initial[i];
            struct window *window=window_create_with_observation(application,
                (AXUIElementRef)CFRetain(candidate->ref),candidate->id,&candidate->observation);
            window->creation_path=WINDOW_CREATION_INITIAL_PREPARED;
            struct window *registered=window_manager_register_window(&g_space_manager,&g_window_manager,window,cause);
            if(registered) {
                window_list[window_count++]=registered;
                ++application_initial_windows;
            } else if (cause == ADMISSION_DELAYED_STARTUP) {
                application->startup_refresh_on_activation = true;
            }
        }
    } else {
        if(job->initial_requested) ++application_initial_fallback;
        window_list=window_manager_add_application_windows(&g_space_manager,&g_window_manager,application,&window_count,cause);
    }
    uint32_t prev_window_id = g_window_manager.focused_window_id;

    uint64_t configured_sid = admission_configured_space(cause);
    int view_count = 0;
    struct view **view_list = ts_alloc_list(struct view *, window_count);

    for (int i = 0; i < window_count; ++i) {
        struct window *window = window_list[i];

        struct view *view = admission_place(window, configured_sid, prev_window_id, true);
        if (view) {
            view_list[view_count++] = view;
            prev_window_id = window->id;
        }

        if (admission_is_creation(cause) && window_manager_is_window_eligible(window)) {
            event_signal_push(SIGNAL_WINDOW_CREATED, window);
        }
    }

    //
    // @cleanup
    //
    // :AXBatching
    //
    // NOTE(asmvik): Flush previously batched operations if the view is marked as dirty.
    // This is necessary to make sure that we do not call the AX API for each modification to the tree.
    //

    for (int i = 0; i < view_count; ++i) {
        struct view *view = view_list[i];
        if (!space_is_visible(view->sid)) continue;
        if (!view_is_dirty(view))         continue;

        window_node_flush(view->root);
        view_clear_flag(view, VIEW_IS_DIRTY);
    }

    if (workspace_is_macos_sequoia() || workspace_is_macos_tahoe() || workspace_is_macos_goldengate()) {
        update_window_notifications();
    }
}

static uint64_t open_menu_count;

static EVENT_HANDLER(APPLICATION_TERMINATED)
{
    struct process *process = context;
    struct application *application = window_manager_find_application(&g_window_manager, process->pid);

    if (!application || !psn_equals(&application->psn,&process->psn)) {
        debug("%s: %s (%d) (not observed)\n", __FUNCTION__, process->name, process->pid);
        goto out;
    }

    debug("%s: %s (%d)\n", __FUNCTION__, process->name, process->pid);
    event_signal_push(SIGNAL_APPLICATION_TERMINATED, application);
    open_menu_count -= application->open_menus;
    application->open_menus = 0;
    window_manager_remove_application(&g_window_manager, application->pid);
    // Stop callbacks before destroying tracked windows. The dead process's
    // per-window subscriptions die with its detached observer.
    application_detach_observer(application);

    for (int i = buf_len(g_window_manager.applications_to_refresh); i > 0; --i) {
        if (application == g_window_manager.applications_to_refresh[i-1])
            buf_del(g_window_manager.applications_to_refresh, i-1);
    }

    int window_count;
    struct window **window_list = window_manager_find_application_windows(&g_window_manager, application, &window_count);

    int view_count = 0;
    struct view **view_list = ts_alloc_list(struct view *, window_count);

    for (int i = 0; i < window_count; ++i) {
        struct window *window = window_list[i];

        if (!__sync_bool_compare_and_swap(&window->id_ptr, &window->id, NULL)) {
            window->application = NULL;
            continue;
        }

        struct view *view = window_manager_find_managed_window(&g_window_manager, window);
        if (view) {

            //
            // @cleanup
            //
            // :AXBatching
            //
            // NOTE(asmvik): Batch all operations and mark the view as dirty so that we can perform a single flush,
            // making sure that each window is only moved and resized a single time, when the final layout has been computed.
            // This is necessary to make sure that we do not call the AX API for each modification to the tree.
            //

            view_remove_window_node(view, window);
            window_manager_remove_managed_window(&g_window_manager, window->id);

            view_set_flag(view, VIEW_IS_DIRTY);
            view_list[view_count++] = view;
        }

        if (g_mouse_state.window == window) {
            bsp_resize_preview_cancel();
            g_mouse_state.preview_resize_active = false;
            g_mouse_state.window = NULL;
        }
        if (g_mouse_state.ffm_window_id == window->id) g_mouse_state.ffm_window_id = 0;

        if (window->is_eligible) {
            event_signal_push(SIGNAL_WINDOW_DESTROYED, window);
        }

        window_manager_remove_scratchpad_for_window(&g_window_manager, window, false);
        window_manager_remove_window(&g_window_manager, window->id);
        window_destroy(window);
    }

    application_retire(application);

    //
    // @cleanup
    //
    // :AXBatching
    //
    // NOTE(asmvik): Flush previously batched operations if the view is marked as dirty.
    // This is necessary to make sure that we do not call the AX API for each modification to the tree.
    //

    for (int i = 0; i < view_count; ++i) {
        struct view *view = view_list[i];
        if (!space_is_visible(view->sid)) continue;
        if (!view_is_dirty(view))         continue;

        window_node_flush(view->root);
        view_clear_flag(view, VIEW_IS_DIRTY);
    }

    if (workspace_is_macos_sequoia() || workspace_is_macos_tahoe() || workspace_is_macos_goldengate()) {
        update_window_notifications();
    }

out:
    process_destroy(process);
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
static EVENT_HANDLER(APPLICATION_FRONT_SWITCHED)
{
    struct process *process = context;
    if (__atomic_load_n(&process->terminated, __ATOMIC_ACQUIRE)) return;
    struct application *application = window_manager_find_application(&g_window_manager, process->pid);

    if (!application) {
        window_manager_add_lost_front_switched_event(&g_window_manager, process->pid);
        return;
    }
    if(!psn_equals(&process->psn,&application->psn) ||
       (param1==SPACE_FOCUS_REPLAY && !application_is_frontmost(application))) return;

    if (g_space_manager.skip_window_focus_animation && param1 == space_manager_focus_generation()) {
        uint64_t last_cmd_tab_time = __atomic_load_n(&__last_cmd_tab_time, __ATOMIC_RELAXED);
        float dt = ((float) read_os_timer() - last_cmd_tab_time) * (1000.0f / (float)read_os_freq());
        if (dt > 1500.0f) {
            CFTypeRef dummy = NULL;
            AXUIElementCopyAttributeValue(application->ref, CFSTR("__fence"), &dummy);
            if (dummy) CFRelease(dummy);
        }
    }

    struct application *deactivated_application = window_manager_find_application(&g_window_manager, g_process_manager.front_pid);
    if (deactivated_application) event_signal_push(SIGNAL_APPLICATION_DEACTIVATED, deactivated_application);

    debug("%s: %s (%d)\n", __FUNCTION__, process->name, process->pid);
    event_signal_push(SIGNAL_APPLICATION_ACTIVATED, application);
    g_process_manager.switch_event_time = GetCurrentEventTime();
    g_process_manager.last_front_pid = g_process_manager.front_pid;
    g_process_manager.front_pid = process->pid;
    event_signal_push(SIGNAL_APPLICATION_FRONT_SWITCHED, NULL);

    // Keep the legacy unresolved-application path when periodic recovery is off.
    if (!window_reconciliation_activate(application)) {
        if (application->startup_refresh_on_activation) {
            window_manager_request_application_refresh(&g_window_manager, application);
            application->startup_refresh_on_activation = false;
        }
        for (int i = 0; i < buf_len(g_window_manager.applications_to_refresh); ++i) {
            if (application == g_window_manager.applications_to_refresh[i]) {
                debug("%s: %s has windows that are not yet resolved\n", __FUNCTION__, application->name);
                window_manager_add_existing_application_windows(&g_space_manager, &g_window_manager, application, i);
                break;
            }
        }
    }

    uint32_t application_focused_window_id = application_focused_window(application);
    if (!application_focused_window_id) {
        struct window *focused_window = window_manager_find_window(&g_window_manager, g_window_manager.focused_window_id);
        if (focused_window) {
            window_manager_set_window_opacity(&g_window_manager, focused_window, g_window_manager.normal_window_opacity);
        }

        g_window_manager.last_window_id = g_window_manager.focused_window_id;
        g_window_manager.focused_window_id = 0;
        g_window_manager.focused_window_psn = application->psn;
        g_mouse_state.ffm_window_id = 0;
        return;
    }

    struct window *window = window_manager_find_window(&g_window_manager, application_focused_window_id);
    if (!window) {
        struct window *focused_window = window_manager_find_window(&g_window_manager, g_window_manager.focused_window_id);
        if (focused_window) {
            window_manager_set_window_opacity(&g_window_manager, focused_window, g_window_manager.normal_window_opacity);
        }

        window_manager_add_lost_focused_event(&g_window_manager, application_focused_window_id);
        return;
    }

    if (window->application != application) return;
    if (!__atomic_load_n(&__pending_window_focus, __ATOMIC_ACQUIRE))
        space_manager_follow_focus(window, param1);
    window_did_receive_focus(&g_window_manager, &g_mouse_state, window);
    event_signal_push(SIGNAL_WINDOW_FOCUSED, window);
    __atomic_store_n(&__pending_window_focus, false, __ATOMIC_RELEASE);
}
#pragma clang diagnostic pop

static EVENT_HANDLER(APPLICATION_VISIBLE)
{
    struct application *application = window_manager_find_application(&g_window_manager, (pid_t)(intptr_t) context);
    if (!application) return;

    debug("%s: %s\n", __FUNCTION__, application->name);
    application->is_hidden = false;

    int window_count;
    struct window **window_list = window_manager_find_application_windows(&g_window_manager, application, &window_count);
    uint32_t prev_window_id = g_window_manager.last_window_id;

    int view_count = 0;
    struct view **view_list = ts_alloc_list(struct view *, window_count);

    for (int i = 0; i < window_count; ++i) {
        struct window *window = window_list[i];

        if (window_manager_should_manage_window(window) && !window_manager_find_managed_window(&g_window_manager, window)) {
            uint64_t sid = window_single_space(window->id);
            if (!sid) continue;
            struct view *view = space_manager_find_view(&g_space_manager, sid);
            if (view->layout == VIEW_FLOAT) continue;

            //
            // @cleanup
            //
            // :AXBatching
            //
            // NOTE(asmvik): Batch all operations and mark the view as dirty so that we can perform a single flush,
            // making sure that each window is only moved and resized a single time, when the final layout has been computed.
            // This is necessary to make sure that we do not call the AX API for each modification to the tree.
            //

            if (!view_add_window_node_with_insertion_point(view, window, prev_window_id) ||
                !window_manager_add_managed_window(&g_window_manager, window, view)) {
                debug("unhide: failed to insert window %u on Space %llu\n", window->id, view->sid);
                continue;
            }
            window_manager_adjust_layer(window, LAYER_BELOW);

            view_set_flag(view, VIEW_IS_DIRTY);
            view_list[view_count++] = view;

            prev_window_id = window->id;
        }
    }

    //
    // @cleanup
    //
    // :AXBatching
    //
    // NOTE(asmvik): Flush previously batched operations if the view is marked as dirty.
    // This is necessary to make sure that we do not call the AX API for each modification to the tree.
    //

    for (int i = 0; i < view_count; ++i) {
        struct view *view = view_list[i];
        if (!space_is_visible(view->sid)) continue;
        if (!view_is_dirty(view))         continue;

        window_node_flush(view->root);
        view_clear_flag(view, VIEW_IS_DIRTY);
    }

    event_signal_push(SIGNAL_APPLICATION_VISIBLE, application);
}

static EVENT_HANDLER(APPLICATION_HIDDEN)
{
    struct application *application = window_manager_find_application(&g_window_manager, (pid_t)(intptr_t) context);
    if (!application) return;

    debug("%s: %s\n", __FUNCTION__, application->name);
    application->is_hidden = true;

    int window_count;
    struct window **window_list = window_manager_find_application_windows(&g_window_manager, application, &window_count);

    int view_count = 0;
    struct view **view_list = ts_alloc_list(struct view *, window_count);

    for (int i = 0; i < window_count; ++i) {
        struct window *window = window_list[i];

        struct view *view = window_manager_find_managed_window(&g_window_manager, window);
        if (view) {

            //
            // @cleanup
            //
            // :AXBatching
            //
            // NOTE(asmvik): Batch all operations and mark the view as dirty so that we can perform a single flush,
            // making sure that each window is only moved and resized a single time, when the final layout has been computed.
            // This is necessary to make sure that we do not call the AX API for each modification to the tree.
            //

            window_manager_adjust_layer(window, LAYER_NORMAL);
            view_remove_window_node(view, window);
            window_manager_remove_managed_window(&g_window_manager, window->id);
            window_manager_purify_window(&g_window_manager, window);

            view_set_flag(view, VIEW_IS_DIRTY);
            view_list[view_count++] = view;
        }
    }

    //
    // @cleanup
    //
    // :AXBatching
    //
    // NOTE(asmvik): Flush previously batched operations if the view is marked as dirty.
    // This is necessary to make sure that we do not call the AX API for each modification to the tree.
    //

    for (int i = 0; i < view_count; ++i) {
        struct view *view = view_list[i];
        if (!space_is_visible(view->sid)) continue;
        if (!view_is_dirty(view))         continue;

        window_node_flush(view->root);
        view_clear_flag(view, VIEW_IS_DIRTY);
    }

    event_signal_push(SIGNAL_APPLICATION_HIDDEN, application);
}

static void window_created_finish(struct window *window);

// Normal AX creation metadata uses the existing bounded collector. Keep
// refresh/startup and rule-driven or non-default-origin creation synchronous.
// A single-flight candidate bounds outstanding work. Bursts use the
// established owner path and can overtake preparation; strict metadata
// invalidation forces a live read rather than stale admission. Final
// rules and observation subscription are still owner operations.
#include "misc/reconcile_observation.h"
struct window_creation_job {
    AXUIElementRef ref,identity;
    pid_t pid;
    uint32_t id;
    uint64_t generation,revision,epoch,started,wall,cpu,title_sequence;
    uint32_t mission_generation;
    bool prepared;
    bool resolved;
    struct window_ax_observation observation;
};
static dispatch_queue_t window_creation_worker;
static struct window_creation_job *window_creation_pending;
static uint64_t window_creation_submitted,window_creation_completed,
    window_creation_applied,window_creation_fallback,window_creation_discarded,
    window_creation_inline,window_creation_registration_failed;
static uint64_t window_creation_collection_failed,window_creation_revision_stale,
    window_creation_context_stale,window_creation_identity_failed,window_creation_identity_inline;

static bool window_creation_claims(struct application *app,AXUIElementRef ref)
{
    struct window_creation_job *job=window_creation_pending;
    return app && job && job->pid==app->pid && job->generation==app->reconcile_generation &&
        reconcile_before(diag_now(),job->started,RECONCILE_BUDGET_NS) && CFEqual(job->ref,ref);
}

static bool creation_server_owner(uint32_t id,pid_t expected)
{
    int connection=0;
    pid_t pid=0;
    return SLSGetWindowOwner(g_connection,id,&connection)==kCGErrorSuccess &&
        SLSConnectionGetPID(connection,&pid)==kCGErrorSuccess && pid==expected;
}

// Dormant unless a separately launched qualification daemon explicitly
// enables a fixture-specific lease; never an arbitrary event filter.
static bool qualification_recovery_env(const char *name)
{
    const char *value=getenv(name);
    return value && string_equals(value,"1");
}
static bool qualification_recovery_enabled(void)
{
    return qualification_recovery_env("YABAI_QUAL_RECOVERY") ||
           qualification_recovery_env("YABAI_QUAL_REGISTRATION");
}
static bool qualification_recovery_scope(struct application *app,struct space_label *label)
{
    if(!app || !label) return false;
    if(qualification_recovery_env("YABAI_QUAL_RECOVERY") &&
       diag_level()>=DIAG_STANDARD && app->name && string_equals(app->name,"Zen") &&
       string_equals(label->label,"yabai-zen-qualification")) return true;
    if(!qualification_recovery_env("YABAI_QUAL_REGISTRATION") ||
       !string_equals(label->label,"yabai-registration-qualification")) return false;
    NSRunningApplication *running=[NSRunningApplication runningApplicationWithProcessIdentifier:app->pid];
    return running && ![running isTerminated] &&
        [[running bundleIdentifier] isEqualToString:@"org.yabai.qualification.float-fixture"];
}
static bool qualification_window_in_space(uint32_t id,uint64_t sid)
{
    return space_manager_confirm_window_on_space(sid,id);
}
static bool qualification_recovery_matches(struct application *app,uint32_t id,uint64_t now,bool suppressing)
{
    struct qualification_recovery_state *q=&qualification_recovery;
    if(!app || !qualification_recovery_candidate(q,qualification_recovery_enabled(),
        app->pid,app->reconcile_generation,q->sid,id,now)) return false;
    struct space_label *label=space_manager_get_label_for_space(&g_space_manager,q->sid);
    // The exact visible WindowServer Space, not a momentary focused window,
    // is authoritative for the native fixture. During new-window activation
    // the focused-window cache may refer to an unregistered or previous window.
    // Keep the historical Zen scope's focus requirement unchanged.
    bool scope=qualification_recovery_scope(app,label);
    bool native=scope && qualification_recovery_env("YABAI_QUAL_REGISTRATION") &&
        string_equals(label->label,"yabai-registration-qualification");
    bool focus=native || (g_space_manager.current_space_id==q->sid &&
        space_manager_active_space()==q->sid);
    unsigned rejected=0;
    if(!scope) rejected|=1u;
    if(!space_is_visible(q->sid)) rejected|=2u;
    if(!focus) rejected|=4u;
    if(g_mission_control_mode) rejected|=8u;
    if(!creation_server_owner(id,app->pid)) rejected|=16u;
    int count=0;
    uint64_t *spaces=window_space_list(id,&count);
    bool exact=spaces && count==1 && spaces[0]==q->sid;
    bool anchor_valid=false;
    if(native && suppressing && !rejected && count==0) {
        // Dropping one event for the expressly authorized fixture is not an
        // admission decision. The stable anchor establishes the test scope
        // while the new target is still unplaced or not yet ordered.
        struct window *anchor=window_manager_find_window(&g_window_manager,q->anchor_id);
        anchor_valid=q->anchor_id && q->anchor_id!=id && anchor &&
            anchor->application==app && creation_server_owner(q->anchor_id,app->pid) &&
            qualification_window_in_space(q->anchor_id,q->sid) &&
            !window_manager_find_window(&g_window_manager,id);
        if(!anchor_valid) rejected|=64u;
    }
    if(!exact) {
        // Record raw membership count and first returned Space (if valid).
        r1_note(&registration_recovery,(struct r1_key){app->pid,id,app->reconcile_generation},
            spaces && count>0?spaces[0]:0,now,R1_QUAL_MEMBERSHIP,count<0 ? -1 : 0,count<0 ? 0 : (unsigned)count);
    }
    if(!qualification_recovery_membership(exact,native,suppressing,count,anchor_valid)) rejected|=32u;
    else if(!exact && !rejected)
        r1_note(&registration_recovery,(struct r1_key){app->pid,id,app->reconcile_generation},
            q->sid,now,R1_QUAL_PENDING_MEMBERSHIP,0,0);
    if(rejected) r1_note(&registration_recovery,
        (struct r1_key){app->pid,id,app->reconcile_generation},q->sid,now,
        R1_QUAL_SCOPE_REJECTED,0,rejected);
    return rejected==0 && !g_mission_control_mode;
}
static bool qualification_recovery_suppress(struct application *app,uint32_t id)
{
    uint64_t now=diag_now();
    if(!qualification_recovery_matches(app,id,now,true)) return false;
    bool suppressed=qualification_recovery_record_suppressed(&qualification_recovery,true,app->pid,
        app->reconcile_generation,qualification_recovery.sid,id,diag_now());
    if(suppressed) r1_note(&registration_recovery,
        (struct r1_key){app->pid,id,app->reconcile_generation},qualification_recovery.sid,
        diag_now(),R1_QUAL_SUPPRESSED,0,0);
    return suppressed;
}
static void qualification_recovery_note(struct application *app,uint32_t id)
{
    uint64_t now=diag_now();
    if(qualification_recovery.suppressed_id==id && qualification_recovery_matches(app,id,now,false))
        qualification_recovery_record_registered(&qualification_recovery,true,app->pid,
            app->reconcile_generation,qualification_recovery.sid,id,diag_now());
}

static bool window_creation_submit(struct application *app,AXUIElementRef ref,uint32_t id)
{
    if(window_creation_pending || buf_len(g_window_manager.rules) ||
       g_window_manager.window_origin_mode!=WINDOW_ORIGIN_DEFAULT || g_mission_control_mode)
        return false;
    if(!window_creation_worker)
        window_creation_worker=dispatch_queue_create("yabai.window.creation.observe",DISPATCH_QUEUE_SERIAL);
    struct window_creation_job *job=window_creation_worker?calloc(1,sizeof(*job)):NULL;
    if(!job) return false;
    job->ref=ref; // transfer caller's retained reference
    job->identity=(AXUIElementRef)CFRetain(app->ref);
    job->pid=app->pid; job->id=id; job->generation=app->reconcile_generation;
    job->revision=g_reconcile_metadata_revision; job->epoch=diag_epoch;
    job->title_sequence=creation_titles.sequence;
    job->mission_generation=g_mission_control_reconcile_generation;
    job->started=diag_now();
    window_creation_pending=job;
    ++window_creation_submitted;
    dispatch_async(window_creation_worker,^{
        uint64_t started=diag_now(),cpu=diag_clock(CLOCK_THREAD_CPUTIME_ID);
        uint32_t id=0;
        pid_t pid=0;
        job->resolved=reconcile_before(started,job->started,RECONCILE_BUDGET_NS) &&
            _AXUIElementGetWindow(job->ref,&id)==kAXErrorSuccess && id &&
            (!job->id || job->id==id) &&
            AXUIElementGetPid(job->ref,&pid)==kAXErrorSuccess && pid==job->pid;
        if(job->resolved) {
            job->id=id;
            job->prepared=window_ax_observation_collect(job->ref,job->identity,
                job->id,job->pid,job->started,&job->observation);
        }
        job->wall=diag_elapsed(started,diag_now());
        job->cpu=diag_elapsed(cpu,diag_clock(CLOCK_THREAD_CPUTIME_ID));
        event_loop_post(&g_event_loop,WINDOW_CREATION_RESULT,job,0);
    });
    return true;
}

static EVENT_HANDLER(WINDOW_CREATION_RESULT)
{
    struct window_creation_job *job=context;
    if(window_creation_pending!=job) abort();
    window_creation_pending=NULL;
    ++window_creation_completed;
    struct application *app=window_manager_find_application(&g_window_manager,job->pid);
    bool same=app && app->ref==job->identity && app->reconcile_generation==job->generation;
    // Preserve legacy handling on a failed identity query; never use an
    // unresolved worker ID. Recheck only on the owner fallback path.
    if(same && !job->resolved) {
        ++window_creation_identity_failed;
        uint32_t id=0;
        job->resolved=application_read_window_id(app,job->ref,&id) && id && (!job->id || job->id==id);
        if(job->resolved) job->id=id;
    }
    bool current=same && job->resolved && !window_manager_find_window(&g_window_manager,job->id) &&
        creation_server_owner(job->id,job->pid);
    bool revision_ok=creation_revision_accept(&creation_titles,job->revision,
        g_reconcile_metadata_revision,job->title_sequence,job->id);
    bool context_ok=job->epoch==diag_epoch && !g_mission_control_mode &&
        job->mission_generation==g_mission_control_reconcile_generation &&
        !buf_len(g_window_manager.rules) && g_window_manager.window_origin_mode==WINDOW_ORIGIN_DEFAULT;
    bool prepared=current && revision_ok && reconcile_prepare_accept(context_ok,
        job->prepared,job->revision,job->revision,true,diag_now(),job->started);
    // Mutually exclusive outcome labels: 0 prepared, 1 collector failure,
    // 2 gone/identity, 3 revision, 4 epoch/config/age.
    int reason=!current?2:!job->prepared?1:!revision_ok?3:!prepared?4:0;
    if(reason==1) ++window_creation_collection_failed;
    if(reason==3) ++window_creation_revision_stale;
    if(reason==4) ++window_creation_context_stale;
    if(diag_level()) diag_record(DIAG_API,DIAG_WINDOW_CREATION_WORKER,job->wall,job->cpu,
        diag_elapsed(job->started,diag_now()),0,reason);
    // An early AX-created callback can arrive before WindowServer has
    // published exact membership. Retry the scoped suppression at the final
    // ordinary registration boundary, including the live fallback path.
    uint32_t live_id=0;
    if(current && qualification_recovery_suppress(app,job->id)) {
        ++window_creation_discarded;
    } else if(prepared) {
        ++g_reconcile_metadata_revision;
        struct window *window=window_create_with_observation(app,(AXUIElementRef)CFRetain(job->ref),
            job->id,&job->observation);
        window->creation_path=WINDOW_CREATION_PREPARED;
        struct window *registered=window_manager_register_window(&g_space_manager,&g_window_manager,window,ADMISSION_AX_CREATED);
        if(registered) ++window_creation_applied; else ++window_creation_registration_failed;
        window_created_finish(registered);
    } else if(current && application_read_window_id(app,job->ref,&live_id) && live_id==job->id &&
              creation_server_owner(live_id,job->pid)) {
        // No stale metadata commit. Preserve the existing behavior of
        // reading live metadata on owner when preparation is unusable.
        ++window_creation_fallback;
        ++g_reconcile_metadata_revision;
        struct window *registered=window_manager_create_and_add_window(&g_space_manager,&g_window_manager,
            app,(AXUIElementRef)CFRetain(job->ref),job->id,ADMISSION_AX_CREATED);
        if(registered) registered->creation_path=WINDOW_CREATION_FALLBACK; else ++window_creation_registration_failed;
        window_created_finish(registered);
    } else ++window_creation_discarded;
    window_ax_observation_dispose(&job->observation);
    CFRelease(job->ref);
    CFRelease(job->identity);
    free(job);
}

static EVENT_HANDLER(WINDOW_AX_CREATED)
{
    struct application_window_event *event=context;
    AXUIElementRef ref=event->element;
    AXObserverRef observer=event->observer;
    free(event);
    // Match the retained observer locally. Do not make a remote AX ID
    // request on the owner for the usual single-flight path.
    struct application *app=NULL;
    table_for (struct application *candidate,g_window_manager.application,{
        if(candidate->observer_ref==observer) { app=candidate; break; }
    })
    bool valid=app && app->observer_ref==observer;
    CFRelease(observer);
    if(!valid) { CFRelease(ref); return; }
    bool armed=qualification_recovery_enabled() && qualification_recovery.pid==app->pid &&
        qualification_recovery.generation==app->reconcile_generation &&
        !qualification_recovery.recovered_id &&
        reconcile_before(diag_now(),qualification_recovery.armed_ns,QUALIFICATION_RECOVERY_LEASE_NS);
    if(window_creation_pending && CFEqual(window_creation_pending->ref,ref) &&
       window_creation_pending->generation==app->reconcile_generation) { CFRelease(ref); return; }
    // Preserve deterministic suppression ordering: the explicitly armed
    // fixture alone resolves creation identity before the recovery worker.
    if(!armed && window_creation_submit(app,ref,0)) return;
    ++window_creation_identity_inline;
    uint32_t id=0;
    if(!application_read_window_id(app,ref,&id) || !id || window_manager_find_window(&g_window_manager,id) ||
        qualification_recovery_suppress(app,id)) { CFRelease(ref); return; }
    if(window_creation_submit(app,ref,id)) return;
    if(!creation_server_owner(id,app->pid)) { CFRelease(ref); return; }
    ++window_creation_inline;
    struct window *registered=window_manager_create_and_add_window(&g_space_manager,&g_window_manager,
        app,ref,id,ADMISSION_AX_CREATED);
    if(registered) registered->creation_path=WINDOW_CREATION_INLINE; else ++window_creation_registration_failed;
    window_created_finish(registered);
}

// Explicit --refresh is the sole producer of this legacy event. Retain the
// original identity across owner turns, including a possible PID/ID reuse.
struct window_refresh_event {
    AXUIElementRef ref;
    pid_t pid;
    uint32_t id;
    uint64_t generation;
};

static EVENT_HANDLER(WINDOW_CREATED)
{
    struct window_refresh_event event = *(struct window_refresh_event *)context;
    free(context);
    uint32_t window_id = event.id, observed_id;
    struct application *application = window_manager_find_application(&g_window_manager, event.pid);
    if (!application || application->reconcile_generation != event.generation ||
        window_manager_find_window(&g_window_manager, window_id) ||
        !application_read_window_id(application, event.ref, &observed_id) || !observed_id || observed_id != window_id ||
        !creation_server_owner(window_id, event.pid) ||
        qualification_recovery_suppress(application,window_id)) {
        CFRelease(event.ref);
        return;
    }

    struct window *window = window_manager_create_and_add_window(&g_space_manager, &g_window_manager,
        application, event.ref, window_id, ADMISSION_REFRESH);
    window_created_finish(window);
}

static void window_created_finish(struct window *window)
{
    if (!window) return;

    if (admission_is_creation(window->admission_cause))
        window_manager_remove_consumed_rules(&g_window_manager);

    admission_place(window, admission_configured_space(window->admission_cause), 0, false);

    if (admission_is_creation(window->admission_cause) && window_manager_is_window_eligible(window)) {
        event_signal_push(SIGNAL_WINDOW_CREATED, window);
    }

    if (workspace_is_macos_sequoia() || workspace_is_macos_tahoe() || workspace_is_macos_goldengate()) {
        update_window_notifications();
    }
}

static struct window *event_window_for_token(void *context)
{
    uintptr_t token = (uintptr_t)context;
    struct window *window = window_manager_find_window(&g_window_manager, (uint32_t)token);
    return window && token && window->event_token == token ? window : NULL;
}

static EVENT_HANDLER(WINDOW_DESTROYED)
{
    struct window *window = event_window_for_token(context);
    if (!window || window->id == 0) {
        debug("%s: window has already been destroyed, ignoring event..\n", __FUNCTION__);
        return;
    }

    __atomic_store_n(&window->id_ptr, NULL, __ATOMIC_RELEASE);
    debug("%s: %s %d\n", __FUNCTION__, window->application ? window->application->name : "<unknown>", window->id);

    struct view *view = window_manager_find_managed_window(&g_window_manager, window);
    if (view) {
        space_manager_untile_window(view, window);
        window_manager_remove_managed_window(&g_window_manager, window->id);
    }

    if (g_mouse_state.window == window) {
        bsp_resize_preview_cancel();
        g_mouse_state.preview_resize_active = false;
        g_mouse_state.window = NULL;
    }
    if (g_mouse_state.ffm_window_id == window->id) g_mouse_state.ffm_window_id = 0;

    if (window->is_eligible) {
        event_signal_push(SIGNAL_WINDOW_DESTROYED, window);
    }

    window_manager_remove_scratchpad_for_window(&g_window_manager, window, false);
    window_manager_remove_window(&g_window_manager, window->id);
    window_unobserve(window);
    window_destroy(window);

    if (workspace_is_macos_sequoia() || workspace_is_macos_tahoe() || workspace_is_macos_goldengate()) {
        update_window_notifications();
    }
}

// AX window IDs can be recycled before dispatch. A retained observer
// establishes the app incarnation and the element identifies the window.
static struct window *event_consume_ax_window(struct application_window_event *event, bool focus)
{
    if (!event) return NULL;
    struct window *window = window_manager_find_window(&g_window_manager,event->wid);
    if (window) {
        if (!window->application || !window->application->is_observing ||
            window->application->observer_ref != event->observer || !window->ref ||
            !CFEqual(window->ref,event->element)) window = NULL;
    } else if (focus) {
        // This is only a hint. Replay verifies both token and actual focus.
        table_for (struct application *app,g_window_manager.application,{
            if (app->is_observing && app->observer_ref == event->observer) {
                window_manager_add_lost_focused_event(&g_window_manager,event->wid);
                break;
            }
        })
    }
    CFRelease(event->observer);
    CFRelease(event->element);
    free(event);
    return window;
}

static EVENT_HANDLER(WINDOW_FOCUSED)
{
    bool replay = param1 == SPACE_FOCUS_REPLAY;
    if (!replay) __atomic_store_n(&__pending_window_focus,false,__ATOMIC_RELEASE);
    struct window *window = replay ? event_window_for_token(context) : event_consume_ax_window(context,true);
    if (!window) return;
    uint32_t window_id = window->id;

    if (!__sync_bool_compare_and_swap(&window->id_ptr, &window->id, &window->id)) {
        debug("%s: %d has been marked invalid by the system, ignoring event..\n", __FUNCTION__, window_id);
        return;
    }

    if (window_check_flag(window, WINDOW_MINIMIZE)) {
        window_manager_add_lost_focused_event(&g_window_manager, window->id);
        return;
    }

    if (!application_is_frontmost(window->application) ||
        (replay && application_focused_window(window->application) != window_id)) return;

    debug("%s: %s %d\n", __FUNCTION__, window->application->name, window->id);

    space_manager_follow_focus(window, param1);
    window_did_receive_focus(&g_window_manager, &g_mouse_state, window);
    event_signal_push(SIGNAL_WINDOW_FOCUSED, window);
}

static EVENT_HANDLER(WINDOW_MOVED)
{
    struct window *window = event_consume_ax_window(context,false);
    if (!window) return;
    uint32_t window_id = window->id;

    if (!__sync_bool_compare_and_swap(&window->id_ptr, &window->id, &window->id)) {
        debug("%s: %d has been marked invalid by the system, ignoring event..\n", __FUNCTION__, window_id);
        return;
    }

    if (window->application->is_hidden) {
        debug("%s: %d was moved while the application is hidden, ignoring event..\n", __FUNCTION__, window_id);
        return;
    }

    CGPoint new_origin = window_ax_origin(window);
    if (CGPointEqualToPoint(new_origin, window->frame.origin)) {
        debug("%s:DEBOUNCED %s %d\n", __FUNCTION__, window->application->name, window->id);
        return;
    }

    debug("%s: %s %d\n", __FUNCTION__, window->application->name, window->id);
    event_signal_push(SIGNAL_WINDOW_MOVED, window);
    bool windowed_fullscreen = CGRectEqualToRect(window->windowed_frame, window->frame);
    window->frame.origin = new_origin;

    if (!windowed_fullscreen) {
        window_clear_flag(window, WINDOW_WINDOWED);

        if (!g_mouse_state.window || g_mouse_state.window != window) {
            struct view *view = window_manager_find_managed_window(&g_window_manager, window);
            if (view && !mouse_live_resize_controls_view(view)) {
                struct window_node *node = view_find_window_node(view, window->id);
                if (node && (AX_DIFF(node->area.x, new_origin.x) ||
                             AX_DIFF(node->area.y, new_origin.y))
                         &&
                   (!node->zoom || AX_DIFF(node->zoom->area.x, new_origin.x) ||
                                   AX_DIFF(node->zoom->area.y, new_origin.y))) {
                    if (space_is_visible(view->sid)) {
                        window_node_flush(node);
                    } else {
                        view_set_flag(view, VIEW_IS_DIRTY);
                    }
                }
            }
        }
    }
}

static EVENT_HANDLER(WINDOW_RESIZED)
{
    struct window *window = event_consume_ax_window(context,false);
    if (!window) return;
    uint32_t window_id = window->id;

    if (!__sync_bool_compare_and_swap(&window->id_ptr, &window->id, &window->id)) {
        debug("%s: %d has been marked invalid by the system, ignoring event..\n", __FUNCTION__, window_id);
        return;
    }

    if (window->application->is_hidden) {
        debug("%s: %d was resized while the application is hidden, ignoring event..\n", __FUNCTION__, window_id);
        return;
    }

    CGRect new_frame = window_ax_frame(window);
    bool was_fullscreen = window_check_flag(window, WINDOW_FULLSCREEN);
    bool is_fullscreen = window_is_fullscreen(window);

    if (was_fullscreen == is_fullscreen && CGRectEqualToRect(new_frame, window->frame)) {
        debug("%s:DEBOUNCED %s %d\n", __FUNCTION__, window->application->name, window->id);
        return;
    }

    debug("%s: %s %d\n", __FUNCTION__, window->application->name, window->id);
    event_signal_push(SIGNAL_WINDOW_RESIZED, window);

    if (is_fullscreen) {
        window_set_flag(window, WINDOW_FULLSCREEN);
    } else {
        window_clear_flag(window, WINDOW_FULLSCREEN);
    }

    if (!was_fullscreen && is_fullscreen) {
        if (window_ax_can_move(window)) {
            window_set_flag(window, WINDOW_MOVABLE);
        } else {
            window_clear_flag(window, WINDOW_MOVABLE);
        }

        if (window_ax_can_resize(window)) {
            window_set_flag(window, WINDOW_RESIZABLE);
        } else {
            window_clear_flag(window, WINDOW_RESIZABLE);
        }

        if (window->role) CFRelease(window->role);
        window->role = window_ax_role(window);

        if (window->subrole) CFRelease(window->subrole);
        window->subrole = window_ax_subrole(window);

        window->frame = new_frame;

        struct view *view = window_manager_find_managed_window(&g_window_manager, window);
        if (view) {
            space_manager_untile_window(view, window);
            window_manager_remove_managed_window(&g_window_manager, window->id);
            window_manager_purify_window(&g_window_manager, window);
        }
    } else if (was_fullscreen && !is_fullscreen) {
        if (!window_manager_wait_for_native_fullscreen_transition(window)) {
            debug("fullscreen exit not settled; defer to later reconciliation\n");
            window_set_flag(window, WINDOW_FULLSCREEN);
            return;
        }

        int attempts = 0;
        while (!window_ax_can_move(window) && attempts++ < 15) {
            usleep(20000);
        }

        if (window_ax_can_move(window)) {
            window_set_flag(window, WINDOW_MOVABLE);
        } else {
            window_clear_flag(window, WINDOW_MOVABLE);
        }

        if (window_ax_can_resize(window)) {
            window_set_flag(window, WINDOW_RESIZABLE);
        } else {
            window_clear_flag(window, WINDOW_RESIZABLE);
        }

        if (window->role) CFRelease(window->role);
        window->role = window_ax_role(window);

        if (window->subrole) CFRelease(window->subrole);
        window->subrole = window_ax_subrole(window);

        window->frame = window_ax_frame(window);

        uint64_t sid = window_single_space(window->id);
        if (sid && space_is_user(sid) && window_manager_should_manage_window(window)) {
            struct view *view = window_manager_find_managed_window(&g_window_manager, window);
            if (!view) {
                view = space_manager_tile_window_on_space(&g_space_manager, window, sid);
                if (!window_manager_add_managed_window(&g_window_manager, window, view)) view = NULL;
            }

            if (view && view->layout != VIEW_FLOAT) {
                view_update(view);
                if (space_is_visible(view->sid)) {
                    window_node_flush(view->root);
                    view_clear_flag(view, VIEW_IS_DIRTY);
                } else {
                    view_set_flag(view, VIEW_IS_DIRTY);
                }
            }
        }
    } else if (!was_fullscreen == !is_fullscreen) {
        bool windowed_fullscreen = CGRectEqualToRect(window->windowed_frame, window->frame);
        window->frame = new_frame;

        if (g_mouse_state.current_action == MOUSE_MODE_MOVE && g_mouse_state.window == window) {
            g_mouse_state.window_frame.size = g_mouse_state.window->frame.size;
        }

        if (!windowed_fullscreen) {
            window_clear_flag(window, WINDOW_WINDOWED);

            if (!g_mouse_state.window || g_mouse_state.window != window) {
                struct view *view = window_manager_find_managed_window(&g_window_manager, window);
                if (view && !mouse_live_resize_controls_view(view)) {
                    struct window_node *node = view_find_window_node(view, window->id);
                    if (node && (AX_DIFF(node->area.x, new_frame.origin.x)   ||
                                 AX_DIFF(node->area.y, new_frame.origin.y)   ||
                                 AX_DIFF(node->area.w, new_frame.size.width) ||
                                 AX_DIFF(node->area.h, new_frame.size.height))
                             &&
                       (!node->zoom || AX_DIFF(node->zoom->area.x, new_frame.origin.x)   ||
                                       AX_DIFF(node->zoom->area.y, new_frame.origin.y)   ||
                                       AX_DIFF(node->zoom->area.w, new_frame.size.width) ||
                                       AX_DIFF(node->zoom->area.h, new_frame.size.height))) {
                        if (space_is_visible(view->sid)) {
                            window_node_flush(node);
                        } else {
                            view_set_flag(view, VIEW_IS_DIRTY);
                        }
                    }
                }
            }
        }
    }
}

static EVENT_HANDLER(WINDOW_MINIMIZED)
{
    struct window *window = event_window_for_token(context);
    if (!window) return;

    if (!__sync_bool_compare_and_swap(&window->id_ptr, &window->id, &window->id)) {
        debug("%s: %d has been marked invalid by the system, ignoring event..\n", __FUNCTION__, window->id);
        return;
    }

    debug("%s: %s %d\n", __FUNCTION__, window->application->name, window->id);
    window_set_flag(window, WINDOW_MINIMIZE);

    if (window_ax_can_move(window)) {
        window_set_flag(window, WINDOW_MOVABLE);
    } else {
        window_clear_flag(window, WINDOW_MOVABLE);
    }

    if (window_ax_can_resize(window)) {
        window_set_flag(window, WINDOW_RESIZABLE);
    } else {
        window_clear_flag(window, WINDOW_RESIZABLE);
    }

    if (window->role) CFRelease(window->role);
    window->role = window_ax_role(window);

    if (window->subrole) CFRelease(window->subrole);
    window->subrole = window_ax_subrole(window);

    if (window->id == g_window_manager.last_window_id) {
        g_window_manager.last_window_id = g_window_manager.focused_window_id;
    }

    struct view *view = window_manager_find_managed_window(&g_window_manager, window);
    if (view) {
        space_manager_untile_window(view, window);
        window_manager_remove_managed_window(&g_window_manager, window->id);
        window_manager_purify_window(&g_window_manager, window);
    }

    event_signal_push(SIGNAL_WINDOW_MINIMIZED, window);
}

static EVENT_HANDLER(WINDOW_DEMINIMIZED)
{
    struct window *window = event_window_for_token(context);
    if (!window) return;

    if (!__sync_bool_compare_and_swap(&window->id_ptr, &window->id, &window->id)) {
        debug("%s: %d has been marked invalid by the system, ignoring event..\n", __FUNCTION__, window->id);
        window_manager_remove_lost_focused_event(&g_window_manager, window->id);
        return;
    }

    window_clear_flag(window, WINDOW_MINIMIZE);

    if (window_ax_can_move(window)) {
        window_set_flag(window, WINDOW_MOVABLE);
    } else {
        window_clear_flag(window, WINDOW_MOVABLE);
    }

    if (window_ax_can_resize(window)) {
        window_set_flag(window, WINDOW_RESIZABLE);
    } else {
        window_clear_flag(window, WINDOW_RESIZABLE);
    }

    if (window->role) CFRelease(window->role);
    window->role = window_ax_role(window);

    if (window->subrole) CFRelease(window->subrole);
    window->subrole = window_ax_subrole(window);

    uint64_t sid = space_manager_active_space();
    if (space_manager_is_window_on_space(sid, window)) {
        debug("%s: window %s %d is deminimized on active space\n", __FUNCTION__, window->application->name, window->id);
        if (window_manager_should_manage_window(window) && !window_manager_find_managed_window(&g_window_manager, window)) {
            struct window *last_window = window_manager_find_window(&g_window_manager, g_window_manager.last_window_id);
            uint32_t insertion_point = last_window && last_window->application->pid != window->application->pid ? last_window->id : 0;
            struct view *view = space_manager_tile_window_on_space_with_insertion_point(&g_space_manager, window, sid, insertion_point);
            if (view && view->layout != VIEW_FLOAT && !window_manager_add_managed_window(&g_window_manager, window, view))
                debug("deminimize: failed to insert window %u on Space %llu\n", window->id, sid);
        }
    } else {
        debug("%s: window %s %d is deminimized on inactive space\n", __FUNCTION__, window->application->name, window->id);
    }

    if (window_manager_find_lost_focused_event(&g_window_manager, window->id)) {
        event_loop_post(&g_event_loop, WINDOW_FOCUSED, (void *)window->event_token, SPACE_FOCUS_REPLAY);
        window_manager_remove_lost_focused_event(&g_window_manager, window->id);
    }

    event_signal_push(SIGNAL_WINDOW_DEMINIMIZED, window);
}

#include "misc/title_observation.h"

// One globally outstanding title read, per-window dirty bit, round-robin
// selection. No mutable window/application pointer crosses to the worker.
// A stuck AX call cannot stall the owner or accumulate worker submissions.
struct title_job {
    AXUIElementRef ref;
    uintptr_t token;
    uint64_t request, started, wall, cpu;
    CFStringRef title;
    AXError error;
    bool success;
};
static dispatch_queue_t title_worker;
static bool title_busy, title_allocation_retry;
static uintptr_t title_last_token;
static uint64_t title_submitted,title_completed,title_applied,title_superseded,
                title_expired,title_failed,title_gone,title_alloc_failed;

static void title_read(struct title_job *job)
{
    uint64_t start=diag_now(),cpu=diag_clock(CLOCK_THREAD_CPUTIME_ID);
    CFTypeRef value=NULL;
    job->error=AXUIElementCopyAttributeValue(job->ref,kAXTitleAttribute,&value);
    if (job->error==kAXErrorSuccess && value && CFGetTypeID(value)==CFStringGetTypeID()) {
        job->title=(CFStringRef)value;
        job->success=true;
        value=NULL;
    } else if (job->error==kAXErrorNoValue ||
               job->error==kAXErrorAttributeUnsupported ||
               (job->error==kAXErrorSuccess && !value)) {
        // A definite absent title is different from transport failure.
        job->success=true;
    }
    if (value) CFRelease(value);
    job->wall=diag_elapsed(start,diag_now());
    job->cpu=diag_elapsed(cpu,diag_clock(CLOCK_THREAD_CPUTIME_ID));
    event_loop_post(&g_event_loop,WINDOW_TITLE_RESULT,job,0);
}

static void title_pump(void)
{
    if (title_busy) return;
    struct window *first=NULL,*next=NULL;
    table_for (struct window *window,g_window_manager.window,{
        if (window->title_dirty && window->ref &&
            __atomic_load_n(&window->id_ptr,__ATOMIC_ACQUIRE)==&window->id) {
            if (!first || window->event_token<first->event_token) first=window;
            if (window->event_token>title_last_token &&
                (!next || window->event_token<next->event_token)) next=window;
        }
    })
    struct window *window=next?next:first;
    if (!window) { title_allocation_retry=false; return; }
    if (!title_worker) title_worker=dispatch_queue_create("yabai.title.observe",DISPATCH_QUEUE_SERIAL);
    struct title_job *job=title_worker?calloc(1,sizeof(*job)):NULL;
    if (!job) { ++title_alloc_failed; title_allocation_retry=true; return; }
    title_allocation_retry=false;
    job->ref=(AXUIElementRef)CFRetain(window->ref);
    job->token=window->event_token;
    job->request=window->title_request;
    job->started=diag_now();
    window->title_dirty=false;
    title_last_token=job->token;
    title_busy=true;
    ++title_submitted;
    dispatch_async(title_worker,^{ title_read(job); });
}

static EVENT_HANDLER(WINDOW_TITLE_CHANGED)
{
    struct window *window = event_consume_ax_window(context,false);
    if (!window || __atomic_load_n(&window->id_ptr,__ATOMIC_ACQUIRE)!=&window->id) return;
    if (!++window->title_request) abort();
    window->title_dirty=true;
    title_pump();
}

static EVENT_HANDLER(WINDOW_TITLE_RESULT)
{
    struct title_job *job=context;
    struct window *window=event_window_for_token((void *)job->token);
    bool live=window && __atomic_load_n(&window->id_ptr,__ATOMIC_ACQUIRE)==&window->id;
    enum title_outcome outcome=title_result_policy(job->token,window?window->event_token:0,
        job->request,window?window->title_request:0,job->started,diag_now(),live,job->success);
    ++title_completed;
    switch (outcome) {
        case TITLE_APPLIED:
            if (window->title) CFRelease(window->title);
            window->title=job->title;
            job->title=NULL;
            ++title_applied;
            event_signal_push(SIGNAL_WINDOW_TITLE_CHANGED,window);
            break;
        case TITLE_SUPERSEDED: ++title_superseded; break;
        case TITLE_EXPIRED: ++title_expired; break;
        case TITLE_FAILED: ++title_failed; break;
        case TITLE_GONE: ++title_gone; break;
    }
    if (diag_level()) {
        if (diag_level()<DIAG_TRACE && job->wall<UINT64_C(50000000))
            ++diag_title_workers_aggregated;
        else diag_record(DIAG_API,DIAG_TITLE_WORKER,job->wall,job->cpu,
            diag_elapsed(job->started,diag_now()),0,outcome);
    }
    if (job->title) CFRelease(job->title);
    CFRelease(job->ref);
    free(job);
    title_busy=false;
    title_pump();
}

// A WindowServer order notification is observed for Mission Control transfers
// even when Dock's AX Expose notifications never arrive. Delay and coalesce
// membership checks; never retile on receipt of an order notification itself.
static uint64_t membership_due[5];
static bool membership_armed[5];
static uint32_t g_space_membership_probe_generation;

// Only the owner reads or updates a slot. It remains armed across dispatch
// and the FIFO until its one callback reaches the owner. A new request
// pushes each deadline forward without allocating another set of timers.
static void membership_arm(unsigned slot, int pass, uint64_t delay)
{
    if (membership_armed[slot]) return;
    membership_armed[slot] = true;
    uint32_t generation = g_space_membership_probe_generation;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)delay), dispatch_get_main_queue(), ^{
        event_loop_post(&g_event_loop, SPACE_MEMBERSHIP_PROBE, (void *)(uintptr_t)generation, pass);
    });
}

static bool space_membership_probe_mismatch(void)
{
    bool mismatch = false;
    table_for (struct window *window, g_window_manager.window, {
        struct view *view = window_manager_find_managed_window(&g_window_manager, window);
        if (view && view->layout != VIEW_FLOAT &&
            !mouse_is_active_move(&g_mouse_state, window)) {
            uint64_t sid = window_single_space(window->id);
            if (sid && sid != view->sid) {
                debug("MC_TRACE membership_mismatch wid=%u managed=%llu actual=%llu\n",
                      window->id, (unsigned long long)view->sid, (unsigned long long)sid);
                mismatch = true;
            }
        }
    })
    return mismatch;
}

static bool space_membership_probe_dock_overlay(void)
{
    // While Mission Control is visibly open, the Space assignment may be
    // provisional. Defer all AX writes until the Dock overlay disappears.
    CFArrayRef list = CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly, 0);
    if (!list) return true; // fail closed
    if (CFGetTypeID(list) != CFArrayGetTypeID()) { CFRelease(list); return true; }
    CFIndex count = CFArrayGetCount(list);
    bool found = count <= 0 || count > 4096;
    for (CFIndex i = 0; !found && i < count; ++i) {
        CFDictionaryRef info = CFArrayGetValueAtIndex(list, i);
        if (!info || CFGetTypeID(info) != CFDictionaryGetTypeID()) { found = true; break; }
        CFStringRef owner = CFDictionaryGetValue(info, kCGWindowOwnerName);
        CFStringRef name = CFDictionaryGetValue(info, kCGWindowName);
        CFNumberRef layer_ref = CFDictionaryGetValue(info, kCGWindowLayer);
        int layer = 0;
        if (!layer_ref || CFGetTypeID(layer_ref) != CFNumberGetTypeID() ||
            !CFNumberGetValue(layer_ref, kCFNumberIntType, &layer)) {
            found = true;
            break;
        }
        if (layer != 18) continue;
        if ((name && CFGetTypeID(name) != CFStringGetTypeID()) ||
            (owner && CFGetTypeID(owner) != CFStringGetTypeID())) {
            found = true;
            break;
        }
        bool unnamed = !name || !CFStringGetLength(name);
        bool possible_dock = !owner || !CFStringGetLength(owner) || CFEqual(owner,CFSTR("Dock"));
        found = unnamed && possible_dock;
    }
    CFRelease(list);
    return found;
}

static void space_membership_probe_schedule(void)
{
    static const uint64_t delays_ms[] = { 300, 750, 1600, 3000, 5000 };
    _Static_assert(array_count(delays_ms) == array_count(membership_due), "membership slots");
    uint64_t timestamp = diag_now();
    if (!timestamp || timestamp > UINT64_MAX - 5*NSEC_PER_SEC) return;
    ++g_space_membership_probe_generation;
    for (unsigned i = 0; i < array_count(delays_ms); ++i) {
        uint64_t delay = delays_ms[i]*NSEC_PER_MSEC;
        membership_due[i] = timestamp + delay;
        membership_arm(i, i+1, delay);
    }
}

static EVENT_HANDLER(SPACE_MEMBERSHIP_PROBE)
{
    if (param1 < 1 || param1 > 65) return;
    unsigned slot = param1 >= 5 ? 4 : (unsigned)param1-1;
    if (!membership_armed[slot]) return;
    membership_armed[slot] = false;
    uint64_t timestamp = diag_now();
    if (!timestamp) return;
    uint32_t generation = g_space_membership_probe_generation;
    // A prior watchdog wake now serves the new fifth pass. Never carry
    // the previous observation's retry count across a new request.
    if ((uint32_t)(uintptr_t)context != generation) param1 = slot+1;
    if (timestamp < membership_due[slot]) {
        membership_arm(slot, param1, membership_due[slot]-timestamp);
        return;
    }
    if (mission_control_is_active() || space_membership_probe_dock_overlay()) {
        debug("MC_TRACE membership_probe deferred pass=%d\n", param1);
        if (param1 >= 5 && param1 < 65 && timestamp <= UINT64_MAX-500*NSEC_PER_MSEC) {
            membership_due[slot] = timestamp + 500*NSEC_PER_MSEC;
            membership_arm(slot, param1+1, 500*NSEC_PER_MSEC);
        }
        return;
    }
    bool membership_mismatch = space_membership_probe_mismatch();
    if (!membership_mismatch) {
        // A former source Space can have the correct tree but stale frames.
        // The first pass is observational; use later settling samples.
        if (param1 > 1) {
            window_manager_reconcile_stale_bsp_geometry(&g_space_manager, &g_window_manager);
        }
        return;
    }
    if (param1 == 1) {
        // The first sample is observational: an order event can precede
        // mouse-up. Later samples require the moved membership to persist.
        debug("MC_TRACE membership_probe unsettled generation=%u\n", generation);
        return;
    }
    debug("MC_TRACE membership_probe reconcile generation=%u pass=%d\n",
          generation, param1);
    window_manager_reconcile_visible_spaces_after_mission_control(
        &g_space_manager, &g_window_manager);
}

static EVENT_HANDLER(SLS_WINDOW_ORDERED)
{
    uint32_t wid = (uint64_t)(intptr_t) context;
    debug("%s: %d\n", __FUNCTION__, wid);
    struct window_node *node = table_find(&g_window_manager.insert_feedback, &wid);
    if (node) SLSOrderWindow(g_connection, node->feedback_window.id, 1, node->window_order[0]);
    // Only schedule when the ordered window is known to yabai. Every order
    // does not imply a transfer; the delayed probe checks actual membership.
    if (window_manager_find_window(&g_window_manager, wid)) {
        space_membership_probe_schedule();
    }
}

static EVENT_HANDLER(SLS_WINDOW_DESTROYED)
{
    uint32_t wid = (uint64_t)(intptr_t) context;
    debug("%s: %d\n", __FUNCTION__, wid);

    struct window *window = window_manager_find_window(&g_window_manager, wid);
    if (!window) return;

    if (!__sync_bool_compare_and_swap(&window->id_ptr, &window->id, &window->id)) {
        debug("%s: %d has been marked invalid by the system, ignoring event..\n", __FUNCTION__, wid);
        return;
    }

    // 804 carries only an ID. A queued event can outlive its registration.
    // Require an independent, successful empty singleton query before using
    // the current token. The token-bearing AX path remains authoritative.
    CFNumberRef id = CFNumberCreate(NULL, kCFNumberSInt32Type, &wid);
    if (!id) return;
    const void *values[] = {id};
    CFArrayRef ids = CFArrayCreate(NULL, values, 1, &kCFTypeArrayCallBacks);
    CFRelease(id);
    if (!ids) return;
    CFTypeRef query = SLSWindowQueryWindows(g_connection, ids, 1);
    CFTypeRef iterator = query ? SLSWindowQueryResultCopyWindows(query) : NULL;
    bool absent = iterator && SLSWindowIteratorGetCount(iterator) == 0 &&
                  !SLSWindowIteratorAdvance(iterator);
    if (iterator) CFRelease(iterator);
    if (query) CFRelease(query);
    CFRelease(ids);
    if (!absent) return;

    EVENT_HANDLER_WINDOW_DESTROYED((void *)window->event_token, 0);
}

static void mission_control_finish(void);
static bool mc_exit_pending;
static unsigned mc_exit_samples, mc_clear_samples;
static uint64_t mc_exit_deadline;
static uint64_t mc_exit_unconfirmed, mc_recovered_exits;
static void float_recovery_pump(void);

static void mouse_cancel_active_gesture(void)
{
    // The release may be intercepted by Mission Control or arrive after exit.
    // Abandon the gesture without committing a resize or drop.
    if (g_mouse_state.window || g_mouse_state.feedback_node || g_mouse_state.preview_resize_active ||
        g_mouse_state.current_action != MOUSE_MODE_NONE) mouse_cancel_gesture(&g_mouse_state);
}

static bool mission_control_begin(enum mission_control_mode mode)
{
    // Renewed enter evidence invalidates an earlier AX exit witness.
    mc_exit_pending = false;
    if (mission_control_is_active()) {
        // A named Spaces bar can clarify an earlier AX notification.
        // Preserve one enter signal and one generation for the whole session.
        if (mode == MISSION_CONTROL_MODE_SHOW_ALL_WINDOWS)
            g_mission_control_mode = mode;
        return false;
    }
    ++g_mission_control_reconcile_generation;
    g_mission_control_mode = mode;
    mouse_cancel_active_gesture();
    event_signal_push(SIGNAL_MISSION_CONTROL_ENTER, (void *)(uintptr_t)mode);
    return true;
}

static EVENT_HANDLER(SLS_SPACE_CREATED)
{
    uint64_t sid = (uint64_t)(intptr_t) context;
    if (!sid) return;
    int type = SLSSpaceGetType(g_connection, sid);

    if (type == 3 && workspace_is_macos_goldengate()) {
        CFStringRef name = SLSSpaceCopyName(g_connection, sid);
        bool marker = mission_control_marker_name(name);
        if (name) CFRelease(name);
        debug("MC_TRACE temporary Space sid=%llu marker=%d destroy_subscription=%d\n",
              sid, marker, mission_control_destroy_subscribed);
        if (marker && mission_control_destroy_subscribed && mission_control_track_space(sid))
            mission_control_begin(MISSION_CONTROL_MODE_SHOW_ALL_WINDOWS);
        return;
    }
    if (type == 0 || type == 4) {
        for (int i = 0; i < array_count(mission_control_spaces); ++i) {
            if (mission_control_spaces[i].sid != sid) continue;
            if (mission_control_spaces[i].active) return;
            mission_control_spaces[i].sid = 0;
        }
        debug("%s: %lld, %d\n", __FUNCTION__, sid, type);
        struct view *created = space_manager_find_view(&g_space_manager, sid);
        if (created) created->retirement_token = 0;
        event_signal_push(SIGNAL_SPACE_CREATED, context);
    }
}

static EVENT_HANDLER(SLS_SPACE_DESTROYED)
{
    uint64_t sid = (uint64_t)(intptr_t) context;
    if (!sid) return;
    for (int i = 0; i < array_count(mission_control_spaces); ++i) {
        if (mission_control_spaces[i].sid != sid) continue;
        if (!mission_control_spaces[i].active) return;
        mission_control_spaces[i].active = false;
        debug("MC_TRACE temporary Space destroyed sid=%llu\n", sid);
        if (!mission_control_has_marker()) mission_control_finish();
        return;
    }
    struct view *view = table_find(&g_space_manager.view, &sid);
    if (!view || view->retirement_token) return;
    static unsigned next_token;
    if (++next_token > INT_MAX) next_token = 1;
    view->retirement_token = next_token;
    int token = (int)next_token;
    // Only immutable numbers cross the queue. A creation or reconnect
    // invalidates the token before a recycled ID can be acted upon.
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 150 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        event_loop_post(&g_event_loop, SPACE_RETIRE_CHECK, (void *)(uintptr_t)sid, token);
    });
}

static bool space_retirement_observed(uint64_t sid)
{
    uint32_t ids[33], count = 0;
    if (CGGetActiveDisplayList(33,ids,&count)!=kCGErrorSuccess || !count || count>32) return false;
    CFStringRef active[32] = {0};
    for (unsigned i=0; i<count; ++i) active[i] = display_uuid(ids[i]);
    struct diag_span span = diag_span_begin();
    CFArrayRef displays = SLSCopyManagedDisplaySpaces(g_connection);
    diag_span_end(span,DIAG_SLS_DISPLAY_SPACES,displays?0:-1);
    bool confirmed = display_inventory_excludes(displays,active,count,sid);
    if (displays) CFRelease(displays);
    for (unsigned i=0; i<count; ++i) if (active[i]) CFRelease(active[i]);
    return confirmed;
}

static EVENT_HANDLER(SPACE_RETIRE_CHECK)
{
    uint64_t sid = (uint64_t)(uintptr_t)context;
    struct view *view = table_find(&g_space_manager.view,&sid);
    if (!view || param1<=0 || view->retirement_token!=(unsigned)param1) return;
    view->retirement_token = 0;
    if (mission_control_space_known(sid) || !space_retirement_observed(sid)) {
        debug("Space retirement unconfirmed sid=%llu\n", sid);
        return;
    }
    ++diag_epoch;
    mouse_cancel_active_gesture();
    space_manager_remove_label_for_space(&g_space_manager,sid);
    table_remove(&g_space_manager.view,&sid);
    view_destroy(view);
    free(view);
    event_signal_push(SIGNAL_SPACE_DESTROYED,context);
}

static EVENT_HANDLER(SPACE_CHANGED)
{
    // Preview overlays must not outlive the Space on which they were drawn.
    focus_reconcile_pending=false;
    uint64_t sid=space_manager_active_space();
    uint32_t did=sid?space_display_id(sid):0;
    if(!sid || !did || mission_control_space_known(sid) || display_space_id(did)!=sid) return;
    space_manager_gesture_observe(did,sid);
    mouse_abort_bsp_preview_gesture(&g_mouse_state);
    if(g_display_manager.current_display_id!=did) {
        g_display_manager.last_display_id=g_display_manager.current_display_id;
        g_display_manager.current_display_id=did;
    }
    if(g_space_manager.current_space_id!=sid) {
        g_space_manager.last_space_id=g_space_manager.current_space_id;
        g_space_manager.current_space_id=sid;
    }

    if (g_window_manager.menubar_opacity != 1.0f) {
        float alpha = space_is_fullscreen(g_space_manager.current_space_id) ? 1.0f : g_window_manager.menubar_opacity;
        SLSSetMenuBarInsetAndAlpha(g_connection, 0, 1, alpha);
    }

    debug("%s: %lld\n", __FUNCTION__, g_space_manager.current_space_id);
    struct view *view = space_manager_find_view(&g_space_manager, g_space_manager.current_space_id);

    if (space_manager_refresh_application_windows(&g_space_manager)) {
        struct window *focused_window = window_manager_focused_window(&g_window_manager);
        if (focused_window && window_manager_find_lost_focused_event(&g_window_manager, focused_window->id)) {
            window_did_receive_focus(&g_window_manager, &g_mouse_state, focused_window);
            window_manager_remove_lost_focused_event(&g_window_manager, focused_window->id);
        }
    }

    if (!mission_control_is_active() && space_is_user(g_space_manager.current_space_id)) {
        window_manager_validate_and_check_for_windows_on_space(&g_space_manager, &g_window_manager, g_space_manager.current_space_id);

        if (view_is_invalid(view)) {
            view_update(view);
        }

        if (view_is_dirty(view)) {
            window_node_flush(view->root);
            view_clear_flag(view, VIEW_IS_DIRTY);
        }
    }

    event_signal_push(SIGNAL_SPACE_CHANGED, NULL);
}

static EVENT_HANDLER(DISPLAY_CHANGED)
{
    focus_reconcile_pending=false;
    uint32_t new_did=display_manager_active_display_id();
    uint64_t new_sid=new_did?display_space_id(new_did):0;
    // Validate the pair before publishing either cached field.
    if(!new_did || !new_sid || mission_control_space_known(new_sid) || space_display_id(new_sid)!=new_did) return;
    space_manager_gesture_observe(new_did,new_sid);
    if(g_display_manager.current_display_id==new_did && g_space_manager.current_space_id==new_sid) return;
    mouse_abort_bsp_preview_gesture(&g_mouse_state);
    if(g_display_manager.current_display_id!=new_did) {
        g_display_manager.last_display_id=g_display_manager.current_display_id;
        g_display_manager.current_display_id=new_did;
    }
    if(g_space_manager.current_space_id!=new_sid) {
        g_space_manager.last_space_id=g_space_manager.current_space_id;
        g_space_manager.current_space_id=new_sid;
    }

    if (g_window_manager.menubar_opacity != 1.0f) {
        float alpha = space_is_fullscreen(g_space_manager.current_space_id) ? 1.0f : g_window_manager.menubar_opacity;
        SLSSetMenuBarInsetAndAlpha(g_connection, 0, 1, alpha);
    }

    debug("%s: %d %lld\n", __FUNCTION__, g_display_manager.current_display_id, g_space_manager.current_space_id);
    struct view *view = space_manager_find_view(&g_space_manager, g_space_manager.current_space_id);

    if (space_manager_refresh_application_windows(&g_space_manager)) {
        struct window *focused_window = window_manager_focused_window(&g_window_manager);
        if (focused_window && window_manager_find_lost_focused_event(&g_window_manager, focused_window->id)) {
            window_did_receive_focus(&g_window_manager, &g_mouse_state, focused_window);
            window_manager_remove_lost_focused_event(&g_window_manager, focused_window->id);
        }
    }

    if (!mission_control_is_active() && space_is_user(g_space_manager.current_space_id)) {
        window_manager_validate_and_check_for_windows_on_space(&g_space_manager, &g_window_manager, g_space_manager.current_space_id);

        if (view_is_invalid(view)) {
            view_update(view);
        }

        if (view_is_dirty(view)) {
            window_node_flush(view->root);
            view_clear_flag(view, VIEW_IS_DIRTY);
        }
    }

    event_signal_push(SIGNAL_DISPLAY_CHANGED, NULL);
}

static EVENT_HANDLER(DISPLAY_ADDED)
{
    mouse_abort_bsp_preview_gesture(&g_mouse_state);
    uint32_t did = (uint32_t)(intptr_t) context;
    debug("%s: %d\n", __FUNCTION__, did);
    if (space_manager_handle_display_add(&g_space_manager, did))
        window_manager_handle_display_add_and_remove(&g_space_manager, &g_window_manager, did);
    else
        debug("display reconnect: unknown or conflicting Space identities on display %u\n", did);
    event_signal_push(SIGNAL_DISPLAY_ADDED, context);
}

static EVENT_HANDLER(DISPLAY_REMOVED)
{
    mouse_abort_bsp_preview_gesture(&g_mouse_state);
    uint32_t did = (uint32_t)(intptr_t) context;
    debug("%s: %d\n", __FUNCTION__, did);
    display_manager_remove_label_for_display(&g_display_manager, did);
    window_manager_handle_display_add_and_remove(&g_space_manager, &g_window_manager, display_manager_main_display_id());
    event_signal_push(SIGNAL_DISPLAY_REMOVED, context);
}

static EVENT_HANDLER(DISPLAY_MOVED)
{
    mouse_abort_bsp_preview_gesture(&g_mouse_state);
    uint32_t did = (uint32_t)(intptr_t) context;
    debug("%s: %d\n", __FUNCTION__, did);
    space_manager_mark_spaces_invalid(&g_space_manager);
    event_signal_push(SIGNAL_DISPLAY_MOVED, context);
}

static EVENT_HANDLER(DISPLAY_RESIZED)
{
    mouse_abort_bsp_preview_gesture(&g_mouse_state);
    uint32_t did = (uint32_t)(intptr_t) context;
    debug("%s: %d\n", __FUNCTION__, did);
    space_manager_mark_spaces_invalid_for_display(&g_space_manager, did);
    event_signal_push(SIGNAL_DISPLAY_RESIZED, context);
}

static EVENT_HANDLER(MOUSE_TAP_DISABLED)
{
    mouse_handler_disabled(&g_mouse_state, (unsigned)param1);
}

static EVENT_HANDLER(MOUSE_TAP_RETRY)
{
    mouse_handler_retry(&g_mouse_state);
}

// Owner only. A throttled drag authorizes one terminal sample, never a
// callback after release or a resize of another registration or layout.
static struct mouse_resize_session {
    uintptr_t token;
    uint64_t epoch, sid;
    enum view_type layout;
    bool live, preview, deferred;
} resize_session;

static bool mouse_resize_current(struct view *view)
{
    struct window *window = g_mouse_state.window;
    return window->event_token == resize_session.token && resize_session.token &&
           window_manager_find_window(&g_window_manager, window->id) == window &&
           diag_epoch == resize_session.epoch &&
           (view ? view->sid : 0) == resize_session.sid &&
           (view ? view->layout : VIEW_DEFAULT) == resize_session.layout &&
           g_mouse_state.bsp_live_resize == resize_session.live &&
           g_mouse_state.bsp_resize_preview == resize_session.preview;
}

static bool mouse_resize_step(struct view *view, CGPoint point, bool release)
{
    bool is_bsp_preview = g_mouse_state.preview_resize_active;
    bool is_bsp_live = !is_bsp_preview && g_mouse_state.bsp_live_resize &&
                       view && view->layout == VIEW_BSP;

    uint64_t event_time = read_os_timer();
    // Subtract nanoseconds before any conversion. Absolute uptime loses
    // an entire resize interval when rounded to a float on long sessions.
    uint64_t last = g_mouse_state.last_moved_time;
    uint64_t interval = (is_bsp_live ? 33 : 16) * NSEC_PER_MSEC;
    resize_session.deferred = false;
    if (last && event_time < last) return false;
    if (!release && last && event_time - last < interval) {
        resize_session.deferred = true;
        return false;
    }

    int dx = point.x - g_mouse_state.down_location.x;
    int dy = point.y - g_mouse_state.down_location.y;
    if (abs(dx) < 2 && abs(dy) < 2) return false;

    bool step_applied = false;
    if (is_bsp_live || is_bsp_preview) {
        uint8_t direction = 0;
        if (dx != 0) {
            if (g_mouse_state.direction & HANDLE_LEFT) direction |= HANDLE_LEFT;
            if (g_mouse_state.direction & HANDLE_RIGHT) direction |= HANDLE_RIGHT;
        }
        if (dy != 0) {
            if (g_mouse_state.direction & HANDLE_TOP) direction |= HANDLE_TOP;
            if (g_mouse_state.direction & HANDLE_BOTTOM) direction |= HANDLE_BOTTOM;
        }

        if (direction != 0) {
            if (is_bsp_preview) {
                step_applied = bsp_resize_preview_adjust(view, direction, dx, dy);
                if (step_applied) g_mouse_state.live_resized = true;
            } else {
                enum window_op_error err = window_manager_resize_window_relative(&g_window_manager, g_mouse_state.window, direction, dx, dy, false);
                if (err == WINDOW_OP_ERROR_SUCCESS) {
                    g_mouse_state.live_resized = true;
                    step_applied = true;
                }
            }
            // Never freely resize a managed BSP tile on an unsupported axis.
        }
    } else {
        // Classic mode resizes only the grabbed client until mouse-up.
        struct window *window = g_mouse_state.window;
        CGRect frame = window->frame;
        if (release) {
            // AX notifications can lag the last accepted step. Resolve the
            // terminal request from the original frame and total travel.
            frame = g_mouse_state.window_frame;
            dx = point.x - g_mouse_state.origin_location.x;
            dy = point.y - g_mouse_state.origin_location.y;
        }
        window_manager_resize_window_relative_internal(window, frame, g_mouse_state.direction, dx, dy, false);
        step_applied = true;
    }

    g_mouse_state.last_moved_time = event_time;
    if (step_applied) {
        // Preserve unconsumed pointer displacement after an AX rejection
        // so a subsequent sample can cross a size-quantization threshold.
        g_mouse_state.down_location = point;
        g_mouse_state.resize_applied = true;
    }
    return step_applied;
}

static EVENT_HANDLER(MOUSE_DOWN)
{
    if (mission_control_is_active())                     goto out;
    if (g_mouse_state.current_action != MOUSE_MODE_NONE) goto out;

    CGPoint point = CGEventGetLocation(context);
    debug("%s: %.2f, %.2f\n", __FUNCTION__, point.x, point.y);

    struct window *window = window_manager_find_window_at_point(&g_window_manager, point);
    if (!window || window_check_flag(window, WINDOW_FULLSCREEN)) goto out;

    g_mouse_state.window = window;
    g_mouse_state.window_frame = g_mouse_state.window->frame;
    g_mouse_state.down_location = point;
    g_mouse_state.origin_location = point;
    g_mouse_state.resize_applied = false;
    g_mouse_state.preview_resize_active = false;
    g_mouse_state.direction = 0;

    int64_t button = CGEventGetIntegerValueField(context, kCGMouseEventButtonNumber);
    uint8_t mod = (uint8_t) param1;

    if (button == kCGMouseButtonLeft && __atomic_load_n(&g_mouse_state.modifier, __ATOMIC_RELAXED) == mod) {
        g_mouse_state.current_action = g_mouse_state.action1;
    } else if (button == kCGMouseButtonRight && __atomic_load_n(&g_mouse_state.modifier, __ATOMIC_RELAXED) == mod) {
        g_mouse_state.current_action = g_mouse_state.action2;
    }

    if (g_mouse_state.current_action == MOUSE_MODE_RESIZE) {
        g_mouse_state.last_moved_time = 0;
        g_mouse_state.live_resized = false;
        struct view *resize_view = window_manager_find_managed_window(&g_window_manager, window);
        resize_session = (struct mouse_resize_session) {
            .token = window->event_token, .epoch = diag_epoch,
            .sid = resize_view ? resize_view->sid : 0,
            .layout = resize_view ? resize_view->layout : VIEW_DEFAULT,
            .live = g_mouse_state.bsp_live_resize, .preview = g_mouse_state.bsp_resize_preview
        };
        if (resize_view && resize_view->layout == VIEW_BSP) {
            if (g_mouse_state.bsp_resize_preview) {
                g_mouse_state.preview_resize_active = bsp_resize_preview_begin(resize_view, window->id);
                if (!g_mouse_state.preview_resize_active) {
                    // Do not silently fall back to real-window mutation.
                    debug("bsp_resize_preview: could not start gesture\n");
                    g_mouse_state.current_action = MOUSE_MODE_NONE;
                    g_mouse_state.window = NULL;
                    goto out;
                }
            } else if (g_mouse_state.bsp_live_resize) {
                view_clear_live_resize_requests(resize_view);
            }
        }
        CGPoint frame_mid = { CGRectGetMidX(g_mouse_state.window_frame), CGRectGetMidY(g_mouse_state.window_frame) };
        if (point.x < frame_mid.x) g_mouse_state.direction |= HANDLE_LEFT;
        if (point.y < frame_mid.y) g_mouse_state.direction |= HANDLE_TOP;
        if (point.x > frame_mid.x) g_mouse_state.direction |= HANDLE_RIGHT;
        if (point.y > frame_mid.y) g_mouse_state.direction |= HANDLE_BOTTOM;
    }

out:
    CFRelease(context);
}

static EVENT_HANDLER(MOUSE_UP)
{
    if (mission_control_is_active()) goto out;
    if (!g_mouse_state.window)       goto res;

    if (!__sync_bool_compare_and_swap(&g_mouse_state.window->id_ptr, &g_mouse_state.window->id, &g_mouse_state.window->id)) {
        debug("%s: %d has been marked invalid by the system, ignoring event..\n", __FUNCTION__, g_mouse_state.window->id);
        goto err;
    }

    if (window_check_flag(g_mouse_state.window, WINDOW_FULLSCREEN)) {
        debug("%s: %d is transitioning into native-fullscreen mode, ignoring event..\n", __FUNCTION__, g_mouse_state.window->id);
        goto err;
    }

    CGPoint point = CGEventGetLocation(context);
    debug("%s: %.2f, %.2f\n", __FUNCTION__, point.x, point.y);

    struct view *src_view = window_manager_find_managed_window(&g_window_manager, g_mouse_state.window);
    bool resizing = g_mouse_state.current_action == MOUSE_MODE_RESIZE;
    if (resizing) {
        if (!mouse_resize_current(src_view) ||
            (resize_session.deferred && src_view &&
             (view_is_invalid(src_view) || !space_is_visible(src_view->sid) ||
              !space_manager_confirm_window_on_space(src_view->sid, g_mouse_state.window->id)))) {
            mouse_cancel_gesture(&g_mouse_state);
            goto out;
        }
        // Use the newest release point only if a real drag was throttled.
        // An accepted drag, stationary click or synthetic up needs no replay.
        if (resize_session.deferred && mouse_gesture_moved(&g_mouse_state, point)) {
            bool applied = mouse_resize_step(src_view, point, true);
            if (applied && src_view && !g_mouse_state.live_resized) {
                // Classic grid reconciliation needs observed geometry. A
                // cached pre-release frame cannot confirm the final write.
                CGRect actual = window_ax_frame(g_mouse_state.window);
                if (!(actual.size.width > 0 && actual.size.height > 0)) goto err;
                g_mouse_state.window->frame = actual;
            }
        }
    }
    if (!src_view) goto err;

    if (g_mouse_state.preview_resize_active) {
        // Preview commits are semantic resize gestures, never window drops.
        // Do not run generic mouse-up classification against optimistic AX
        // frame caches: it can misinterpret a top-edge resize as a move.
        bool changed = g_mouse_state.live_resized;
        if (!bsp_resize_preview_commit(src_view) && changed) {
            debug("bsp_resize_preview: canceled stale or invalid preview\n");
        }
        view_clear_live_resize_requests(src_view);
        goto err;
    }

    // A cross-display move can complete before its AX moved notification is
    // processed. Use the actual release-time frame to classify the drop.
    if (g_mouse_state.current_action == MOUSE_MODE_MOVE) {
        CGRect actual = window_ax_frame(g_mouse_state.window);
        if (actual.size.width > 0.0f && actual.size.height > 0.0f) {
            g_mouse_state.window->frame = actual;
        }
    }

    struct mouse_window_info info;
    mouse_window_info_populate(&g_mouse_state, &info);

    bool cursor_moved = mouse_gesture_moved(&g_mouse_state, point);

    // Mouse-up commits the drop. Source BSP flushes must include the
    // previously dragged window again, even though its pointer remains set.
    g_mouse_state.current_action = MOUSE_MODE_NONE;

    if (!resizing && cursor_moved && info.changed_position && !info.changed_size) {
        uint64_t cursor_sid = display_space_id(display_manager_point_display_id(point));
        struct view *dst_view = space_manager_find_view(&g_space_manager, cursor_sid);

        struct window *window = window_manager_find_window_at_point_filtering_window(&g_window_manager, point, g_mouse_state.window->id);
        if (!window) window = window_manager_find_window_at_point(&g_window_manager, point);
        if (window == g_mouse_state.window) window = NULL;

        struct window_node *a_node = view_find_window_node(src_view, g_mouse_state.window->id);
        struct window_node *b_node = window ? view_find_window_node(dst_view, window->id) : NULL;

        if (a_node && b_node && a_node != b_node) {
            if (g_mouse_state.feedback_node) {
                g_mouse_state.feedback_node->insert_dir = 0;
                insert_feedback_destroy(g_mouse_state.feedback_node);
                g_mouse_state.feedback_node = NULL;
            }

            enum mouse_drop_action drop_action = mouse_determine_drop_action(&g_mouse_state, a_node, window, point);
            switch (drop_action) {
            case MOUSE_DROP_ACTION_STACK: {
                mouse_drop_action_stack(&g_window_manager, src_view, g_mouse_state.window, dst_view, window);
            } break;
            case MOUSE_DROP_ACTION_SWAP: {
                mouse_drop_action_swap(&g_window_manager, src_view, a_node, g_mouse_state.window, dst_view, b_node, window);
            } break;
            case MOUSE_DROP_ACTION_WARP_TOP: {
                mouse_drop_action_warp(&g_window_manager, src_view, a_node, g_mouse_state.window, dst_view, b_node, window, SPLIT_X, CHILD_FIRST);
            } break;
            case MOUSE_DROP_ACTION_WARP_RIGHT: {
                mouse_drop_action_warp(&g_window_manager, src_view, a_node, g_mouse_state.window, dst_view, b_node, window, SPLIT_Y, CHILD_SECOND);
            } break;
            case MOUSE_DROP_ACTION_WARP_BOTTOM: {
                mouse_drop_action_warp(&g_window_manager, src_view, a_node, g_mouse_state.window, dst_view, b_node, window, SPLIT_X, CHILD_SECOND);
            } break;
            case MOUSE_DROP_ACTION_WARP_LEFT: {
                mouse_drop_action_warp(&g_window_manager, src_view, a_node, g_mouse_state.window, dst_view, b_node, window, SPLIT_Y, CHILD_FIRST);
            } break;
            case MOUSE_DROP_ACTION_NONE: {
                /* silence compiler warning.. */
            } break;
            }
        } else if (a_node) {
            mouse_drop_no_target(&g_space_manager, &g_window_manager, src_view, dst_view, g_mouse_state.window, a_node);
        }
    } else if (cursor_moved && (info.changed_position || info.changed_size)) {
        if (!g_mouse_state.live_resized) {
            mouse_drop_try_adjust_bsp_grid(&g_window_manager, src_view, g_mouse_state.window, &info);
        }
    }

    if (g_mouse_state.live_resized) {
        // AX events resume normal cache ownership after the gesture ends.
        view_clear_live_resize_requests(src_view);
    }

err:
    g_mouse_state.window = NULL;
res:
    if (g_mouse_state.feedback_node) {
        g_mouse_state.feedback_node->insert_dir = 0;
        insert_feedback_destroy(g_mouse_state.feedback_node);
    }
    bsp_resize_preview_cancel();
    g_mouse_state.preview_resize_active = false;
    g_mouse_state.live_resized = false;
    g_mouse_state.resize_applied = false;
    g_mouse_state.current_action = MOUSE_MODE_NONE;
out:
    if (mission_control_is_active()) mouse_cancel_active_gesture();
    CFRelease(context);
}

static EVENT_HANDLER(MOUSE_DRAGGED)
{
    if (mission_control_is_active()) {
        mouse_abort_bsp_preview_gesture(&g_mouse_state);
        goto out;
    }
    if (!g_mouse_state.window) goto out;

    if (!__sync_bool_compare_and_swap(&g_mouse_state.window->id_ptr, &g_mouse_state.window->id, &g_mouse_state.window->id)) {
        debug("%s: %d has been marked invalid by the system, ignoring event..\n", __FUNCTION__, g_mouse_state.window->id);
        g_mouse_state.window = NULL;
        g_mouse_state.current_action = MOUSE_MODE_NONE;
        bsp_resize_preview_cancel();
        g_mouse_state.preview_resize_active = false;
        CFRelease(context);
        return;
    }

    CGPoint point = CGEventGetLocation(context);
    debug("%s: %.2f, %.2f\n", __FUNCTION__, point.x, point.y);

    if (g_mouse_state.current_action == MOUSE_MODE_MOVE) {
        CGPoint new_point = { g_mouse_state.window_frame.origin.x + (point.x - g_mouse_state.down_location.x),
                              g_mouse_state.window_frame.origin.y + (point.y - g_mouse_state.down_location.y) };

        uint32_t did = display_manager_point_display_id(new_point);
        if (did) {
            CGRect bounds = display_bounds_constrained(did, false);
            if (new_point.y < bounds.origin.y) new_point.y = bounds.origin.y;
        }

        if (!scripting_addition_move_window(g_mouse_state.window->id, new_point.x, new_point.y)) {
            window_manager_move_window(g_mouse_state.window, new_point.x, new_point.y);
        }
    } else if (g_mouse_state.current_action == MOUSE_MODE_RESIZE) {
        struct view *view = window_manager_find_managed_window(&g_window_manager, g_mouse_state.window);
        if (mouse_resize_current(view)) mouse_resize_step(view, point, false);
        else mouse_cancel_gesture(&g_mouse_state);
        goto out;
    }

    struct view *src_view = window_manager_find_managed_window(&g_window_manager, g_mouse_state.window);
    if (!src_view) goto out;

    struct mouse_window_info info;
    mouse_window_info_populate(&g_mouse_state, &info);

    if (info.changed_position && !info.changed_size) {
        uint64_t cursor_sid = display_space_id(display_manager_point_display_id(point));
        struct view *dst_view = space_manager_find_view(&g_space_manager, cursor_sid);

        struct window *window = window_manager_find_window_at_point_filtering_window(&g_window_manager, point, g_mouse_state.window->id);
        if (!window) window = window_manager_find_window_at_point(&g_window_manager, point);
        if (window == g_mouse_state.window) window = NULL;

        struct window_node *a_node = view_find_window_node(src_view, g_mouse_state.window->id);
        struct window_node *b_node = window ? view_find_window_node(dst_view, window->id) : NULL;

        if (a_node && b_node && a_node != b_node) {
            if (g_mouse_state.feedback_node && g_mouse_state.feedback_node != b_node) {
                g_mouse_state.feedback_node->insert_dir = 0;
                insert_feedback_destroy(g_mouse_state.feedback_node);
            }

            int insert_dir = 0;
            enum mouse_drop_action drop_action = mouse_determine_drop_action(&g_mouse_state, a_node, window, point);
            switch (drop_action) {
            case MOUSE_DROP_ACTION_STACK: {
                insert_dir = STACK;
            } break;
            case MOUSE_DROP_ACTION_SWAP: {
                insert_dir = STACK;
            } break;
            case MOUSE_DROP_ACTION_WARP_TOP: {
                insert_dir = DIR_NORTH;
            } break;
            case MOUSE_DROP_ACTION_WARP_RIGHT: {
                insert_dir = DIR_EAST;
            } break;
            case MOUSE_DROP_ACTION_WARP_BOTTOM: {
                insert_dir = DIR_SOUTH;
            } break;
            case MOUSE_DROP_ACTION_WARP_LEFT: {
                insert_dir = DIR_WEST;
            } break;
            case MOUSE_DROP_ACTION_NONE: {
                /* silence compiler warning.. */
            } break;
            }

            // A stack target previews the whole stack, never a split edge.
            if (insert_dir && dst_view->layout == VIEW_STACK) insert_dir = STACK;

            if (b_node->insert_dir != insert_dir) {
                b_node->insert_dir = insert_dir;
                insert_feedback_show(b_node);
                g_mouse_state.feedback_node = b_node;
            }
        } else if (!b_node) {
            if (g_mouse_state.feedback_node) {
                g_mouse_state.feedback_node->insert_dir = 0;
                insert_feedback_destroy(g_mouse_state.feedback_node);
                g_mouse_state.feedback_node = NULL;
            }
        }
    }

out:
    CFRelease(context);
}

static EVENT_HANDLER(MOUSE_MOVED)
{
    if (g_window_manager.ffm_mode == FFM_DISABLED || open_menu_count) goto out;
    if (mission_control_is_active())               goto out;
    if (g_mouse_state.ffm_window_id)               goto out;

    if (__atomic_load_n(&__pending_gesture, __ATOMIC_RELAXED)) goto out;
    uint64_t last_gesture_time = __atomic_load_n(&__last_gesture_time, __ATOMIC_RELAXED);
    float dt = ((float) read_os_timer() - last_gesture_time) * (1000.0f / (float)read_os_freq());
    if (dt < 1250.0f) goto out;

    CGPoint point = CGEventGetLocation(context);

    struct window *focused_window = window_manager_find_window(&g_window_manager, g_window_manager.focused_window_id);
    if (focused_window && window_check_rule_flag(focused_window, WINDOW_RULE_FFM) && !window_check_rule_flag(focused_window, WINDOW_RULE_FFM_VALUE)) goto out;

    struct window *window = window_manager_find_window_at_point(&g_window_manager, point);

    if (window) {
        if (window->id == g_window_manager.focused_window_id) goto out;
        if (!window_manager_is_window_eligible(window))       goto out;
        if (window_check_rule_flag(window, WINDOW_RULE_FFM) && !window_check_rule_flag(window, WINDOW_RULE_FFM_VALUE)) goto out;

        if (g_window_manager.ffm_mode == FFM_AUTOFOCUS) {

            //
            // NOTE(asmvik): Look for a window with role AXSheet or AXDrawer
            // and forward focus to it because we are not allowed to focus the main
            // window in these cases.
            //

            CFArrayRef window_list = SLSCopyAssociatedWindows(g_connection, window->id);
            if (window_list) {
                int window_count = CFArrayGetCount(window_list);

                uint32_t child_wid;
                for (int i = 0; i < window_count; ++i) {
                    CFNumberGetValue(CFArrayGetValueAtIndex(window_list, i), kCFNumberSInt32Type, &child_wid);
                    struct window *child = window_manager_find_window(&g_window_manager, child_wid);
                    if (!child) continue;

                    CFTypeRef role = window_role(child);
                    if (!role) continue;

                    bool valid = CFEqual(role, kAXSheetRole) || CFEqual(role, kAXDrawerRole);
                    CFRelease(role);

                    if (valid) {
                        window = child;
                        break;
                    }
                }

                CFRelease(window_list);
            }

            window_manager_focus_window_without_raise(&window->application->psn, window->id);
            g_mouse_state.ffm_window_id = window->id;
        } else if (g_window_manager.ffm_mode == FFM_AUTORAISE) {

            //
            // NOTE(asmvik): If any **floating** window would be fully occluded by
            // autoraising the window below the cursor we do not actually perform the
            // focus change, as it is likely that the user is trying to reach for the
            // smaller window that sits on top of the window we would otherwise raise.
            //

            bool occludes_window = false;

            int window_count;
            uint32_t *window_list = space_window_list(g_space_manager.current_space_id, &window_count, false);

            if (window_list) {
                for (int i = 0; i < window_count; ++i) {
                    uint32_t wid = window_list[i];
                    if (wid == window->id) break;

                    struct window *sub_window = window_manager_find_window(&g_window_manager, wid);
                    if (!sub_window) continue;

                    if (!window_check_flag(sub_window, WINDOW_FLOAT))                     continue;
                    if (window_level(window->id) != window_level(sub_window->id))         continue;
                    if (window_sub_level(window->id) != window_sub_level(sub_window->id)) continue;

                    if (CGRectContainsRect(window->frame, sub_window->frame)) {
                        occludes_window = true;
                        break;
                    }
                }
            }

            if (!occludes_window) {
                window_manager_focus_window_with_raise(&window->application->psn, window->id, window->ref);
                g_mouse_state.ffm_window_id = window->id;
            }
        }
    } else {
        uint32_t cursor_did = display_manager_point_display_id(point);
        if (g_display_manager.current_display_id == cursor_did) goto out;

        CGRect bounds = display_bounds_constrained(cursor_did, false);
        if (!cgrect_contains_point(bounds, point)) goto out;

        uint32_t wid = display_manager_focus_display_with_window_at_point(point);
        if (!wid) display_manager_set_active_display_id(cursor_did);
        g_mouse_state.ffm_window_id = wid;
    }

out:
    CFRelease(context);
}

static EVENT_HANDLER(MISSION_CONTROL_SHOW_ALL_WINDOWS)
{
    if (mission_control_current_observer(context))
        mission_control_begin(MISSION_CONTROL_MODE_SHOW_ALL_WINDOWS);
}

static EVENT_HANDLER(MISSION_CONTROL_SHOW_FRONT_WINDOWS)
{
    if (mission_control_current_observer(context))
        mission_control_begin(MISSION_CONTROL_MODE_SHOW_FRONT_WINDOWS);
}

static EVENT_HANDLER(MISSION_CONTROL_SHOW_DESKTOP)
{
    if (mission_control_current_observer(context))
        mission_control_begin(MISSION_CONTROL_MODE_SHOW_DESKTOP);
}

static unsigned mc_poll_token;

static void mission_control_schedule_exit_poll(uint32_t generation)
{
    unsigned token = ++mc_poll_token;
    int delay = mc_exit_pending ? 500 : 100;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)delay * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        event_loop_post(&g_event_loop, MISSION_CONTROL_CHECK_FOR_EXIT, (void *)(uintptr_t)generation, (int)token);
    });
}

static bool mission_control_exit_clear(void)
{
    // A failed metadata read never proves exit. Require a current AX exit
    // and repeated independent observations of an ordinary visible desktop.
    uint32_t did = display_manager_active_display_id();
    uint64_t sid = did ? display_space_id(did) : 0;
    if (!sid || mission_control_space_known(sid) || !space_is_user(sid) ||
        !space_is_visible(sid) || space_membership_probe_dock_overlay()) return false;
    for (unsigned i = 0; i < array_count(mission_control_spaces); ++i) {
        if (!mission_control_spaces[i].active) continue;
        int type = SLSSpaceGetType(g_connection, mission_control_spaces[i].sid);
        if (type < 0 || type == 3) return false;
    }
    return true;
}

static EVENT_HANDLER(MISSION_CONTROL_ENTER)
{
    if (mission_control_begin(MISSION_CONTROL_MODE_SHOW)) {
        mc_exit_samples = 0;
        mc_exit_deadline = diag_now() + 60 * NSEC_PER_SEC;
        mission_control_schedule_exit_poll(g_mission_control_reconcile_generation);
    }
}

static EVENT_HANDLER(MISSION_CONTROL_CHECK_FOR_EXIT)
{
    uint32_t generation = (uint32_t)(uintptr_t)context;
    if (!mission_control_is_active() || generation != g_mission_control_reconcile_generation ||
        (unsigned)param1 != mc_poll_token) return;
    bool named = mission_control_has_marker();
    if (named && !mc_exit_pending) return;
    if (++mc_exit_samples > (named ? 10u : 600u) || diag_now() >= mc_exit_deadline) {
        ++mc_exit_unconfirmed;
        mc_exit_pending = false;
        debug("MC_TRACE exit unconfirmed generation=%u\n", generation);
        return;
    }
    if (named) {
        if (mission_control_exit_clear()) ++mc_clear_samples;
        else mc_clear_samples = 0;
        if (mc_clear_samples < 2) {
            mission_control_schedule_exit_poll(generation);
            return;
        }
        for (unsigned i = 0; i < array_count(mission_control_spaces); ++i)
            mission_control_spaces[i].active = false;
        ++mc_recovered_exits;
    } else if (space_membership_probe_dock_overlay()) {
        mission_control_schedule_exit_poll(generation);
        return;
    }
    mission_control_finish();
}

static EVENT_HANDLER(MISSION_CONTROL_EXIT)
{
    if (!mission_control_current_observer(context)) return;
    if (!mission_control_has_marker()) {
        mission_control_finish();
    } else if (!mc_exit_pending) {
        mc_exit_pending = true;
        mc_exit_samples = mc_clear_samples = 0;
        mc_exit_deadline = diag_now() + 6 * NSEC_PER_SEC;
        mission_control_schedule_exit_poll(g_mission_control_reconcile_generation);
    }
}

static void mission_control_finish(void)
{
    mc_exit_pending = false;
    // Dock can emit both an AX exit notification and a fallback poll result.
    // Do not let a duplicate exit cancel the follow-up checks.
    if (!mission_control_is_active()) {
        debug("MC_TRACE exit ignored inactive mode=%d\n", g_mission_control_mode);
        return;
    }
    uint32_t generation = ++g_mission_control_reconcile_generation;
    debug("MC_TRACE exit generation=%u mode=%d\n", generation, g_mission_control_mode);

    if (g_window_manager.menubar_opacity != 1.0f) {
        float alpha = space_is_fullscreen(g_space_manager.current_space_id) ? 1.0f : g_window_manager.menubar_opacity;
        SLSSetMenuBarInsetAndAlpha(g_connection, 0, 1, alpha);
    }

    bool reconcile_spaces = mission_control_mode_needs_space_reconcile(g_mission_control_mode);
    debug("MC_TRACE exit reconcile_spaces=%d\n", reconcile_spaces);
    if (reconcile_spaces) {
        window_manager_correct_for_mission_control_changes(&g_space_manager, &g_window_manager);
    }

    event_signal_push(SIGNAL_MISSION_CONTROL_EXIT, (void*)(uintptr_t)g_mission_control_mode);
    g_mission_control_mode = MISSION_CONTROL_MODE_INACTIVE;

    if (reconcile_spaces) {
        mission_control_schedule_space_reconcile(generation);
    }
    // All three sources share the exit observation, including a direct
    // SLS destruction that never passes through an AX exit event.
    float_recovery_pump();
}

static EVENT_HANDLER(MISSION_CONTROL_RECONCILE)
{
    uint32_t generation = (uint32_t)(uintptr_t)context;
    bool active = mission_control_is_active();
    bool allowed = mission_control_reconcile_retry_allowed(
        generation, g_mission_control_reconcile_generation, active);
    debug("MC_TRACE callback generation=%u current=%u pass=%d active=%d allowed=%d\n",
          generation, g_mission_control_reconcile_generation, param1, active, allowed);
    if (!allowed) return;

    debug("%s: post-exit pass %d\n", __FUNCTION__, param1);
    window_manager_reconcile_visible_spaces_after_mission_control(
        &g_space_manager, &g_window_manager);
}

static EVENT_HANDLER(DOCK_DID_RESTART)
{
    debug("%s:\n", __FUNCTION__);

    if (workspace_is_macos_monterey() ||
        workspace_is_macos_ventura() ||
        workspace_is_macos_sonoma() ||
        workspace_is_macos_sequoia() ||
        (workspace_is_macos_tahoe() || workspace_is_macos_goldengate())) {
        mission_control_unobserve();
        // The old Dock cannot complete its lifecycle. Retire its markers and
        // invalidate pending work without claiming a successful Space move.
        for (int i = 0; i < array_count(mission_control_spaces); ++i)
            mission_control_spaces[i].active = false;
        if (mission_control_is_active()) mission_control_finish();
        mission_control_observe();
    }

    event_signal_push(SIGNAL_DOCK_DID_RESTART, NULL);
}

// Menu subscriptions are optional. Counting opens without a working
// close subscription would suppress focus-follows-mouse until app exit.
static void event_loop_menu_update(void *context, bool opened)
{
    if (!context) return;
    const unsigned pair = (1u << AX_APPLICATION_WINDOW_MENU_OPENED_INDEX) |
                          (1u << AX_APPLICATION_WINDOW_MENU_CLOSED_INDEX);
    table_for (struct application *app, g_window_manager.application, {
        if (app->observer_ref != (AXObserverRef)context || !app->is_observing ||
            (app->notification & pair) != pair) continue;
        if (opened && app->open_menus < UINT32_MAX) {
            ++app->open_menus;
            ++open_menu_count;
        } else if (!opened && app->open_menus) {
            --app->open_menus;
            --open_menu_count;
        }
    })
    CFRelease(context);
}

static EVENT_HANDLER(MENU_OPENED)
{
    event_loop_menu_update(context, true);
}

static EVENT_HANDLER(MENU_CLOSED)
{
    event_loop_menu_update(context, false);
}

static EVENT_HANDLER(MENU_BAR_HIDDEN_CHANGED)
{
    debug("%s:\n", __FUNCTION__);
    space_manager_mark_spaces_invalid(&g_space_manager);
    event_signal_push(SIGNAL_MENU_BAR_HIDDEN_CHANGED, NULL);
}

static EVENT_HANDLER(DOCK_DID_CHANGE_PREF)
{
    debug("%s:\n", __FUNCTION__);
    space_manager_mark_spaces_invalid(&g_space_manager);
    event_signal_push(SIGNAL_DOCK_DID_CHANGE_PREF, NULL);
}

static EVENT_HANDLER(SYSTEM_WOKE)
{
    debug("%s:\n", __FUNCTION__);

    struct window *focused_window = window_manager_find_window(&g_window_manager, g_window_manager.focused_window_id);
    if (focused_window) {
        window_manager_set_window_opacity(&g_window_manager, focused_window, g_window_manager.active_window_opacity);
        window_manager_center_mouse(&g_window_manager, focused_window);
    }

    event_signal_push(SIGNAL_SYSTEM_WOKE, NULL);
}

static EVENT_HANDLER(WINDOW_RECONCILE)
{
    window_reconciliation_tick();
    if (title_allocation_retry) title_pump();
}

static EVENT_HANDLER(WINDOW_RECONCILE_RESULT)
{
    window_reconciliation_result(context);
}

// Diagnostic-only, read-only settle worker. All AX writes retain owner
// ordering. Jobs carry retained AX references and copied identities only.
struct layout_effect_job {
    AXUIElementRef ref;
    pid_t pid;
    uint32_t wid;
    uint64_t token,serial,epoch,sid,started,sampled,wall,cpu;
    CGRect ax,cg;
    bool observed;
};
static dispatch_queue_t layout_effect_worker;
static struct layout_effect_job *layout_effect_pending;
static uint64_t layout_effect_serial,layout_effect_last_pump;
static uint64_t layout_effect_submitted,layout_effect_completed,layout_effect_stale,
    layout_effect_matched,layout_effect_diverged,layout_effect_unobservable,layout_effect_write_errors;

static struct layout_effect_frame layout_effect_rect(CGRect r)
{
    return (struct layout_effect_frame){r.origin.x,r.origin.y,r.size.width,r.size.height};
}

static void layout_effect_invalidate(struct window *w)
{
    if(!diag_owner) return;
    if(w->layout_effect.state!=LAYOUT_EFFECT_NONE)
        w->layout_effect.state=LAYOUT_EFFECT_SUPERSEDED;
}

static void layout_effect_begin(struct window *w,CGRect target)
{
    layout_effect_invalidate(w);
    if(!diag_owner || diag_level()<DIAG_STANDARD || g_window_manager.window_animation_duration ||
       g_mission_control_mode || g_mouse_state.current_action!=MOUSE_MODE_NONE ||
       g_mouse_state.preview_resize_active || !layout_effect_valid(layout_effect_rect(target))) return;
    w->layout_effect=(struct window_layout_effect){.serial=++layout_effect_serial,
        .epoch=diag_epoch,.target=target,.state=LAYOUT_EFFECT_PENDING};
    if(!layout_effect_serial) abort();
}

static void layout_effect_write(struct window *w,unsigned index,AXError status)
{
    if(!diag_owner || w->layout_effect.state!=LAYOUT_EFFECT_PENDING || w->layout_effect.started) return;
    w->layout_effect.attempted|=1u<<index;
    w->layout_effect.status[index]=status;
    if(status!=kAXErrorSuccess) ++layout_effect_write_errors;
}

static bool layout_effect_wake_pending, layout_effect_work;
#define LAYOUT_PUMP_NS UINT64_C(50000000)

// At most one disposable wake in the timer or FIFO. The owner alone
// observes pending effects, including when no AX notification follows.
static void layout_effect_schedule(void)
{
    if (__atomic_exchange_n(&layout_effect_wake_pending,true,__ATOMIC_ACQ_REL)) return;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,LAYOUT_PUMP_NS),dispatch_get_main_queue(),^{
        event_loop_post(&g_event_loop,LAYOUT_EFFECT_WAKE,NULL,0);
    });
}

static EVENT_HANDLER(LAYOUT_EFFECT_WAKE)
{
    __atomic_store_n(&layout_effect_wake_pending,false,__ATOMIC_RELEASE);
}

static void layout_effect_end(struct window *w)
{
    if(diag_owner && w->layout_effect.state==LAYOUT_EFFECT_PENDING && !w->layout_effect.started) {
        w->layout_effect.started=diag_now();
        if (!w->layout_effect.started) {
            w->layout_effect.state=LAYOUT_EFFECT_UNOBSERVABLE;
            ++layout_effect_unobservable;
            return;
        }
        layout_effect_work=true;
        layout_effect_schedule();
    }
}

static bool layout_effect_scope(struct window *w,struct view **out)
{
    if(!w || !w->ref || !w->event_token || !w->application || w->application->is_hidden ||
       __atomic_load_n(&w->id_ptr,__ATOMIC_ACQUIRE)!=&w->id ||
       window_check_flag(w,WINDOW_MINIMIZE|WINDOW_FULLSCREEN|WINDOW_FLOAT|WINDOW_STICKY) ||
       g_mission_control_mode || g_mouse_state.current_action!=MOUSE_MODE_NONE ||
       g_mouse_state.preview_resize_active || g_window_manager.window_animation_duration) return false;
    struct view *v=window_manager_find_managed_window(&g_window_manager,w);
    if(!v || v->layout!=VIEW_BSP || !v->sid || !space_is_visible(v->sid) || window_single_space(w->id)!=v->sid) return false;
    struct window_node *n=view_find_window_node(v,w->id);
    if(!n || n->zoom || n->window_count!=1) return false;
    struct layout_effect_frame target={n->area.x,n->area.y,n->area.w,n->area.h};
    if(!layout_effect_equal(target,layout_effect_rect(w->layout_effect.target))) return false;
    *out=v;
    return true;
}

static bool layout_effect_ax_frame(AXUIElementRef ref,CGRect *out)
{
    CFTypeRef p=NULL,s=NULL;
    bool ok=AXUIElementCopyAttributeValue(ref,kAXPositionAttribute,&p)==kAXErrorSuccess &&
        p && CFGetTypeID(p)==AXValueGetTypeID() && AXValueGetValue(p,kAXValueTypeCGPoint,&out->origin) &&
        AXUIElementCopyAttributeValue(ref,kAXSizeAttribute,&s)==kAXErrorSuccess &&
        s && CFGetTypeID(s)==AXValueGetTypeID() && AXValueGetValue(s,kAXValueTypeCGSize,&out->size);
    if(p) CFRelease(p);
    if(s) CFRelease(s);
    return ok && layout_effect_valid(layout_effect_rect(*out));
}

static bool layout_effect_cg_frame(struct layout_effect_job *job)
{
    CFArrayRef list=CGWindowListCopyWindowInfo(kCGWindowListOptionIncludingWindow,job->wid);
    if(!list) return false;
    if(CFGetTypeID(list)!=CFArrayGetTypeID() || CFArrayGetCount(list)!=1) {
        CFRelease(list);
        return false;
    }
    bool ok=false;
    for(CFIndex i=0;i<CFArrayGetCount(list);++i) {
        CFDictionaryRef d=CFArrayGetValueAtIndex(list,i);
        if(!d||CFGetTypeID(d)!=CFDictionaryGetTypeID()) continue;
        CFNumberRef id=CFDictionaryGetValue(d,kCGWindowNumber),pid=CFDictionaryGetValue(d,kCGWindowOwnerPID);
        CFDictionaryRef bounds=CFDictionaryGetValue(d,kCGWindowBounds);
        int64_t actual=0,owner=0;
        if(id&&pid&&bounds&&CFGetTypeID(id)==CFNumberGetTypeID()&&CFGetTypeID(pid)==CFNumberGetTypeID()&&
           !CFNumberIsFloatType(id)&&!CFNumberIsFloatType(pid)&&
           CFGetTypeID(bounds)==CFDictionaryGetTypeID()&&CFNumberGetValue(id,kCFNumberSInt64Type,&actual)&&
           CFNumberGetValue(pid,kCFNumberSInt64Type,&owner)&&actual==job->wid&&owner==job->pid) {
            ok=CGRectMakeWithDictionaryRepresentation(bounds,&job->cg)&&layout_effect_valid(layout_effect_rect(job->cg));
            break;
        }
    }
    CFRelease(list);
    return ok;
}

static void layout_effect_observe(struct layout_effect_job *job)
{
    uint64_t started=diag_now(),cpu=diag_clock(CLOCK_THREAD_CPUTIME_ID);
    uint32_t id=0; pid_t pid=0;
    job->observed=_AXUIElementGetWindow(job->ref,&id)==kAXErrorSuccess && id==job->wid &&
        AXUIElementGetPid(job->ref,&pid)==kAXErrorSuccess && pid==job->pid &&
        layout_effect_ax_frame(job->ref,&job->ax) && layout_effect_cg_frame(job) &&
        _AXUIElementGetWindow(job->ref,&id)==kAXErrorSuccess && id==job->wid;
    job->sampled=diag_now();
    job->wall=diag_elapsed(started,job->sampled);
    job->cpu=diag_elapsed(cpu,diag_clock(CLOCK_THREAD_CPUTIME_ID));
    event_loop_post(&g_event_loop,LAYOUT_EFFECT_RESULT,job,0);
}

static void layout_effect_pump(void)
{
    if(diag_level()<DIAG_STANDARD || !layout_effect_work) return;
    uint64_t now=diag_now();
    if (layout_effect_last_pump && now>=layout_effect_last_pump && now-layout_effect_last_pump<LAYOUT_PUMP_NS) {
        layout_effect_schedule();
        return;
    }
    layout_effect_last_pump=now;
    layout_effect_work=false;
    struct window *candidate=NULL;
    struct view *candidate_view=NULL;
    table_for(struct window *w,g_window_manager.window,{
        struct window_layout_effect *e=&w->layout_effect;
        if(e->state!=LAYOUT_EFFECT_PENDING || !e->started) continue;
        if(now<e->started || now-e->started>=LAYOUT_EFFECT_DEADLINE_NS) {
            e->state=LAYOUT_EFFECT_UNOBSERVABLE; ++layout_effect_unobservable; continue;
        }
        layout_effect_work=true;
        if(layout_effect_pending || now-e->started<LAYOUT_EFFECT_SETTLE_NS ||
           (e->last_ns && now-e->last_ns<LAYOUT_EFFECT_SETTLE_NS)) continue;
        if(e->epoch!=diag_epoch) {
            e->state=LAYOUT_EFFECT_SUPERSEDED; ++layout_effect_stale; continue;
        }
        if(!candidate || e->last_ns<candidate->layout_effect.last_ns ||
           (e->last_ns==candidate->layout_effect.last_ns && e->serial<candidate->layout_effect.serial)) candidate=w;
    })
    if(layout_effect_work) layout_effect_schedule();
    if(!candidate) return;
    if(!layout_effect_scope(candidate,&candidate_view)) {
        candidate->layout_effect.state=LAYOUT_EFFECT_SUPERSEDED; ++layout_effect_stale; return;
    }
    now=diag_now();
    if (now<candidate->layout_effect.started || now-candidate->layout_effect.started>=LAYOUT_EFFECT_DEADLINE_NS) {
        candidate->layout_effect.state=LAYOUT_EFFECT_UNOBSERVABLE; ++layout_effect_unobservable; return;
    }
    if(!layout_effect_worker) layout_effect_worker=dispatch_queue_create("yabai.layout.readback",DISPATCH_QUEUE_SERIAL);
    struct layout_effect_job *job=layout_effect_worker?calloc(1,sizeof(*job)):NULL;
    if(!job) return;
    job->ref=(AXUIElementRef)CFRetain(candidate->ref);
    job->pid=candidate->application->pid; job->wid=candidate->id; job->token=candidate->event_token;
    job->serial=candidate->layout_effect.serial; job->epoch=diag_epoch;
    job->sid=candidate_view->sid; job->started=now;
    layout_effect_pending=job; ++layout_effect_submitted;
    dispatch_async(layout_effect_worker,^{ layout_effect_observe(job); });
}

static EVENT_HANDLER(LAYOUT_EFFECT_RESULT)
{
    struct layout_effect_job *job=context;
    if(layout_effect_pending!=job) abort();
    layout_effect_pending=NULL; ++layout_effect_completed;
    struct window *w=window_manager_find_window(&g_window_manager,job->wid);
    struct view *v=NULL;
    enum layout_effect_state result=LAYOUT_EFFECT_SUPERSEDED;
    if(diag_level()>=DIAG_STANDARD && w && w->application && w->ref==job->ref &&
       w->application->pid==job->pid && w->layout_effect.state==LAYOUT_EFFECT_PENDING &&
       layout_effect_scope(w,&v) &&
       layout_effect_current(job->token,w->event_token,job->serial,w->layout_effect.serial,
            job->epoch,diag_epoch,job->sid,v->sid)) {
        struct window_layout_effect *e=&w->layout_effect;
        uint64_t now=diag_now();
        result=now<e->started || now-e->started>=LAYOUT_EFFECT_DEADLINE_NS?
            LAYOUT_EFFECT_UNOBSERVABLE:
            layout_effect_classify(layout_effect_rect(e->target),layout_effect_rect(job->ax),
                layout_effect_rect(job->cg),layout_effect_rect(e->last),job->observed,e->previous_valid,
                job->sampled,e->started,e->last_ns);
        e->previous_valid=job->observed&&layout_effect_equal(layout_effect_rect(job->ax),layout_effect_rect(job->cg));
        e->last=job->ax; e->last_ns=job->sampled; e->state=result;
        if(result==LAYOUT_EFFECT_MATCH) ++layout_effect_matched;
        if(result==LAYOUT_EFFECT_DIVERGED) ++layout_effect_diverged;
        if(result==LAYOUT_EFFECT_UNOBSERVABLE) ++layout_effect_unobservable;
    } else {
        ++layout_effect_stale;
        if(w && w->event_token==job->token && w->layout_effect.serial==job->serial &&
           w->layout_effect.state==LAYOUT_EFFECT_PENDING) w->layout_effect.state=result;
    }
    if(diag_level()>=DIAG_STANDARD) diag_record(DIAG_API,DIAG_LAYOUT_EFFECT_WORKER,job->wall,job->cpu,
        diag_elapsed(job->started,diag_now()),0,result);
    CFRelease(job->ref); free(job);
}

// A single retained-identity AX read job; no AX reads on the owner for
// candidate properties. The owner revalidates live WindowServer membership.
struct float_recovery_job {
    AXUIElementRef ref, app;
    pid_t pid;
    uint32_t wid;
    uint64_t token, intent, sticky_revision, epoch, mission, gesture, sid, started;
    CGRect prior_frame;
    struct window_ax_observation observation;
    bool observed;
};
static dispatch_queue_t float_recovery_worker;
static struct float_recovery_job *float_recovery_pending;
static uint64_t float_recovery_last_pump, float_recovery_gesture_revision;

static bool float_recovery_settled(void)
{
    return !g_mission_control_mode && g_mouse_state.current_action == MOUSE_MODE_NONE &&
        !g_mouse_state.preview_resize_active &&
        !CGEventSourceButtonState(kCGEventSourceStateCombinedSessionState, kCGMouseButtonLeft) &&
        !CGEventSourceButtonState(kCGEventSourceStateCombinedSessionState, kCGMouseButtonRight);
}
static bool float_recovery_candidate(struct window *w)
{
    return w && w->application && w->ref && w->application->ref &&
        __atomic_load_n(&w->id_ptr,__ATOMIC_ACQUIRE)==&w->id &&
        g_window_manager.manage && w->is_root && w->is_eligible && !w->sticky_requested &&
        float_policy_recoverable(w->float_origin) && window_check_flag(w, WINDOW_FLOAT) &&
        !window_check_flag(w, WINDOW_MINIMIZE|WINDOW_FULLSCREEN) &&
        !window_check_rule_flag(w, WINDOW_RULE_MANAGED) &&
        !w->scratchpad && !w->application->is_hidden &&
        !window_manager_find_managed_window(&g_window_manager,w);
}
static uint64_t float_recovery_space(struct window *w)
{
    // One positive singleton also excludes sticky membership. Never fall
    // back to a display's active Space for a missing or malformed list.
    uint64_t sid=window_single_space(w->id);
    if (!sid || !space_is_user(sid) || !space_is_visible(sid) ||
        !creation_server_owner(w->id,w->application->pid)) return 0;
    struct view *v=space_manager_query_view(&g_space_manager,sid);
    return v && v->layout != VIEW_FLOAT && !view_find_window_node(v,w->id) ? sid : 0;
}
static void float_recovery_pump(void)
{
    if (float_recovery_pending || !g_window_manager.manage) return;
    uint64_t now=diag_now();
    if (float_recovery_last_pump && now-float_recovery_last_pump < UINT64_C(250000000)) return;
    float_recovery_last_pump=now;
    struct window *candidate=NULL;
    table_for(struct window *w,g_window_manager.window,{
        if (!float_recovery_candidate(w) || now<w->float_probe_after_ns) continue;
        if (!candidate || w->float_probe_after_ns<candidate->float_probe_after_ns ||
            (w->float_probe_after_ns==candidate->float_probe_after_ns && w->id<candidate->id))
            candidate=w;
    })
    if (!candidate || !float_recovery_settled()) return;
    // Fair, rate-limited fallback: a persistent dialog cannot monopolize probes.
    candidate->float_probe_after_ns=now+UINT64_C(5000000000);
    uint64_t sid=float_recovery_space(candidate);
    if (!sid) return;
    if (!float_recovery_worker)
        float_recovery_worker=dispatch_queue_create("yabai.float.observe",DISPATCH_QUEUE_SERIAL);
    struct float_recovery_job *job=float_recovery_worker?calloc(1,sizeof(*job)):NULL;
    if (!job) return;
    job->ref=(AXUIElementRef)CFRetain(candidate->ref);
    job->app=(AXUIElementRef)CFRetain(candidate->application->ref);
    job->pid=candidate->application->pid; job->wid=candidate->id;
    job->token=candidate->event_token; job->intent=candidate->float_revision;
    job->sticky_revision=candidate->sticky_revision;
    job->epoch=diag_epoch; job->mission=g_mission_control_reconcile_generation;
    job->gesture=float_recovery_gesture_revision;
    job->sid=sid; job->started=now; job->prior_frame=candidate->frame;
    float_recovery_pending=job;
    dispatch_async(float_recovery_worker,^{
        job->observed=window_ax_observation_collect(job->ref,job->app,job->wid,
            job->pid,job->started,&job->observation);
        event_loop_post(&g_event_loop,FLOAT_RECOVERY_RESULT,job,0);
    });
}
static EVENT_HANDLER(FLOAT_RECOVERY_RESULT)
{
    struct float_recovery_job *job=context;
    if (float_recovery_pending!=job) abort();
    float_recovery_pending=NULL;
    struct window *w=window_manager_find_window(&g_window_manager,job->wid);
    bool current=float_recovery_candidate(w) && w->event_token==job->token &&
        w->ref==job->ref && w->application->ref==job->app &&
        w->application->pid==job->pid && w->float_revision==job->intent &&
        w->sticky_revision==job->sticky_revision &&
        CGRectEqualToRect(w->frame,job->prior_frame) &&
        job->epoch==diag_epoch && job->mission==g_mission_control_reconcile_generation &&
        job->gesture==float_recovery_gesture_revision &&
        reconcile_before(diag_now(),job->started,RECONCILE_RESULT_AGE_NS);
    if (!current || !job->observed || !job->sid) goto done;
    struct window_ax_observation *o=&job->observation;
    // Ordinary creation tolerates omitted AX booleans. Reversing an existing
    // float decision requires fresh evidence for both exclusions.
    if (!o->minimized_known || !o->fullscreen_known) goto done;
    if (!float_recovery_settled() || float_recovery_space(w)!=job->sid) goto done;
    bool standard=o->role && o->subrole && CFEqual(o->role,kAXWindowRole) &&
        CFEqual(o->subrole,kAXStandardWindowSubrole);
    uint32_t parent;
    int level;
    if (!window_read_properties(w->id,&parent,&level) ||
        !reconcile_before(diag_now(),job->started,RECONCILE_RESULT_AGE_NS) ||
        !float_recovery_settled() || !float_recovery_candidate(w)) goto done;
    bool root=!parent || o->parent_is_application;
    unsigned reasons=float_policy_reasons(g_window_manager.manage,false,
        o->movable,standard,level==g_layer_normal_window_level,o->resizable,
        o->frame.size.width<=500 || o->frame.size.height<=500,
        o->frame.size.width>0 && o->frame.size.height>0);
    if (!root) reasons |= FLOAT_REASON_NONROOT;
    if (!float_policy_admit(w->float_origin,reasons,true,true,true,true,root,
        w->application->is_hidden,o->minimized,o->fullscreen,w->scratchpad!=NULL,
        window_check_rule_flag(w,WINDOW_RULE_MANAGED))) {
        // A complete fresh observation may explain a continuing exclusion.
        // Do not churn the history on identical reasons or overwrite initial evidence.
        if (reasons && reasons != w->float_reasons) {
            window_manager_set_float_state(w,w->float_origin,reasons,FLOAT_RECOVERY);
            w->float_probe_after_ns=diag_now()+UINT64_C(5000000000);
        }
        goto done;
    }

    // Update only the successfully observed policy attributes, not title/rules.
    // The unchanged prior frame guard rejects an intervening move/resize.
    w->frame=o->frame;
    if (w->role) CFRelease(w->role);
    if (w->subrole) CFRelease(w->subrole);
    w->role=(CFStringRef)CFRetain(o->role);
    w->subrole=(CFStringRef)CFRetain(o->subrole);
    window_set_flag(w,WINDOW_MOVABLE);
    if (o->resizable) window_set_flag(w,WINDOW_RESIZABLE);
    else window_clear_flag(w,WINDOW_RESIZABLE);
    window_clear_flag(w,WINDOW_STICKY);
    enum float_origin prior=w->float_origin;
    unsigned prior_reasons=w->float_reasons;
    window_manager_set_float_state(w,FLOAT_NONE,0,FLOAT_RECOVERY);
    // A window first seen at launch may since have moved to another display.
    // Use the verified Space and the same whole-view repair as missed admission.
    // candidate + policy already checked management, root, visibility,
    // singleton membership, size, role, level and mobility before any write.
    if (!admission_insert(w,job->sid,0,false,true)) {
        window_manager_set_float_state(w,prior,prior_reasons|FLOAT_REASON_INSERTION,FLOAT_RECOVERY);
        w->float_probe_after_ns=diag_now()+UINT64_C(5000000000);
    }
done:
    window_ax_observation_dispose(&job->observation);
    CFRelease(job->ref); CFRelease(job->app); free(job);
}

static EVENT_HANDLER(DIAGNOSTIC_TICK)
{
    __atomic_store_n(&diag_timer_pending,false,__ATOMIC_RELEASE);
    diag_periodic();
}

static EVENT_HANDLER(DAEMON_MESSAGE)
{
    TIME_FUNCTION;
    message_request_execute(context);
}
#pragma clang diagnostic pop

// Only consecutive motion samples may be collapsed. The last observed
// position wins, but mouse-up/down and other events remain ordering barriers.
static inline bool event_loop_can_coalesce(enum event_type current, enum event_type next)
{
    return (current == MOUSE_DRAGGED || current == MOUSE_MOVED) && current == next;
}

static bool event_has_process(enum event_type type)
{
    return type == APPLICATION_LAUNCHED || type == APPLICATION_TERMINATED || type == APPLICATION_FRONT_SWITCHED;
}

static void *event_loop_run(void *context)
{
    struct event_loop *event_loop = context;
    dispatch_semaphore_wait(event_loop->ready, DISPATCH_TIME_FOREVER);

    for (;;) {
        dispatch_semaphore_wait(event_loop->semaphore, DISPATCH_TIME_FOREVER);
        // A concurrent publication after this clear schedules another wake.
        // If it occurs before the clear, this drain observes its publication.
        __atomic_exchange_n(&event_loop->wake_pending, false, __ATOMIC_ACQ_REL);
        NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
        struct event_queue_item current, next;
        bool available = event_queue_pop(&event_loop->queue, &current);
        // A continuously replenished queue need never go idle. Reclaim
        // temporary Cocoa objects between complete handlers even then.
        unsigned batch = 0;
        while (available) {
            if (batch == 256) {
                [pool drain];
                pool = [[NSAutoreleasePool alloc] init];
                batch = 0;
            }
            ++batch;
            profile_begin();
            available = event_queue_pop(&event_loop->queue, &next);
            while (available && event_loop_can_coalesce(current.type, next.type)) {
                if (current.context) CFRelease(current.context);
                __atomic_add_fetch(&event_loop->coalesced_motion, 1, __ATOMIC_RELAXED);
                current = next;
                available = event_queue_pop(&event_loop->queue, &next);
            }

            // The tap may have been replaced by a prior configuration event.
            // Never start (or complete) a gesture from its queued samples.
            if (current.type >= MOUSE_DOWN && current.type <= MOUSE_MOVED &&
                ((unsigned)current.param1 >> 8) != g_mouse_state.generation) {
                ++g_mouse_state.stale_samples;
                CFRelease(current.context);
                profile_end_and_print();
                if (available) current = next;
                else available = event_queue_pop(&event_loop->queue, &current);
                continue;
            }

            diag_owner = true;
            diag_own_request = false;
            diag_current_event = (unsigned)current.type + 1;
            if (current.type==MOUSE_DOWN || current.type==MOUSE_UP || current.type==MOUSE_DRAGGED)
                ++float_recovery_gesture_revision;
            unsigned diagnostic_level = diag_level();
            uint64_t started = diagnostic_level ? diag_now() : 0;
            uint64_t cpu_started = diagnostic_level ? diag_clock(CLOCK_THREAD_CPUTIME_ID) : 0;
            ++diag_revision;
            // Conservative registration preparation invalidation. A change
            // to any observed lifecycle/geometry/title can invalidate a
            // not-yet-registered window, so retry rather than commit stale data.
            switch (current.type) {
                case WINDOW_TITLE_CHANGED:
                    creation_title_record(&creation_titles,(uint32_t)current.param1);
                    ++g_reconcile_metadata_revision; break;
                case WINDOW_CREATED: case WINDOW_AX_CREATED: case WINDOW_DESTROYED: case SLS_WINDOW_DESTROYED:
                case WINDOW_MOVED: case WINDOW_RESIZED:
                case WINDOW_MINIMIZED: case WINDOW_DEMINIMIZED:
                case APPLICATION_LAUNCHED: case APPLICATION_OBSERVER_RESULT: case APPLICATION_TERMINATED:
                case APPLICATION_VISIBLE: case APPLICATION_HIDDEN:
                case SLS_WINDOW_ORDERED:
                    ++g_reconcile_metadata_revision; break;
                default: break;
            }
            if (current.type >= DISPLAY_ADDED && current.type <= DISPLAY_CHANGED) ++diag_epoch;
            if (current.type == SPACE_CHANGED || current.type == SLS_SPACE_CREATED || current.type == SLS_SPACE_DESTROYED) ++diag_epoch;
            switch (current.type) {
#define EVENT_TYPE_ENTRY(value) case value: EVENT_HANDLER_##value(current.context, current.param1); break;
                EVENT_TYPE_LIST
#undef EVENT_TYPE_ENTRY
            }

            // These events merely request a bounded fresh observation; they
            // never infer eligibility from the notification alone.
            switch (current.type) {
                case WINDOW_CREATED: case WINDOW_AX_CREATED: case WINDOW_CREATION_RESULT:
                case APPLICATION_LAUNCHED: case APPLICATION_OBSERVER_RESULT:
                case APPLICATION_VISIBLE: case WINDOW_FOCUSED: case WINDOW_MOVED:
                case WINDOW_RESIZED: case WINDOW_DEMINIMIZED: case SLS_WINDOW_ORDERED:
                case SPACE_CHANGED: case DISPLAY_CHANGED:
                case MOUSE_UP: case WINDOW_RECONCILE: case DIAGNOSTIC_TICK:
                    float_recovery_pump(); break;
                default: break;
            }
            event_signal_flush();
            if (event_has_process(current.type)) process_destroy(current.context);
            ts_reset();
            if (started && diag_level()) {
                uint64_t reserved=__atomic_load_n(&event_loop->queue.reserved,__ATOMIC_ACQUIRE);
                uint64_t consumed=__atomic_load_n(&event_loop->queue.consumed,__ATOMIC_ACQUIRE);
                uint64_t wall=diag_elapsed(started,diag_now());
                // Ordinary title notifications are counted, not allowed to
                // displace management history. Trace retains every raw event.
                if (diagnostic_level<DIAG_TRACE && wall<UINT64_C(50000000) &&
                    (current.type==WINDOW_TITLE_CHANGED || current.type==WINDOW_TITLE_RESULT))
                    ++diag_title_events_aggregated;
                else
                    diag_record(DIAG_EVENT,current.type,wall,diag_elapsed(cpu_started,diag_clock(CLOCK_THREAD_CPUTIME_ID)),
                        diag_elapsed(current.receipt_ns,started),(unsigned)(reserved-consumed),0);
                if (diagnostic_level>=DIAG_STANDARD && wall>=UINT64_C(50000000) && !diag_own_request && current.type!=DIAGNOSTIC_TICK && !diag_incident.id)
                    diag_mark();
            }
            if (diag_level()>=DIAG_STANDARD) diag_trigger(current.type);
            diag_owner = false;
            profile_end_and_print();
            if (available) current = next;
            else available = event_queue_pop(&event_loop->queue, &current);
        }
        [pool drain];
    }
    return NULL;
}

static bool event_loop_try_post(struct event_loop *event_loop, enum event_type type, void *context, int param1)
{
    // Only retryable work may be refused at the reserve threshold. A
    // rejected context is disposed here, regardless of the caller.
    bool expendable = type == MOUSE_MOVED || type == DAEMON_MESSAGE ||
                      type == DIAGNOSTIC_TICK || type == LAYOUT_EFFECT_WAKE ||
                      type == MOUSE_TAP_RETRY || type == WINDOW_CREATED;
    uint64_t limit = expendable ? EVENT_QUEUE_CAPACITY - EVENT_QUEUE_CRITICAL_RESERVE
                                : EVENT_QUEUE_CAPACITY;
    if ((type == APPLICATION_FRONT_SWITCHED || type == WINDOW_FOCUSED) && !param1)
        param1 = space_manager_focus_generation();
    if (event_has_process(type)) process_retain(context);
    struct event_queue_item item = { type, param1, context, diag_level() ? diag_now() : 0 };
    if (!event_queue_push(&event_loop->queue, limit, item)) {
        if (type == WINDOW_CREATED) {
            struct window_refresh_event *event = context;
            CFRelease(event->ref);
            free(event);
            return false;
        }
        if (type == MOUSE_MOVED) {
            if (context) CFRelease(context);
            __atomic_add_fetch(&event_loop->rejected_motion, 1, __ATOMIC_RELAXED);
            return false;
        }
        if (type == MOUSE_TAP_RETRY) {
            __atomic_add_fetch(&g_mouse_state.retry_refusals, 1, __ATOMIC_RELAXED);
            __atomic_store_n(&g_mouse_state.retry_pending, false, __ATOMIC_RELEASE);
            return false;
        }
        if (type == LAYOUT_EFFECT_WAKE) {
            __atomic_add_fetch(&diag_tick_skipped,1,__ATOMIC_RELAXED);
            __atomic_store_n(&layout_effect_wake_pending,false,__ATOMIC_RELEASE);
            return false;
        }
        if (type == DIAGNOSTIC_TICK) {
            __atomic_add_fetch(&diag_tick_skipped,1,__ATOMIC_RELAXED);
            __atomic_store_n(&diag_timer_pending,false,__ATOMIC_RELEASE);
            return false;
        }
        if (type == DAEMON_MESSAGE) {
            message_request_reject(context);
            __atomic_add_fetch(&event_loop->rejected_ipc, 1, __ATOMIC_RELAXED);
            return false;
        }

        // Fail closed rather than corrupting ownership or losing a terminal
        // gesture/lifecycle event. This is an explicit emergency exit, not a
        // production reconciliation mechanism; recovery is a later gate.
        __atomic_add_fetch(&event_loop->critical_overflow, 1, __ATOMIC_RELAXED);
        _Static_assert(LAYOUT_EFFECT_WAKE < 256, "overload event ordinal must fit");
        event_overload_mark(event_loop->overload, type, diag_owner);
        _exit(EVENT_QUEUE_OVERLOAD_EXIT);
    }

    if (!__atomic_exchange_n(&event_loop->wake_pending, true, __ATOMIC_ACQ_REL)) {
        dispatch_semaphore_signal(event_loop->semaphore);
    }
    return true;
}

void event_loop_post(struct event_loop *event_loop, enum event_type type, void *context, int param1)
{
    event_loop_try_post(event_loop, type, context, param1);
}

bool event_loop_begin(struct event_loop *event_loop)
{
    if (!event_queue_init(&event_loop->queue, event_loop->slots, EVENT_QUEUE_CAPACITY)) return false;
    event_loop->semaphore = dispatch_semaphore_create(0);
    event_loop->ready = dispatch_semaphore_create(0);
    if (!event_loop->semaphore || !event_loop->ready ||
        pthread_create(&event_loop->thread, NULL, &event_loop_run, event_loop) != 0) {
        if (event_loop->semaphore) dispatch_release(event_loop->semaphore);
        if (event_loop->ready) dispatch_release(event_loop->ready);
        return false;
    }
    return true;
}

void event_loop_activate(struct event_loop *event_loop)
{
    // Startup callbacks may enqueue before model construction, but the
    // authoritative event thread must not dispatch into half-built managers.
    dispatch_semaphore_signal(event_loop->ready);
}
