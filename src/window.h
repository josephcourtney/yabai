#ifndef WINDOW_H
#define WINDOW_H
#include "misc/float_policy.h"
#include "misc/admission.h"

const CFStringRef kAXFullscreenAttribute = CFSTR("AXFullScreen");

#define AX_WINDOW_MINIMIZED_INDEX      0
#define AX_WINDOW_DEMINIMIZED_INDEX    1
#define AX_WINDOW_DESTROYED_INDEX      2

#define AX_WINDOW_DESTROYED      (1 << AX_WINDOW_DESTROYED_INDEX)
#define AX_WINDOW_MINIMIZED      (1 << AX_WINDOW_MINIMIZED_INDEX)
#define AX_WINDOW_DEMINIMIZED    (1 << AX_WINDOW_DEMINIMIZED_INDEX)
#define AX_WINDOW_ALL            (AX_WINDOW_DESTROYED |\
                                  AX_WINDOW_MINIMIZED |\
                                  AX_WINDOW_DEMINIMIZED)

static const char *ax_window_notification_str[] =
{
    [AX_WINDOW_DESTROYED_INDEX]      = "kAXUIElementDestroyedNotification",
    [AX_WINDOW_MINIMIZED_INDEX]      = "kAXWindowMiniaturizedNotification",
    [AX_WINDOW_DEMINIMIZED_INDEX]    = "kAXWindowDeminiaturizedNotification"
};

static CFStringRef ax_window_notification[] =
{
    [AX_WINDOW_DESTROYED_INDEX]      = kAXUIElementDestroyedNotification,
    [AX_WINDOW_MINIMIZED_INDEX]      = kAXWindowMiniaturizedNotification,
    [AX_WINDOW_DEMINIMIZED_INDEX]    = kAXWindowDeminiaturizedNotification
};

#define WINDOW_PROPERTY_LIST \
    WINDOW_PROPERTY_ENTRY("id",                   WINDOW_PROPERTY_ID,                  0x000000001) \
    WINDOW_PROPERTY_ENTRY("pid",                  WINDOW_PROPERTY_PID,                 0x000000002) \
    WINDOW_PROPERTY_ENTRY("app",                  WINDOW_PROPERTY_APP,                 0x000000004) \
    WINDOW_PROPERTY_ENTRY("title",                WINDOW_PROPERTY_TITLE,               0x000000008) \
    WINDOW_PROPERTY_ENTRY("scratchpad",           WINDOW_PROPERTY_SCRATCHPAD,          0x000000010) \
    WINDOW_PROPERTY_ENTRY("frame",                WINDOW_PROPERTY_FRAME,               0x000000020) \
    WINDOW_PROPERTY_ENTRY("role",                 WINDOW_PROPERTY_ROLE,                0x000000040) \
    WINDOW_PROPERTY_ENTRY("subrole",              WINDOW_PROPERTY_SUBROLE,             0x000000080) \
    WINDOW_PROPERTY_ENTRY("root-window",          WINDOW_PROPERTY_ROOT_WINDOW,         0x000000100) \
    WINDOW_PROPERTY_ENTRY("display",              WINDOW_PROPERTY_DISPLAY,             0x000000200) \
    WINDOW_PROPERTY_ENTRY("space",                WINDOW_PROPERTY_SPACE,               0x000000400) \
    WINDOW_PROPERTY_ENTRY("level",                WINDOW_PROPERTY_LEVEL,               0x000000800) \
    WINDOW_PROPERTY_ENTRY("sub-level",            WINDOW_PROPERTY_SUB_LEVEL,           0x000001000) \
    WINDOW_PROPERTY_ENTRY("layer",                WINDOW_PROPERTY_LAYER,               0x000002000) \
    WINDOW_PROPERTY_ENTRY("sub-layer",            WINDOW_PROPERTY_SUB_LAYER,           0x000004000) \
    WINDOW_PROPERTY_ENTRY("opacity",              WINDOW_PROPERTY_OPACITY,             0x000008000) \
    WINDOW_PROPERTY_ENTRY("split-type",           WINDOW_PROPERTY_SPLIT_TYPE,          0x000010000) \
    WINDOW_PROPERTY_ENTRY("split-child",          WINDOW_PROPERTY_SPLIT_CHILD,         0x000020000) \
    WINDOW_PROPERTY_ENTRY("stack-index",          WINDOW_PROPERTY_STACK_INDEX,         0x000040000) \
    WINDOW_PROPERTY_ENTRY("can-move",             WINDOW_PROPERTY_CAN_MOVE,            0x000080000) \
    WINDOW_PROPERTY_ENTRY("can-resize",           WINDOW_PROPERTY_CAN_RESIZE,          0x000100000) \
    WINDOW_PROPERTY_ENTRY("has-focus",            WINDOW_PROPERTY_HAS_FOCUS,           0x000200000) \
    WINDOW_PROPERTY_ENTRY("has-shadow",           WINDOW_PROPERTY_HAS_SHADOW,          0x000400000) \
    WINDOW_PROPERTY_ENTRY("has-parent-zoom",      WINDOW_PROPERTY_HAS_PARENT_ZOOM,     0x000800000) \
    WINDOW_PROPERTY_ENTRY("has-fullscreen-zoom",  WINDOW_PROPERTY_HAS_FULLSCREEN_ZOOM, 0x001000000) \
    WINDOW_PROPERTY_ENTRY("has-ax-reference",     WINDOW_PROPERTY_HAS_AX_REFERENCE,    0x002000000) \
    WINDOW_PROPERTY_ENTRY("is-native-fullscreen", WINDOW_PROPERTY_IS_FULLSCREEN,       0x004000000) \
    WINDOW_PROPERTY_ENTRY("is-visible",           WINDOW_PROPERTY_IS_VISIBLE,          0x008000000) \
    WINDOW_PROPERTY_ENTRY("is-minimized",         WINDOW_PROPERTY_IS_MINIMIZED,        0x010000000) \
    WINDOW_PROPERTY_ENTRY("is-hidden",            WINDOW_PROPERTY_IS_HIDDEN,           0x020000000) \
    WINDOW_PROPERTY_ENTRY("is-floating",          WINDOW_PROPERTY_IS_FLOATING,         0x040000000) \
    WINDOW_PROPERTY_ENTRY("is-sticky",            WINDOW_PROPERTY_IS_STICKY,           0x080000000) \
    WINDOW_PROPERTY_ENTRY("is-grabbed",           WINDOW_PROPERTY_IS_GRABBED,          0x100000000)

