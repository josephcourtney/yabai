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
    assert result.index("application_attach_observer(application)")<result.index("application_admit(process,application)")
    assert "process_destroy(process)" in result

def test_detach_before_retirement_and_dead_window_cleanup():
    retire=EV.split("static void application_retire(",1)[1].split("static EVENT_HANDLER(APPLICATION_OBSERVER_RETIRED)",1)[0]
    term=EV.split("static EVENT_HANDLER(APPLICATION_TERMINATED)",1)[1].split("static EVENT_HANDLER(APPLICATION_FRONT_SWITCHED)",1)[0]
    assert retire.index("application_detach_observer")<retire.index("dispatch_async(application_retire_worker")
    assert "application_retire_pending>=APPLICATION_OBSERVER_CAP" in retire
    assert term.index("application_detach_observer(application)")<term.index("window_destroy(window)")
    assert "window_unobserve(window)" not in term
    assert "application_retire(application)" in term
    assert "ax_application_notification[i], NULL)" in APP
