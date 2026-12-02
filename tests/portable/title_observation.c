#include <assert.h>
#include <stdio.h>
#include "../../src/misc/title_observation.h"

int main(void)
{
    assert(title_result_policy(1,1,2,2,100,101,true,true)==TITLE_APPLIED);
    assert(title_result_policy(1,1,2,3,100,101,true,true)==TITLE_SUPERSEDED);
    assert(title_result_policy(1,2,2,2,100,101,true,true)==TITLE_GONE);
    assert(title_result_policy(1,1,2,2,100,101,false,true)==TITLE_GONE);
    assert(title_result_policy(1,1,2,2,100,100+TITLE_RESULT_AGE_NS,true,true)==TITLE_EXPIRED);
    assert(title_result_policy(1,1,2,2,100,99,true,true)==TITLE_EXPIRED);
    assert(title_result_policy(1,1,2,2,100,101,true,false)==TITLE_FAILED);
    puts("title observation: generation, supersession, deadline and failure guards passed");
    return 0;
}
