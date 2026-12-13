"""Shared passive geometry witness for qualification and external diagnostics."""
import math


def layout_geometry_evidence(sid, snapshot, ax, tolerance=1.5):
    """Report intended tile discrepancies separately from inventory convergence.

    Stacked/zoomed arrangements are explicit exemptions, not proof of fit.
    Known minima are lower bounds only; unknown minima never imply feasibility.
    """
    nodes=snapshot.get("nodes",[])
    internal={w["id"]:w for w in snapshot.get("windows",[])}
    targets={}
    exemptions=[]
    def valid_frame(frame):
        return isinstance(frame,(list,tuple)) and len(frame)==4 and all(
            type(v) in (int,float) and math.isfinite(v) for v in frame
        ) and frame[2]>0 and frame[3]>0
    for node in nodes:
        if node.get("sid")!=sid or not node.get("windows"):
            continue
        ids=node["windows"]
        if len(ids)!=1 or node.get("zoom",-1)!=-1:
            exemptions.extend(ids)
            continue
        wid=ids[0]
        area=node.get("raw_area")
        if wid in targets or not valid_frame(area):
            return {"result":"unobservable","reason":"duplicate or missing intended tile geometry"}
        targets[wid]=area
    if set(targets)|set(exemptions)!=set(ax) or set(targets)&set(exemptions):
        return {"result":"unobservable","reason":"intended tile identities incomplete"}
    if exemptions:
        return {"result":"unobservable","reason":"stack or zoom present","exemptions":sorted(exemptions)}
    rows={}
    for wid,target in targets.items():
        actual=ax[wid]["frame"]
        if not valid_frame(actual):
            return {"result":"unobservable","reason":"invalid actual frame"}
        minimum=internal.get(wid,{}).get("learned_minimum")
        known_conflicts=[]
        if isinstance(minimum,(list,tuple)) and len(minimum)==2:
            for axis,value,extent in zip(("width","height"),minimum,target[2:]):
                if isinstance(value,(int,float)) and math.isfinite(value) and value>extent+tolerance:
                    known_conflicts.append(axis)
        rows[str(wid)]={"target":target,"actual":actual,
            "target_delta":max(abs(a-b) for a,b in zip(actual,target)),
            "known_minimum_conflicts":known_conflicts,
            "observed_oversize":[max(0,actual[2]-target[2]),max(0,actual[3]-target[3])],
            "effect":internal.get(wid,{}).get("layout_effect")}
    overlaps=[]
    ids=sorted(targets)
    for i,first in enumerate(ids):
        a=ax[first]["frame"]
        for second in ids[i+1:]:
            b=ax[second]["frame"]
            w=min(a[0]+a[2],b[0]+b[2])-max(a[0],b[0])
            h=min(a[1]+a[3],b[1]+b[3])-max(a[1],b[1])
            if w>tolerance and h>tolerance:
                overlaps.append({"ids":[first,second],"width":w,"height":h,"area":w*h})
    conflicts=any(row["known_minimum_conflicts"] for row in rows.values())
    mismatch=any(row["target_delta"]>tolerance for row in rows.values())
    result="known_minimum_conflict" if conflicts else "overlap" if overlaps else "target_mismatch" if mismatch else "observed_fit"
    return {"result":result,"windows":rows,"overlaps":overlaps,"tolerance_points":tolerance}
