#ifndef YABAI_RUNTIME_SOCKET_H
#define YABAI_RUNTIME_SOCKET_H

#include "socket_io.h"
#include <stdio.h>

// A single listener. Bind and chmod behind the owner directory, then
// publish the same socket inode for old clients with a no-replace link.
struct ipc_endpoint {
    char path[sizeof(((struct sockaddr_un *)0)->sun_path)];
    struct stat identity;
};

static inline bool ipc_endpoint_matches(const struct stat *record, const char *path)
{
    struct stat current;
    return lstat(path,&current)==0 && S_ISSOCK(current.st_mode) &&
           current.st_uid==geteuid() && current.st_dev==record->st_dev &&
           current.st_ino==record->st_ino;
}

static inline void ipc_endpoint_cleanup(const struct ipc_endpoint *ep, const char *legacy)
{
    if (ipc_endpoint_matches(&ep->identity,legacy)) unlink(legacy);
    if (ipc_endpoint_matches(&ep->identity,ep->path)) unlink(ep->path);
}

// Caller holds the daemon lock shared with legacy versions. The parent
// is the system sticky temporary directory or a private fixture directory.
static inline int ipc_publish_daemon(struct ipc_endpoint *ep, const char *directory,
                                     const char *legacy, int backlog)
{
    struct sockaddr_un address;
    if (!ipc_address(legacy,&address)) return -1;
    int n=snprintf(ep->path,sizeof ep->path,"%s/daemon.sock",directory);
    if (n<0 || (size_t)n>=sizeof ep->path || !strcmp(ep->path,legacy)) return -1;
    if (mkdir(directory,0700)<0 && errno!=EEXIST) return -1;
    struct stat parent;
    if (lstat(directory,&parent) || !S_ISDIR(parent.st_mode) ||
        parent.st_uid!=geteuid() || (parent.st_mode&07777)!=0700) return -1;

    struct stat old;
    bool stale = lstat(legacy,&old)==0;
    if (stale) {
        if (!S_ISSOCK(old.st_mode) || old.st_uid!=geteuid()) return -1;
        int probe=ipc_connect(legacy,ipc_now_ms()+100);
        if (probe>=0) { close(probe); return -1; }
        if (errno!=ECONNREFUSED) return -1;
    } else if (errno!=ENOENT) return -1;

    int fd=ipc_listen(ep->path,backlog);
    if (fd<0) return -1;
    if (lstat(ep->path,&ep->identity) || !S_ISSOCK(ep->identity.st_mode) ||
        ep->identity.st_uid!=geteuid() || (ep->identity.st_mode&07777)!=0600 ||
        ep->identity.st_nlink!=1) {
        close(fd);
        return -1;
    }
    if ((stale && (!ipc_endpoint_matches(&old,legacy) || unlink(legacy))) ||
        link(ep->path,legacy) || !ipc_endpoint_matches(&ep->identity,legacy)) {
        ipc_endpoint_cleanup(ep,legacy);
        close(fd);
        return -1;
    }
    return fd;
}

#endif
