static bool display_ok = true;
static uint64_t visible_space = 1;
#define display_manager_active_display_id() 1
#define display_manager_arrangement_display_id(index) (index)
#define display_space_id(did) ((did) == 1 ? visible_space : 4)
#define display_manager_focus_display(did, sid) display_ok
#define display_manager_focus_space(did, sid) (display_ok ? SPACE_OP_ERROR_SUCCESS : SPACE_OP_ERROR_SCRIPTING_ADDITION)
#include "message.c"
#undef display_manager_focus_space
#undef display_manager_focus_display
#undef display_space_id
#undef display_manager_arrangement_display_id
#undef display_manager_active_display_id
