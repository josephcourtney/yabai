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
