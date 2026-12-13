#ifndef YABAI_QUERY_STRINGS_H
#define YABAI_QUERY_STRINGS_H

struct query_strings {
    char *text;
    size_t used, capacity, row_max;
};

static char *query_reserve(struct query_strings *q, size_t bytes, uint32_t *offset)
{
    if (bytes >= IPC_REPLY_LIMIT-q->used) return NULL;
    size_t needed = q->used+bytes+1;
    if (needed>q->capacity) {
        size_t capacity = q->capacity ? q->capacity : 256;
        while (capacity<needed) capacity*=2;
        char *buffer = realloc(q->text,capacity);
        if (!buffer) return NULL;
        q->text = buffer;
        q->capacity = capacity;
    }
    *offset = (uint32_t)q->used+1;
    char *dst = q->text+q->used;
    dst[bytes] = 0;
    q->used = needed;
    return dst;
}

static bool query_copy(struct query_strings *q, const char *s, uint32_t *offset)
{
    if (!s || !*s) return true;
    size_t n = strnlen(s,IPC_REPLY_LIMIT-q->used);
    char *dst = query_reserve(q,n,offset);
    if (!dst) return false;
    memcpy(dst,s,n);
    return true;
}

static bool query_string(struct query_strings *q, CFStringRef string, uint32_t *offset)
{
    if (!string) return true;
    if (CFGetTypeID(string)!=CFStringGetTypeID()) return false;
    CFIndex n = CFStringGetLength(string), bytes = 0;
    if (!n) return true;
    if (n<0 || (size_t)n>=IPC_REPLY_LIMIT-q->used) return false;
    CFRange range = CFRangeMake(0,n);
    if (CFStringGetBytes(string,range,kCFStringEncodingUTF8,0,false,NULL,0,&bytes)!=n || bytes<=0) return false;
    char *dst = query_reserve(q,(size_t)bytes,offset);
    CFIndex written = 0;
    return dst && CFStringGetBytes(string,range,kCFStringEncodingUTF8,0,false,
                                  (UInt8 *)dst,bytes,&written)==n &&
           written==bytes && !memchr(dst,0,(size_t)bytes);
}

static const char *query_text(const struct query_strings *q, uint32_t offset, struct json_scratch *scratch)
{
    return offset ? json_text(q->text+(offset-1),scratch) : "";
}

#endif
