#include "../../src/misc/layout_geometry.h"
#include <assert.h>
#include <stdio.h>

static struct lg_scratch work;
static struct lg_frame frames[5];
static struct lg_member members[4];
static struct lg_node nodes[] = {
    {LG_LEAF,0,1,0,0}, {LG_LEAF,1,1,0,0}, {LG_WIDTH,0,1,2,.5f},
    {LG_LEAF,2,2,0,0}, {LG_HEIGHT,2,3,1,.5f}
};
static struct lg_input in = {5,4,nodes,members,{{-100,-50},{108,104}},{3,1},{5,3}};

static void expect(enum lg_status status)
{
    struct lg_frame original[5];
    struct lg_node before[5];
    struct lg_member limits[4];
    memcpy(before,nodes,sizeof nodes);
    memcpy(limits,members,sizeof members);
    memcpy(original,frames,sizeof frames);
    assert(lg_plan(&in,&work,frames) == status);
    if (status != LG_OK) assert(!memcmp(original,frames,sizeof frames));
    assert(!memcmp(nodes,before,sizeof nodes) && !memcmp(limits,members,sizeof members));
}

static struct lg_range any = {1,0,1,0,true,true};
static unsigned seed = 12345;
static int pick(unsigned n)
{
    seed = seed*1664525u+1013904223u;
    return (seed>>8)%n;
}

static bool accepts(int i, int n)
{
    struct lg_range r = members[i].axis[0];
    return n >= r.min && n <= r.max && n%r.step == r.residue;
}

// Enumerate complete partitions independently of subtree aggregation.
// Prefer the closest root split, then the closest nested split. Break ties up.
static void differential(void)
{
    nodes[4].axis = LG_WIDTH;
    int successes = 0;
    for (int t=0; t<12000; ++t) {
        int w = 3+pick(155);
        in.bounds.size[0] = w+8;
        for (int j=0; j<4; ++j) {
            int step = 1+pick(4);
            members[j].axis[0] = (struct lg_range){1+pick(5),8+pick(148),step,pick(step),true,false};
        }
        nodes[4].ratio = (1+pick(7))/8.f;
        nodes[2].ratio = (1+pick(7))/8.f;
        nodes[4].gap = pick(4);
        nodes[2].gap = pick(4);
        int total = w-nodes[4].gap, first = 0, inner = 0;
        float root_error = 1000, nested_error = 1000;
        for (int x=total-1; x>0; --x) {
            if (!accepts(2,total-x) || !accepts(3,total-x)) continue;
            int inside = x-nodes[2].gap;
            for (int y=inside-1; y>0; --y) {
                if (!accepts(0,y) || !accepts(1,inside-y)) continue;
                float a = fabsf(x-total*nodes[4].ratio), b = fabsf(y-inside*nodes[2].ratio);
                if (a < root_error || (x == first && b < nested_error)) {
                    first=x; inner=y; root_error=a; nested_error=b;
                }
            }
        }
        expect(first ? LG_OK : LG_INFEASIBLE);
        if (first) {
            ++successes;
            assert(frames[2].size[0] == first && frames[0].size[0] == inner);
            assert(frames[3].size[0] == total-first && frames[1].size[0] == first-nodes[2].gap-inner);
            assert(frames[3].origin[0] == -97+first+nodes[4].gap);
        }
    }
    assert(successes > 500 && successes < 10000);
    printf("geometry: %d feasible of 12000 exhaustive comparisons\n",successes);
}

int main(void)
{
    for (int j=0; j<4; ++j) members[j] = (struct lg_member){{any,any}};
    expect(LG_OK);
    assert(frames[0].size[0] == 49 && frames[0].size[1] == 50);
    assert(frames[1].origin[0] == -46 && frames[3].origin[1] == 2);
    members[0].axis[0].min = 67;
    expect(LG_OK);
    assert(frames[0].size[0] == 67);
    members[1].axis[0].min = 32;
    expect(LG_INFEASIBLE);
    members[0].axis[0] = members[1].axis[0] = any;
    expect(LG_OK);
    assert(frames[0].size[0] == 49);
    members[3].axis[1] = (struct lg_range){34,34,1,0,true,false};
    expect(LG_OK);
    assert(frames[0].size[1] == 65);
    members[2].axis[1].min = 35;
    expect(LG_INFEASIBLE);
    members[2].axis[1] = members[3].axis[1] = any;
    members[2].axis[0].known=false;
    expect(LG_UNKNOWN);
    members[2].axis[0] = any;
    nodes[2].ratio = NAN;
    expect(LG_INVALID);
    nodes[2].ratio = .5f;
    nodes[4].second=1;
    expect(LG_INVALID);
    nodes[4].second=3;
    nodes[3].first=1;
    expect(LG_INVALID);
    nodes[3].first=2;
    members[1].axis[0].step=0;
    expect(LG_INVALID);
    members[1].axis[0] = any;
    in.bounds.size[0] = LG_LIMIT+1;
    expect(LG_BUDGET);
    in.bounds.size[0] = LG_LIMIT;
    nodes[2].gap = INT32_MAX;
    expect(LG_INFEASIBLE);
    nodes[2].gap = 2;
    in.bounds.origin[0] = INT32_MAX;
    expect(LG_INVALID);
    in.bounds.origin[0] = -100;
    members[1].axis[0].step=2;
    expect(LG_OK);
    assert(frames[1].size[0] % 2 == 0);
    struct lg_set limited = {0};
    int budget = 1;
    assert(lg_join(&limited,&work.sets[0][0],&work.sets[1][0],LG_LIMIT,2,true,&budget) == LG_BUDGET);
    // Exercise whole-word shifts, a partial final word and the exact cap.
    in.before[0] = in.after[0] = 0;
    nodes[2].gap = 0;
    members[0].axis[0] = (struct lg_range){64,64,1,0,true,false};
    expect(LG_OK);
    assert(frames[0].size[0] == 64 && frames[1].size[0] == LG_LIMIT-64);
    in.before[0] = 3;
    in.after[0] = 5;
    differential();
}
