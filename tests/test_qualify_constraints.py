"""No fixture windows. Deterministic helper replies plus a private process adapter."""
from pathlib import Path
import subprocess
import sys

import pytest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
import qualify_constraints as g
sys.path.pop(0)


def control(i,lo,hi):
    size = [521,360]
    row = dict(wid=100+i,revision=i,started_ns=10*i,ended_ns=10*i+1,state="reported",run_loop_ns=0,
               matches_control=True,observed_size=size,fixed_size=size if i==3 else None,
               expected_min=lo,expected_max=hi)
    for j,name in enumerate(("width","height")):
        state = "unpublished" if i==3 else "finite"
        row[name]=dict(minimum=dict(state=state,raw=lo[j]),maximum=dict(state=state,raw=hi[j]),
                       observed_comparison="unknown" if i==3 else "within_reported_bounds")
    return row


@pytest.mark.parametrize("case",["symbols","match","wrong_build","wrong_arch","unsupported","occupied",
    "late_conflict","timeout","signal","partial","failed_exit","order","false_zero","mismatch",
    "out_of_bounds","zero_frame","wrong_state","identity","nonfinite","missing_fixed",
    "deferred","too_early","wrong_mode","missing_delay","visible","unshown","unexpected_visible","no_visibility"])
def test_supervision(case):
    report = dict(os_build="26A434",architecture="arm64")
    caps = dict(report,schema=1,source="SLSWindowIteratorGetConstraints",symbol_present=True,
                dependencies_present=True,abi="unverified",observations=[])
    rows = [control(1,[201,143],[813,541]),control(2,[243,175],[723,612]),control(3,[0,0],[0,0])]
    fixture = dict(caps,observations=rows,abi="fixture_matched")
    visible = case in ("visible","unshown")
    for row in rows:
        row["visible"]=visible
    if case in ("unshown","unexpected_visible"):
        rows[1]["visible"]=not visible
    if case=="no_visibility":
        del rows[0]["visible"]
    deferred = visible or case in ("deferred","too_early","missing_delay")
    if deferred or case=="wrong_mode":
        for row in rows:
            row["run_loop_ns"]=250_000_000
    if case=="too_early":
        rows[1]["run_loop_ns"]=199_999_999
    if case=="missing_delay":
        del rows[0]["run_loop_ns"]
    if case=="unsupported":
        caps["dependencies_present"]=False
    if case=="wrong_arch":
        caps["architecture"]="x86_64"
    if case=="partial":
        rows.pop()
    if case=="order":
        rows[1]["started_ns"]=2
    if case=="false_zero":
        rows[2]["width"]["minimum"]["raw"]=False
    if case=="mismatch":
        rows[0]["width"]["maximum"]["raw"]=812
    if case=="out_of_bounds":
        rows[0]["observed_size"][1]=660
    if case=="zero_frame":
        rows[2]["observed_size"][1]=0
    if case=="wrong_state":
        rows[2]["width"]["minimum"]["state"]="finite"
    if case=="identity":
        rows[0]["wid"]=0
    if case=="nonfinite":
        rows[1]["observed_size"][1]=float("nan")
    if case=="missing_fixed":
        rows[2]["fixed_size"]=None
    calls=[]
    class Pin:
        def run(self,*args,**options):
            calls.append(args)
            assert options["timeout"]==7 and options["limit"]==65536
            if args==("--capabilities",):
                return caps
            mode="--verify-deferred-fixture" if deferred else "--verify-fixture"
            if visible:
                mode="--verify-visible-fixture"
            assert args==(mode,"26A434") and options["failure_report"]
            if case=="timeout":
                raise subprocess.TimeoutExpired(args,7)
            if case=="signal":
                raise subprocess.CalledProcessError(-11,args)
            return int(case=="failed_exit"),fixture
    def check():
        if case=="occupied" or (case=="late_conflict" and len(calls)==2):
            raise RuntimeError
    requested = {"symbols":None,"wrong_build":"wrong"}.get(case,"26A434")
    if case in ("match","symbols","deferred","visible"):
        assert g.supervise(Pin(),report,requested,check,deferred=deferred,visible=visible)==("fixture_matched" if requested else "symbols_only")
    else:
        with pytest.raises((ValueError,RuntimeError,subprocess.SubprocessError)):
            g.supervise(Pin(),report,requested,check,deferred=deferred,visible=visible)
    assert len(calls)==(1 if case in ("symbols","occupied","wrong_arch","wrong_build","unsupported") else 2)
    if case=="failed_exit":
        assert report["fixture_exit"]==1 and report["fixture"]==fixture


@pytest.mark.parametrize("code",[0,1,2])
def test_subprocess_exit_contract(tmp_path,code):
    path=tmp_path/"fixture"
    path.write_text("#!/bin/sh\necho '{\"schema\":1}'\nexit "+str(code)+"\n")
    path.chmod(0o700)
    pin=g.PinnedExecutable(path,g.fingerprint(path))
    if code:
        with pytest.raises(subprocess.CalledProcessError):
            pin.run()
    if code==2:
        with pytest.raises(subprocess.CalledProcessError):
            pin.run(failure_report=True)
    else:
        assert pin.run(failure_report=True)==(code,{"schema":1})


@pytest.mark.parametrize("args",[[],["--after-run-loop"],["--disposable-fixture","26B123"]])
def test_visible_requires_both_gates(tmp_path,args):
    with pytest.raises(SystemExit) as failure:
        g.main(["--directory",str(tmp_path),"--show-controls",*args])
    assert failure.value.code==2 and not list(tmp_path.iterdir())
