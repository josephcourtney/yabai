"""Offline safety and convergence tests; no macOS or GUI actions."""
import sys
from pathlib import Path

import pytest

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"scripts"))
import qualify_interactive as q


def space(**changes):
    return {"index":3,"id":2475,"label":q.SOURCE_LABEL,"type":"bsp",
            "windows":[11],"has-focus":True,**changes}


def window(**changes):
    return {"id":11,"pid":123,"space":3,"title":"yabai-qual-test-base",
            "has-ax-reference":True,"is-floating":False,**changes}


def observation():
    frame=[10.,30.,700.,480.]
    return (space(), {11:window()},
        {"truncated":False,"structural_violations":0,"gesture":False,
         "mission_control":False,"active_space":2475,"revision":100,"epoch":1,
         "windows":[{"id":11,"pid":123,"generation":10011,"eligible":True,
                     "managed_space":2475,"cached_frame":frame}],
         "nodes":[{"sid":2475,"windows":[11]}]},
        {"complete":True,"pid":123,"ax":[{"id":11,"title":"yabai-qual-test-base","frame":frame}],
         "cg":[{"id":11,"frame":frame}]})


def test_space_requires_persistent_identity_and_label():
    assert q.space_for([space()],3,2475,q.SOURCE_LABEL)["id"]==2475
    with pytest.raises(q.Refused,match="identity"):
        q.space_for([space(id=999)],3,2475,q.SOURCE_LABEL)
    with pytest.raises(q.Refused,match="label"):
        q.space_for([space(label="work")],3,2475,q.SOURCE_LABEL)


def test_scope_refuses_foreign_and_offspace():
    assert set(q.scope(space(),[window()],123))=={11}
    with pytest.raises(q.Refused,match="foreign"):
        q.scope(space(),[window(pid=999)],123)
    with pytest.raises(q.Refused,match="outside"):
        q.scope(space(),[window(),window(id=12,space=4)],123)
    with pytest.raises(q.Pending,match="unresolved|not resolved"):
        q.scope(space(),[],123)


def test_scope_tolerates_transient_owned_membership_only():
    with pytest.raises(q.Pending,match="converged"):
        q.scope(space(),[window(),window(id=12)],123)


def test_independent_id_geometry_and_title_success():
    key,result=q.verify_observations(*observation(),1,{11},{11:"test-base"})
    assert key[0][0:2]==(11,10011)
    assert result["leaves"]==[11]
    assert result["geometry_delta"]=={"11":0.}


@pytest.mark.parametrize("change,exception,reason",[
    ("foreign_cg",q.Pending,"identities"),
    ("duplicate_leaf",q.Pending,"leaf"),
    ("stale_title",q.Pending,"title"),
    ("geometry",q.Pending,"geometry"),
    ("truncated",q.Refused,"truncated"),
    ("violation",q.Refused,"violation"),
    ("wrong_space",q.Pending,"managed Space"),
])
def test_no_false_pass(change,exception,reason):
    s,w,d,o=observation()
    if change=="foreign_cg": o["cg"][0]["id"]=99
    if change=="duplicate_leaf": d["nodes"][0]["windows"]=[11,11]
    if change=="stale_title": w[11]["title"]="old"
    if change=="geometry": o["cg"][0]["frame"]=[10.,30.,800.,480.]
    if change=="truncated": d["truncated"]=True
    if change=="violation": d["structural_violations"]=1
    if change=="wrong_space": d["windows"][0]["managed_space"]=99
    with pytest.raises(exception,match=reason):
        q.verify_observations(s,w,d,o,1,{11},{11:"test-base"})


def test_poll_requires_two_consecutive_matching_samples():
    values=iter([1,2,None,2,2])
    t=[0.]
    def read():
        v=next(values)
        if v is None: raise q.Pending("not yet")
        return v,v
    v,stats=q.converge(read,clock=lambda:t[0],sleep=lambda n:t.__setitem__(0,t[0]+n))
    assert v==2 and stats["attempts"]==5


def test_poll_stops_immediately_on_safety_violation():
    def read(): raise q.Refused("foreign window")
    with pytest.raises(q.Refused,match="foreign window"):
        q.converge(read)


