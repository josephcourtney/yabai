"""Regression guards for the MRC payload's connection cleanup and crash containment."""
import re
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
PAYLOAD=(ROOT/"src/osax/payload.m").read_text()
SPACE=(ROOT/"src/space_manager.c").read_text()


def test_autoreleased_array_literals_are_not_manually_released():
    # This payload is compiled without ARC. Literal arrays are +0; their
    # owning autorelease pool will release them. Owned CF arrays are separate.
    names=re.findall(r"NSArray\s*\*\s*(\w+)\s*=\s*@\[",PAYLOAD)
    assert set(names)>={"ns_source_space","ns_dest_space","ns_dest_monitor_space","window_list"}
    for name in names:
        assert not re.search(r"\[\s*"+re.escape(name)+r"\s+release\s*\]",PAYLOAD)


def test_focus_runs_on_dock_main_queue_and_drains_before_ack():
    case=PAYLOAD.split("case SA_OPCODE_SPACE_FOCUS:",1)[1].split("case SA_OPCODE_SPACE_CREATE:",1)[0]
    assert "dispatch_sync(dispatch_get_main_queue()" in case
    assert case.index("ipc_now_ms()<deadline")<case.index("do_space_focus(message)")
    assert "@autoreleasepool" in case
    serve=PAYLOAD.split("static void payload_serve(int fd)",1)[1].split("static void *handle_connection",1)[0]
    assert serve.index("@autoreleasepool { result=handle_message")<serve.index("ipc_write_exact(fd,&result")


def test_unconfirmed_sa_focus_never_falls_back():
    focus=SPACE.split("enum space_op_error space_manager_focus_space(uint64_t sid)",1)[1].split("enum space_op_error space_manager_switch_space",1)[0]
    assert focus.index("SA_RESULT_UNCONFIRMED")<focus.index("space_manager_focus_space_using_gesture")
    # Allow logging inside the guard, but require an unconditional return
    # before the block closes, not merely a return elsewhere in the function.
    guard=re.search(
        r"if\s*\(\s*scripting_addition_last_result\(\)\s*==\s*SA_RESULT_UNCONFIRMED\s*\)\s*"
        r"(?:return SPACE_OP_ERROR_SCRIPTING_ADDITION;|"
        r"\{\s*(?:debug\(\"[^\"\n]*\"\);\s*)*return SPACE_OP_ERROR_SCRIPTING_ADDITION;\s*\})",
        focus,
    )
    assert guard is not None
    assert guard.end()<focus.index("space_manager_focus_space_using_gesture")
