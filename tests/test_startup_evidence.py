import io
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"scripts"))
from startup_evidence import StartupEvidence, MAX_EVENTS
sys.path.pop(0)


def test_allowlist_and_bounded_capture():
    data = (b"secret path and window title\n"
            + b"YABAI_STARTUP_STAGE accessibility_check\n"
            + b"x"*1000 + b"\n"
            + b"YABAI_STARTUP_STAGE unexpected-secret\n"
            + b"yabai: could not access accessibility features! abort..\n")
    result = StartupEvidence(io.BytesIO(data)).finish()
    assert result["complete"]
    assert result["events"] == [{"stage":"accessibility_check"},
                                {"failure":"accessibility_denied"}]
    assert result["oversize_lines"] == 1
    assert result["unrecognized_lines"] == 2
    assert "secret" not in repr(result)


def test_ring_omissions_and_final_line():
    data = b"YABAI_STARTUP_STAGE lock\n"*(MAX_EVENTS+5)+b"YABAI_STARTUP_STAGE run_loop"
    result = StartupEvidence(io.BytesIO(data)).finish()
    assert result["total"] == MAX_EVENTS+6
    assert result["omitted"] == 6
    assert result["events"][-1] == {"stage":"run_loop"}
