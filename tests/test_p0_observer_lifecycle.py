"""Source-contract guards for detached application observer lifecycle."""
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
EV=(ROOT/"src/event_loop.c").read_text()
APP=(ROOT/"src/application.c").read_text()

def test_application_observer_worker_only_prepares_detached_application():
    submit=EV.split("static void application_observer_submit(",1)[1].split("static EVENT_HANDLER(APPLICATION_OBSERVER_RESULT)",1)[0]
    result=EV.split("static EVENT_HANDLER(APPLICATION_OBSERVER_RESULT)",1)[1].split("static EVENT_HANDLER(APPLICATION_LAUNCHED)",1)[0]
    assert "APPLICATION_OBSERVER_CAP" in submit and "process_retain(process)" in submit
    assert "dispatch_async(application_observer_worker" in submit
    assert "application_prepare_observer(job->application)" in submit
    assert "application_attach_observer" not in submit
    assert "process->terminated" in result and "psn_equals" in result
    assert result.index("application_attach_observer(application)")<result.index("application_admit(process,application,job)")
    assert "process_destroy(process)" in result

def test_detach_before_retirement_and_dead_window_cleanup():
    retire=EV.split("static void application_retire(",1)[1].split("static EVENT_HANDLER(APPLICATION_OBSERVER_RETIRED)",1)[0]
    term=EV.split("static EVENT_HANDLER(APPLICATION_TERMINATED)",1)[1].split("static EVENT_HANDLER(APPLICATION_FRONT_SWITCHED)",1)[0]
    assert retire.index("application_detach_observer")<retire.index("dispatch_async(application_retire_worker")
    assert "application_retire_pending<APPLICATION_OBSERVER_CAP" in retire
    assert term.index("application_detach_observer(application)")<term.index("window_destroy(window)")
    assert "window_unobserve(window)" not in term
    assert "application_retire(application)" in term
    assert "ax_application_notification[i], NULL)" in APP

def test_normal_creation_worker_validates_incarnation_and_falls_back_to_live_metadata():
    result=EV.split("static EVENT_HANDLER(WINDOW_CREATION_RESULT)",1)[1].split("static EVENT_HANDLER(WINDOW_AX_CREATED)",1)[0]
    callback=EV.split("static EVENT_HANDLER(WINDOW_AX_CREATED)",1)[1].split("static EVENT_HANDLER(WINDOW_CREATED)",1)[0]
    submit=EV.split("static bool window_creation_submit(",1)[1].split("static EVENT_HANDLER(WINDOW_CREATION_RESULT)",1)[0]
    assert "window_creation_pending" in submit and "window_ax_observation_collect" in submit
    assert "buf_len(g_window_manager.rules)" in submit
    assert "app->observer_ref==observer" in callback and "CFRelease(observer)" in callback
    assert "app->reconcile_generation==job->generation" in result
    assert "creation_server_owner(job->id,job->pid)" in result
    assert "reconcile_prepare_accept" in result and "creation_revision_accept" in result
    assert "window_creation_submit(app,ref,0)" in callback
    assert callback.index("window_creation_submit(app,ref,0)")<callback.index("application_read_window_id(app,ref,&id)")
    assert "_AXUIElementGetWindow(job->ref,&id)" in submit
    assert "window_create_with_observation" in result
    assert "application_read_window_id(app,job->ref,&live_id) && live_id==job->id" in result
    assert "(!job->id || job->id==id)" in result
    assert "window_manager_create_and_add_window" in result
    assert "window_ax_observation_dispose" in result

