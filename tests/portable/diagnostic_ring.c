#include <assert.h>
#include <stdio.h>
#include "../../src/misc/diagnostic_ring.h"
static struct diag_ring ring;
static struct diag_incident incident;
int main(void)
{
    static struct diag_record page[DIAG_RING_CAP];
    uint64_t cursor;
    assert(diag_parse_cursor("18446744073709551615",20,&cursor) && cursor==UINT64_MAX);
    assert(!diag_parse_cursor("18446744073709551616",20,&cursor));
    assert(!diag_parse_cursor("",0,&cursor));
    assert(!diag_parse_cursor("-1",2,&cursor));
    assert(!diag_parse_cursor("1 ",2,&cursor));
    assert(diag_parse_cursor("0",1,&cursor) && !cursor);
    struct diag_page p=diag_copy_page(&ring,true,0,page);
    assert(!p.gap && !p.count && !p.sequence && p.first==1);
    struct diag_record row;
    assert(!diag_ring_get(&ring,1,&row));
    for(unsigned i=0;i<DIAG_RING_CAP+17;++i)
        diag_ring_append(&ring,(struct diag_record){.ns=i+1});
    assert(ring.overwritten==17 && diag_ring_first(&ring)==18);
    assert(!diag_ring_get(&ring,17,&row));
    assert(diag_ring_get(&ring,18,&row) && row.ns==18);
    p=diag_copy_page(&ring,true,16,page);
    assert(p.gap && !p.count);
    p=diag_copy_page(&ring,true,17,page);
    assert(!p.gap && p.count==DIAG_PAGE_CAP && page[0].seq==18);
    unsigned received=0;
    cursor=17;
    do {
        p=diag_copy_page(&ring,true,cursor,page);
        assert(!p.gap && p.count<=DIAG_PAGE_CAP);
        for(unsigned j=0;j<p.count;++j) {
            ++received;
            assert(page[j].seq==++cursor);
        }
    } while(p.count);
    assert(received==DIAG_RING_CAP && cursor==ring.sequence);
    assert(diag_copy_page(&ring,true,cursor+1,page).gap);
    assert(diag_copy_page(&ring,false,0,page).count==DIAG_RING_CAP);
    assert(diag_incident_start(&incident,&ring,5000));
    assert(!diag_incident_start(&incident,&ring,5001));
    assert(incident.pre_count==DIAG_PRE_CAP);
    diag_incident_profile(&incident,5001,1,1);
    assert(!incident.post_profile_changed && !incident.post_recording_interrupted);
    diag_incident_profile(&incident,5001,1,2);
    assert(incident.post_profile_changed && !incident.post_recording_interrupted);
    diag_incident_profile(&incident,5001,2,0);
    diag_incident_profile(&incident,5001,0,2);
    assert(incident.post_profile_changed && incident.post_recording_interrupted);
    for(unsigned i=0;i<DIAG_POST_CAP+3;++i)
        diag_incident_append(&incident,diag_ring_append(&ring,(struct diag_record){.ns=5001+i}));
    assert(incident.post_count==DIAG_POST_CAP && incident.post_lost==3);
    diag_incident_tick(&incident,5000+DIAG_POST_NS);
    assert(incident.complete && !incident.active);
    static struct diag_ring management;
    struct diag_record decision={.ns=6000,.kind=DIAG_MANAGEMENT,.window_id=23638,
        .window_token=UINT64_C(0x100005c56),.old_origin=1,.new_origin=0,
        .old_reasons=4,.reasons=0,.source=7,.trigger=9};
    diag_ring_append(&management,decision);
    for(unsigned i=0;i<DIAG_RING_CAP+1;++i)
        diag_ring_append(&ring,(struct diag_record){.kind=DIAG_EVENT,.ns=6001+i});
    assert(diag_ring_get(&management,1,&row));
    assert(row.kind==DIAG_MANAGEMENT && row.window_id==23638 && row.window_token==decision.window_token);
    assert(row.old_reasons==4 && row.reasons==0 && row.source==7 && row.trigger==9);
    ring.sequence=UINT64_MAX-DIAG_PRE_CAP;
    for(unsigned j=0;j<DIAG_PRE_CAP;++j)
        diag_ring_append(&ring,(struct diag_record){.ns=10000+j});
    static struct diag_incident boundary;
    assert(diag_incident_start(&boundary,&ring,20000));
    assert(boundary.pre_count==DIAG_PRE_CAP && boundary.pre[DIAG_PRE_CAP-1].seq==UINT64_MAX);
    diag_incident_profile(&boundary,boundary.deadline,2,0);
    assert(boundary.complete && !boundary.post_profile_changed && !boundary.post_recording_interrupted);
    puts("diagnostic ring: wrap, cursor, incident cap, deadline and isolated decision history passed");
}
