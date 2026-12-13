"""Run the owner settle pump with a virtual clock and no real AX or SLS calls."""
import subprocess
import sys
from pathlib import Path

import pytest


@pytest.mark.skipif(sys.platform != "darwin", reason="requires macOS frameworks")
def test_layout_wake(tmp_path):
    src = Path(__file__).resolve().parents[1] / "src"
    loop = (src / "event_loop.c").read_text()
    start = loop.index("static void layout_effect_begin(")
    end = loop.index("struct float_recovery_job {", start)
    section = loop[start:end]
    assert section.count("dispatch_async(layout_effect_worker,") == 1
    section = section.replace("dispatch_async(layout_effect_worker,^{ layout_effect_observe(job); });",
                              "assert(job == layout_effect_pending);")
    (tmp_path / "event_loop.c").write_text(loop[:start]+"""
#define diag_now() virtual_ns
#define window_space(wid) fixture_sid
#define window_single_space(wid) (membership == 1 ? fixture_sid : 0)
#define space_is_visible(sid) ((virtual_ns+=lookup_delay),true)
#define dispatch_time(base,delay) (delay)
#define dispatch_after(delay,queue,callback) do { assert(!scheduled); scheduled=virtual_ns+(delay); wake=Block_copy(callback); } while (0)
""" + section + """
#undef dispatch_after
#undef dispatch_time
#undef space_is_visible
#undef window_single_space
#undef window_space
#undef diag_now
""" + loop[end:])
    (tmp_path / "manifest.m").write_text((src / "manifest.m").read_text())
    binary = tmp_path / "wake"
    fixture = Path(__file__).parent / "native/layout_wake.m"
    subprocess.run(["clang", "-DTESTS", "-DPROFILE=1", "-I", str(tmp_path), "-I", str(src),
                    "-fsanitize=address,undefined", "-fno-sanitize-recover=all", str(fixture),
                    "-o", str(binary), "-F/System/Library/PrivateFrameworks", "-framework", "Carbon",
                    "-framework", "Cocoa", "-framework", "CoreServices", "-framework", "CoreVideo",
                    "-framework", "SkyLight"], check=True, timeout=90)
    for mode in ("quiet", "ambiguous", "missing", "stalled", "replaced", "off", "slow", "invalid", "fair"):
        subprocess.run([binary, mode], check=True, timeout=10)
