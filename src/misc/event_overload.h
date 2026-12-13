#ifndef YABAI_EVENT_OVERLOAD_H
#define YABAI_EVENT_OVERLOAD_H
#include "runtime_directory.h"
#include <fcntl.h>
#include <stdint.h>
#include <sys/mman.h>

// First terminal refusal per daemon. One native-endian, versioned shared word.
// 16-bit tag, 32-bit saturating count, 8-bit owner flag, 8-bit event ordinal.
// An unrecognized existing file is never resized, removed or initialized.
#define EVENT_OVERLOAD_TAG UINT64_C(0x5941000000000000)
struct event_overload {
    uint64_t *word;
    uint64_t prior;
};

static inline uint32_t event_overload_count(uint64_t value)
{
    return (uint32_t)(value >> 16);
}

// Only after acquiring the daemon lock, before starting any producers.
// This mapping has process lifetime. No queue traffic depends on its availability.
static inline struct event_overload event_overload_open(const char *directory)
{
    struct event_overload result = {0};
    if (!runtime_directory_prepare(directory)) return result;
    int dir = open(directory,O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
    if (dir<0) return result;
    const char *name = "critical-overflow.v1";
    int flags = O_RDWR|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK;
    int fd = openat(dir,name,flags|O_CREAT|O_EXCL,0600);
    bool created = fd>=0;
    if (!created && errno==EEXIST) {
        // Avoid opening devices, FIFOs or aliases of the daemon lock.
        // Closing a second descriptor to that inode can release a POSIX lock.
        struct stat prior;
        if (!fstatat(dir,name,&prior,AT_SYMLINK_NOFOLLOW) && S_ISREG(prior.st_mode) &&
            prior.st_uid==geteuid() && prior.st_nlink==1 && (prior.st_mode&07777)==0600 &&
            prior.st_size==sizeof(uint64_t)) fd = openat(dir,name,flags);
    }
    close(dir);
    if (fd<0) return result;
    struct stat st;
    uint64_t value = EVENT_OVERLOAD_TAG;
    if (fstat(fd,&st) || !S_ISREG(st.st_mode) || (st.st_mode&07777)!=0600 ||
        st.st_uid!=geteuid() || st.st_nlink!=1) goto done;
    if (created) {
        if (write(fd,&value,sizeof value)!=sizeof value) goto done;
    } else {
        if (st.st_size!=sizeof value || pread(fd,&value,sizeof value,0)!=sizeof value ||
            (value >> 48)!=(EVENT_OVERLOAD_TAG >> 48) || ((value >> 8)&255)>1 ||
            (!event_overload_count(value) && value!=EVENT_OVERLOAD_TAG)) goto done;
    }
    {
        void *page = mmap(NULL,sizeof value,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
        if (page!=MAP_FAILED) {
            result.word = page;
            result.prior = value;
        }
    }
done:
    close(fd);
    return result;
}

static inline void event_overload_mark(struct event_overload record, unsigned type, bool owner)
{
    if (!record.word) return;
    _Static_assert(__atomic_always_lock_free(sizeof(uint64_t),0),"lock-free emergency record required");
    uint64_t count = event_overload_count(record.prior);
    if (count < UINT32_MAX) ++count;
    uint64_t next = EVENT_OVERLOAD_TAG | (count<<16) | ((uint64_t)owner<<8) | (type&255u);
    // Contending terminal producers all expect the same pre-start word.
    // One wins. Never wait for a lock, a failed producer or the consumer.
    __atomic_compare_exchange_n(record.word,&record.prior,next,false,__ATOMIC_RELEASE,__ATOMIC_RELAXED);
}
#endif