def test_poll_has_finite_deadline():
    t=[0.]
    def read(): raise q.Pending("never settles")
    with pytest.raises(q.Refused,match="deadline"):
        q.converge(read,timeout=.5,clock=lambda:t[0],sleep=lambda n:t.__setitem__(0,t[0]+n))


def test_private_fixture_pages_and_distinct_titles(tmp_path):
    profile,pages=q.create_profile(tmp_path,"nonce")
    assert profile.parent==tmp_path
    assert len({p["title"] for p in pages.values()})==5
    assert all(p["url"].startswith("file:///") for p in pages.values())
    assert "user_pref" in (profile/"user.js").read_text()


def test_native_driver_is_guarded_and_bounded():
    c=(ROOT/"scripts/qualification_ui_driver.m").read_text()
    assert "CGPreflightPostEventAccess()" in c
    assert "point_owned(a,pid,wid)" in c
    assert "point_owned(b,pid,wid)" in c
    assert "CGEventPostToPid(pid" in c
    assert "focused(app)==wid" in c
    assert "n>512" in c
    assert "kCGEventLeftMouseUp" in c

def test_poll_cannot_accept_observation_after_deadline():
    t=[0.]
    def read():
        t[0]+=2.
        return 1,1
    with pytest.raises(q.Refused,match="deadline"):
        q.converge(read,timeout=1.,stable=1,clock=lambda:t[0],sleep=lambda n:t.__setitem__(0,t[0]+n))

def nav_spaces():
    return [space(index=1,id=101,display=1,windows=[],label="",type="float",**{"has-focus":True,"is-visible":True}),
            space(index=2,id=102,display=1,windows=[],label="",type="float",**{"has-focus":False,"is-visible":False}),
            space(index=3,id=2475,display=1,windows=[],**{"has-focus":False,"is-visible":False})]


def test_keyboard_route_is_adjacent_and_directional():
    ss=nav_spaces()
    assert q.keyboard_route(ss,ss[2])==[("right",2,102),("right",3,2475)]
    ss[0].update({"has-focus":False,"is-visible":False})
    ss[2].update({"has-focus":True,"is-visible":True})
    assert q.keyboard_route(ss,ss[0])==[("left",2,102),("left",1,101)]
    assert q.keyboard_route(ss,ss[2])==[]


def test_focus_sample_distinguishes_visibility_and_cache():
    ss=nav_spaces()
    ss[0]["is-visible"]=False
    ss[2]["is-visible"]=True
    sample=q.focus_sample(ss,ss[2])
    assert sample["focused"]==[101] and sample["visible_on_display"]==[2475]
    with pytest.raises(q.Pending,match="disagree"):
        q.keyboard_route(ss,ss[2])


def test_keyboard_route_rejects_multidisplay_and_fullscreen():
    ss=nav_spaces()
    ss[1]["display"]=2
    with pytest.raises(q.Refused,match="single display"):
        q.keyboard_route(ss,ss[2])
    ss=nav_spaces()
    ss[1]["is-native-fullscreen"]=True
    with pytest.raises(q.Refused,match="unsupported"):
        q.keyboard_route(ss,ss[2])


def test_keyboard_route_rejects_nonconsecutive_indexes():
    ss=nav_spaces()
    ss[1]["index"]=4
    with pytest.raises(q.Refused,match="nonconsecutive"):
        q.keyboard_route(ss,ss[2])

def test_native_title_failure_distinct_from_cache_failure():
    s,w,d,o=observation()
    o["ax"][0]["title"]="Zen Browser"
    with pytest.raises(q.Pending,match="native fixture window title"):
        q.verify_observations(s,w,d,o,1,{11},{11:"test-base"})
    o["ax"][0]["title"]="yabai-qual-test-base"
    w[11]["title"]="Zen Browser"
    with pytest.raises(q.Pending,match="cached window title.*matching native"):
        q.verify_observations(s,w,d,o,1,{11},{11:"test-base"})


def test_fixture_profile_disables_zen_specific_onboarding(tmp_path):
    profile,_=q.create_profile(tmp_path,"nonce")
    prefs=(profile/"user.js").read_text()
    assert 'user_pref("zen.welcome-screen.seen", true);' in prefs
    assert 'user_pref("browser.aboutwelcome.enabled", false);' in prefs

