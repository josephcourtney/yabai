#include <assert.h>
unsigned char __src_osax_payload[1], __src_osax_loader[1];
unsigned int __src_osax_payload_len, __src_osax_loader_len;
#include "manifest.m"
#define TEST_FUNC(...)
#include "../src/observation.c"

enum { CLEAN, DIRTY, INVALID, STALE, REJECT, HIDDEN, MISSING, WRONG_OWNER, FLOAT_VIEW, ALREADY_PRESENT, UNSUPPORTED, NO_VALUE, EMPTY, ACTIVE, BAD_TYPE, UNKNOWN_ROW, LATE_ROW, DESTROYED_ROW, GESTURE_ROW };
static unsigned mode, membership_reads, updates, whole_flushes, partial, layers, undo, inserts;
static bool managed, test_minimized;
static struct view affected;
static struct window subject;
static struct window_node inserted;

static AXError copy_attribute(AXUIElementRef ref, CFStringRef attr, CFTypeRef *out)
{
    *out=NULL;
    if (CFEqual(attr,kAXSubroleAttribute)) {
        *out=CFRetain(kAXStandardWindowSubrole);
        return kAXErrorSuccess;
    }
    if (!CFEqual(attr,kAXMinimizedAttribute) && !CFEqual(attr,kAXFullscreenAttribute))
        return fake_obs_copy(ref,attr,out);
    if (CFEqual(attr,kAXMinimizedAttribute)==test_minimized) {
        if (mode==UNSUPPORTED) return kAXErrorAttributeUnsupported;
        if (mode==NO_VALUE) return kAXErrorNoValue;
        if (mode==EMPTY) return kAXErrorSuccess;
        if (mode==ACTIVE) *out=CFRetain(kCFBooleanTrue);
        if (mode==BAD_TYPE) *out=CFRetain(CFSTR("false"));
    }
    if (!*out) *out=CFRetain(kCFBooleanFalse);
    return kAXErrorSuccess;
}

static AXError settable(AXUIElementRef ref,CFStringRef attr,Boolean *out)
{
    *out=true;
    return kAXErrorSuccess;
}

static struct window_node *insert_node(struct view *v)
{
    assert(v==&affected && !view_is_invalid(v) && !managed);
    ++inserts;
    return &inserted;
}

#define diag_now() fake_obs_now
#define window_manager_find_window(wm,id) (&subject)
#define float_recovery_candidate fixture_candidate
static unsigned row_reads;
static bool read_properties(uint32_t wid,uint32_t *parent,int *level)
{
    assert(wid==17);
    ++row_reads;
    *parent=0;
    *level=g_layer_normal_window_level;
    if (mode==LATE_ROW) fake_obs_now+=RECONCILE_RESULT_AGE_NS;
    if (mode==DESTROYED_ROW) subject.id_ptr=NULL;
    return mode!=UNKNOWN_ROW;
}
#define float_recovery_settled() (mode!=GESTURE_ROW || !row_reads)
#define window_read_properties read_properties
#define float_recovery_space fixture_space
#define creation_server_owner(w,p) (mode!=WRONG_OWNER)
#define space_is_user(sid) true
#define space_manager_query_view(sm,id) (&affected)
#define view_find_window_node(v,id) (mode==ALREADY_PRESENT ? &inserted : NULL)
#define window_parent(wid) (abort(),0)
#define window_is_sticky(wid) (abort(),false)
#define window_level_is_standard(w) (abort(),false)
#define window_manager_find_managed_window(wm,w) (managed ? &affected : NULL)
#define window_manager_should_manage_window(w) (abort(),false)
#define window_single_space(id) (++membership_reads,mode==STALE ? 43 : mode==MISSING ? 0 : 42)
#define window_space(id) (abort(),0)
#define space_manager_find_view(sm,id) ((id)==42 ? &affected : NULL)
#define space_is_visible(sid) (mode!=HIDDEN || inserts==0)
#define view_update(v) (view_set_flag(v,VIEW_IS_VALID),++updates)
#define view_add_window_node_with_insertion_point(v,w,i) insert_node(v)
#define window_manager_add_managed_window(wm,w,v) (managed=mode!=REJECT)
#define view_remove_window_node(v,w) (++undo)
#define window_manager_adjust_layer(w,l) (assert(managed),++layers)
#define view_flush(v) (assert(managed && (v)==&affected),++whole_flushes)
#define window_node_flush(n) (assert(managed && (n)==&inserted),++partial)
#define admission_insert fixture_insert
#define admission_place fixture_place
#define EVENT_HANDLER_FLOAT_RECOVERY_RESULT fixture_result
#include "f1.inc"

