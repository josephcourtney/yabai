#ifndef YABAI_SOCKET_IO_H
#define YABAI_SOCKET_IO_H
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <errno.h>
#include <stdint.h>
#include <stdbool.h>
#include <limits.h>
#include <string.h>
#include <time.h>

#define IPC_REQUEST_LIMIT (1024u * 1024u)
#define IPC_REPLY_LIMIT (8u * 1024u * 1024u)
#define IPC_READ_MS 1000
#define IPC_OPERATION_MS 10000
#define IPC_CLIENT_MS 12000
#define IPC_V2_TOKEN "__yabai_ipc2"
#define IPC_V2_MAGIC UINT32_C(0x32425959)

static inline uint64_t ipc_now_ms(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t) != 0) return UINT64_MAX;
    return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000;
}

static inline bool ipc_prepare_socket(int fd)
{
    int flags = fcntl(fd, F_GETFL);
    if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0 ||
        fcntl(fd, F_SETFD, FD_CLOEXEC) < 0) return false;
#ifdef SO_NOSIGPIPE
    int one = 1;
    if (setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one)) != 0) return false;
#endif
    return true;
}

static inline bool ipc_wait(int fd, short events, uint64_t deadline)
{
    for (;;) {
        uint64_t now = ipc_now_ms();
        if (now >= deadline) { errno = ETIMEDOUT; return false; }
        uint64_t remain = deadline - now;
        struct pollfd p = { .fd = fd, .events = events };
        int n = poll(&p, 1, remain > INT_MAX ? INT_MAX : (int)remain);
        if (n > 0) {
            if (p.revents & POLLNVAL) { errno = EBADF; return false; }
            return true; // recv/send/getsockopt reports EOF or actual error
        }
        if (n == 0) { errno = ETIMEDOUT; return false; }
        if (errno != EINTR) return false;
    }
}

static inline ssize_t ipc_recv(int fd, void *buf, size_t n, uint64_t deadline)
{
    for (;;) {
        if (ipc_now_ms() >= deadline) { errno = ETIMEDOUT; return -1; }
        ssize_t got = recv(fd, buf, n, MSG_DONTWAIT);
        if (got >= 0) return got;
        if (errno == EINTR) continue;
        if (errno != EAGAIN && errno != EWOULDBLOCK) return -1;
        if (!ipc_wait(fd, POLLIN, deadline)) return -1;
    }
}

static inline bool ipc_read_exact(int fd, void *buf, size_t n, uint64_t deadline)
{
    if (n && !buf) { errno = EINVAL; return false; }
    size_t off = 0;
    while (off < n) {
        ssize_t got = ipc_recv(fd, (char *)buf + off, n - off, deadline);
        if (got < 0) return false;
        if (!got) { errno = EPROTO; return false; } // EOF within a field
        off += (size_t)got;
    }
    return true;
}

static inline bool ipc_write_exact(int fd, const void *buf, size_t n, uint64_t deadline)
{
    if (n && !buf) { errno = EINVAL; return false; }
    size_t off = 0;
    while (off < n) {
        if (ipc_now_ms() >= deadline) { errno = ETIMEDOUT; return false; }
        int flags = MSG_DONTWAIT;
#ifdef MSG_NOSIGNAL
        flags |= MSG_NOSIGNAL;
#endif
        ssize_t sent = send(fd, (const char *)buf + off, n - off, flags);
        if (sent > 0) { off += (size_t)sent; continue; }
        if (!sent) { errno = EPIPE; return false; }
        if (errno == EINTR) continue;
        if (errno != EAGAIN && errno != EWOULDBLOCK) return false;
        if (!ipc_wait(fd, POLLOUT, deadline)) return false;
    }
    return true;
}

static inline bool ipc_address(const char *path, struct sockaddr_un *addr)
{
    if (!path || !*path) { errno = EINVAL; return false; }
    size_t n = strnlen(path, sizeof(addr->sun_path));
    if (n == sizeof(addr->sun_path)) { errno = ENAMETOOLONG; return false; }
    memset(addr, 0, sizeof(*addr));
    addr->sun_family = AF_UNIX;
    memcpy(addr->sun_path, path, n + 1);
    return true;
}