enum window_property
{
#define WINDOW_PROPERTY_ENTRY(n, p, v) p = v,
    WINDOW_PROPERTY_LIST
#undef WINDOW_PROPERTY_ENTRY
};

static uint64_t window_property_val[] =
{
#define WINDOW_PROPERTY_ENTRY(n, p, v) p,
    WINDOW_PROPERTY_LIST
#undef WINDOW_PROPERTY_ENTRY
};

static char *window_property_str[] =
{
#define WINDOW_PROPERTY_ENTRY(n, p, v) n,
    WINDOW_PROPERTY_LIST
#undef WINDOW_PROPERTY_ENTRY
};

enum window_creation_path {
    WINDOW_CREATION_LEGACY=0, WINDOW_CREATION_PREPARED, WINDOW_CREATION_FALLBACK,
    WINDOW_CREATION_RECONCILED, WINDOW_CREATION_INLINE, WINDOW_CREATION_INITIAL_PREPARED
};

#include "misc/layout_effect.h"
struct window_layout_effect {
    uint64_t serial,epoch,started,last_ns;
    CGRect target,last;
    int status[5]; // EUI disable, size, position, size, EUI restore
    unsigned attempted;
    enum layout_effect_state state;
    bool previous_valid;
};

struct window
{
    struct application *application;
    AXUIElementRef ref;
    uint32_t id;
    uint32_t *volatile id_ptr;
    uintptr_t event_token;
    enum window_creation_path creation_path;
    enum admission_cause admission_cause;
    bool defer_active_space_tiling;
    uint64_t title_request;
    bool title_dirty;
    CFStringRef role;
    CFStringRef subrole;
    CFStringRef title;
    CGRect frame;
    struct window_layout_effect layout_effect;
    CGRect windowed_frame;
    // Lower bounds learned from repeated, delayed AX observations during
    // live BSP gestures. Zero means the minimum is not yet established.
    CGSize live_resize_minimum;
    CGSize live_resize_requested;
    // Last submitted AX geometry is separate from the asynchronously updated
    // observed frame. Stale AX notifications must not trigger duplicate writes.
    CGRect live_resize_target_frame;
    CGSize live_resize_last_observed;
    uint8_t live_resize_width_stall;
    uint8_t live_resize_height_stall;
    // Sample observed AX geometry at a lower cadence than pointer updates.
    uint64_t live_resize_last_observation_ns;
    // Enhanced UI is an application property. Cache its value for one gesture
    // instead of making a synchronous AX query for every frame.
    bool live_resize_eui_known;
    bool live_resize_eui_enabled;
    bool live_resize_has_request;
    bool is_root;
    bool is_eligible;
    bool sticky_requested;
    uint64_t sticky_revision;
    enum float_origin float_origin;
    unsigned float_reasons, float_initial_reasons;
    uint64_t float_revision, float_changed_ns, float_probe_after_ns;
    uint8_t notification;
    uint8_t rule_flags;
    uint8_t flags;
    float opacity;
    int layer;
    char *scratchpad;
};

enum window_flag
{
    WINDOW_SHADOW     = 0x01,
    WINDOW_FULLSCREEN = 0x02,
    WINDOW_MINIMIZE   = 0x04,
    WINDOW_FLOAT      = 0x08,
    WINDOW_STICKY     = 0x10,
    WINDOW_WINDOWED   = 0x20,
    WINDOW_MOVABLE    = 0x40,
    WINDOW_RESIZABLE  = 0x80
};

