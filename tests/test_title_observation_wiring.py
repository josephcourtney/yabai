"""Source wiring guards supplement the portable title-result policy tests."""
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]

def test_title_worker_owns_refs_not_model():
    source=(ROOT/"src/event_loop.c").read_text()
    callback=(ROOT/"src/application.c").read_text()
    read=source.split("static void title_read(struct title_job *job)",1)[1].split("static void title_pump",1)[0]
    pump=source.split("static void title_pump(void)",1)[1].split("static EVENT_HANDLER(WINDOW_TITLE_CHANGED)",1)[0]
    handler=source.split("static EVENT_HANDLER(WINDOW_TITLE_CHANGED)",1)[1].split("static EVENT_HANDLER(WINDOW_TITLE_RESULT)",1)[0]
    result=source.split("static EVENT_HANDLER(WINDOW_TITLE_RESULT)",1)[1].split("// A WindowServer order notification",1)[0]
    assert "application_post_window_event(WINDOW_TITLE_CHANGED,observer,element)" in callback
    assert "CFRetain(element)" in callback and "CFRetain(observer)" in callback
    assert "event_consume_ax_window(context,false)" in handler
    consume=source.split("static struct window *event_consume_ax_window(",1)[1].split("static EVENT_HANDLER(WINDOW_FOCUSED)",1)[0]
    assert "CFEqual(window->ref,event->element)" in consume
    assert "CFRelease(event->element)" in consume and "CFRelease(event->observer)" in consume
    assert "window->title_request" in handler
    assert "if (title_busy) return;" in pump
    assert "CFRetain(window->ref)" in pump
    assert "dispatch_async(title_worker" in pump
    assert "AXUIElementCopyAttributeValue" in read
    assert "g_window_manager" not in read
    assert "WINDOW_TITLE_RESULT" in read
    assert "event_window_for_token" in result
    assert "title_result_policy" in result
    assert "case TITLE_APPLIED:" in result
    assert "SIGNAL_WINDOW_TITLE_CHANGED" in result
    assert "CFRelease(job->ref)" in result
    assert "title_busy=false;" in result
