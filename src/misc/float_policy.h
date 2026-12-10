#ifndef FLOAT_POLICY_H
#define FLOAT_POLICY_H
#include <stdbool.h>
#include <stdint.h>

// Origin is persistent intent; reasons describe the observation at classification.
enum float_origin {
    FLOAT_NONE, FLOAT_AUTO, FLOAT_GLOBAL, FLOAT_RULE, FLOAT_USER,
    FLOAT_SCRATCHPAD, FLOAT_STRUCTURAL, FLOAT_RECOVERY
};
enum float_reason {
    FLOAT_REASON_GLOBAL=1u<<0, FLOAT_REASON_STICKY=1u<<1,
    FLOAT_REASON_IMMOVABLE=1u<<2, FLOAT_REASON_NONSTANDARD=1u<<3,
    FLOAT_REASON_LEVEL=1u<<4, FLOAT_REASON_SMALL_FIXED=1u<<5,
    FLOAT_REASON_NONROOT=1u<<6, FLOAT_REASON_INELIGIBLE=1u<<7,
    FLOAT_REASON_EMPTY=1u<<8, FLOAT_REASON_INSERTION=1u<<9
};
static inline unsigned float_policy_reasons(bool manage, bool sticky, bool movable,
    bool standard, bool level_standard, bool resizable, bool undersized, bool nonempty)
{
    return (!manage ? FLOAT_REASON_GLOBAL : 0) |
           (sticky ? FLOAT_REASON_STICKY : 0) |
           (!movable ? FLOAT_REASON_IMMOVABLE : 0) |
           (!standard ? FLOAT_REASON_NONSTANDARD : 0) |
           (!level_standard ? FLOAT_REASON_LEVEL : 0) |
           (!resizable && undersized ? FLOAT_REASON_SMALL_FIXED : 0) |
           (!nonempty ? FLOAT_REASON_EMPTY : 0);
}
static inline bool float_policy_recoverable(enum float_origin origin)
{
    return origin == FLOAT_AUTO || origin == FLOAT_GLOBAL;
}
static inline bool float_policy_admit(enum float_origin origin, unsigned reasons,
    bool same_identity, bool same_intent, bool settled, bool visible_user_space,
    bool root, bool hidden, bool minimized, bool fullscreen, bool scratchpad, bool override)
{
    return float_policy_recoverable(origin) && !reasons && same_identity &&
        same_intent && settled && visible_user_space && root && !hidden &&
        !minimized && !fullscreen && !scratchpad && !override;
}
static inline const char *float_origin_name(enum float_origin origin)
{
    switch (origin) {
        case FLOAT_NONE: return "none";
        case FLOAT_AUTO: return "automatic";
        case FLOAT_GLOBAL: return "global";
        case FLOAT_RULE: return "rule";
        case FLOAT_USER: return "user";
        case FLOAT_SCRATCHPAD: return "scratchpad";
        case FLOAT_STRUCTURAL: return "structural";
        case FLOAT_RECOVERY: return "recovery";
    }
    return "unknown";
}
#endif
