// Reorder by one or two insert-after operations. The exact indexed display
// list is the precondition and the receipt for each individual operation.
enum { SPACE_ORDER_LIMIT = 256 };
struct space_order {
    uint64_t ids[SPACE_ORDER_LIMIT];
    int count;
};

static int space_order_index(const struct space_order *order, uint64_t sid)
{
    for (int i=0; i<order->count; ++i) if (order->ids[i] == sid) return i;
    return -1;
}

static bool space_order_read(uint32_t did, struct space_order *order)
{
    int count = 0;
    uint64_t *ids = display_space_list(did,&count);
    if (!ids || count < 1 || count > SPACE_ORDER_LIMIT) return false;
    order->count = 0;
    for (int i=0; i<count; ++i) {
        if (!ids[i] || mission_control_space_known(ids[i]) || space_order_index(order,ids[i]) >= 0)
            return false;
        order->ids[order->count++] = ids[i];
    }
    return true;
}

static bool space_order_after(struct space_order *order, uint64_t sid, uint64_t after)
{
    int from = space_order_index(order,sid), to = space_order_index(order,after);
    if (from < 0 || to < 0 || from == to) return false;
    if (from < to) {
        memmove(&order->ids[from],&order->ids[from+1],(to-from)*sizeof sid);
        order->ids[to] = sid;
    } else {
        memmove(&order->ids[to+2],&order->ids[to+1],(from-to-1)*sizeof sid);
        order->ids[to+1] = sid;
    }
    return true;
}

static enum space_op_error space_reorder(uint32_t did, uint64_t acting, uint64_t target, bool swap)
{
    if (!did || !space_is_user(acting) || !space_is_user(target)) return SPACE_OP_ERROR_TRANSFER_REFUSED;
    if (display_manager_display_is_animating(did)) return SPACE_OP_ERROR_DISPLAY_IS_ANIMATING;
    if (space_manager_gesture_busy()) return SPACE_OP_ERROR_GESTURE_PENDING;
    struct space_order order;
    if (!space_order_read(did,&order)) return SPACE_OP_ERROR_TRANSFER_REFUSED;
    int a = space_order_index(&order,acting), b = space_order_index(&order,target);
    if (a < 0 || b < 0 || a == b) return SPACE_OP_ERROR_TRANSFER_REFUSED;
    uint64_t source[2] = {acting,0}, after[2] = {target,0};
    if (swap) {
        int lo = a < b ? a : b, hi = a < b ? b : a;
        source[0] = order.ids[lo];
        after[0] = order.ids[hi];
        if (hi-lo > 1) {
            if (!lo) {
                source[0] = order.ids[hi];
                after[0] = order.ids[lo];
                source[1] = order.ids[lo];
                after[1] = order.ids[hi-1];
            } else {
                source[1] = order.ids[hi];
                after[1] = order.ids[lo-1];
            }
        }
    } else if (b < a) {
        if (b) after[0] = order.ids[b-1];
        else {
            int step = a == 1 ? 0 : 1;
            source[step] = target;
            after[step] = acting;
        }
    }

    struct space_order original = order;
    uint64_t start = diag_now();
    for (int step=0; step<2 && source[step]; ++step) {
        if (!space_is_user(after[step]) || !space_order_after(&order,source[step],after[step]))
            return SPACE_OP_ERROR_TRANSFER_REFUSED;
    }
    // Verify the original input again before the first mutation.
    struct space_order live;
    if (!space_order_read(did,&live) || live.count != original.count ||
        memcmp(original.ids,live.ids,live.count*sizeof(uint64_t))) return SPACE_OP_ERROR_TRANSFER_REFUSED;
    for (int step=0; step<2 && source[step]; ++step) {
        if (!space_swap_in_time(start) || mission_control_is_active() ||
            display_manager_display_is_animating(did) || space_display_id(source[step]) != did ||
            space_display_id(after[step]) != did || !space_order_after(&live,source[step],after[step]))
            return step ? SPACE_OP_ERROR_TRANSFER_PARTIAL : SPACE_OP_ERROR_TRANSFER_REFUSED;
        bool focus = source[step] == space_manager_active_space();
        if (!scripting_addition_move_space_after_space(source[step],after[step],focus))
            return step ? SPACE_OP_ERROR_TRANSFER_PARTIAL :
                scripting_addition_last_result() == SA_RESULT_UNCONFIRMED ?
                SPACE_OP_ERROR_TRANSFER_PENDING : SPACE_OP_ERROR_SCRIPTING_ADDITION;
        struct space_order observed;
        if (!space_order_read(did,&observed) || observed.count != live.count ||
            memcmp(observed.ids,live.ids,live.count*sizeof(uint64_t)))
            return step ? SPACE_OP_ERROR_TRANSFER_PARTIAL : SPACE_OP_ERROR_TRANSFER_PENDING;
    }
    return !memcmp(order.ids,live.ids,order.count*sizeof(uint64_t)) ?
        SPACE_OP_ERROR_SUCCESS : SPACE_OP_ERROR_TRANSFER_PARTIAL;
}

