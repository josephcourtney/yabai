#include <assert.h>
#include <stdio.h>
#include "../../src/misc/float_policy.h"

static bool admit(enum float_origin o,unsigned r,bool identity,bool intent,bool settled,
    bool visible,bool root,bool hidden,bool minimized,bool fullscreen,bool scratchpad,bool override)
{
    return float_policy_admit(o,r,identity,intent,settled,visible,root,hidden,minimized,fullscreen,scratchpad,override);
}
#define READY(o,r) admit(o,r,true,true,true,true,true,false,false,false,false,false)
int main(void)
{
    assert(float_policy_reasons(true,false,true,true,true,true,false,true)==0);
    unsigned initial=float_policy_reasons(true,false,false,true,false,false,true,true);
    assert(initial==(FLOAT_REASON_IMMOVABLE|FLOAT_REASON_LEVEL|FLOAT_REASON_SMALL_FIXED));
    assert(!READY(FLOAT_AUTO,initial));
    assert(READY(FLOAT_AUTO,0));
    assert(READY(FLOAT_GLOBAL,0));
    assert(!READY(FLOAT_GLOBAL,FLOAT_REASON_GLOBAL));
    assert(!READY(FLOAT_RULE,0));
    assert(!READY(FLOAT_USER,0));
    assert(!READY(FLOAT_SCRATCHPAD,0));
    assert(!READY(FLOAT_STRUCTURAL,0));
    assert(!READY(FLOAT_NONE,0));
    assert(!READY(FLOAT_AUTO,FLOAT_REASON_STICKY));
    assert(!READY(FLOAT_AUTO,FLOAT_REASON_EMPTY));
    assert(!admit(FLOAT_AUTO,0,false,true,true,true,true,false,false,false,false,false));
    assert(!admit(FLOAT_AUTO,0,true,false,true,true,true,false,false,false,false,false));
    assert(!admit(FLOAT_AUTO,0,true,true,false,true,true,false,false,false,false,false));
    assert(!admit(FLOAT_AUTO,0,true,true,true,false,true,false,false,false,false,false));
    assert(!admit(FLOAT_AUTO,0,true,true,true,true,false,false,false,false,false,false));
    assert(!admit(FLOAT_AUTO,0,true,true,true,true,true,true,false,false,false,false));
    assert(!admit(FLOAT_AUTO,0,true,true,true,true,true,false,true,false,false,false));
    assert(!admit(FLOAT_AUTO,0,true,true,true,true,true,false,false,true,false,false));
    assert(!admit(FLOAT_AUTO,0,true,true,true,true,true,false,false,false,true,false));
    assert(!admit(FLOAT_AUTO,0,true,true,true,true,true,false,false,false,false,true));
    puts("float policy: pass");
    return 0;
}
