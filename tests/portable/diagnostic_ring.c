#include <assert.h>
#include <stdio.h>
#include "../../src/misc/diagnostic_ring.h"
static struct diag_ring ring;
static struct diag_incident incident;
int main(void)
{
    struct diag_record row;
    assert(!diag_ring_get(&ring,1,&row));
    for(unsigned i=0;i<DIAG_RING_CAP+17;++i)
        diag_ring_append(&ring,(struct diag_record){.ns=i+1});
    assert(ring.overwritten==17 && diag_ring_first(&ring)==18);
    assert(!diag_ring_get(&ring,17,&row));
    assert(diag_ring_get(&ring,18,&row) && row.ns==18);
    assert(diag_incident_start(&incident,&ring,5000));
    assert(!diag_incident_start(&incident,&ring,5001));
    assert(incident.pre_count==DIAG_PRE_CAP);
    for(unsigned i=0;i<DIAG_POST_CAP+3;++i)
        diag_incident_append(&incident,diag_ring_append(&ring,(struct diag_record){.ns=5001+i}));
    assert(incident.post_count==DIAG_POST_CAP && incident.post_lost==3);
    diag_incident_tick(&incident,5000+DIAG_POST_NS);
    assert(incident.complete && !incident.active);
    puts("diagnostic ring: wrap, cursor, incident cap and deadline passed");
}
