#ifndef YABAI_RUNTIME_DIRECTORY_H
#define YABAI_RUNTIME_DIRECTORY_H
#include <errno.h>
#include <stdio.h>
#include <stdbool.h>
#include <sys/stat.h>
#include <unistd.h>

static inline bool runtime_directory_path(char *directory, size_t size)
{
    int n = snprintf(directory, size, "/private/tmp/yabai-%lu", (unsigned long)geteuid());
    return n > 0 && (size_t)n < size;
}

static inline bool runtime_directory_prepare(const char *directory)
{
    if (mkdir(directory,0700)<0 && errno!=EEXIST) return false;
    struct stat parent;
    return lstat(directory,&parent)==0 && S_ISDIR(parent.st_mode) &&
           parent.st_uid==geteuid() && (parent.st_mode&07777)==0700;
}
#endif
