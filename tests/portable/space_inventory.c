// Exercise production enumeration against an independent, fallible inventory.
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
typedef long CFIndex;
typedef const void *CFTypeRef, *CFArrayRef, *CFStringRef, *CFUUIDRef;
static int objects[5], refs[5], rows, reported, step, fail;
static uint32_t storage[65536];
int g_connection;
static const void *acquire(int index)
{
    if (index == fail) return NULL;
    ++refs[index];
    return objects + index;
}
void CFRelease(const void *p)
{
    assert(p && --refs[(const int *)p - objects] == 0);
}
#define SLSCopyManagedDisplayForSpace(...) acquire(1)
#define CFUUIDCreateFromString(...) acquire(2)
#define CGDisplayGetDisplayIDFromUUID(uuid) (assert(uuid),42)
#define CFGetTypeID(value) (fail==5 ? 0 : ((value)==objects+1 ? 1 : 2))
#define CFStringGetTypeID() 1
#define CFArrayGetTypeID() 2
#define SLSSpaceGetType(...) 0
#define display_space_id(...) 0
#define cfarray_of_cfnumbers(...) acquire(1)
#define SLSCopyWindowsWithOptionsAndTags(...) acquire(2)
#define CFArrayGetCount(...) reported
typedef const void *CFNumberRef;
#define CFArrayGetValueAtIndex(list,i) ((const void *)(uintptr_t)(100+reported-(i)))
#define CFNumberGetTypeID() 2
#define CFNumberIsFloatType(value) false
#define CFNumberGetValue(value,type,ptr) (*(ptr)=(intptr_t)(value),true)
#define SLSWindowQueryWindows(...) acquire(3)
#define SLSWindowQueryResultCopyWindows(...) acquire(4)
#define SLSWindowIteratorAdvance(...) (step++ < rows)
#define SLSWindowIteratorGetTags(...) 1
#define SLSWindowIteratorGetAttributes(...) 2
#define SLSWindowIteratorGetParentID(...) 0
#define SLSWindowIteratorGetWindowID(...) (fail==6?101:fail==7?200+step:100+step)
#define SLSWindowIteratorGetLevel(...) 0
static struct { void *memory; uint64_t used, size; } g_temp_storage = {storage,0,sizeof storage};
#define MAP_FAILED ((void *)-1)
#define ts_align(n,a) (((n)+(a)-1)&~((uint64_t)(a)-1))
#define ts_alloc_list(type,n) (assert((n)<=65536),storage)
#define ts_resize(ptr,old,size) (ptr)
#define window_manager_find_window(...) NULL
#define window_check_flag(...) false
struct diag_span {int value;};
#define diag_span_begin() ((struct diag_span){0})
#define diag_span_end(...) ((void)diagnostic_span)
uint32_t space_display_id(uint64_t sid);
#define malloc(n) (fail==8 ? NULL : malloc(n))
#include "../../src/space.c"
#undef malloc

static uint32_t displays[] = {3};
static uint64_t spaces[] = {7};
#define display_manager_active_display_list(n) (*(n)=1,displays)
#define display_space_list(d,n) (*(n)=1,spaces)
#define window_space(wid) ((wid)==101?7:0)
#include "process_space.inc"

static void check(int failure,int count,int delivered,bool expected)
{
    fail=failure; reported=count; rows=delivered; step=0;
    int n=-1;
    uint32_t *list=storage;
    assert(space_window_inventory(10,&list,&n)==expected);
    assert(n==(expected?count:0));
    if(!n) assert(!list);
    for(int i=0;i<n;++i) assert(list[i]==101u+i);
    for(int i=1;i<=4;++i) assert(!refs[i]);
}
int main(void)
{
    for (int i=0;i<=5;++i) {
        fail=i; reported=rows=1; step=0;
        assert(process_manager_active_space_for_psn(11)==(fail ? 0 : 7));
        for(int j=1;j<=4;++j) assert(!refs[j]);
    }
    for(int i=1;i<=4;++i) check(i,2,2,false);
    check(5,2,2,false);
    check(6,2,2,false);
    check(7,2,2,false);
    for (int error=0;error<3;++error) {
        fail=error;
        assert(space_display_id(123)==(error ? 0 : 42));
        assert(!refs[1] && !refs[2]);
    }
    fail=5;
    assert(!space_display_id(123) && !refs[1] && !refs[2]);
    check(0,0,0,true);
    check(0,2,2,true);
    check(0,2,1,false);
    check(0,2,3,false);
    g_temp_storage.used=sizeof storage-7;
    check(0,2,2,false);
    check(0,1,1,true);
    g_temp_storage.used=0;
    check(0,128,128,true);
    check(8,129,129,false);
    check(0,65536,65536,true);
    check(0,65537,0,false);
    check(0,1,1,true);
}
