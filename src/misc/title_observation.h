#ifndef TITLE_OBSERVATION_H
#define TITLE_OBSERVATION_H
#include <stdint.h>
#include <stdbool.h>
#define TITLE_RESULT_AGE_NS UINT64_C(1000000000)
enum title_outcome { TITLE_APPLIED=0, TITLE_SUPERSEDED, TITLE_EXPIRED, TITLE_FAILED, TITLE_GONE };
static inline enum title_outcome title_result_policy(uint64_t token, uint64_t current_token,
    uint64_t request, uint64_t current_request, uint64_t started, uint64_t now,
    bool live, bool success)
{
    if (!live || !token || token!=current_token) return TITLE_GONE;
    if (request!=current_request) return TITLE_SUPERSEDED;
    if (!started || now<started || now-started>=TITLE_RESULT_AGE_NS) return TITLE_EXPIRED;
    return success?TITLE_APPLIED:TITLE_FAILED;
}
#endif
