"""Pure checks for signed-binary qualification provenance."""
import importlib.util
from pathlib import Path

import pytest


SCRIPT = Path(__file__).resolve().parents[1] / "scripts" / "qualification_build_stamp.py"
SPEC = importlib.util.spec_from_file_location("qualification_build_stamp", SCRIPT)
assert SPEC is not None and SPEC.loader is not None
module = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(module)


@pytest.fixture
def signed_build():
    return module.build_record("abcdef", "012345", False)


def test_clean_matching_record(signed_build):
    assert module.record_issues(signed_build, "abcdef", "012345", False) == []


@pytest.mark.parametrize(("head", "hash_value", "expected"), [
    ("newhead", "012345", "binary stamp does not match checked-out HEAD"),
    ("abcdef", "otherhash", "signed binary hash does not match build stamp"),
])
def test_rejects_revision_or_binary_mismatch(signed_build, head, hash_value, expected):
    assert expected in module.record_issues(signed_build, head, hash_value, False)


def test_reject_dirty_build_and_worktree(signed_build):
    assert module.record_issues(
        module.build_record("abcdef", "012345", True), "abcdef", "012345", False
    )
    assert "tracked files have changed since checkout" in module.record_issues(
        signed_build, "abcdef", "012345", True
    )


@pytest.mark.parametrize("record", [None, {}])
def test_rejects_missing_or_malformed_stamp(record):
    assert module.record_issues(record, "abcdef", "012345", False)


def test_build_recipe_and_preflight_enforce_stamp():
    root = SCRIPT.parents[1]
    justfile = (root / "justfile").read_text()
    build_recipe = justfile.split("\nbuild:\n", 1)[1].split("\n\n", 1)[0]
    assert "qualification_build_stamp.py write" in build_recipe
    assert build_recipe.index("codesign --verify") < build_recipe.index(
        "qualification_build_stamp.py write"
    )
    preflight = (root / "scripts" / "qualify_runtime.py").read_text()
    assert '"qualification_build_stamp.py"' in preflight
    assert '"verify", check=False' in preflight


@pytest.fixture
def suite_build(tmp_path, monkeypatch):
    folder = tmp_path / "bin"
    folder.mkdir()
    daemon = folder / "yabai"
    daemon.write_bytes(b"daemon")
    daemon.chmod(0o700)
    (folder / module.STAMP.name).write_text(module.json.dumps(
        module.build_record("abc", module.fingerprint(daemon), False)))
    monkeypatch.setattr(module, "ROOT", tmp_path)
    monkeypatch.setattr(module, "git", lambda cmd, *_: "abc" if cmd == "rev-parse" else "")
    calls = []

    def run(argv, **options):
        assert options["check"] and 0 < options["timeout"] <= 180
        calls.append(argv)
        if argv[0] == "just":
            (folder / module.FIXTURE.parent).mkdir(parents=True)
            for name in (*module.HELPERS, module.FIXTURE):
                (folder / name).write_bytes(str(name).encode())
                (folder / name).chmod(0o700)
        else:
            assert argv[:3] == ["/usr/bin/codesign", "--verify", "--strict"]

    monkeypatch.setattr(module.subprocess, "run", run)
    return folder, calls


def test_suite_signed_paths_and_private_record(suite_build):
    folder, calls = suite_build
    module.suite(True)
    assert calls[0][1:] == ["build-diagnostic-observer", "build-qualification-helpers", "build-float-fixture"]
    assert [Path(args[-1]).name for args in calls[1:]] == ["yabai", *module.HELPERS, str(module.APP)]
    assert (folder / module.SUITE).stat().st_mode & 0o777 == 0o600
    module.suite(False)
    assert calls[1:6] == calls[6:]
    with pytest.raises(ValueError, match="existing"):
        module.suite(True)


@pytest.mark.parametrize("change", ["bytes", "link", "writable", "manifest", "daemon", "platform"])
def test_suite_drift(suite_build, monkeypatch, change):
    folder, _ = suite_build
    module.suite(True)
    helper = folder / module.HELPERS[0]
    if change == "bytes":
        helper.write_bytes(b"replacement")
    elif change == "link":
        original = helper.rename(folder / "old")
        helper.symlink_to(original)
    elif change == "writable":
        helper.chmod(0o777)
    elif change == "manifest":
        (folder / module.SUITE).write_text("{}")
    elif change == "daemon":
        (folder / "yabai").write_bytes(b"changed")
    else:
        monkeypatch.setattr(module.platform, "machine", lambda: "different")
    with pytest.raises(ValueError):
        module.suite(False)


@pytest.mark.parametrize("failure", ["dirty", "drift", "timeout", "signature", "stale"])
def test_suite_no_stamp_on_failure(suite_build, monkeypatch, failure):
    folder, calls = suite_build
    run = module.subprocess.run

    def fail(argv, **options):
        if failure == "timeout":
            raise module.subprocess.TimeoutExpired(argv, 180)
        if failure == "signature" and argv[0] != "just":
            raise module.subprocess.CalledProcessError(1, argv)
        run(argv, **options)

    monkeypatch.setattr(module.subprocess, "run", fail)
    if failure == "dirty":
        monkeypatch.setattr(module, "git", lambda *_: "?? untracked")
    elif failure == "drift":
        revisions = iter(["abc", "def"])
        monkeypatch.setattr(module, "clean_revision", lambda: next(revisions))
    elif failure == "stale":
        (folder / module.APP).symlink_to(folder / "missing")
    with pytest.raises((ValueError, module.subprocess.SubprocessError)):
        module.suite(True)
    assert not (folder / module.SUITE).exists()
    if failure in ("dirty", "stale"):
        assert not calls
