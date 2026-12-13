"""Pure process-detection checks; no macOS desktop required."""
import importlib.util
from pathlib import Path

import pytest


SCRIPT = Path(__file__).resolve().parents[1] / "scripts" / "qualify_runtime.py"
SPEC = importlib.util.spec_from_file_location("qualify_runtime", SCRIPT)
assert SPEC is not None and SPEC.loader is not None
module = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(module)


@pytest.mark.parametrize("command_line", [
    "/Users/example/.local/bin/scroot menubar",
    "/usr/bin/python3 -m scroot menubar",
    "python /tmp/mund/packages/scroot/src/scroot/worker.py",
    "launchagent org.mund.scroot.menubar",
    "scroot",
])
def test_recognizes_live_scroot_processes(command_line):
    assert module.scroot_process(command_line)


@pytest.mark.parametrize("command_line", [
    "/opt/homebrew/bin/yabai --verbose",
    "/usr/bin/python3 scripts/qualify_runtime.py running",
    "/Applications/kitty.app/Contents/MacOS/kitty",
    "/usr/bin/python3 scripts/qualify_runtime.py --ref origin/integration/test",
    "/usr/bin/python3 /tmp/scrooter.py",
])
def test_does_not_match_unrelated_tools(command_line):
    assert not module.scroot_process(command_line)


@pytest.mark.parametrize("options,expected", [
    ({},{}), ({"recovery":True},{"YABAI_QUAL_RECOVERY":"1"}),
    ({"registration":True},{"YABAI_QUAL_REGISTRATION":"1"})])
def test_scoped_child_environment(monkeypatch, options, expected):
    monkeypatch.setenv("YABAI_QUAL_RECOVERY","1")
    monkeypatch.setenv("YABAI_QUAL_REGISTRATION","1")
    monkeypatch.setenv("YABAI_QUAL_NO_PROMPT","0")
    monkeypatch.setenv("YABAI_QUAL_FUTURE_FLAG","1")
    monkeypatch.setenv("KEEP_THIS","ok")
    original = dict(module.os.environ)
    env = module.qualification_environment(**options)
    assert {k:v for k,v in env.items() if k.startswith("YABAI_QUAL_")} == {
        "YABAI_QUAL_NO_PROMPT":"1", **expected}
    assert env["KEEP_THIS"] == "ok" and dict(module.os.environ) == original
    with pytest.raises(ValueError):
        module.qualification_environment(recovery=True,registration=True)
    with pytest.raises(ValueError):
        module.qualification_environment(registration="false")


@pytest.mark.parametrize("case", [
    "ready", "unverified", "wrong_ref", "denied", "ambiguous", "timeout", "borders",
    "inventory_failed", "inventory_malformed", "inventory_empty", "existing"])
def test_preflight_fails_closed_without_prompt_or_service_control(monkeypatch, tmp_path, case, capsys):
    from subprocess import CompletedProcess, TimeoutExpired
    candidate = tmp_path/"candidate"
    candidate.touch(mode=0o700)
    monkeypatch.setattr(module,"CANDIDATE",candidate)
    monkeypatch.setattr(module.sys,"platform","darwin")
    monkeypatch.setattr(module.sys,"argv",["runtime","preflight","--ref","requested"])
    monkeypatch.setattr(module,"find_scroot",lambda:[])
    monkeypatch.setattr(module,"yabai_pids",lambda:[8] if case=="existing" else [])
    monkeypatch.setattr(module,"window_error_count",lambda:"0")
    calls=[]
    def command(*args,**kw):
        calls.append(args)
        def result(code, text):
            return CompletedProcess(args,code,stdout=text,stderr="")
        if args[0]=="git":
            return result(0, "other" if args[-1]=="requested" and case=="wrong_ref" else "head")
        if args[-1]=="verify":
            return result(int(case=="unverified"), "verified")
        if args==(str(candidate),"--version"):
            return result(0,"synthetic")
        if args==(str(candidate),"--qualification-ax-check"):
            assert kw=={"timeout":5,"check":False}
            if case=="timeout":
                raise TimeoutExpired(args,5)
            return result(int(case=="denied"), "trusted extra" if case=="ambiguous" else "trusted\n")
        if args==("pgrep","-x","borders"):
            return result(*{"borders":(0,"5\n"),"inventory_failed":(2,""),
                            "inventory_malformed":(0,"oops"),"inventory_empty":(0,"")}.get(case,(1,"")))
        pytest.fail(f"unapproved command {args}")
    monkeypatch.setattr(module,"command",command)
    assert module.main()==int(case!="ready")
    out=capsys.readouterr()
    assert ("PASS: preflight" in out.out)==(case=="ready")
    probes=[a[-1] for a in calls if a[0]==str(candidate)]
    assert probes==([] if case in ("unverified","wrong_ref") else ["--version","--qualification-ax-check"])
