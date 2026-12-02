from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
EV=(ROOT/"src/event_loop.c").read_text()
WM=(ROOT/"src/window_manager.c").read_text()

def test_readback_worker_is_read_only_and_owner_checks_identity():
    worker=EV.split("static void layout_effect_observe(",1)[1].split("static void layout_effect_pump(",1)[0]
    pump=EV.split("static void layout_effect_pump(",1)[1].split("static EVENT_HANDLER(LAYOUT_EFFECT_RESULT)",1)[0]
    result=EV.split("static EVENT_HANDLER(LAYOUT_EFFECT_RESULT)",1)[1].split("static EVENT_HANDLER(DIAGNOSTIC_TICK)",1)[0]
    assert "layout_effect_ax_frame" in worker and "layout_effect_cg_frame" in worker
    assert "AXUIElementSetAttributeValue" not in worker and "diag_ax_set" not in worker
    assert "layout_effect_pending" in pump and "CFRetain(candidate->ref)" in pump
    assert "layout_effect_current" in result and "layout_effect_scope" in result
    assert "w->ref==job->ref" in result and "CFRelease(job->ref)" in result

def test_legacy_writer_retains_order_and_reports_each_outcome():
    writer=WM.split("void window_manager_set_window_frame(struct window *window",1)[1].split("// A live resize",1)[0]
    assert writer.index("layout_effect_write(window,1,")<writer.index("layout_effect_write(window,2,")<writer.index("layout_effect_write(window,3,")
    assert "layout_effect_write(window,0," in writer and "layout_effect_write(window,4," in writer
    assert "layout_effect_begin" in writer and "layout_effect_end" in writer

def test_reconciliation_yields_only_on_bounded_exact_ordinary_claim():
    claim=EV.split("static bool window_creation_claims(",1)[1].split("static bool creation_server_owner(",1)[0]
    msg=(ROOT/"src/message.c").read_text()
    assert "CFEqual(job->ref,ref)" in claim
    assert "RECONCILE_BUDGET_NS" in claim and "job->generation==app->reconcile_generation" in claim
    assert "job->id" not in claim
    assert "window_creation_claims(app,job->items[i].ref)" in msg
    assert "bool current=!claimed && reconcile_prepare_accept" in msg