enum window_rule_flag
{
    WINDOW_RULE_MANAGED    = 0x01,
    WINDOW_RULE_FULLSCREEN = 0x02,
    WINDOW_RULE_MFF        = 0x04,
    WINDOW_RULE_MFF_VALUE  = 0x08,
    WINDOW_RULE_FFM        = 0x10,
    WINDOW_RULE_FFM_VALUE  = 0x20
};

static inline bool window_check_flag(struct window *w, enum window_flag x) { return w->flags & x; }
static inline void window_clear_flag(struct window *w, enum window_flag x) { w->flags &= ~x; }
static inline void window_set_flag(struct window *w, enum window_flag x) { w->flags |= x; }

// An acknowledged request carries intent even if membership still reports
// one Space. A sticky flag sampled at creation alone has no such authority.
static inline void window_record_sticky_request(struct window *w, bool enabled)
{
    w->sticky_requested = enabled;
    if (enabled) window_set_flag(w, WINDOW_STICKY);
    else window_clear_flag(w, WINDOW_STICKY);
    ++w->sticky_revision; // invalidate probes across an on/off cycle too
}

static inline bool window_check_rule_flag(struct window *w, enum window_rule_flag x) { return w->rule_flags & x; }
static inline void window_clear_rule_flag(struct window *w, enum window_rule_flag x) { w->rule_flags &= ~x; }
static inline void window_set_rule_flag(struct window *w, enum window_rule_flag x) { w->rule_flags |= x; }

CFStringRef window_display_uuid(uint32_t wid);
uint32_t window_display_id(uint32_t wid);
uint64_t window_space(uint32_t wid);
uint64_t window_single_space(uint32_t wid);
uint64_t *window_space_list(uint32_t wid, int *count);
enum query_scope { QUERY_SCOPE_ALL, QUERY_SCOPE_DISPLAY, QUERY_SCOPE_SPACE, QUERY_SCOPE_WINDOW };
struct window_query;
static struct window_query *window_manager_capture_windows(enum query_scope scope, uint64_t id,
                                                            uint64_t flags, uint64_t deadline);
static bool window_query_write(FILE *rsp, const struct window_query *q, uint64_t deadline, bool newline);
static void window_query_free(struct window_query *q);
void window_nonax_serialize(FILE *rsp, uint32_t wid, uint64_t flags);
void window_serialize(FILE *rsp, struct window *window, uint64_t flags);
char *window_title_ts(struct window *window);
CFStringRef window_title(struct window *window);
bool window_shadow(uint32_t wid);
float window_opacity(uint32_t wid);
static bool window_read_row(uint32_t wid, uint32_t *parent, int *level);
static bool window_read_properties(uint32_t wid, uint32_t *parent, int *level);
uint32_t window_parent(uint32_t wid);
int window_level(uint32_t wid);
int window_sub_level(uint32_t wid);
uint64_t window_tags(uint32_t wid);
bool window_is_sticky(uint32_t wid);
CGPoint window_ax_origin(struct window *window);
CGRect window_ax_frame(struct window *window);
CFStringRef window_ax_role(struct window *window);
CFStringRef window_role(struct window *window);
char *window_role_ts(struct window *window);
CFStringRef window_ax_subrole(struct window *window);
CFStringRef window_subrole(struct window *window);
char *window_subrole_ts(struct window *window);
bool window_ax_can_move(struct window *window);
bool window_can_move(struct window *window);
bool window_ax_can_resize(struct window *window);
bool window_can_resize(struct window *window);
bool window_can_minimize(struct window *window);
bool window_is_undersized(struct window *window);
bool window_is_fullscreen(struct window *window);
bool window_is_real(struct window *window);
bool window_is_standard(struct window *window);
bool window_level_is_standard(struct window *window);
bool window_is_unknown(struct window *window);
bool window_observe(struct window *window);
void window_unobserve(struct window *window);
// Immutable AX-only preparation. Strings are owned by the observation;
// window creation retains them, and the worker result disposes its own refs.
struct window_ax_observation {
    CGRect frame;
    CFStringRef role, subrole, title;
    bool parent_is_application, minimized, movable, resizable, fullscreen;
    bool minimized_known, fullscreen_known;
};
bool window_ax_observation_collect(AXUIElementRef ref, AXUIElementRef app,
    uint32_t id, pid_t pid, uint64_t started, struct window_ax_observation *out);
void window_ax_observation_dispose(struct window_ax_observation *out);
struct window *window_create_with_observation(struct application *application, AXUIElementRef window_ref,
    uint32_t window_id, const struct window_ax_observation *observation);
struct window *window_create(struct application *application, AXUIElementRef window_ref, uint32_t window_id);
void window_destroy(struct window *window);

#endif