def test_tab_selection_uses_one_semantic_or_guarded_mouse_stimulus():
    c=(ROOT/"scripts/qualification_ui_driver.m").read_text()
    press=c.split("static bool tab_press(",1)[1].split("static bool mouse(",1)[0]
    assert "AXUIElementCopyActionNames" in press
    assert press.index("*attempted=true")<press.index("AXUIElementPerformAction")
    assert "kAXPressAction" in press
    select=c.split("bool attempted=false;",1)[1].split('isEqualToString:@"close"',1)[0]
    assert "if(!attempted &&" in select
    assert "focused(app)==wid" in select
    assert "point_owned(p,pid,wid)" in select
    assert "CGRectContainsRect(wr,tr)" in c
    assert "hit refused:" in c
    assert "focus refused:" in c

def test_scope_evidence_captures_exact_foreign_member_and_no_foreign_title():
    s=space(windows=[11,12,99],display=1)
    owned=window()
    foreign=window(id=12,pid=456,app="Other",title="private",**{"is-sticky":True})
    unrelated=window(id=13,pid=789)
    evidence=q.scope_evidence(s,[owned,foreign,unrelated],123)
    assert evidence["members"]==[11,12,99]
    assert evidence["foreign_count"]==1
    assert evidence["foreign"][0]["id"]==12
    assert evidence["foreign"][0]["pid"]==456
    assert evidence["foreign"][0]["app"]=="Other"
    assert evidence["foreign"][0]["is-sticky"] is True
    assert "title" not in evidence["foreign"][0]
    assert evidence["unresolved"]==[99]
    assert evidence["owned_count"]==1
    assert not evidence["truncated"]


def test_scope_evidence_bounds_rows_without_losing_counts():
    windows=[window(id=i,pid=456) for i in range(1,201)]
    evidence=q.scope_evidence(space(windows=list(range(1,201))),windows,123)
    assert evidence["foreign_count"]==200
    assert len(evidence["foreign"])==64
    assert len(evidence["members"])==128
    assert evidence["truncated"]


def test_new_window_is_exact_menu_action_without_keyboard_retry():
    c=(ROOT/"scripts/qualification_ui_driver.m").read_text()
    menu=c.split("static bool fixture_file_command(",1)[1].split("static bool key(",1)[0]
    assert 'isEqualToString:@"File"' in menu and 'isEqualToString:@"New Window"' in menu
    assert "matches.count!=1" in menu and "kAXEnabledAttribute" in menu
    assert "focused(app)!=wid" in menu and "AXUIElementCopyActionNames" in menu
    assert menu.count("AXUIElementPerformAction(")==1
    assert "CGEventPost" not in menu
    assert "ok=new_window_menu(pid,app,wid)" in c
    assert "ok=key(pid,45,kCGEventFlagMaskCommand)" not in c


def test_display_focus_does_not_synthesize_desktop_click():
    d=(ROOT/"src/display_manager.c").read_text()
    s=(ROOT/"src/space_manager.c").read_text()
    focus=d.split("bool display_manager_focus_display(",1)[1].split("enum space_op_error display_manager_focus_space",1)[0]
    gesture=s.split("bool space_manager_focus_space_using_gesture(",1)[1].split("enum space_op_error space_manager_focus_space(",1)[0]
    assert "CGPostMouseEvent" not in focus and "CGPostMouseEvent" not in gesture
    assert "return observed;" in focus
    assert "return display_manager_focus_display(new_did, new_sid);" in gesture


