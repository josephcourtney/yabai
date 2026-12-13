#include "../../src/misc/layout_learning.h"
#include <assert.h>
#include <stdio.h>

static struct lg_context key = {11,22,33,44,8};
static struct lg_learning l;
static struct lg_sample s;
static uint64_t serial;

static void sample(int request, int actual)
{
    struct layout_effect_frame target = {10,20,request,200}, settled = {10,20,actual,200};
    s = (struct lg_sample){.key=key,.serial=++serial,.revision=12,.attempted=14,
                           .requested=target,.settled=settled};
    s.state=layout_effect_classify(target,settled,settled,settled,true,true,
                                  LAYOUT_EFFECT_SETTLE_NS+1,1,1);
}
static enum lg_evidence reduce(void)
{
    return lg_learn(&l,key,12,serial,&s,LG_WIDTH);
}
int main(void)
{
    struct lg_range envelope = {1,0,1,0,true,true};
    sample(60,100);
    s.status[1]=-1;
    assert(reduce()==LG_IGNORED);
    s.status[1]=0; s.attempted=6;
    assert(reduce()==LG_IGNORED);
    s.attempted=31; s.interference=true;
    assert(reduce()==LG_IGNORED);
    s.interference=false; s.state=LAYOUT_EFFECT_PENDING;
    assert(reduce()==LG_IGNORED);
    s.state=LAYOUT_EFFECT_DIVERGED; ++s.key.token;
    assert(reduce()==LG_IGNORED);
    s.key=key; s.revision--;
    assert(reduce()==LG_IGNORED);
    s.revision++; --s.serial;
    assert(reduce()==LG_IGNORED);
    sample(60,100); s.settled.h++;
    assert(reduce()==LG_IGNORED);
    sample(60,100); s.settled.w=NAN;
    assert(reduce()==LG_IGNORED);
    assert(!l.count);
    for (int i=0;i<4;++i) {
        sample(60+i,100);
        assert(reduce()==LG_RECORDED && reduce()==LG_IGNORED);
    }
    assert(l.count==4 && !l.minimum); // fixed and stalled are still possible
    sample(180,180);
    assert(reduce()==LG_RECORDED && l.minimum==100);
    struct lg_range r=envelope;
    assert(lg_tighten(&l,key,LG_WIDTH,&r)==LG_OK && r.min==100);
    r=envelope; r.unlimited=false; r.max=99;
    assert(lg_tighten(&l,key,LG_WIDTH,&r)==LG_INFEASIBLE && r.min==1);
    sample(95,95);
    assert(reduce()==LG_CONFLICT && !l.minimum);
    sample(180,180);
    assert(reduce()==LG_CONFLICT);
    ++key.context;
    for (int i=0;i<4;++i) {
        sample(78+i*8,80+i*8);
        assert(reduce()==LG_RECORDED);
        if (i<3) assert(!l.period);
    }
    assert(l.period==8 && !l.residue);
    r=envelope;
    assert(lg_tighten(&l,key,LG_WIDTH,&r)==LG_OK && r.step==8);
    struct lg_member member = {{r,envelope}};
    struct lg_node leaf = {LG_LEAF,0,1,0,0};
    struct lg_input in = {1,1,&leaf,&member,{{0,0},{80,200}},{0,0},{0,0}};
    static struct lg_scratch work;
    struct lg_frame out;
    assert(lg_plan(&in,&work,&out)==LG_OK);
    in.bounds.size[0]=82;
    assert(lg_plan(&in,&work,&out)==LG_INFEASIBLE && out.size[0]==80);
    struct lg_learning trained=l;
    sample(200,112); // same lattice but exceeds the rounding assumption
    assert(reduce()==LG_CONFLICT && !l.period);
    assert(lg_tighten(&l,key,LG_WIDTH,&r)==LG_UNKNOWN);
    l=trained;
    r=envelope; r.residue=1;
    assert(lg_tighten(&l,key,LG_WIDTH,&r)==LG_INVALID && r.step==1 && r.residue==1);
    r=envelope; r.unlimited=false; r.min=109; r.max=111;
    assert(lg_tighten(&l,key,LG_WIDTH,&r)==LG_INFEASIBLE && r.step==1);
    r.min=INT32_MAX-1; r.max=INT32_MAX;
    assert(lg_tighten(&l,key,LG_WIDTH,&r)==LG_INFEASIBLE && r.step==1);
    r.min=109; r.max=112;
    assert(lg_tighten(&l,key,LG_WIDTH,&r)==LG_OK && r.step==8);
    sample(108,108);
    assert(reduce()==LG_CONFLICT && !l.period);
    ++key.epoch;
    assert(lg_tighten(&l,key,LG_WIDTH,&r)==LG_UNKNOWN);
    assert(reduce()==LG_IGNORED && !l.count);
    for (int i=0;i<8;++i) {
        sample(100+i,100+i);
        assert(reduce()==LG_RECORDED && !l.period);
    }
    sample(110,110);
    assert(reduce()==LG_EXHAUSTED);
    ++key.sid;
    assert(reduce()==LG_IGNORED && !l.count);
    puts("geometry: settlement, hypotheses, invalidation and refusal passed");
}
