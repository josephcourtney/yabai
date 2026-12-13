#include <assert.h>
#include <stdio.h>
#include "../../src/misc/registration_recovery.h"
static struct r1_state state;
static void activation_priority(void)
{
    struct r1_key a={40,1,20},b={41,2,21};
    uint64_t t=3*R1_SECOND;
    r1_begin(&state,t);
    struct r1_candidate *oldest=r1_touch(&state,a,9,t);
    struct r1_candidate *front=r1_touch(&state,b,12,t);
    r1_activate(&state,b.pid,b.generation+1,t,R1_SECOND);
    assert(r1_pick(&state,t+R1_SETTLE)==oldest); // reused PID
    r1_activate(&state,b.pid,b.generation,t,R1_SECOND);
    assert(!r1_pick(&state,t));
    assert(r1_pick(&state,t+R1_SETTLE)==front);
    r1_activate(&state,b.pid,b.generation,t+R1_SECOND,R1_SECOND);
    assert(r1_pick(&state,t+2*R1_SECOND)==oldest); // mandatory ordinary turn
    assert(r1_pick(&state,t+2*R1_SECOND)==front);
    r1_activate(&state,b.pid,b.generation,t+2*R1_SECOND,R1_SECOND);
    assert(r1_pick(&state,t+2*R1_SECOND)==oldest);
    assert(r1_pick(&state,t+2*R1_SECOND+1)==oldest); // throttle
    r1_finish(&state,b,12,t+3*R1_SECOND,R1_AX_ERROR,-1,0);
    assert(r1_pick(&state,t+3*R1_SECOND)==oldest); // backoff
    assert(r1_pick(&state,t+6*R1_SECOND)==oldest); // expired hint
    r1_activate(&state,b.pid,b.generation,t+6*R1_SECOND,R1_SECOND);
    r1_activate(&state,a.pid,a.generation,t+6*R1_SECOND,R1_SECOND);
    assert(r1_pick(&state,t+6*R1_SECOND)==oldest); // latest switch wins
    r1_begin(&state,t+7*R1_SECOND);
    assert(!r1_pick(&state,t+7*R1_SECOND)); // no fresh gap
    memset(&state,0,sizeof state);
}
int main(void)
{
    activation_priority();
    struct r1_key tart={85176,30309,1},obsidian={90260,30453,2},reused={85176,30309,3};
    uint64_t t=10*R1_SECOND;
    r1_begin(&state,t);
    struct r1_candidate *a=r1_touch(&state,tart,732,t);
    struct r1_candidate *b=r1_touch(&state,obsidian,732,t);
    assert(a && b && state.seq==2);
    assert(!r1_pick(&state,t));
    assert(r1_pick(&state,t+R1_SETTLE)==a);
    r1_finish(&state,tart,732,t+R1_SETTLE,R1_AX_ABSENT,0,0);
    assert(a->failures==1 && r1_pick(&state,t+R1_SETTLE)==b);
    r1_finish(&state,obsidian,732,t+R1_SETTLE,R1_PAGE,0,128);
    assert(b->offset==128 && !b->failures);
    r1_finish(&state,obsidian,732,t+R1_SECOND,R1_REGISTERED,0,0);
    assert(!r1_find(&state,obsidian));
    r1_begin(&state,t+2*R1_SECOND);
    assert(r1_touch(&state,tart,732,t+2*R1_SECOND)==a && a->failures==1);
    assert(r1_pick(&state,t+2*R1_SECOND)==a);
    r1_finish(&state,tart,732,t+2*R1_SECOND,R1_UNKNOWN,0,0);
    assert(a->failures==2 && a->due==t+4*R1_SECOND);
    r1_begin(&state,t+3*R1_SECOND);
    struct r1_candidate *c=r1_touch(&state,reused,733,t+3*R1_SECOND);
    assert(c && c!=a && !c->failures && !c->offset);
    r1_finish(&state,tart,732,t+3*R1_SECOND,R1_REGISTERED,0,0);
    assert(r1_find(&state,reused)==c && c->key.generation==3);
    r1_begin(&state,t+4*R1_SECOND);
    c=r1_touch(&state,reused,734,t+4*R1_SECOND);
    assert(c && c->sid==734 && c->first==t+4*R1_SECOND);
    assert(r1_delay(1)==R1_SECOND && r1_delay(2)==2*R1_SECOND);
    assert(r1_delay(UINT_MAX)==R1_MAX_DELAY && r1_due(UINT64_MAX-1,10)==UINT64_MAX);
    for(unsigned i=0;i<R1_HISTORY+5;++i)
        r1_note(&state,reused,734,t,R1_AX_ERROR,-25204,i);
    assert(state.overwritten==state.seq-R1_HISTORY);
    assert(state.events[(state.seq-1)%R1_HISTORY].status==-25204);
    memset(&state,0,sizeof state);
    r1_begin(&state,t);
    for(unsigned i=0;i<R1_CAP;++i)
        assert(r1_touch(&state,(struct r1_key){1,i+1,1},1,t));
    assert(!r1_touch(&state,(struct r1_key){1,999,1},1,t));
    assert(!state.complete && state.dropped==1);
    r1_begin(&state,t+1);
    assert(!r1_pick(&state,t+R1_SECOND));
    r1_begin(&state,t+2);
    assert(r1_touch(&state,(struct r1_key){2,999,2},1,t+2));
    puts("registration recovery policy passed");
    return 0;
}
