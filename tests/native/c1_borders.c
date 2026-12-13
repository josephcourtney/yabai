#include <assert.h>
#include <mach/mach.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

static mach_port_t endpoint, g_bs_port;
static unsigned lookups, waits;
static unsigned returned;
static void dispose_returned(mach_msg_header_t *header)
{
    assert(MACH_MSGH_BITS_REMOTE(header->msgh_bits)==MACH_MSG_TYPE_MOVE_SEND);
    ++returned;
    mach_msg_destroy(header);
}
#define mach_msg_destroy dispose_returned
struct window_animation { bool skip; struct { uint32_t id; } proxy; uint32_t wid; };

static kern_return_t lookup(mach_port_t bootstrap, const char *name, mach_port_t *out)
{
    assert(bootstrap==1 && !strcmp(name,"git.felix.jbevent"));
    ++lookups;
    if (!endpoint) return KERN_FAILURE;
    *out=endpoint;
    return mach_port_insert_right(mach_task_self(),endpoint,endpoint,MACH_MSG_TYPE_MAKE_SEND);
}
#define bootstrap_look_up lookup
#define usleep(delay) do { assert(delay==20000); ++waits; } while (0)
#include "sender.inc"
#undef mach_msg_destroy

static void check_rights(void)
{
    mach_port_type_t type;
    assert(mach_port_type(mach_task_self(),endpoint,&type)==KERN_SUCCESS);
    assert((type&MACH_PORT_TYPE_RECEIVE) && !(type&MACH_PORT_TYPE_SEND));
}

static void receive_batch(unsigned offset, unsigned count)
{
    struct {
        mach_msg_header_t header;
        mach_msg_body_t body;
        mach_msg_ool_descriptor_t ool;
        mach_msg_max_trailer_t trailer;
    } msg = {0};
    assert(mach_msg(&msg.header,MACH_RCV_MSG|MACH_RCV_TIMEOUT,0,sizeof msg,endpoint,100,0)==MACH_MSG_SUCCESS);
    struct payload { uint32_t event, count, proxy[512], real[512]; };
    assert(msg.body.msgh_descriptor_count==1 && msg.ool.size==sizeof(struct payload));
    struct payload *data=msg.ool.address;
    assert(data->event==1325 && data->count==count);
    for (unsigned i=0;i<count;++i) {
        assert(data->proxy[i]==10000+offset+i && data->real[i]==20000+offset+i);
    }
    mach_msg_destroy(&msg.header);
}

int main(void)
{
    struct window_animation windows[1025]={0};
    for (unsigned i=0;i<1025;++i) {
        windows[i].proxy.id=10000+i;
        windows[i].wid=20000+i;
    }
    window_manager_notify_jankyborders(windows,1,1325,false,true);
    assert(!lookups && !waits);
    g_bs_port=1;
    window_manager_notify_jankyborders(windows,1,1325,false,true);
    assert(lookups==1 && !waits);
    assert(mach_port_allocate(mach_task_self(),MACH_PORT_RIGHT_RECEIVE,&endpoint)==KERN_SUCCESS);
    window_manager_notify_jankyborders(windows,1025,1325,false,true);
    check_rights();
    receive_batch(0,512);
    receive_batch(512,512);
    receive_batch(1024,1);
    assert(waits==1 && !border_send_failures);
    windows[0].skip=true;
    window_manager_notify_jankyborders(windows,1,1325,true,false);
    receive_batch(0,0);
    window_manager_notify_jankyborders(windows,513,1325,true,false);
    receive_batch(1,512);
    check_rights();

    mach_port_limits_t limits={.mpl_qlimit=1};
    assert(mach_port_set_attributes(mach_task_self(),endpoint,MACH_PORT_LIMITS_INFO,
           (mach_port_info_t)&limits,MACH_PORT_LIMITS_INFO_COUNT)==KERN_SUCCESS);
    window_manager_notify_jankyborders(windows,1025,1325,false,true);
    assert(border_send_failures==2 && returned==2 && waits==2);
    check_rights();
    receive_batch(0,512);
    window_manager_notify_jankyborders(windows,1,1325,false,false);
    receive_batch(0,1);
    check_rights();
    assert(border_send_failures==2);
    assert(mach_port_mod_refs(mach_task_self(),endpoint,MACH_PORT_RIGHT_RECEIVE,-1)==KERN_SUCCESS);
}