enum space_op_error space_manager_swap_space_with_space(uint64_t acting_sid, uint64_t selector_sid)
{
    if (mission_control_is_active()) return SPACE_OP_ERROR_IN_MISSION_CONTROL;
    if (acting_sid == selector_sid) return SPACE_OP_ERROR_SAME_SPACE;
    uint32_t a = space_display_id(acting_sid), b = space_display_id(selector_sid);
    if (a != b) return space_manager_swap_space_with_space_on_display(a,acting_sid,b,selector_sid);
    return space_reorder(a,acting_sid,selector_sid,true);
}

enum space_op_error space_manager_move_space_to_space(uint64_t acting_sid, uint64_t selector_sid)
{
    if (mission_control_is_active()) return SPACE_OP_ERROR_IN_MISSION_CONTROL;
    if (acting_sid == selector_sid) return SPACE_OP_ERROR_SAME_SPACE;
    uint32_t did = space_display_id(acting_sid);
    if (did != space_display_id(selector_sid)) return SPACE_OP_ERROR_SAME_DISPLAY;
    return space_reorder(did,acting_sid,selector_sid,false);
}

enum space_op_error space_manager_move_space_to_display(struct space_manager *sm, uint64_t sid, uint32_t did)
{
    if (mission_control_is_active()) return SPACE_OP_ERROR_IN_MISSION_CONTROL;
    if (space_manager_gesture_busy()) return SPACE_OP_ERROR_GESTURE_PENDING;
    uint32_t src = sid ? space_display_id(sid) : 0;
    if (!src || !space_is_user(sid)) return SPACE_OP_ERROR_MISSING_SRC;
    if (src == did) return SPACE_OP_ERROR_INVALID_DST;
    if (!did) return SPACE_OP_ERROR_MISSING_DST;
    if (display_manager_display_is_animating(src) || display_manager_display_is_animating(did))
        return SPACE_OP_ERROR_DISPLAY_IS_ANIMATING;
    uint64_t anchor = display_space_id(did), visible = display_space_id(src);
    if (!anchor || !space_is_user(anchor) || space_display_id(anchor) != did) return SPACE_OP_ERROR_MISSING_DST;
    struct space_order order;
    if (!visible || !space_order_read(src,&order) || space_order_index(&order,visible)<0)
        return SPACE_OP_ERROR_TRANSFER_REFUSED;
    int index = space_order_index(&order,sid);
    if (index < 0) return SPACE_OP_ERROR_MISSING_SRC;
    uint64_t replacement = 0;
    for (int i=index-1; i>=0 && !replacement; --i)
        if (space_is_user(order.ids[i])) replacement = order.ids[i];
    for (int i=index+1; i<order.count && !replacement; ++i)
        if (space_is_user(order.ids[i])) replacement = order.ids[i];
    if (!replacement) return SPACE_OP_ERROR_INVALID_SRC;
    uint64_t active = space_manager_active_space();
    if (!active || (active == sid && visible != sid) || space_display_id(replacement)!=src ||
        display_space_id(src)!=visible || display_space_id(did)!=anchor) return SPACE_OP_ERROR_TRANSFER_REFUSED;
    if (!scripting_addition_move_space_to_display(sid,anchor,visible==sid ? replacement : 0,active==sid))
        return scripting_addition_last_result()==SA_RESULT_UNCONFIRMED ?
            SPACE_OP_ERROR_TRANSFER_PENDING : SPACE_OP_ERROR_SCRIPTING_ADDITION;
    struct space_order old, dest;
    if (space_display_id(sid)!=did || !space_order_read(src,&old) || !space_order_read(did,&dest) ||
        space_order_index(&old,sid)>=0 || space_order_index(&old,replacement)<0 ||
        space_order_index(&dest,anchor)<0 || space_order_index(&dest,sid)!=space_order_index(&dest,anchor)+1 ||
        (visible==sid && display_space_id(src)!=replacement)) return SPACE_OP_ERROR_TRANSFER_PENDING;
    space_manager_mark_view_invalid(sm,sid);
    if (active==sid && space_manager_active_space()!=sid) {
        enum space_op_error result = space_manager_focus_space(sid);
        if ((result!=SPACE_OP_ERROR_SUCCESS && result!=SPACE_OP_ERROR_SAME_SPACE) ||
            space_manager_active_space()!=sid)
            return SPACE_OP_ERROR_TRANSFER_PARTIAL;
    }
    return SPACE_OP_ERROR_SUCCESS;
}