static void exercise(AXUIElementRef ref)
{
    row_reads=membership_reads=updates=whole_flushes=partial=layers=undo=inserts=0;
    managed=false;
    affected=(struct view){.sid=42,.layout=mode==FLOAT_VIEW?VIEW_FLOAT:VIEW_BSP};
    if (mode!=INVALID) view_set_flag(&affected,VIEW_IS_VALID);
    if (mode==DIRTY) view_set_flag(&affected,VIEW_IS_DIRTY);
    struct application app={.ref=ref,.pid=42};
    subject=(struct window){.application=&app,.id=17,.ref=ref,.admission_cause=ADMISSION_AX_CREATED,
        .id_ptr=&subject.id,.is_root=true,.is_eligible=true,
        .float_origin=FLOAT_AUTO,.flags=WINDOW_FLOAT,.float_reasons=FLOAT_REASON_IMMOVABLE};
    fake_obs_reset();
    struct window_observation_api api=fake_obs_api;
    api.copy=copy_attribute;
    api.settable=settable;
    struct float_recovery_job *job=calloc(1,sizeof *job);
    job->ref=(AXUIElementRef)CFRetain(ref);
    job->app=(AXUIElementRef)CFRetain(ref);
    job->pid=42; job->wid=17; job->sid=42; job->started=100;
    job->epoch=diag_epoch; job->mission=g_mission_control_reconcile_generation;
    job->gesture=float_recovery_gesture_revision;
    job->observed=window_ax_observation_collect_with_api(&api,ref,ref,17,42,100,&job->observation);
    assert(job->observed==(mode!=BAD_TYPE));
    if (mode>=UNSUPPORTED && mode<=EMPTY) {
        assert(!job->observation.minimized && !job->observation.fullscreen);
        assert(job->observation.minimized_known==!test_minimized);
        assert(job->observation.fullscreen_known==test_minimized);
    }
    float_recovery_pending=job;
    fixture_result(job,0);
    assert(!float_recovery_pending);
    assert(membership_reads==(mode<UNSUPPORTED || mode==ACTIVE || mode>=UNKNOWN_ROW));
    assert(row_reads==(mode<=INVALID || mode==REJECT || mode==HIDDEN || mode==ACTIVE || mode>=UNKNOWN_ROW));
    assert(managed==(mode<=INVALID || mode==HIDDEN));
    assert(inserts==(managed || mode==REJECT) && undo==(mode==REJECT));
    assert(layers==managed && updates==(mode==INVALID));
    assert(whole_flushes==(mode==DIRTY || mode==INVALID) && partial==(mode==CLEAN));
    if (mode==HIDDEN) assert(view_is_dirty(&affected));
    if (!managed) {
        assert(subject.float_origin==FLOAT_AUTO && window_check_flag(&subject,WINDOW_FLOAT));
        if (mode==REJECT) assert(subject.float_reasons & FLOAT_REASON_INSERTION);
        else assert(!subject.float_revision && !subject.role && CGRectEqualToRect(subject.frame,CGRectZero));
    }
    if (subject.role) CFRelease(subject.role);
    if (subject.subrole) CFRelease(subject.subrole);
}

int main(void)
{
    g_window_manager.manage=true;
    AXUIElementRef ref=AXUIElementCreateApplication(getpid());
    assert(ref);
    for(mode=CLEAN;mode<=GESTURE_ROW;++mode) {
        test_minimized=false;
        exercise(ref);
        test_minimized=true;
        exercise(ref);
    }
    CFRelease(ref);
}
