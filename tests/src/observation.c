// Pure CoreFoundation/AXValue fixtures; no real window or desktop mutation.
static uint64_t fake_obs_now;
static unsigned fake_obs_calls, fake_obs_fail_at, fake_obs_delay_at;
static uint32_t fake_obs_id;
static bool fake_obs_wrong_type;
static uint64_t fake_obs_clock(void) { return fake_obs_now; }

static AXError fake_obs_copy(AXUIElementRef ref,CFStringRef attr,CFTypeRef *out)
{
    *out=NULL;
    ++fake_obs_calls;
    if (fake_obs_calls==fake_obs_delay_at) fake_obs_now+=RECONCILE_BUDGET_NS;
    if (fake_obs_calls==fake_obs_fail_at) return kAXErrorCannotComplete;
    if (CFEqual(attr,kAXPositionAttribute)) {
        CGPoint point=CGPointMake(10,20);
        *out=AXValueCreate(kAXValueTypeCGPoint,&point);
    } else if (CFEqual(attr,kAXSizeAttribute)) {
        CGSize size=CGSizeMake(640,480);
        *out=AXValueCreate(kAXValueTypeCGSize,&size);
    } else if (CFEqual(attr,kAXRoleAttribute)) {
        *out=CFRetain(fake_obs_wrong_type?(CFTypeRef)kCFBooleanTrue:(CFTypeRef)kAXWindowRole);
    } else if (CFEqual(attr,kAXSubroleAttribute)) {
        return kAXErrorNoValue;
    } else if (CFEqual(attr,kAXTitleAttribute)) {
        *out=CFRetain(CFSTR("fixture"));
    } else if (CFEqual(attr,kAXParentAttribute)) {
        *out=CFRetain(ref);
    } else if (CFEqual(attr,kAXMinimizedAttribute)) {
        *out=CFRetain(kCFBooleanFalse);
    } else if (CFEqual(attr,kAXFullscreenAttribute)) {
        return kAXErrorAttributeUnsupported;
    } else return kAXErrorIllegalArgument;
    return *out?kAXErrorSuccess:kAXErrorFailure;
}

static AXError fake_obs_settable(AXUIElementRef ref,CFStringRef attr,Boolean *out)
{
    (void)ref;
    *out=CFEqual(attr,kAXPositionAttribute);
    return kAXErrorSuccess;
}

static AXError fake_obs_get_id(AXUIElementRef ref,uint32_t *out)
{
    (void)ref;
    *out=fake_obs_id;
    return kAXErrorSuccess;
}

static AXError fake_obs_pid(AXUIElementRef ref,pid_t *out)
{
    (void)ref;
    *out=42;
    return kAXErrorSuccess;
}

static const struct window_observation_api fake_obs_api={
    fake_obs_clock,fake_obs_copy,fake_obs_settable,fake_obs_get_id,fake_obs_pid
};

static void fake_obs_reset(void)
{
    fake_obs_now=100;
    fake_obs_calls=fake_obs_fail_at=fake_obs_delay_at=0;
    fake_obs_id=17;
    fake_obs_wrong_type=false;
}

TEST_FUNC(p0_ax_metadata_success_and_optional,
    fake_obs_reset();
    AXUIElementRef ref=AXUIElementCreateApplication(getpid());
    if (!ref) return false;
    struct window_ax_observation obs={0};
    bool ok=window_ax_observation_collect_with_api(&fake_obs_api,ref,ref,17,42,100,&obs);
    TEST_CHECK(ok,true);
    TEST_CHECK(obs.frame.origin.x==10 && obs.frame.origin.y==20,true);
    TEST_CHECK(obs.frame.size.width==640 && obs.frame.size.height==480,true);
    TEST_CHECK(obs.role && CFEqual(obs.role,kAXWindowRole),true);
    TEST_CHECK(obs.title && CFEqual(obs.title,CFSTR("fixture")),true);
    TEST_CHECK(obs.subrole==NULL,true);
    TEST_CHECK(obs.parent_is_application && obs.movable && !obs.resizable,true);
    TEST_CHECK(!obs.minimized && !obs.fullscreen,true);
    window_ax_observation_dispose(&obs);
    TEST_CHECK(!obs.title && !obs.role,true);
    CFRelease(ref);
)

TEST_FUNC(p0_ax_metadata_faults_discard_partial,
    AXUIElementRef ref=AXUIElementCreateApplication(getpid());
    if (!ref) return false;
    for (unsigned scenario=0;scenario<4;++scenario) {
        fake_obs_reset();
        if (scenario==0) fake_obs_fail_at=6; // parent, after title ownership
        if (scenario==1) fake_obs_delay_at=5; // title succeeds but deadline expires
        if (scenario==2) fake_obs_wrong_type=true;
        if (scenario==3) fake_obs_id=18;
        struct window_ax_observation obs={0};
        bool ok=window_ax_observation_collect_with_api(&fake_obs_api,ref,ref,17,42,100,&obs);
        TEST_CHECK(ok,false);
        TEST_CHECK(!obs.role && !obs.subrole && !obs.title,true);
        if (scenario==1) TEST_CHECK(fake_obs_calls==5,true);
        window_ax_observation_dispose(&obs);
    }
    CFRelease(ref);
)
