#ifndef YABAI_ADMISSION_H
#define YABAI_ADMISSION_H

#include <stdbool.h>
#include <stdint.h>

// Why we first saw a window is independent of how its AX metadata was read.
// Only positive creation evidence may consume one-shot rules or emit signals.
enum admission_cause {
    ADMISSION_INITIAL,
    ADMISSION_DELAYED_STARTUP,
    ADMISSION_LAUNCH,
    ADMISSION_AX_CREATED,
    ADMISSION_MISSED,
    ADMISSION_REFRESH,
};

static inline bool admission_is_creation(enum admission_cause cause)
{
    return cause == ADMISSION_LAUNCH || cause == ADMISSION_AX_CREATED;
}

static inline const char *admission_name(enum admission_cause cause)
{
    switch (cause) {
    case ADMISSION_INITIAL: return "initial";
    case ADMISSION_DELAYED_STARTUP: return "delayed_startup";
    case ADMISSION_LAUNCH: return "launch";
    case ADMISSION_AX_CREATED: return "ax_created";
    case ADMISSION_MISSED: return "missed";
    case ADMISSION_REFRESH: return "refresh";
    }
    return "unknown";
}

#endif
