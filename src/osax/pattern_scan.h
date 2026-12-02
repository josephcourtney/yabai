#ifndef YABAI_SA_PATTERN_SCAN_H
#define YABAI_SA_PATTERN_SCAN_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
static inline int sa_hex_nibble(char c)
{
    if(c>='0'&&c<='9') return c-'0';
    if(c>='A'&&c<='F') return c-'A'+10;
    if(c>='a'&&c<='f') return c-'a'+10;
    return -1;
}

// Search only a caller-validated executable region, requiring a unique
// match. Supports partial-byte wildcards and rejects invalid patterns.
static inline bool sa_unique_pattern(const unsigned char *data,size_t size,
                                     const char *pattern,size_t step,size_t *match)
{
    if(!data || !pattern || !step || !match) return false;
    size_t len=strlen(pattern);
    if(len<2 || len%3!=2 || len>3*1024-1) return false;
    size_t n=(len+1)/3;
    if(n>size) return false;
    unsigned char expected[1024],mask[1024];
    bool constrained=false;
    for(size_t i=0;i<n;++i) {
        if(i && pattern[3*i-1]!=' ') return false;
        expected[i]=mask[i]=0;
        for(unsigned j=0;j<2;++j) {
            char c=pattern[3*i+j];
            if(c=='?') continue;
            int v=sa_hex_nibble(c);
            if(v<0) return false;
            unsigned shift=(1-j)*4;
            expected[i]|=(unsigned char)(v<<shift);
            mask[i]|=(unsigned char)(15<<shift);
            constrained=true;
        }
    }
    if(!constrained) return false;
    bool found=false;
    for(size_t i=0;i<=size-n;) {
        size_t j=0;
        while(j<n && (data[i+j]&mask[j])==expected[j]) ++j;
        if(j==n) {
            if(found) return false;
            found=true; *match=i;
        }
        if(step>size-n-i) break;
        i+=step;
    }
    return found;
}
/* Exact 26A434 ARM64e command-dispatch witness, preceding the existing
 * signature by three instructions: mov w8,#0x2329; cmp w21,w8; b.ne.
 * A branch target is not used for admission. */
static inline bool sa_dock_spaces_context(const unsigned char *data,size_t size)
{
    if(!data || size<12) return false;
    uint32_t mov,cmp,branch;
    memcpy(&mov,data,4); memcpy(&cmp,data+4,4); memcpy(&branch,data+8,4);
    return mov==UINT32_C(0x52846528) && cmp==UINT32_C(0x6b0802bf) &&
           (branch&UINT32_C(0xff00001f))==UINT32_C(0x54000001);
}
#endif
