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
    puts("reconciliation: deadline, config, epoch, application identity and transition guards passed");
    return 0;
}