def test_drag_and_mouse_fallback_require_independent_system_wide_ax_hit():
    c=(ROOT/"scripts/qualification_ui_driver.m").read_text()
    cg=c.split("static bool point_owned(",1)[1].split("static bool ax_hit_matches(",1)[0]
    ax=c.split("static bool ax_hit_matches(",1)[1].split("static int printjson(",1)[0]
    overlay=c.split("static bool dock_overlay(",1)[1].split("static bool point_owned(",1)[0]
    drag=c.split("static bool drag(",1)[1].split("static int space_step(",1)[0]
    select=c.split("bool attempted=false;",1)[1].split('isEqualToString:@"close"',1)[0]
    assert "layer!=20" in overlay and 'isEqualToString:@"com.apple.dock"' in overlay
    assert "/System/Library/CoreServices/Dock.app/Contents/MacOS/Dock" in overlay
    assert "overlays<8" in cg and "owner==pid && number==wid && layer==0" in cg
    assert "AXUIElementCreateSystemWide()" in ax and "AXUIElementCopyElementAtPosition(system" in ax
    assert "owner!=pid" in ax and "CFEqual(e,target)" in ax and "matched && axid(e)==wid" in ax
    assert "depth<24" in ax
    assert "ax_hit_matches(b,pid,wid,win_element)" in drag
    assert drag.count("ax_hit_matches(a,pid,wid,tab_element)") == 2
    assert drag.rindex("ax_hit_matches(a,pid,wid,tab_element)")<drag.index("press_left(a)")
    press=c.split("static CGEventRef press_left(",1)[1].split("static bool release_left(",1)[0]
    assert press.index("kCGEventLeftMouseUp")<press.index("mouse(kCGEventLeftMouseDown,p)")
    assert drag.index("pointer_at(a)")<drag.index("press_left(a)")
    assert drag.index("pointer_at(b)")<drag.index("release_left(up,last)")
    assert "return " not in drag.split("if(!up) return false;",1)[1].split("release_left(up,last)",1)[0]
    assert "up&&release_left(up,p)" in select
    assert select.count("ax_hit_matches(p,pid,wid,(__bridge AXUIElementRef)tab)") == 2

def test_recovery_witness_matches_exact_fixture_and_periodic_path():
    w={"pid":123,"generation":101,"sid":2475,"suppressed_id":55,
       "recovered_id":55,"suppressed_count":1,"armed_ns":100,
       "suppressed_ns":200,"recovered_ns":1000200}
    assert q.verify_recovery_witness(w,123,101,2475,55,3)["elapsed_ms"]==1
    for args in [(456,101,2475,55,3),(123,102,2475,55,3),
                 (123,101,2476,55,3),(123,101,2475,56,3),(123,101,2475,55,1)]:
        with pytest.raises(q.Refused):
            q.verify_recovery_witness(w,*args)
    for changes in [{"suppressed_count":0},{"recovered_id":56},{"recovered_ns":199},
                    {"recovered_ns":20_000_000_100}]:
        with pytest.raises(q.Refused):
            q.verify_recovery_witness({**w,**changes},123,101,2475,55,3)

def test_new_tab_is_single_exact_menu_action_and_navigation_logs_failures():
    c=(ROOT/"scripts/qualification_ui_driver.m").read_text()
    menu=c.split("static bool fixture_file_command(",1)[1].split("static bool new_window_menu(",1)[0]
    tab=c.split("static bool new_tab_menu(",1)[1].split("static bool tabrole(",1)[0]
    nav=c.split("static bool navigate(",1)[1].split("static bool new_tab_menu(",1)[0]
    assert '[command isEqualToString:@"New Tab"]' in menu
    assert 'isEqualToString:command' in menu
    assert menu.count("AXUIElementPerformAction(")==1
    assert tab.count('fixture_file_command(pid,app,wid,@"New Tab")')==1
    readiness=tab.split("NSArray *old_tabs",1)[0]
    assert readiness.index("strattr(app,kAXRoleAttribute)") < readiness.index("selected_tabs(win,ready_until)")
    assert "attempt<8&&ui_before(ready_until)" in readiness
    assert 'if(!before||[before[@"tabs"] count]) break;' in readiness
    assert "AXUIElementSetAttributeValue" not in readiness and "key(pid," not in readiness
    refused=tab.split("initial semantic tab selection unavailable",1)[1].split("return false;",1)[0]
    assert 'before?"returned":"failed"' in refused
    assert 'if(!interrupted&&front(pid)&&focused(app)==wid) log_chrome(app,win,pid,wid,"BEFORE");' in refused
    assert "observed&&observed!=wid" in tab and "i<12" in tab
    assert "ok=new_tab_menu(pid,app,win,wid," in c
    assert "tabs.count==old_tabs.count+1" in tab
    assert "!contains_ax(old_tabs,selected[0])" in tab
    assert "old_tabs_preserved(old_tabs,titles,tabs)" in tab
    assert "same_ax(selected[0],previous)" in tab
    assert tab.index("deferred search overlay verified")<tab.index("submitted=navigate(pid,app,wid,url,field)")
    assert tab.index("submitted=navigate(pid,app,wid,url,field)")<tab.index("distinct newly selected tab verified after URL")
    assert c.count("key(pid,17,kCGEventFlagMaskCommand)")==1
    assert "if(!existing_field&&!key(pid,37,kCGEventFlagMaskCommand))" in nav
    assert "if(existing_field&&!same_ax(existing_field,current)) return false;" in nav
    assert nav.index("!same_ax(candidate,current)") < nav.index("since=now;")
    assert nav.index("now-since>=250000000ULL") < nav.index("CGEventKeyboardSetUnicodeString")
    assert nav.count("key(pid,37,kCGEventFlagMaskCommand)")==1
    assert "overlay value not empty; input withheld" in tab
    assert "post-submit tab preservation/selection not witnessed" in tab
    assert "focused(app)!=wid" in nav and "focus changed during URL input" in nav
    assert "Return submitted" in nav
    assert "same_ax(field,focused_chrome_field(app,pid,wid))" in nav
    assert nav.index("exact fixture URL verified")<nav.index("key(pid,36,0)")
    assert "Return withheld" in nav

