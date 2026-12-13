enum swap_fault {
    SWAP_OK, NO_INVENTORY, DUPLICATE, LOST_FIRST, LOST_SECOND, REFUSE_FIRST,
    REFUSE_SECOND, REUSED, CLEANUP, VANISHED, RACE, TIMEOUT, LATE_EXTRA, MISSING_LEAF, SUBSET,
    SOURCE_DRIFT, LATE_SECOND, EXPIRED_FINAL, INVALIDATED_FINAL, RETIRED_FINAL,
    NEW_GENERATION, BEFORE_BOUNDARY, INVALIDATED_SECOND, STALE_REGISTRATION,
    LAZY_SUCCESS, LAZY_TIMEOUT, LAZY_INVALIDATED, FIRST_TIMEOUT
};
static enum swap_fault fault;
static uint64_t left_sid = UINT64_C(0x100000001), right_sid = UINT64_C(0x200000001);
static uint64_t locations[4], clock_ns;
static int submissions, probes, updates, flushes;
static bool hidden;
static struct window clients[3];
static struct application owner = {.pid=42};
static uint32_t rows[8][8];
static int reads;

static uint32_t *inventory(uint64_t sid, int *count, bool minimized, bool *complete)
{
    assert(minimized && reads < 8);
    *complete = fault != NO_INVENTORY;
    uint32_t *ids = rows[reads++];
    if (fault == SOURCE_DRIFT && !submissions && sid == right_sid) locations[1] = 99;
    if (submissions == 2 && sid == left_sid) {
        if (fault == INVALIDATED_FINAL) clients[0].id_ptr = NULL;
        if (fault == RETIRED_FINAL) table_remove(&g_window_manager.application,&owner.pid);
    }
    *count = 0;
    for (int id=1; id<=3; ++id) {
        if (locations[id] != sid || (fault == MISSING_LEAF && id == 1)) continue;
        ids[(*count)++] = id;
    }
    if (fault == DUPLICATE && *count) ids[(*count)++] = ids[0];
    if (fault == LATE_EXTRA && submissions == 2) ids[(*count)++] = 17;
    return ids;
}
static enum space_transfer_result transfer(uint64_t sid, uint32_t *ids, int count)
{
    assert(count && submissions < 2);
    ++submissions;
    if (fault == REFUSE_FIRST || (fault == REFUSE_SECOND && submissions == 2))
        return SPACE_TRANSFER_REFUSED;
    if (fault == LOST_FIRST || (fault == LOST_SECOND && submissions == 2))
        return SPACE_TRANSFER_UNCONFIRMED;
    for (int i=0; i<count; ++i) locations[ids[i]] = sid;
    if (fault == SUBSET) locations[1] = left_sid;
    if (fault == NEW_GENERATION) ++owner.reconcile_generation;
    if (fault == REUSED) ++clients[0].event_token;
    if (fault == VANISHED) clients[1].id_ptr = NULL;
    if (fault == RACE && submissions == 2) locations[1] = left_sid;
    if (fault == TIMEOUT) clock_ns += UINT64_C(3000000000);
    if (fault == CLEANUP) return SPACE_TRANSFER_PARTIAL;
    return SPACE_TRANSFER_UNCONFIRMED; // a bridge with observed completion
}
static bool confirm_member(uint64_t sid, uint32_t id)
{
    if (submissions == 1 && id == 2) {
        if (fault == LATE_SECOND) clock_ns += UINT64_C(3000000000);
        if (fault == INVALIDATED_SECOND) clients[0].id_ptr = NULL;
    }
    return id < 4 && locations[id] == sid;
}
static bool animating(uint32_t did)
{
    if (fault == FIRST_TIMEOUT && !reads && did == 2) clock_ns += UINT64_C(3000000000);
    if (submissions == 2 && did == 2) {
        if (fault == EXPIRED_FINAL) clock_ns = 1 + UINT64_C(3000000000);
        if (fault == BEFORE_BOUNDARY) clock_ns = UINT64_C(3000000000);
    }
    return false;
}
static struct view *detached_view(uint64_t sid)
{
    assert(sid == right_sid && submissions == 1 && !table_find(&g_space_manager.view,&sid));
    struct view *view = calloc(1,sizeof(*view));
    view->sid = sid;
    view->root = calloc(1,sizeof(*view->root));
    view->uuid = CFStringCreateCopy(NULL,CFSTR("b"));
    if (fault == LAZY_TIMEOUT) clock_ns += UINT64_C(3000000000);
    if (fault == LAZY_INVALIDATED) clients[0].id_ptr = NULL;
    return view;
}
#define view_create detached_view
#define space_manager_move_window_list_to_space transfer
#define space_manager_confirm_window_on_space confirm_member
#define space_read_windows(space,n,cid,count,minimized,ok) inventory(*(space),count,minimized,ok)
#define display_manager_display_is_animating animating
#define space_display_id(sid) ((sid)==left_sid?1u:2u)
#define space_is_user(sid) true
#define space_is_visible(sid) (!hidden || (sid)==left_sid)
#define space_membership_probe_schedule() (++probes)
#define view_update(v) (++updates)
#define view_flush(v) (++flushes)
#define diag_now() clock_ns
#define creation_server_owner(id,pid) ((pid)==42)
#include "space_swap.c"
#undef creation_server_owner
#undef diag_now
#undef view_flush
#undef view_update
#undef space_membership_probe_schedule
#undef space_is_visible
#undef space_is_user
#undef space_display_id
#undef display_manager_display_is_animating
#undef space_read_windows
#undef space_manager_confirm_window_on_space
#undef space_manager_move_window_list_to_space
#undef view_create
