#include <assert.h>
#include <stdio.h>
#include "../../src/misc/qualification_recovery.h"
int main(void)
{
    struct qualification_recovery_state q={.pid=17,.generation=101,.sid=99,.armed_ns=100};
    assert(!qualification_recovery_record_suppressed(&q,false,17,101,99,8,101));
    assert(!qualification_recovery_record_suppressed(&q,true,18,101,99,8,101));
    assert(!qualification_recovery_record_suppressed(&q,true,17,102,99,8,101));
    assert(!qualification_recovery_record_suppressed(&q,true,17,101,98,8,101));
    assert(!qualification_recovery_record_suppressed(&q,true,17,101,99,0,101));
    assert(!qualification_recovery_record_suppressed(&q,true,17,101,99,8,99));
    assert(!qualification_recovery_record_suppressed(&q,true,17,101,99,8,100+QUALIFICATION_RECOVERY_LEASE_NS));
    assert(!qualification_recovery_record_registered(&q,true,17,101,99,8,101));
    assert(qualification_recovery_record_suppressed(&q,true,17,101,99,8,102));
    assert(qualification_recovery_record_suppressed(&q,true,17,101,99,8,103));
    assert(q.suppressed_id==8 && q.suppressed_ns==102 && q.suppressed_count==2);
    assert(!qualification_recovery_record_suppressed(&q,true,17,101,99,9,104));
    assert(!qualification_recovery_record_registered(&q,true,17,102,99,8,104));
    assert(!qualification_recovery_record_registered(&q,true,17,101,99,9,104));
    assert(!qualification_recovery_record_registered(&q,true,17,101,99,8,101));
    assert(qualification_recovery_record_registered(&q,true,17,101,99,8,104));
    assert(q.recovered_id==8 && q.recovered_ns==104);
    assert(!qualification_recovery_record_suppressed(&q,true,17,101,99,8,105));
    assert(!qualification_recovery_record_retired(&q,17,102,106));
    assert(qualification_recovery_record_retired(&q,17,101,100+QUALIFICATION_RECOVERY_LEASE_NS+1));
    assert(!qualification_recovery_record_retired(&q,17,101,107));
    assert(qualification_recovery_membership(true,false,false,1,false));
    assert(qualification_recovery_membership(false,true,true,0,true));
    assert(!qualification_recovery_membership(false,true,true,-1,true));
    assert(!qualification_recovery_membership(false,true,false,0,true));
    assert(!qualification_recovery_membership(false,false,true,0,true));
    assert(!qualification_recovery_membership(false,true,true,0,false));
    assert(!qualification_recovery_membership(false,true,true,1,true));
    assert(!qualification_recovery_membership(false,true,true,2,true));
    // No known target membership can authorize recovery, even when the
    // isolated anchor is valid. A positive target membership is mandatory.
    assert(!qualification_recovery_membership(false,true,false,0,true));
    assert(!qualification_recovery_membership(false,true,false,1,true));
    puts("qualification recovery: scope, lease, exact ID, duplicate, retirement and pending membership guards passed");
}