def test_layout_geometry_separates_independent_agreement_from_fit():
    snap={"nodes":[{"sid":2475,"windows":[11],"raw_area":[0,31,420,495],"zoom":-1},
                   {"sid":2475,"windows":[12],"raw_area":[420,31,420,495],"zoom":-1}],
          "windows":[{"id":11,"learned_minimum":[0,0]},{"id":12,"learned_minimum":[0,0]}]}
    ax={11:{"frame":[0,31,500,495]},12:{"frame":[420,31,500,495]}}
    evidence=q.layout_geometry_evidence(2475,snap,ax)
    assert evidence["result"]=="overlap"
    assert evidence["overlaps"]==[{"ids":[11,12],"width":80,"height":495,"area":39600}]
    assert evidence["windows"]["11"]["target_delta"]==80
    snap["windows"][0]["learned_minimum"]=[500,0]
    assert q.layout_geometry_evidence(2475,snap,ax)["result"]=="known_minimum_conflict"
    snap["windows"][0]["learned_minimum"]=[0,0]
    ax[11]["frame"]=[0,31,420,495]
    ax[12]["frame"]=[420,31,420,495]
    assert q.layout_geometry_evidence(2475,snap,ax)["result"]=="observed_fit"
    ax[12]["frame"]=[421,31,419,470]
    assert q.layout_geometry_evidence(2475,snap,ax)["result"]=="target_mismatch"
    snap["nodes"][0]["zoom"]=1
    assert q.layout_geometry_evidence(2475,snap,ax)["result"]=="unobservable"

def test_layout_geometry_missing_area_is_unobservable():
    assert q.layout_geometry_evidence(2475,{"nodes":[{"sid":2475,"windows":[11]}]},
                                      {11:{"frame":[0,0,10,10]}})["result"]=="unobservable"

def test_navigation_requires_exact_chrome_ancestry_and_bounded_tab_observation():
    c=(ROOT/"scripts/qualification_ui_driver.m").read_text()
    field=c.split("static id focused_chrome_field(",1)[1].split("static bool same_ax(",1)[0]
    tabs=c.split("static NSDictionary *selected_tabs(",1)[1].split("static bool contains_ax(",1)[0]
    assert "owner!=pid" in field and "axid(e)==wid" in field and 'isEqualToString:@"AXWebArea"' in field
    assert "i<24" in field
    assert "kAXSelectedAttribute" in tabs and "kAXValueAttribute" in tabs
    assert "++n>512" in tabs and "ui_before(deadline)" in tabs
    assert "depth>=18" in tabs and "todo.count+children.count>1024" in tabs

def test_action_preflight_retry_is_read_only_and_narrow():
    import subprocess
    def result(code,err="",out=""):
        return subprocess.CompletedProcess([],code,stdout=out,stderr=err)
    calls=[]
    def execute(argv,**kwargs):
        calls.append(argv)
        return result(75,"AX window inventory error=-25204\n")
    with pytest.raises(q.Pending,match="temporarily unavailable"):
        q.inspect_before_action(123,execute=execute)
    assert calls==[[str(q.DRIVER),"inspect","123"]]
    for code,err in [(1,"AX window inventory exceeds cap"),(75,"other failure"),(1,"AX window inventory error=-25204")]:
        with pytest.raises(q.Refused):
            q.inspect_before_action(123,execute=lambda *a,**kw:result(code,err))
    def timeout(*a,**kw):
        raise subprocess.TimeoutExpired("inspect",2)
    with pytest.raises(q.Pending,match="timed out"):
        q.inspect_before_action(123,execute=timeout)
    assert q.inspect_before_action(123,execute=lambda *a,**kw:result(0,out='{"pid":123}'))=={"pid":123}

