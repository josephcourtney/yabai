"""Admission boundaries across asynchronous observer and recovery paths."""

from pathlib import Path

SRC = Path(__file__).resolve().parents[1] / "src"
EV = (SRC / "event_loop.c").read_text()
WM = (SRC / "window_manager.c").read_text()
MSG = (SRC / "message.c").read_text()


def test_original_process_survives_observer_retries_and_activation():
    pm = (SRC / "process_manager.c").read_text()
    assert "process_create(psn, pid, true)" in pm.split("static void process_manager_add_running_processes", 1)[1]
    assert "process_create(psn, pid, false)" in pm.split("case kEventAppLaunched:", 1)[1]
    assert pm.count("process->present_at_startup =") == 1
    startup = WM.split("void window_manager_begin(", 1)[1]
    assert "if(retry) application_launch_retry(process)" in startup
    assert "process->ns_application" in startup and "application_launch_retry(process)" in startup
    retry = EV.split("static void application_launch_retry(", 1)[1].split("static void application_retire", 1)[0]
    assert retry.index("process_retain(process)") < retry.index("dispatch_after(")
    assert retry.index("process->terminated") < retry.index("APPLICATION_LAUNCHED") < retry.index("process_destroy(process)")
    assert "process_manager_find_process(" not in retry
    admit = EV.split("static struct view *admission_place(", 1)[1].split("static uint64_t open_menu_count", 1)[0]
    assert "process->present_at_startup ? ADMISSION_DELAYED_STARTUP : ADMISSION_LAUNCH" in admit
    assert "if (cause == ADMISSION_LAUNCH) event_signal_push(SIGNAL_APPLICATION_LAUNCHED" in admit
    assert "window_manager_register_window(&g_space_manager,&g_window_manager,window,cause)" in admit
    assert "window_manager_add_application_windows(&g_space_manager,&g_window_manager,application,&window_count,cause)" in admit
    assert "if (admission_is_creation(cause) && window_manager_is_window_eligible(window))" in admit


def test_recovery_never_substitutes_active_space_or_replays_creation():
    assert "ADMISSION_MISSED" in MSG
    assert EV.count("ADMISSION_AX_CREATED") == 3  # prepared, live fallback, inline
    assert "ADMISSION_REFRESH" in EV
    assert "refresh_index == -1 ? ADMISSION_INITIAL : ADMISSION_DELAYED_STARTUP" in WM
    assert "bool one_shot_rules = admission_is_creation(cause)" in WM
    assert "window->defer_active_space_tiling = !admission_is_creation(cause)" in WM
    assert WM.count("!window->defer_active_space_tiling &&") == 2
    place = EV.split("static struct view *admission_place(", 1)[1].split("static void application_admit(", 1)[0]
    assert "recovered ? window_single_space(window->id)" in place
    assert place.index("if (!sid)") < place.index("space_manager_find_view(")
    assert place.index("view_update(view)") < place.index("view_add_window_node_with_insertion_point")
    assert place.index("window_manager_add_managed_window") < place.index("window_manager_adjust_layer")
    assert "if (node) view_remove_window_node(view, window)" in place
    assert "else if (full) view_flush(view)" in place
    assert "if (admission_is_creation(window->admission_cause) && window_manager_is_window_eligible(window))" in EV
    assert EV.count("event_signal_push(SIGNAL_WINDOW_CREATED") == 2
    assert "admission_name(w->admission_cause)" in (SRC / "diagnostics.c").read_text()
