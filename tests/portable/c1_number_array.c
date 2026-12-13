// Synthetic CF ownership accounting, including partially constructed arrays.
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdbool.h>
typedef const void *CFNumberRef, *CFArrayRef;
typedef int CFNumberType;
enum { kCFNumberSInt32Type=4, kCFNumberSInt64Type=8 };
static int kCFTypeArrayCallBacks;
static uint64_t ids[4097];
static unsigned made, released, fail_at, arrays;
static bool heap_fail, array_fail;
static CFNumberRef CFNumberCreate(void *allocator, CFNumberType type, const void *p)
{
    assert(!allocator && type==8 && p==&ids[made]);
    if (fail_at==made+1) return NULL;
    return &ids[made++];
}
static CFArrayRef CFArrayCreate(void *allocator, const void **values, int count, int *callbacks)
{
    assert(!allocator && callbacks==&kCFTypeArrayCallBacks);
    ++arrays;
    for (int i=0;i<count;++i) assert(values[i]==&ids[i]);
    return array_fail ? NULL : ids;
}
static void CFRelease(const void *object) { assert(object && released<made); ++released; }
#define malloc(n) (heap_fail ? NULL : malloc(n))
#include "number_array.inc"
#undef malloc

static void run(int n, unsigned bad, bool no_array, bool no_heap)
{
    made=released=arrays=0;
    fail_at=bad;
    array_fail=no_array;
    heap_fail=no_heap;
    CFArrayRef a=cfarray_of_cfnumbers(ids,sizeof(*ids),n,kCFNumberSInt64Type);
    assert(made==released);
    assert((a!=NULL)==(!bad && !no_array && !heap_fail));
    assert(arrays==(!bad && !no_heap));
    if (bad) assert(made==bad-1);
}
int main(void)
{
    run(1,0,false,false);
    run(3,2,false,false);
    run(1,1,false,false);
    run(4096,0,false,false);
    run(4096,4096,false,false);
    run(4096,0,true,false);
    run(4096,0,false,true);
    assert(!cfarray_of_cfnumbers(NULL,8,1,8));
    assert(!cfarray_of_cfnumbers(ids,8,-1,8));
    assert(!cfarray_of_cfnumbers(ids,8,0,8));
    assert(!cfarray_of_cfnumbers(ids,4,1,8));
    assert(!cfarray_of_cfnumbers(ids,8,INT32_MAX,8));
}
