#include "../../src/misc/layout_observation.h"
#include <assert.h>
#include <stdio.h>

static struct lg_scratch work;
static struct lg_member limits[3];
static struct lg_frame frames[3];
static struct lg_node nodes[]={{LG_LEAF,0,2,0,0},{LG_LEAF,2,1,0,0},{LG_WIDTH,0,1,4,0.5f}};
static struct lg_input tree={3,3,nodes,NULL,{{-102,0},{104,100}},{0,0},{0,0}};
static struct lg_binding slots[3];
static struct lg_report rows[3];
static struct nt_group group;
static struct lg_evidence_view e;
static const uint64_t sid=UINT64_C(0x100000003);
static struct nt_member member(unsigned id)
{
    return (struct nt_member){{45,19},id,(UINT64_C(17)<<32)|id};
}
static void setup(void)
{
    group=(struct nt_group){.id={{45,19},2},.sid=sid,.revision=3,.selected=member(2),
                            .count=2,.members={member(2),member(4)}};
    e=(struct lg_evidence_view){slots,rows,3,51,700,100,{&group,1,true},{sid,3,4,5,6,true,true,false}};
    for (unsigned i=0;i<3;++i) {
        slots[i]=(struct lg_binding){member(i+1),i==1?2:0,i==1?3:0,
            {member(i+1).event_token,sid,4,12,8}};
        rows[2-i]=(struct lg_report){.binding=slots[i],.revision=51,.sampled_ns=601,.verified_source=true};
        for (int d=0;d<2;++d)
            rows[2-i].axis[d]=(struct lg_axis_report){.lower={LG_FINITE,2.2},.upper={LG_FINITE,100.7}};
    }
}
static void check(enum lg_status expected)
{
    struct lg_frame before[3];
    memcpy(before,frames,sizeof frames);
    assert(lg_plan_observed(tree,e,limits,&work,frames)==expected);
    if (expected!=LG_OK) assert(!memcmp(before,frames,sizeof frames));
    assert(nodes[2].ratio==0.5f && !tree.limits);
}
int main(void)
{
    setup(); check(LG_OK);
    assert(frames[0].size[0]==50 && limits[0].axis[0].min==3 && limits[0].axis[0].max==100);
    rows[1].axis[0].lower.value=60.5;
    check(LG_OK);
    assert(frames[0].size[0]==61 && frames[1].size[0]==39 && frames[1].origin[0]==-37);
    float candidate=0;
    assert(lg_relative_split(nodes+2,frames[2],frames[0],frames[1],51,50,5,&candidate)==LG_UNKNOWN);
    assert(!candidate);
    struct lg_frame bad=frames[1];
    bad.origin[0]++;
    assert(lg_relative_split(nodes+2,frames[2],frames[0],bad,51,51,5,&candidate)==LG_INVALID);
    assert(!candidate);
    assert(lg_relative_split(nodes+2,frames[2],frames[0],frames[1],51,51,0,&candidate)==LG_OK);
    assert(candidate==0.5f);
    assert(lg_relative_split(nodes+2,frames[2],frames[0],frames[1],51,51,5,&candidate)==LG_OK);
    struct lg_node next[3];
    memcpy(next,nodes,sizeof next);
    next[2].ratio=candidate;
    struct lg_input proposed=tree;
    proposed.nodes=next;
    assert(lg_plan_observed(proposed,e,limits,&work,frames)==LG_OK);
    assert(frames[0].size[0]==66 && frames[1].size[0]==34 && nodes[2].ratio==0.5f);
    assert(lg_relative_split(next+2,frames[2],frames[0],frames[1],51,51,INT32_MIN,&candidate)==LG_OK);
    assert(candidate==0.1f);
    assert(lg_relative_split(next+2,frames[2],frames[0],frames[1],51,51,INT32_MAX,&candidate)==LG_OK);
    assert(candidate==0.9f);
    // A constraint can change the nearest integer by less than a point.
    rows[1].axis[0].lower.value=51;
    next[2].ratio=0.5025f;
    assert(lg_plan_observed(proposed,e,limits,&work,frames)==LG_OK);
    assert(frames[0].size[0]==51);
    assert(lg_relative_split(next+2,frames[2],frames[0],frames[1],51,51,0,&candidate)==LG_OK);
    assert(candidate==next[2].ratio);
    assert(lg_relative_split(next+2,frames[2],frames[0],frames[1],51,51,1,&candidate)==LG_OK);
    next[2].ratio=candidate;
    assert(lg_plan_observed(proposed,e,limits,&work,frames)==LG_OK);
    assert(frames[0].size[0]==52);
    // With ordinary nearest rounding, keep the fractional intent.
    next[2].ratio=0.5075f;
    assert(lg_plan_observed(proposed,e,limits,&work,frames)==LG_OK);
    assert(frames[0].size[0]==51);
    assert(lg_relative_split(next+2,frames[2],frames[0],frames[1],51,51,1,&candidate)==LG_OK);
    assert(candidate==next[2].ratio+0.01f);
    rows[1].axis[0]=(struct lg_axis_report){.fixed=true,.fixed_extent=43};
    check(LG_OK);
    assert(frames[0].size[0]==43);
    rows[1].axis[0].fixed_extent=43.1; check(LG_UNKNOWN);
    rows[1].axis[0].fixed_extent=NAN; check(LG_INVALID);
    setup(); rows[1].axis[0].upper.state=LG_UNLIMITED_CANDIDATE; check(LG_UNKNOWN);
    rows[1].axis[0].upper.state=LG_VERIFIED_UNLIMITED; check(LG_OK);
    assert(limits[1].axis[0].unlimited && frames[0].size[0]==50);
    rows[1].axis[0].lower.state=LG_UNPUBLISHED; check(LG_UNKNOWN);
    setup(); rows[0].axis[0].upper.value=2.8; check(LG_INFEASIBLE);
    rows[2].axis[0].lower.state=LG_READ_FAILED; check(LG_UNKNOWN);
    setup(); rows[1].axis[0].upper.value=2; check(LG_INVALID);
    setup(); rows[1].verified_source=false; check(LG_UNKNOWN);
    setup(); rows[1].revision++; check(LG_UNKNOWN);
    setup(); rows[1].sampled_ns=600; check(LG_UNKNOWN);
    setup(); rows[1].sampled_ns=701; check(LG_UNKNOWN);
    setup(); rows[1].binding.context.context++; check(LG_UNKNOWN);
    setup(); rows[1].binding.member.event_token+=UINT64_C(1)<<32; check(LG_UNKNOWN);
    setup(); rows[1].binding.member.app.incarnation++; check(LG_UNKNOWN);
    setup(); rows[1].binding.context.sid=3; check(LG_UNKNOWN);
    setup(); rows[1].binding.group_revision++; check(LG_UNKNOWN);
    setup(); rows[1].binding.group++; check(LG_UNKNOWN);
    setup(); rows[1]=rows[2]; check(LG_INVALID);
    setup(); slots[2]=slots[0]; check(LG_INVALID);
    setup(); e.groups.complete=false; check(LG_UNKNOWN);
    setup(); e.scope.transition=true; check(LG_UNKNOWN);
    setup(); group.selected=member(4); check(LG_UNKNOWN);
    setup(); group.revision++; check(LG_UNKNOWN);
    setup(); e.scope.enabled=false; check(LG_UNKNOWN);
    e.groups.count=0; check(LG_UNKNOWN);
    slots[1].group=slots[1].group_revision=0;
    rows[1].binding=slots[1]; check(LG_OK);
    puts("observed geometry: identity, group selection, freshness and exact bounds passed");
}