def test_fault_injection_is_exact_fixture_and_recovery_only():
    diag=(ROOT/"src/diagnostics.c").read_text()
    msg=(ROOT/"src/message.c").read_text()
    env=EV.split("static bool qualification_recovery_env(",1)[1].split("static bool qualification_recovery_enabled(",1)[0]
    enabled=EV.split("static bool qualification_recovery_enabled(",1)[1].split("static bool qualification_recovery_scope(",1)[0]
    scope=EV.split("static bool qualification_recovery_scope(",1)[1].split("static bool qualification_window_in_space(",1)[0]
    matches=EV.split("static bool qualification_recovery_matches(",1)[1].split("static bool qualification_recovery_suppress(",1)[0]
    arm=diag.split('token_equals(cmd,"--qualification-arm-recovery")',1)[1].split('token_equals(cmd,"--enable")',1)[0]
    assert 'getenv(name)' in env and 'string_equals(value,"1")' in env
    assert 'qualification_recovery_env("YABAI_QUAL_RECOVERY")' in enabled
    assert 'qualification_recovery_env("YABAI_QUAL_REGISTRATION")' in enabled
    # Separate authorization domains; the historical Zen scope must still
    # require its own opt-in and standard recording. Native RQ may use off.
    assert 'qualification_recovery_env("YABAI_QUAL_RECOVERY")' in scope
    assert 'diag_level()>=DIAG_STANDARD' in scope
    assert 'string_equals(app->name,"Zen")' in scope
    assert 'string_equals(label->label,"yabai-zen-qualification")' in scope
    assert '!qualification_recovery_env("YABAI_QUAL_REGISTRATION")' in scope
    assert 'string_equals(label->label,"yabai-registration-qualification")' in scope
    assert 'runningApplicationWithProcessIdentifier:app->pid' in scope
    assert 'bundleIdentifier' in scope and 'org.yabai.qualification.float-fixture' in scope
    assert '![running isTerminated]' in scope
    assert 'qualification_recovery_scope(app,label)' in matches
    assert 'qualification_recovery_scope(app,label)' in arm
    assert 'qualification_recovery_candidate(q,qualification_recovery_enabled()' in matches
    assert 'creation_server_owner(id,app->pid)' in matches
    assert 'space_manager_active_space()==q->sid' in matches
    assert 'bool focus=native || (g_space_manager.current_space_id==q->sid' in matches
    assert 'space_is_visible(q->sid)' in matches and '!g_mission_control_mode' in matches
    assert 'R1_QUAL_SCOPE_REJECTED' in matches
    assert 'return rejected==0' in matches
    # Both ordinary callback and asynchronous commit must respect the lease,
    # including fallback registration. Reconciliation alone may recover it.
    ordinary=EV.split("static EVENT_HANDLER(WINDOW_CREATION_RESULT)",1)[1].split("static EVENT_HANDLER(WINDOW_AX_CREATED)",1)[0]
    legacy=EV.split("static EVENT_HANDLER(WINDOW_CREATED)",1)[1].split("static void window_created_finish(",1)[0]
    assert ordinary.index("if(current && qualification_recovery_suppress(app,job->id))") < ordinary.index("window_manager_register_window")
    assert ordinary.index("qualification_recovery_suppress(app,job->id)") < ordinary.index("window_manager_create_and_add_window")
    assert "qualification_recovery_suppress(application,window_id)" in legacy
    assert "qualification_recovery_suppress" not in msg.split("void window_reconciliation_result(void *context)",1)[1].split("static void refresh_untracked_windows",1)[0]
    assert 'if(!owned || foreign || (native && owned!=1))' in arm
    assert '.anchor_id=native?anchor_id:0' in arm
    header=(ROOT/"src/misc/qualification_recovery.h").read_text()
    assert "QUALIFICATION_RECOVERY_LEASE_NS" in header
    assert "q->generation==generation" in header
    assert "q->suppressed_id==id" in header
    assert "window_space_list(id,&count)" in matches
    assert "spaces && count==1 && spaces[0]==q->sid" in matches
    assert "native && suppressing && !rejected && count==0" in matches
    assert "anchor->application==app" in matches
    assert "creation_server_owner(q->anchor_id,app->pid)" in matches
    assert "qualification_window_in_space(q->anchor_id,q->sid)" in matches
    assert "q->anchor_id!=id" in matches
    assert "!window_manager_find_window(&g_window_manager,id)" in matches
    assert "qualification_recovery_membership(exact,native,suppressing,count,anchor_valid)" in matches
    assert "qualification_recovery_matches(app,id,now,true)" in EV
    assert "qualification_recovery_matches(app,id,now,false)" in EV
    assert "R1_QUAL_MEMBERSHIP" in matches
    assert "qualification_window_in_space(wid,sid)" in msg
    window=(ROOT/"src/window.c").read_text()
    membership=window.split("uint64_t *window_space_list(",1)[1].split("static inline const char *window_layer",1)[0]
    assert "kCFNumberSInt64Type,&value" in membership
    assert "space_list[i]=(uint64_t)value" in membership
    assert "CFNumberGetType(id_ref)" not in membership
    assert "qualification_recovery_record_retired(&qualification_recovery,timing->pid,timing->generation" in EV
    assert "qualification_recovery.pid" in diag
    assert "qualification recovery requires isolated fixture Space" in diag
    assert "if(registered) qualification_recovery_note(app,candidate->id);" in msg

