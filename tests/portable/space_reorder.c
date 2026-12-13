#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
struct space_manager { int invalidated; };
#include "space_errors.inc"
enum { SA_RESULT_REFUSED, SA_RESULT_UNCONFIRMED };
static uint64_t ids[2][16], visible[2], active, fullscreen;
static int counts[2], calls, fail, pending, reads, drift;
static bool busy, no_focus;
static uint64_t diag_now(void) { return 1; }
static bool space_swap_in_time(uint64_t start) { return start==1; }
static bool mission_control_space_known(uint64_t sid) { return sid==9999; }
static bool mission_control_is_active(void) { return false; }
static bool space_manager_gesture_busy(void) { return busy; }
static bool display_manager_display_is_animating(uint32_t did) { return !did; }
static uint64_t space_manager_active_space(void) { return active; }
static bool space_is_user(uint64_t sid) { return sid && sid!=fullscreen; }
static uint32_t space_display_id(uint64_t sid)
{
    for (int d=0; d<2; ++d)
        for (int j=0; j<counts[d]; ++j)
            if (ids[d][j]==sid) return d+1;
    return 0;
}
static uint64_t *display_space_list(uint32_t did, int *count)
{
    assert(did && did<=2);
    if (++reads==drift) ids[0][counts[0]-1]=4321;
    *count = counts[did-1];
    return ids[did-1];
}
static uint64_t display_space_id(uint32_t did) { return visible[did-1]; }
static int scripting_addition_last_result(void) { return pending ? SA_RESULT_UNCONFIRMED : SA_RESULT_REFUSED; }
static void space_manager_mark_view_invalid(struct space_manager *sm,uint64_t sid)
{
    assert(space_display_id(sid)==2);
    ++sm->invalidated;
}
static enum space_op_error space_manager_focus_space(uint64_t sid)
{
    assert(space_display_id(sid)==2);
    if (no_focus) return SPACE_OP_ERROR_SCRIPTING_ADDITION;
    active = sid;
    return SPACE_OP_ERROR_SUCCESS;
}
static enum space_op_error space_manager_swap_space_with_space_on_display(uint32_t a,uint64_t x,uint32_t b,uint64_t y)
{
    assert(a!=b && x!=y);
    return SPACE_OP_ERROR_TRANSFER_REFUSED;
}

// Independent list model, with separate loss of ACK and loss of effect.
static bool scripting_addition_move_space_after_space(uint64_t sid,uint64_t anchor,bool focus)
{
    assert(focus==(sid==active) && sid!=anchor);
    if (++calls==fail) return false;
    if (calls==pending) return true;
    uint64_t output[16];
    int n=0;
    for (int i=0; i<counts[0]; ++i) {
        if (ids[0][i]==sid) continue;
        output[n++]=ids[0][i];
        if (ids[0][i]==anchor) output[n++]=sid;
    }
    assert(n==counts[0]);
    memcpy(ids[0],output,n*sizeof sid);
    return true;
}
static uint64_t expected_replacement;
static bool scripting_addition_move_space_to_display(uint64_t sid,uint64_t anchor,uint64_t replacement,bool focus)
{
    assert(anchor==visible[1] && focus==(active==sid));
    assert(replacement==expected_replacement);
    if (++calls==fail) return false;
    if (calls==pending) return true;
    int n=0;
    for (int i=0;i<counts[0];++i) if (ids[0][i]!=sid) ids[0][n++]=ids[0][i];
    counts[0]=n;
    ids[1][counts[1]++]=sid;
    if (replacement) visible[0]=replacement;
    if (focus) active=visible[0];
    return true;
}
static struct space_manager g_space_manager;
static int g_window_manager;
static uint64_t validated;
static void window_manager_validate_and_check_for_windows_on_space(struct space_manager *sm, int *wm, uint64_t sid)
{
    assert(sm==&g_space_manager && wm==&g_window_manager && !validated);
    validated=sid;
}
static bool scripting_addition_destroy_space(uint64_t sid)
{
    if (++calls==fail) return false;
    if (calls==pending) return true;
    int n=0;
    for (int i=0;i<counts[0];++i) if (ids[0][i]!=sid) ids[0][n++]=ids[0][i];
    counts[0]=n;
    if (visible[0]==sid) visible[0]=ids[0][n-1];
    return true;
}
static bool scripting_addition_create_space(uint64_t sid)
{
    assert(space_display_id(sid)==1);
    if (++calls==fail) return false;
    if (calls==pending) return true;
    memmove(ids[0]+2,ids[0]+1,(counts[0]-1)*sizeof sid);
    ids[0][1]=87;
    ++counts[0];
    return true;
}
#include "../../src/space_reorder.c"

static void reset(int n)
{
    calls=fail=pending=reads=drift=0;
    validated=0;
    busy=no_focus=false;
    counts[0]=n;
    counts[1]=1;
    fullscreen=0;
    for (int i=0;i<n;++i) ids[0][i]=((uint64_t)(i+1)<<32)+1;
    active=visible[0]=ids[0][0];
    visible[1]=ids[1][0]=90;
}

