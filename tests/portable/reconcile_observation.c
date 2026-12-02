#include "../../src/misc/reconcile_observation.h"
#include <assert.h>
#include <stdio.h>
int main(void)
{
    uint64_t start=1000;
    assert(reconcile_before(start,start,RECONCILE_BUDGET_NS));
    assert(reconcile_before(start+RECONCILE_BUDGET_NS-1,start,RECONCILE_BUDGET_NS));
    assert(!reconcile_before(start+RECONCILE_BUDGET_NS,start,RECONCILE_BUDGET_NS));
    assert(!reconcile_before(start-1,start,RECONCILE_BUDGET_NS));
    assert(!reconcile_before(start,0,RECONCILE_BUDGET_NS));
    assert(reconcile_accept(start+1,start,1,1,2,2,true,true,true,false));
    assert(!reconcile_accept(start+RECONCILE_RESULT_AGE_NS,start,1,1,2,2,true,true,true,false));
    assert(!reconcile_accept(start+1,start,1,2,2,2,true,true,true,false));
    assert(!reconcile_accept(start+1,start,1,1,2,3,true,true,true,false));
    assert(!reconcile_accept(start+1,start,1,1,2,2,false,true,true,false));
    assert(!reconcile_accept(start+1,start,1,1,2,2,true,false,true,false));
    assert(!reconcile_accept(start+1,start,1,1,2,2,true,true,false,false));
    assert(!reconcile_accept(start+1,start,1,1,2,2,true,true,true,true));
    assert(reconcile_next_offset(0,128,400)==128);
    assert(reconcile_next_offset(128,1,400)==129);
    assert(reconcile_next_offset(399,1,400)==0);
    assert(reconcile_next_offset(500,128,400)==0);
    assert(reconcile_next_offset(UINT64_MAX-1,128,UINT64_MAX)==0);
    assert(reconcile_next_offset(0,0,0)==0);
    assert(reconcile_prepare_accept(true,true,2,2,true,101,100));
    assert(!reconcile_prepare_accept(false,true,2,2,true,101,100));
    assert(!reconcile_prepare_accept(true,false,2,2,true,101,100));
    assert(!reconcile_prepare_accept(true,true,2,3,true,101,100));
    assert(!reconcile_prepare_accept(true,true,2,2,false,101,100));
    assert(!reconcile_prepare_accept(true,true,2,2,true,100+RECONCILE_RESULT_AGE_NS,100));
    puts("reconciliation: deadline, config, epoch, identity, transition and pagination guards passed");
    return 0;
}
