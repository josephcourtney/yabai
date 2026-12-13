#include <assert.h>
unsigned char __src_osax_payload[1], __src_osax_loader[1];
unsigned int __src_osax_payload_len, __src_osax_loader_len;
#include "manifest.m"
enum { LOCAL, SPACE, DISPLAY, REFUSED, PARTIAL, BAD_DISPLAY, FULL_SOURCE, FOCUS_FAILED,
       PENDING, CHANGED, WRONG_DISPLAY, RETIRED, LATE, OWNER_LOST, GRID_CHANGED, AX_FAILED, FOCUS_CHANGED };
static unsigned scenario, moves, focuses, grids, screens, missed;
static uint64_t now;
static struct window subject;
static enum window_op_error move_to(uint64_t sid)
{
    assert(sid==42); ++moves;
    if (scenario==RETIRED) subject.id_ptr=NULL;
    if (scenario==LATE) now+=UINT64_C(3000000000);
    if (scenario==REFUSED) return WINDOW_OP_ERROR_MAX_STACK;
    if (scenario==PARTIAL) return WINDOW_OP_ERROR_SPACE_UNCONFIRMED;
    return WINDOW_OP_ERROR_SUCCESS;
}
static enum space_op_error follow(uint64_t sid)
{
    assert(sid==42); ++focuses;
    return scenario==FOCUS_FAILED ? SPACE_OP_ERROR_SCRIPTING_ADDITION :
           scenario==SPACE ? SPACE_OP_ERROR_SAME_SPACE : SPACE_OP_ERROR_SUCCESS;
}
#define window_manager_apply_rule_effects_to_window fixture_effects
#define window_is_fullscreen(w) (scenario==FULL_SOURCE)
#define window_space(id) 19
#define space_is_fullscreen(sid) false
#define display_space_id(did) (scenario==BAD_DISPLAY ? 0 : 42)
#define window_manager_send_window_to_space(sm,wm,w,sid,rule) move_to(sid)
#define space_manager_focus_space(sid) follow(sid)
#define window_apply_grid_checked fixture_grid
#define window_manager_find_managed_window(...) NULL
#define space_manager_find_view(...) NULL
#define display_bounds_constrained(...) fixture_bounds()
#define window_manager_animate_window(...) (++grids)
static CGRect fixture_bounds(void)
{
    if (scenario==GRID_CHANGED) now+=UINT64_C(3000000000);
    return CGRectMake(0,0,1440,900);
}
#define diag_ax_set(...) (++screens,scenario==AX_FAILED?kAXErrorFailure:kAXErrorSuccess)
#define diag_now() now
#define rule_destination_current fixture_current
#define window_send_in_time(send) reconcile_before(now,(send)->start,UINT64_C(3000000000))
#define space_manager_active_space() (scenario==FOCUS_CHANGED ? 19 : 42)
#define space_manager_gesture_busy() (scenario==PENDING)
#define space_manager_confirm_window_on_space(sid,id) (scenario!=CHANGED)
#define space_display_id(sid) 88
#define window_display_id(id) (scenario==WRONG_DISPLAY ? 89 : 88)
#define creation_server_owner(id,pid) (scenario!=OWNER_LOST)
#define space_transfer_destination_valid(sid) true
#define mission_control_is_active() false
#define window_send_registered(wm,identity) (subject.id_ptr==&subject.id)
#include "effects.inc"

int main(void)
{
    struct application app={.pid=123,.reconcile_generation=1};
    for(scenario=LOCAL;scenario<=FOCUS_CHANGED;++scenario) for(int fullscreen=0;fullscreen<2;++fullscreen) {
        subject=(struct window){.id=7,.application=&app,.event_token=100,.id_ptr=&subject.id};
        struct rule_effects effects={.mff=RULE_PROP_ON};
        if (scenario==DISPLAY || scenario==BAD_DISPLAY) effects.did=88;
        else if (scenario!=LOCAL) effects.sid=42;
        if (fullscreen) effects.fullscreen=RULE_PROP_ON;
        else effects.grid[0]=effects.grid[1]=2;
        moves=focuses=grids=screens=0;
        now=100;
        rule_placement_withheld=0;
        fixture_effects(&g_space_manager,&g_window_manager,&subject,&effects);
        assert(!!window_check_rule_flag(&subject,WINDOW_RULE_MFF_VALUE)==(scenario!=RETIRED));
        bool allowed=scenario<=DISPLAY || scenario==AX_FAILED || (fullscreen && scenario==GRID_CHANGED) ||
            (!fullscreen && (scenario==FOCUS_FAILED || scenario==PENDING || scenario==FOCUS_CHANGED));
        bool ax_failed=fullscreen && scenario==AX_FAILED;
        assert(rule_placement_withheld==(!allowed || ax_failed));
        if (screens!=(allowed && fullscreen) || grids!=(allowed && !fullscreen) ||
            !!window_check_rule_flag(&subject,WINDOW_RULE_FULLSCREEN)!=(screens && !ax_failed) ||
            moves!=(scenario!=LOCAL && scenario!=BAD_DISPLAY && scenario!=FULL_SOURCE) ||
            (focuses && (!fullscreen || scenario==REFUSED || scenario==PARTIAL)) ||
            (fullscreen && (scenario==DISPLAY || scenario==SPACE) && focuses!=1)) {
            fprintf(stderr,"scenario %u fullscreen %d moves %u focuses %u grids %u screens %u\n",
                    scenario,fullscreen,moves,focuses,grids,screens);
            ++missed;
        }
    }
    for (scenario=SPACE;scenario<=PARTIAL;++scenario) {
        subject=(struct window){.id=7,.application=&app,.event_token=100,.id_ptr=&subject.id};
        struct rule_effects effects={.sid=42,.flags=RULE_FOLLOW_SPACE};
        moves=focuses=grids=screens=0;
        rule_placement_withheld=0;
        now=100;
        fixture_effects(&g_space_manager,&g_window_manager,&subject,&effects);
        assert(moves==1 && focuses==(scenario<=DISPLAY) && !grids && !screens);
        assert(rule_placement_withheld==(scenario>DISPLAY));
    }
    return missed!=0;
}
