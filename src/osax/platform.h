#ifndef YABAI_SA_PLATFORM_H
#define YABAI_SA_PLATFORM_H
#include <stdbool.h>
#include <string.h>

// Local qualification candidate, not evidence that a private ABI works.
static inline bool sa_platform_candidate(const char *build, bool arm64)
{
    return arm64 && build && strcmp(build,"26A434")==0;
}
#ifdef __APPLE__
#include <sys/sysctl.h>
static inline bool sa_platform_local(void)
{
    char build[64]={0};
    size_t size=sizeof build;
    if(sysctlbyname("kern.osversion",build,&size,NULL,0)!=0 ||
       !size || size>sizeof build || build[size-1]!=0) return false;
#if defined(__arm64__) || defined(__aarch64__)
    return sa_platform_candidate(build,true);
#else
    return false;
#endif
}
#endif
#endif
