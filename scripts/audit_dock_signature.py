#!/usr/bin/env python3
"""Read-only Dock signature census. Never loads, injects or executes Dock code."""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
import sys

DOCK = Path("/System/Library/CoreServices/Dock.app/Contents/MacOS/Dock")
PATTERN = "?8 ?? ?? ?? 08 ?? ?? 91 00 01 40 F9 E2 03 13 AA ?? ?? ?? 94 ?? ?? ?? ?? 08"
START = 0x30000
LIMIT = 0x1286A0
ARM64 = 0x0100000C
MAX_FILE = 128 * 1024 * 1024
CAP = 64


def arm_slices(data):
    magic = data[:4]
    if magic == b"\xcf\xfa\xed\xfe":
        return [(0, len(data))]
    formats = {
        b"\xca\xfe\xba\xbe": (">", False), b"\xbe\xba\xfe\xca": ("<", False),
        b"\xca\xfe\xba\xbf": (">", True), b"\xbf\xba\xfe\xca": ("<", True),
    }
    if magic not in formats:
        raise ValueError("not a supported Mach-O or universal binary")
    endian, wide = formats[magic]
    n, = struct.unpack_from(endian+"I", data, 4)
    size = 32 if wide else 20
    if not 0 < n <= 32 or 8+n*size > len(data):
        raise ValueError("invalid universal slice table")
    result = []
    for i in range(n):
        cpu, _, offset, length, *_ = struct.unpack_from(
            endian+("IIQQII" if wide else "IIIII"), data, 8+i*size)
        if not length or offset < 8+n*size or offset+length > len(data):
            raise ValueError("invalid universal slice bounds")
        if cpu == ARM64:
            result.append((offset, length))
    if not result:
        raise ValueError("no ARM64 slice")
    return result


def sections(data):
    magic,cpu,subtype,filetype,ncmds,cmdsize,_,_ = struct.unpack_from("<8I", data)
    if magic != 0xfeedfacf or cpu != ARM64 or filetype != 2:
        raise ValueError("expected ARM64 MH_EXECUTE")
    end = 32+cmdsize
    if end > len(data) or ncmds > 4096:
        raise ValueError("invalid load command bounds")
    pos=32
    segments=[]
    texts=[]
    for _ in range(ncmds):
        if pos+8 > end:
            raise ValueError("truncated load command")
        command,size=struct.unpack_from("<II",data,pos)
        if size<8 or pos+size>end:
            raise ValueError("invalid load command length")
        if command==0x19:
            if size<72:
                raise ValueError("truncated segment")
            _,_,name,vmaddr,vmsize,fileoff,filesize,_,initprot,nsects,_=struct.unpack_from("<II16sQQQQiiII",data,pos)
            name=name.rstrip(b"\0").decode("ascii")
            if nsects>4096 or 72+80*nsects>size or fileoff+filesize>len(data):
                raise ValueError("invalid segment bounds")
            segments.append(dict(name=name,vmaddr=vmaddr,vmsize=vmsize,fileoff=fileoff,
                                 filesize=filesize,initprot=initprot))
            for j in range(nsects):
                section,seg,addr,length,offset,*_=struct.unpack_from("<16s16sQQ8I",data,pos+72+80*j)
                if section.rstrip(b"\0")==b"__text" and seg.rstrip(b"\0")==b"__TEXT" and name=="__TEXT":
                    if not length or addr<vmaddr or addr+length>vmaddr+vmsize or offset<fileoff or offset+length>fileoff+filesize or initprot&5!=5:
                        raise ValueError("invalid executable text section")
                    texts.append(dict(addr=addr,length=length,offset=offset,base=vmaddr))
        pos+=size
    if pos!=end or len(texts)!=1:
        raise ValueError("missing or ambiguous executable text section")
    return subtype,texts[0],segments


def regex_pattern(pattern, legacy=False):
    # The old scanner treated any token beginning with '?' as a byte wildcard.
    chunks=[]
    for token in pattern.split():
        if not re.fullmatch("[0-9a-fA-F?]{2}",token):
            raise ValueError("invalid pattern")
        if legacy and token.startswith("?"):
            token="??"
        values=[v for v in range(256) if all(c=="?" or c.lower()==f"{v:02x}"[i] for i,c in enumerate(token))]
        if len(values)==256:
            chunks.append(b".")
        elif len(values)==1:
            chunks.append(re.escape(bytes(values)))
        else:
            chunks.append(b"["+b"".join(re.escape(bytes([v])) for v in values)+b"]")
    if not chunks:
        raise ValueError("empty pattern")
    return re.compile(b"(?="+b"".join(chunks)+b")",re.DOTALL)


