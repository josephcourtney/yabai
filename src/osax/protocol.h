#ifndef YABAI_SA_PROTOCOL_H
#define YABAI_SA_PROTOCOL_H
#include "common.h"
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <math.h>
#include <limits.h>

static inline uint32_t sa_u32(const void *p) { uint32_t x; memcpy(&x,p,4); return x; }
static inline uint64_t sa_u64(const void *p) { uint64_t x; memcpy(&x,p,8); return x; }
static inline float sa_f32(const void *p) { float x; memcpy(&x,p,4); return x; }

// Validate the entire native-endian command before making any OS calls.
static inline bool sa_command_valid(const unsigned char *p, size_t n)
{
    if (!p || !n || n > SA_SOCKET_BUFF_LEN - 4) return false;
    unsigned op = *p++; --n;
    switch (op) {
    case SA_OPCODE_SPACE_FOCUS: case SA_OPCODE_SPACE_CREATE: case SA_OPCODE_SPACE_DESTROY:
        return n == 8 && sa_u64(p);
    case SA_OPCODE_SPACE_MOVE:
        return n == 25 && sa_u64(p) && sa_u64(p+8) && sa_u64(p)!=sa_u64(p+8) && p[24]<=1;
    case SA_OPCODE_WINDOW_MOVE: case SA_OPCODE_WINDOW_ORDER:
        return n == 12 && sa_u32(p);
    case SA_OPCODE_WINDOW_OPACITY: case SA_OPCODE_WINDOW_OPACITY_FADE: {
        if (n != 12 || !sa_u32(p)) return false;
        float alpha=sa_f32(p+4), duration=sa_f32(p+8);
        return isfinite(alpha) && alpha>=0 && alpha<=1 && isfinite(duration) &&
               duration>=0 && duration<=60 && (op!=SA_OPCODE_WINDOW_OPACITY_FADE || duration>0);
    }
    case SA_OPCODE_WINDOW_LAYER:
        return n==8 && sa_u32(p) && sa_u32(p+4)<32;
    case SA_OPCODE_WINDOW_STICKY: case SA_OPCODE_WINDOW_SHADOW:
        return n==5 && sa_u32(p) && p[4]<=1;
    case SA_OPCODE_WINDOW_FOCUS:
        return n==4 && sa_u32(p);
    case SA_OPCODE_WINDOW_SCALE: {
        if(n!=20 || !sa_u32(p)) return false;
        for(size_t i=4;i<20;i+=4) if(!isfinite(sa_f32(p+i)) || fabsf(sa_f32(p+i))>1000000) return false;
        return sa_f32(p+12)>=4 && sa_f32(p+16)>0;
    }
    case SA_OPCODE_WINDOW_TO_SPACE:
        return n==12 && sa_u64(p) && sa_u32(p+8);
    case SA_OPCODE_WINDOW_SWAP_PROXY_IN: case SA_OPCODE_WINDOW_SWAP_PROXY_OUT:
    case SA_OPCODE_WINDOW_ORDER_IN: case SA_OPCODE_WINDOW_LIST_TO_SPACE: {
        bool space=op==SA_OPCODE_WINDOW_LIST_TO_SPACE;
        if(space) { if(n<8 || !sa_u64(p)) return false; p+=8; n-=8; }
        if(n<4) return false;
        uint32_t count=sa_u32(p); p+=4; n-=4;
        if(!count || count>SA_SOCKET_BUFF_LEN/4) return false;
        if(op==SA_OPCODE_WINDOW_SWAP_PROXY_IN || op==SA_OPCODE_WINDOW_SWAP_PROXY_OUT) {
            for(uint32_t i=0;i<count;++i) {
                if(n<4) return false;
                uint32_t wid=sa_u32(p); p+=4; n-=4;
                if(wid) { if(n<4 || !sa_u32(p)) return false; p+=4; n-=4; }
            }
            return n==0;
        }
        if(n != (size_t)count*4) return false;
        if(space) for(uint32_t i=0;i<count;++i) if(!sa_u32(p+4*i)) return false;
        return true;
    }
    default: return false;
    }
}

static inline bool sa_handshake_parse(const unsigned char *p, size_t n, char *version, size_t cap, uint32_t *attrib)
{
    const unsigned char *zero=memchr(p,0,n);
    if(!zero || zero==p) return false;
    size_t len=(size_t)(zero-p);
    if(len>=cap || n!=len+1+sizeof(uint32_t)+1 || p[n-1]!='\n') return false;
    for(size_t i=0;i<len;++i) if((p[i]<'0'||p[i]>'9')&&p[i]!='.') return false;
    memcpy(version,p,len+1);
    memcpy(attrib,zero+1,sizeof(*attrib));
    return true;
}

static inline uint32_t sa_required_attributes(unsigned op)
{
    switch(op) {
    case SA_OPCODE_SPACE_FOCUS: return OSAX_ATTRIB_DOCK_SPACES;
    case SA_OPCODE_SPACE_CREATE: return OSAX_ATTRIB_DOCK_SPACES|OSAX_ATTRIB_ADD_SPACE;
    case SA_OPCODE_SPACE_DESTROY: return OSAX_ATTRIB_DOCK_SPACES|OSAX_ATTRIB_REM_SPACE;
    case SA_OPCODE_SPACE_MOVE: return OSAX_ATTRIB_DOCK_SPACES|OSAX_ATTRIB_DPPM|OSAX_ATTRIB_MOV_SPACE;
    case SA_OPCODE_WINDOW_FOCUS: return OSAX_ATTRIB_SET_WINDOW;
    default: return 0;
    }
}
#endif