static inline int ipc_connect(const char *path, uint64_t deadline)
{
    struct sockaddr_un addr;
    if (!ipc_address(path, &addr)) return -1;
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    if (!ipc_prepare_socket(fd)) goto fail;
    // An immediate local connect bypasses poll. Do not enqueue another
    // connection after the shared handshake/operation budget has expired.
    if (ipc_now_ms() >= deadline) { errno = ETIMEDOUT; goto fail; }
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        if (errno != EINPROGRESS && errno != EAGAIN && errno != EINTR) goto fail;
        if (!ipc_wait(fd, POLLOUT, deadline)) goto fail;
        int err = 0;
        socklen_t len = sizeof(err);
        if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) != 0) goto fail;
        if (err) { errno = err; goto fail; }
        // A full AF_UNIX backlog can yield EAGAIN with no pending
        // connection. Writable plus zero SO_ERROR is then insufficient.
        len = sizeof(addr);
        if (getpeername(fd, (struct sockaddr *)&addr, &len) != 0) goto fail;
    }
    if (ipc_now_ms() >= deadline) { errno = ETIMEDOUT; goto fail; }
    return fd;
fail:;
    int saved = errno;
    close(fd);
    errno = saved;
    return -1;
}

static inline bool ipc_peer_is(int fd, uid_t uid)
{
#ifdef __APPLE__
    uid_t peer; gid_t group;
    return getpeereid(fd, &peer, &group) == 0 && peer == uid;
#else
    (void)fd; (void)uid;
    return false; // only macOS runtime uses this authorization path
#endif
}

// Refuse unrelated filesystem entries; callers must already own their
// daemon lifecycle lock (or be the single Dock payload constructor).
static inline int ipc_listen(const char *path, int backlog)
{
    struct sockaddr_un addr;
    if (!ipc_address(path, &addr)) return -1;
    struct stat st;
    if (lstat(path, &st) == 0) {
        if (!S_ISSOCK(st.st_mode) || st.st_uid != geteuid()) return -1;
        // Never unlink a live listener, including a duplicate payload.
        int existing = ipc_connect(path, ipc_now_ms() + 100);
        if (existing >= 0) { close(existing); return -1; }
        // Only a definitive connection refusal permits stale removal.
        if (errno != ECONNREFUSED || unlink(path) != 0) return -1;
    } else if (errno != ENOENT) return -1;
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    if (fcntl(fd, F_SETFD, FD_CLOEXEC) < 0 ||
        bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        close(fd); return -1;
    }
    if (chmod(path, 0600) != 0 || listen(fd, backlog) != 0) {
        close(fd); unlink(path); return -1;
    }
    return fd;
}

static inline bool ipc_reply_frame_write(int fd, const char *body, size_t n, uint64_t deadline)
{
    if (n > IPC_REPLY_LIMIT) { errno = EMSGSIZE; return false; }
    if (n && !body) { errno = EINVAL; return false; }
    uint32_t header[2] = { IPC_V2_MAGIC, (uint32_t)n };
    return ipc_write_exact(fd, header, sizeof header, deadline) &&
           ipc_write_exact(fd, body, n, deadline);
}

static inline bool ipc_reply_frame_read(int fd, char *body, size_t cap, size_t *size, uint64_t deadline)
{
    if (!size) { errno = EINVAL; return false; }
    *size = 0;
    uint32_t header[2];
    if (!ipc_read_exact(fd, header, sizeof header, deadline)) return false;
    if (header[0] != IPC_V2_MAGIC) { errno = EPROTO; return false; }
    if (header[1] > cap || header[1] > IPC_REPLY_LIMIT) { errno = EMSGSIZE; return false; }
    if (!ipc_read_exact(fd, body, header[1], deadline)) return false;
    char extra;
    ssize_t trailing = ipc_recv(fd, &extra, 1, deadline);
    if (trailing < 0) return false;
    if (trailing) { errno = EPROTO; return false; }
    *size = header[1];
    return true;
}

static inline bool ipc_legacy_frame_valid(const char *body, size_t n)
{
    if (!body || n < 3 || n > IPC_REQUEST_LIMIT || !body[0] ||
        body[n-1] || body[n-2]) return false;
    for (size_t i = 0; i + 2 < n; ++i)
        if (!body[i] && !body[i+1]) return false;
    return true;
}
#endif