// The larger observation must differ by precisely one ID in any position.
// Preserve the full order of all other Spaces, including fullscreen entries.
static uint64_t space_order_extra(const struct space_order *larger, const struct space_order *smaller)
{
    if (larger->count != smaller->count + 1) return 0;
    int i = 0;
    while (i < smaller->count && larger->ids[i] == smaller->ids[i]) ++i;
    uint64_t extra = larger->ids[i];
    for (; i < smaller->count; ++i) if (larger->ids[i+1] != smaller->ids[i]) return 0;
    return extra;
}

static enum space_op_error space_change_count(uint64_t sid, bool create)
{
    if (mission_control_is_active()) return SPACE_OP_ERROR_IN_MISSION_CONTROL;
    if (space_manager_gesture_busy()) return SPACE_OP_ERROR_GESTURE_PENDING;
    if (!sid) return SPACE_OP_ERROR_MISSING_SRC;
    uint32_t did = space_display_id(sid);
    if (!did) return SPACE_OP_ERROR_MISSING_SRC;
    if (display_manager_display_is_animating(did)) return SPACE_OP_ERROR_DISPLAY_IS_ANIMATING;

    uint64_t start = diag_now(), survivor = 0, visible = display_space_id(did);
    struct space_order before, live;
    if (!space_order_read(did,&before) || space_order_index(&before,sid)<0 ||
        space_order_index(&before,visible)<0 || (create && before.count == SPACE_ORDER_LIMIT))
        return SPACE_OP_ERROR_TRANSFER_REFUSED;
    if (!create) {
        if (!space_is_user(sid)) return SPACE_OP_ERROR_INVALID_TYPE;
        for (int i=0; i<before.count; ++i) {
            if (before.ids[i]!=sid && space_is_user(before.ids[i])) {
                survivor = before.ids[i];
                break;
            }
        }
        if (!survivor) return SPACE_OP_ERROR_INVALID_SRC;
    }
    if (!space_order_read(did,&live) || live.count != before.count ||
        memcmp(live.ids,before.ids,before.count*sizeof sid) || space_display_id(sid)!=did ||
        display_space_id(did)!=visible || (!create && space_display_id(survivor)!=did) ||
        mission_control_is_active() || display_manager_display_is_animating(did) || !space_swap_in_time(start))
        return SPACE_OP_ERROR_TRANSFER_REFUSED;

    bool accepted = create ? scripting_addition_create_space(sid) : scripting_addition_destroy_space(sid);
    if (!accepted) return scripting_addition_last_result()==SA_RESULT_UNCONFIRMED ?
        SPACE_OP_ERROR_TRANSFER_PENDING : SPACE_OP_ERROR_SCRIPTING_ADDITION;
    if (!space_order_read(did,&live) || !space_swap_in_time(start)) return SPACE_OP_ERROR_TRANSFER_PENDING;
    if (create) {
        uint64_t added = space_order_extra(&live,&before);
        if (!added || !space_is_user(added) || space_display_id(added)!=did)
            return SPACE_OP_ERROR_TRANSFER_PENDING;
    } else {
        uint64_t current = display_space_id(did);
        if (space_order_extra(&before,&live)!=sid || space_order_index(&live,current)<0 ||
            (visible==sid ? !space_is_user(current) : current!=visible) ||
            !space_is_user(survivor) || space_display_id(survivor)!=did)
            return SPACE_OP_ERROR_TRANSFER_PENDING;
        window_manager_validate_and_check_for_windows_on_space(&g_space_manager,&g_window_manager,survivor);
    }
    return SPACE_OP_ERROR_SUCCESS;
}

enum space_op_error space_manager_destroy_space(uint64_t sid)
{
    return space_change_count(sid,false);
}

enum space_op_error space_manager_add_space(uint64_t sid)
{
    return space_change_count(sid,true);
}
