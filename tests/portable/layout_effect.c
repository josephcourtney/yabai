#include <assert.h>
#include <stdio.h>
#include "../../src/misc/layout_effect.h"
int main(void)
{
    struct layout_effect_frame t={0,31,420,495}, a={0,31,500,495}, bad={0,0,NAN,1};
    uint64_t s=100,n=s+200000000;
    assert(layout_effect_current(1,1,2,2,3,3,4,4));
    assert(!layout_effect_current(1,2,2,2,3,3,4,4));
    assert(!layout_effect_current(1,1,2,3,3,3,4,4));
    assert(!layout_effect_current(1,1,2,2,3,4,4,4));
    assert(!layout_effect_current(1,1,2,2,3,3,4,5));
    assert(layout_effect_classify(t,t,t,t,true,true,n,s,s)==LAYOUT_EFFECT_MATCH);
    assert(layout_effect_classify(t,a,a,a,true,true,n,s,s)==LAYOUT_EFFECT_DIVERGED);
    assert(layout_effect_classify(t,a,t,a,true,true,n,s,s)==LAYOUT_EFFECT_PENDING);
    assert(layout_effect_classify(t,a,a,t,true,true,n,s,s)==LAYOUT_EFFECT_PENDING);
    assert(layout_effect_classify(t,a,a,a,true,false,n,s,s)==LAYOUT_EFFECT_PENDING);
    assert(layout_effect_classify(t,a,a,a,true,true,s+1,s,s)==LAYOUT_EFFECT_PENDING);
    assert(layout_effect_classify(t,bad,bad,bad,true,true,n,s,s)==LAYOUT_EFFECT_PENDING);
    assert(layout_effect_classify(t,t,t,t,false,true,n,s,s)==LAYOUT_EFFECT_PENDING);
    assert(layout_effect_classify(t,t,t,t,true,true,s+LAYOUT_EFFECT_DEADLINE_NS,s,s)==LAYOUT_EFFECT_UNOBSERVABLE);
    puts("layout effect: identity, freshness, independent agreement and stable divergence passed");
}