int main(void)
{
    int tested=0;
    for (int n=2;n<=12;++n) for (int a=0;a<n;++a) for (int b=0;b<n;++b) {
        if (a==b) continue;
        for (int swap=0;swap<2;++swap) {
            reset(n);
            uint64_t expected[16];
            memcpy(expected,ids[0],sizeof expected);
            if (swap) expected[a]=ids[0][b];
            else for (int i=a; i!=b; i+=b>a?1:-1) expected[i]=ids[0][i+(b>a?1:-1)];
            expected[b]=ids[0][a];
            enum space_op_error result = swap ?
                space_manager_swap_space_with_space(ids[0][a],ids[0][b]) :
                space_manager_move_space_to_space(ids[0][a],ids[0][b]);
            assert(result==SPACE_OP_ERROR_SUCCESS && calls>=1 && calls<=2);
            assert(!memcmp(expected,ids[0],n*sizeof(uint64_t)));
            ++tested;
        }
    }
    reset(5); fail=1;
    assert(space_reorder(1,ids[0][0],ids[0][4],true)==SPACE_OP_ERROR_SCRIPTING_ADDITION && calls==1);
    reset(5); pending=1;
    assert(space_reorder(1,ids[0][0],ids[0][4],true)==SPACE_OP_ERROR_TRANSFER_PENDING && calls==1);
    reset(5); fail=2;
    assert(space_reorder(1,ids[0][0],ids[0][4],true)==SPACE_OP_ERROR_TRANSFER_PARTIAL && calls==2);
    reset(5); drift=2;
    assert(space_reorder(1,ids[0][0],ids[0][4],true)==SPACE_OP_ERROR_TRANSFER_REFUSED && !calls);
    reset(5); ids[0][1]=ids[0][2];
    assert(space_reorder(1,ids[0][0],ids[0][4],true)==SPACE_OP_ERROR_TRANSFER_REFUSED && !calls);
    struct space_manager sm={0};
    reset(1);
    assert(space_manager_move_space_to_display(&sm,active,2)==SPACE_OP_ERROR_INVALID_SRC && !calls);
    reset(4); expected_replacement=ids[0][2]; fullscreen=ids[0][1];
    assert(space_manager_move_space_to_display(&sm,active,2)==SPACE_OP_ERROR_SUCCESS && sm.invalidated==1);
    reset(4); active=visible[1]; visible[0]=ids[0][2]; expected_replacement=ids[0][1];
    assert(space_manager_move_space_to_display(&sm,visible[0],2)==SPACE_OP_ERROR_SUCCESS && sm.invalidated==2);
    reset(4); expected_replacement=0;
    assert(space_manager_move_space_to_display(&sm,ids[0][2],2)==SPACE_OP_ERROR_SUCCESS && sm.invalidated==3);
    reset(4); expected_replacement=ids[0][1]; pending=1;
    assert(space_manager_move_space_to_display(&sm,active,2)==SPACE_OP_ERROR_TRANSFER_PENDING && sm.invalidated==3);
    reset(4); expected_replacement=ids[0][1]; no_focus=true;
    assert(space_manager_move_space_to_display(&sm,active,2)==SPACE_OP_ERROR_TRANSFER_PARTIAL && sm.invalidated==4);
    reset(4); fullscreen=ids[0][1];
    uint64_t survivor=ids[0][2];
    assert(space_manager_destroy_space(active)==SPACE_OP_ERROR_SUCCESS && calls==1 && validated==survivor);
    reset(4);
    assert(space_manager_destroy_space(ids[0][3])==SPACE_OP_ERROR_SUCCESS && calls==1 && validated==active);
    reset(2); fullscreen=ids[0][1];
    assert(space_manager_destroy_space(active)==SPACE_OP_ERROR_INVALID_SRC && !calls);
    assert(space_manager_destroy_space(fullscreen)==SPACE_OP_ERROR_INVALID_TYPE && !calls);
    assert(space_manager_add_space(fullscreen)==SPACE_OP_ERROR_SUCCESS && calls==1 && !validated);
    for (int create=0; create<=1; ++create) {
        enum space_op_error (*op)(uint64_t)=create ? space_manager_add_space : space_manager_destroy_space;
        reset(4); busy=true;
        assert(op(active)==SPACE_OP_ERROR_GESTURE_PENDING && !calls);
        reset(4); fail=1;
        assert(op(active)==SPACE_OP_ERROR_SCRIPTING_ADDITION && calls==1 && !validated);
        reset(4); pending=fail=1;
        assert(op(active)==SPACE_OP_ERROR_TRANSFER_PENDING && calls==1 && !validated);
        reset(4); pending=1;
        assert(op(active)==SPACE_OP_ERROR_TRANSFER_PENDING && calls==1 && !validated);
        reset(4); drift=2;
        assert(op(active)==SPACE_OP_ERROR_TRANSFER_REFUSED && !calls);
        reset(4); drift=3;
        assert(op(ids[0][3])==SPACE_OP_ERROR_TRANSFER_PENDING && calls==1 && !validated);
    }
    printf("Space reorder: %d permutations plus failure and replacement controls passed\n",tested);
}