def test_action_preflight_requires_exact_inventory():
    ws={11:window()}
    native={"pid":123,"complete":True,"ax":[{"id":11}],"cg":[{"id":11}]}
    assert q.verify_action_inventory(native,ws,123,11)[0]==(11,)
    with pytest.raises(q.Pending,match="incomplete"):
        q.verify_action_inventory({**native,"complete":False},ws,123,11)
    with pytest.raises(q.Pending,match="incomplete"):
        q.verify_action_inventory({**native,"ax":[]},ws,123,11)
    with pytest.raises(q.Refused,match="unexpected"):
        q.verify_action_inventory({**native,"ax":[{"id":11},{"id":12}]},ws,123,11)
    with pytest.raises(q.Refused,match="duplicate"):
        q.verify_action_inventory({**native,"ax":[{"id":11},{"id":11}]},ws,123,11)
    with pytest.raises(q.Refused,match="PID"):
        q.verify_action_inventory({**native,"pid":456},ws,123,11)


def test_deferred_zen_overlay_requires_observed_semantics_and_scope():
    c=(ROOT/"scripts/qualification_ui_driver.m").read_text()
    overlay=c.split("static id new_tab_overlay(",1)[1].split("static bool old_tabs_preserved(",1)[0]
    preserved=c.split("static bool old_tabs_preserved(",1)[1].split("static bool new_tab_menu(",1)[0]
    for required in ("focused_chrome_field", "same_ax(field,prior)", "AXComboBox",
                     "Search...", "CGRectContainsRect", "AXToolbar", "Navigation", "AXList",
                     'snapshot[@"complete"]'):
        assert required in overlay
    assert "contains_ax(tabs,old)" in preserved
    assert "kAXTitleAttribute" in preserved
    runner=(ROOT/"scripts/qualify_interactive.py").read_text()
    assert '"CHROME_FINAL "' in runner


def test_navigation_refusal_records_predicates_without_raw_value_or_return():
    source=(ROOT/"scripts/qualification_ui_driver.m").read_text()
    witness=source.split("static void navigation_witness(",1)[1].split("static bool navigate(",1)[0]
    for key in ("same_ax_identity","ax_value_status","value_is_string","matching_prefix_length",
                "matching_suffix_length","exact_value","previous_exact_verification"):
        assert '@"'+key+'"' in witness
    assert '@"value":' not in witness
    nav=source.split("static bool navigate(",1)[1].split("static NSDictionary *selected_tabs(",1)[0]
    assert nav.index("Return withheld")<nav.index("navigation_witness(app,pid,wid,field,url,value_verified)")<nav.index("key(pid,36,0)")
    for runner in ("qualify_interactive.py","qualify_zen_fixture.py"):
        assert "navigation_witnesses" in (ROOT/"scripts"/runner).read_text()
    assert "ordinary_admission_before_navigation" in (ROOT/"scripts/qualify_interactive.py").read_text()


@pytest.mark.parametrize("flags", [[], ["--disable-split-drop"]])
def test_zen_split_drop_is_profile_only_and_recorded(tmp_path, flags):
    import argparse
    import json

    parser=argparse.ArgumentParser()
    q.add_zen_options(parser)
    args=parser.parse_args(flags)
    report={}
    profile,_=q.create_profile(tmp_path,"nonce",disable_split_drop=args.disable_split_drop,report=report)
    policy=report["fixture_profile_policy"]
    key="zen.splitView.enable-tab-drop"
    if flags:
        assert policy[key] is False
    else:
        assert key not in policy
    assert "browser.tabs.allowTabDetach" not in policy
    assert (profile/"user.js").read_text().splitlines()==[
        f"user_pref({json.dumps(k)}, {json.dumps(v)});" for k,v in policy.items()]