def test_initial_discovery_uses_bounded_complete_inventory_and_legacy_fallback():
    worker=EV.split("static void application_initial_observe(",1)[1].split("static bool application_initial_accept(",1)[0]
    accept=EV.split("static bool application_initial_accept(",1)[1].split("static void application_launch_retry(",1)[0]
    admit=EV.split("static void application_admit(struct process *process,struct application *application,\n    struct application_observer_job *job)\n{",1)[1].split("static uint64_t open_menu_count",1)[0]
    assert "count>APPLICATION_INITIAL_CAP" in worker
    assert "CFArrayGetCount(list)!=count" in worker and "window_ax_observation_collect" in worker
    assert "job->initial_complete" in worker and "application_initial_dispose(job)" in EV
    assert "g_reconcile_metadata_revision-job->initial_revision!=1" in accept
    assert "window_manager_existing_application_window_list" in accept
    assert "hits!=1" in accept and "creation_server_owner" in accept
    assert "WINDOW_CREATION_INITIAL_PREPARED" in admit
    assert "window_manager_add_application_windows" in admit

def test_focus_reconciliation_requires_live_agreement_and_validates_pair_before_cache_write():
    focus=EV.split("static void focus_reconcile_window(",1)[1].split("static void window_did_receive_focus(",1)[0]
    display=EV.split("static EVENT_HANDLER(DISPLAY_CHANGED)",1)[1].split("static EVENT_HANDLER(",1)[0]
    assert "application_focused_window(window->application)!=window->id" in focus
    assert "display_manager_active_display_id()!=did" in focus
    assert "window_single_space(window->id)!=sid" in focus
    assert "focus_reconcile_pending=true" in focus
    assert "event_loop_post" in focus and "CGPostMouseEvent" not in focus
    assert display.index("space_display_id(new_sid)!=new_did")<display.index("g_display_manager.current_display_id=new_did")
    assert "g_space_manager.current_space_id==new_sid" in display
    assert "param1==SPACE_FOCUS_REPLAY && !application_is_frontmost(application)" in EV


def test_application_subscription_capacity(tmp_path):
    """Compile an optional eighth notification, reject mask overflow."""
    import subprocess
    import sys
    import pytest
    if sys.platform != "darwin":
        pytest.skip("requires macOS headers")
    source = ROOT / "src"
    manifest = (source / "manifest.m").read_text().replace(
        '#include "application.h"', '#include "capacity.h"')
    (tmp_path / "manifest.m").write_text(manifest)
    header = (source / "application.h").read_text()
    for count in (8, 9):
        for marker in ('"kAXMenuClosedNotification"', 'kAXMenuClosedNotification'):
            suffix = marker + '\n};'
            header = header.replace(suffix, marker + ',\n    ' + suffix, 1)
        (tmp_path / "capacity.h").write_text(header + f"""
_Static_assert(array_count(((struct application *)0)->observer_notification_status) == {count},
               "observer storage mismatch");
""")
        result = subprocess.run(["clang", "-fsyntax-only", "-DTESTS", "-DPROFILE=1",
                                 "-I", str(source), str(tmp_path / "manifest.m")],
                                capture_output=True, text=True, timeout=60)
        if count == 8:
            assert result.returncode == 0, result.stderr
        else:
            assert result.returncode and "widen application notification" in result.stderr
