"""Read-only signature census tests; no Apple binaries required."""
import importlib.util
from pathlib import Path
import struct

import pytest

ROOT=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location("dock_signature",ROOT/"scripts/audit_dock_signature.py")
q=importlib.util.module_from_spec(spec)
spec.loader.exec_module(q)


def test_wildcard_semantics_and_ambiguity():
    exact=bytes.fromhex("08 00 00 90 08 01 00 91 00 01 40 F9 E2 03 13 AA 00 00 00 94 00 00 00 00 08")
    old_only=bytes([0x09])+exact[1:]
    data=exact+b"\0"*3+old_only+b"\0"*3+exact
    info={"base":0,"addr":q.START}
    current=q.census(data,info,[])
    old=q.census(data,info,[],legacy=True)
    assert current["count"]==2 and current["status"]=="ambiguous"
    assert old["count"]==3
    assert all(m["decode"]=="valid" for m in current["matches"])
    assert [m["decode"] for m in old["matches"]]==["valid","invalid_adrp_add","valid"]


def test_scan_bounds_and_alignment():
    exact=bytes.fromhex("08 00 00 90 08 01 00 91 00 01 40 F9 E2 03 13 AA 00 00 00 94 00 00 00 00 08")
    info={"base":0,"addr":q.START}
    assert q.census(b"\0"+exact,info,[])["count"]==0
    assert q.census(b"\0"+exact,info,[],legacy=True)["count"]==1
    assert q.census(exact,{"base":0,"addr":q.START+4},[])["status"]=="start_outside_text"


def test_decode_slot_guard():
    code=struct.pack("<II",0x90000008,0x91000108)
    good={"name":"__DATA","vmaddr":0x1000,"vmsize":0x1000,"initprot":1}
    assert q.decode_slot(code,0,0x1000,[good])["current_slot_guard"]
    assert not q.decode_slot(code,0,0x1000,[])["current_slot_guard"]
    assert q.decode_slot(b"\0"*8,0,0x1000,[])["decode"]=="invalid_adrp_add"
    # ADD x8, x0, #0 is not a valid continuation of ADRP x8.
    mismatched=struct.pack("<II",0x90000008,0x91000008)
    assert q.decode_slot(mismatched,0,0x1000,[good])["decode"]=="invalid_adrp_add"


def test_signature_stays_in_sync_with_source():
    source=(ROOT/"src/osax/arm64_payload.m").read_text()
    assert f'return "{q.PATTERN}";' in source
    assert "return 0x30000;" in source


def test_malformed_macho_rejected():
    with pytest.raises(ValueError):
        q.arm_slices(b"not macho")
    with pytest.raises(ValueError):
        q.arm_slices(b"\xca\xfe\xba\xbe"+struct.pack(">I",999))


def test_minimal_macho_text_census():
    code=bytes.fromhex("08 00 00 90 08 01 00 91 00 01 40 F9 E2 03 13 AA 00 00 00 94 00 00 00 00 08")
    base=0x100000000
    off=q.START
    length=off+len(code)
    header=struct.pack("<8I",0xfeedfacf,q.ARM64,2,2,1,152,0,0)
    segment=struct.pack("<II16sQQQQiiII",0x19,152,b"__TEXT",base,length,0,length,5,5,1,0)
    section=struct.pack("<16s16sQQ8I",b"__text",b"__TEXT",base+off,len(code),off,2,0,0,0,0,0,0)
    image=(header+segment+section).ljust(off,b"\0")+code
    result=q.analyze(image)
    assert result["slices"][0]["current"]["count"]==1
    assert result["slices"][0]["current"]["matches"][0]["decode"]=="valid"
    assert result["slices"][0]["current"]["matches"][0]["image_offset"]==hex(off)