def decode_slot(text, offset, address, segments):
    if offset+8>len(text) or address%4:
        return {"decode":"not_aligned_or_truncated"}
    adrp,add=struct.unpack_from("<II",text,offset)
    if adrp&0x9f000000!=0x90000000 or add&0xff800000!=0x91000000 or adrp&31!=(add>>5)&31 or adrp&31!=add&31:
        return {"decode":"invalid_adrp_add"}
    imm=((adrp>>5)&0x7ffff)<<2 | ((adrp>>29)&3)
    pages=imm-0x200000 if imm&0x100000 else imm
    slot=(address&~4095)+pages*4096+(((add>>10)&0xfff)<<(12 if add&(1<<22) else 0))
    mapped=[s for s in segments if s["vmaddr"]<=slot and slot+8<=s["vmaddr"]+s["vmsize"]]
    accepted=slot>0 and slot%8==0 and any(s["name"] in ("__DATA","__DATA_CONST","__AUTH","__AUTH_CONST") and s["initprot"]&1 for s in mapped)
    return {"decode":"valid","slot_vmaddr":hex(slot),"mapped_segments":[s["name"] for s in mapped],
            "current_slot_guard":bool(accepted)}


def census(text, info, segments, *, legacy=False, entire=False):
    base,addr=info["base"],info["addr"]
    start=addr if entire else base+START
    end=addr+len(text) if entire else min(addr+len(text),start+LIMIT)
    if start<addr or start>=end:
        return {"status":"start_outside_text","count":0,"matches":[]}
    pattern=regex_pattern(PATTERN,legacy=legacy)
    begin=start-addr
    # No lookahead may cross the admitted current scan range. The historical
    # comparison is also bounded by executable text (never arbitrary memory).
    window=text[begin:end-addr]
    count=0
    candidates=[]
    for m in pattern.finditer(window):
        offset=begin+m.start()
        address=addr+offset
        if not legacy and address%4:
            continue
        count+=1
        if len(candidates)<CAP:
            candidates.append({"image_offset":hex(address-base),"vmaddr":hex(address),
                               **decode_slot(text,offset,address,segments)})
    return {"status":"unique" if count==1 else "ambiguous" if count else "no_match",
            "count":count,"matches":candidates,"truncated":count>CAP,
            "range_image_offsets":[hex(start-base),hex(end-base)]}


def analyze(data):
    results=[]
    for offset,length in arm_slices(data):
        image=data[offset:offset+length]
        subtype,info,segments=sections(image)
        text=image[info["offset"]:info["offset"]+info["length"]]
        results.append({"slice_file_offset":offset,"cpu_subtype":hex(subtype),
                        "slice_sha256":hashlib.sha256(image).hexdigest(),
                        "text":{k:hex(v) for k,v in info.items()},
                        "current":census(text,info,segments),
                        "legacy_bounded":census(text,info,segments,legacy=True),
                        "full_text_diagnostic":census(text,info,segments,entire=True)})
    return {"schema":1,"binary_sha256":hashlib.sha256(data).hexdigest(),
            "pattern":PATTERN,"scan_start":hex(START),"scan_limit":hex(LIMIT),"slices":results,
            "limitations":["File-backed observations only, not loaded image or live object identity.",
                           "Legacy comparison bounded to executable text; no first-match selection.",
                           "Full-text results are diagnostic only; no admission rule is relaxed."]}


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--dock",type=Path,default=DOCK)
    a=p.parse_args()
    try:
        if not 0<a.dock.stat().st_size<=MAX_FILE:
            raise ValueError("Dock binary outside size bound")
        with a.dock.open("rb") as f:
            data=f.read(MAX_FILE+1)
        if len(data)>MAX_FILE:
            raise ValueError("Dock binary exceeds size bound")
        result=analyze(data)
        result["path"]=str(a.dock)
        if sys.platform=="darwin":
            result["os_build"]=subprocess.run(["sw_vers","-buildVersion"],capture_output=True,text=True,check=True,timeout=5).stdout.strip()
        print(json.dumps(result,indent=2,sort_keys=True))
        return 0
    except (OSError,ValueError,struct.error,subprocess.SubprocessError) as exc:
        print(f"FAIL: {exc}",file=sys.stderr)
        return 1


if __name__=="__main__":
    raise SystemExit(main())
