import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "Fixtures"))
import importlib.util
import subprocess
import shlex
import re
import os
import tempfile
import textwrap
import shutil
import json
import plistlib

ROOT = Path(__file__).resolve().parents[2]
bash = shutil.which("bash")
if sys.platform == "win32":
    git_bash = Path("C:/Program Files/Git/bin/bash.exe")
    if git_bash.exists():
        bash = str(git_bash)
assert bash, "bash is required for the release gate fixture"
workflow = (ROOT / ".github/workflows/build.yml").read_text(encoding="utf-8")
triggers = workflow.split("\njobs:", 1)[0]
assert re.search(
    r"  push:\n    branches: \[(?:main, develop|'main', 'develop')\]\n    tags: \['v\*'\]",
    triggers,
)
assert re.search(
    r"  pull_request:\n    branches: \[(?:main, develop|'main', 'develop')\]\n  workflow_dispatch:",
    triggers,
)
assert "cancel-in-progress: true" in triggers
build_job, release_job = workflow.split("\n  release:\n", 1)
assert "needs: [build]" in release_job
for name in (
    "Record build source identity",
    "Build Release kext",
    "Build Debug kext",
    "Verify build artifacts",
    "Run host regression test suite",
    "Package kext bundles",
    "Upload Release artifact",
    "Upload Debug artifact",
):
    step = build_job.split("      - name: " + name + "\n", 1)[1].split(
        "\n      - name:", 1
    )[0]
    assert not re.search(r"^        if:", step, re.M), name + " must also run on PRs"
condition = re.search(r"^    if: (.+)$", release_job, re.M).group(1)
for event, ref, expected in (
    ("push", "refs/heads/main", False),
    ("push", "refs/heads/develop", False),
    ("pull_request", "refs/tags/v1.2.2", False),
    ("workflow_dispatch", "refs/tags/v1.2.2", False),
    ("push", "refs/tags/other", False),
    ("push", "refs/tags/v1.2.2", True),
):
    expression = condition.replace("github.event_name", repr(event)).replace(
        "github.ref", repr(ref)
    ).replace("&&", "and")
    assert eval(expression, {"__builtins__": {}, "startsWith": str.startswith}) == expected
assert "fetch-depth: 0" in release_job
assert release_job.index("Verify release ancestry") < release_job.index("Validate release identity")

def release_step(name):
    return release_job.split("      - name: " + name + "\n", 1)[1].split(
        "\n      - name:", 1
    )[0]

ancestry = release_step("Verify release ancestry").split("run: ", 1)[1].strip()
identity_command = release_step("Validate release identity").split("run: ", 1)[1].strip()
assert '--tag "$GITHUB_REF_NAME"' in identity_command
gate = release_job.split("      - name: Check release status\n", 1)[1].split(
    "\n      - name:", 1
)[0]
gate = textwrap.dedent(gate.split("run: |\n", 1)[1])
assert release_job.index("Check release status") < release_job.index(
    "Publish a new version"
)
with tempfile.TemporaryDirectory(prefix="cirrus-release-gate-") as directory:
    tmp = Path(directory)
    output_file = tmp / "output.txt"
    mock_gh = '''gh() {
        test "$1" = api && test "$2" = --include || return 2
        case "${3##*/}" in
          v1.0.0) printf 'HTTP/2.0 200 OK\\n\\n{"draft":false}\\n';;
          v1.1.1) printf 'HTTP/2.0 200 OK\\n\\n{"draft":true}\\n';;
          v2.0.0) printf 'HTTP/2.0 404 Not Found\\n'; return 1;;
          v2.0.1) printf 'HTTP/2 404\\n'; return 1;;
          v3.0.0) printf 'HTTP/2.0 403 Forbidden\\n'; return 1;;
          v4.0.0) printf 'HTTP/2.0 500 Server Error\\n'; return 1;;
          *) return 1;;
        esac
    }\n'''
    test_env = {**os.environ, "GITHUB_OUTPUT": str(output_file), "GITHUB_REPOSITORY": "test/repo"}
    for tag_name, expected_skip in (
        ("v1.0.0", True),
        ("v1.1.1", True),
        ("v2.0.0", False),
        ("v2.0.1", False),
        ("v3.0.0", None),
        ("v4.0.0", None),
        ("v5.0.0", None),
    ):
        output_file.unlink(missing_ok=True)
        result = subprocess.run(
            [bash, "-eu", "-c", mock_gh + gate],
            cwd=tmp,
            env={**test_env, "TAG": tag_name},
            capture_output=True,
            text=True,
        )
        if expected_skip is None:
            assert result.returncode != 0 and not output_file.exists(), result.stdout + result.stderr
            continue
        assert result.returncode == 0, result.stdout + result.stderr
        content = output_file.read_text(encoding="utf-8")
        assert ("skip=true" in content) == expected_skip

    # Execute the workflow's ancestry command on a real diverged Git history.
    def git(*args):
        return subprocess.check_output(["git", "-C", str(tmp), *args], text=True).strip()
    git("init", "-q")
    git("config", "user.email", "release-test@example.invalid")
    git("config", "user.name", "Release fixture")
    git("commit", "--allow-empty", "-qm", "base")
    base = git("rev-parse", "HEAD")
    git("commit", "--allow-empty", "-qm", "main")
    main = git("rev-parse", "HEAD")
    git("update-ref", "refs/remotes/origin/main", main)
    git("checkout", "--detach", "-q", base)
    git("commit", "--allow-empty", "-qm", "outside main")
    outsider = git("rev-parse", "HEAD")
    git("tag", "-am", "annotated release", "v1.0.0", base)
    for commit, allowed in ((base, True), (main, True), (outsider, False), ("missing", False), ("v1.0.0", True)):
        result = subprocess.run([bash, "-eu", "-c", ancestry], cwd=tmp,
                                env={**os.environ, "GITHUB_SHA": commit}, capture_output=True)
        assert (result.returncode == 0) == allowed

    version = plistlib.loads((ROOT / "CirrusAudioFixup/Info.plist").read_bytes())["CFBundleVersion"]
    command = identity_command.replace("python3 Tools/Build/release_metadata.py", shlex.join([
        Path(sys.executable).as_posix(), (ROOT / "Tools/Build/release_metadata.py").as_posix()
    ]))
    for tag, allowed in (("v" + version, True), ("v0.0.0", False)):
        result = subprocess.run([bash, "-eu", "-c", command], cwd=tmp,
                                env={**os.environ, "GITHUB_REF_NAME": tag, "GITHUB_SHA": base},
                                capture_output=True, text=True)
        assert (result.returncode == 0) == allowed, result.stdout + result.stderr
        if allowed:
            metadata = json.loads((tmp / "dist/BUILD_METADATA.json").read_text())
            assert metadata["tag"] == tag and metadata["commit"] == base

publish = release_step("Publish a new version (never overwrite an existing release)")
assert "gh release create" in publish and "--verify-tag" in publish
assert "--clobber" not in release_job and "gh release upload" not in release_job and "gh release edit" not in release_job
assert "xcodebuild -version |" not in workflow, (
    "Do not close Xcode's stdout before it finishes"
)
lipo_commands = [
    shlex.split(line.strip())
    for line in workflow.splitlines()
    if line.strip().startswith("lipo ")
]
assert lipo_commands == [
    ["lipo", "${BUNDLE}/Contents/MacOS/CirrusAudioFixup", "-verify_arch", "x86_64"]
], "lipo input must precede -verify_arch"
spec = importlib.util.spec_from_file_location(
    "release_metadata", ROOT / "Tools/Build/release_metadata.py"
)
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)
with tempfile.TemporaryDirectory(prefix="cirrus-firmware-notices-") as directory:
    notice_root = Path(directory)
    bundle = notice_root / "CirrusAudioFixup.kext"
    resources = bundle / "Contents/Resources"
    resources.mkdir(parents=True)
    sources = (notice_root / "LICENSE.cirrus", notice_root / "docs/firmware/WHENCE.cirrus")
    for source in sources:
        source.parent.mkdir(parents=True, exist_ok=True)
        source.write_bytes(b"notice\r\n" + source.name.encode())
        (resources / source.name).write_bytes(source.read_bytes())
    module.validate_firmware_resources(notice_root, bundle)
    for source in sources:
        packaged = resources / source.name
        for data in (None, source.read_bytes() + b"modified"):
            if data is None:
                packaged.unlink()
            else:
                packaged.write_bytes(data)
            try:
                module.validate_firmware_resources(notice_root, bundle)
            except ValueError:
                pass
            else:
                raise AssertionError("Missing or altered firmware notice accepted")
            packaged.write_bytes(source.read_bytes())
info = {"CFBundleVersion": "1.0.1", "CFBundleShortVersionString": "1.0.1"}
notes = "## [1.0.1] - 2026-10-10\n\nFixes.\n\n## [1.0.0]\nOld notes.\n"
assert module.validate(notes, info, "v1.0.1") == ("1.0.1", "Fixes.")
for text, plist, tag in [
    (notes, info, "v1.0.0"),
    (notes, {**info, "CFBundleVersion": "1.0.0"}, "v1.0.1"),
    ("## [Unreleased]\nPending fixes.\n" + notes, info, "v1.0.1"),
    ("## [Unreleased]\n", info, None),
    (notes + "\n## [1.0.1]\nDuplicate.\n", info, "v1.0.1"),
    ("## [1.0.1]\n\n", info, "v1.0.1"),
    ("## [1.0.1]\n\n### Fixed\n\n", info, "v1.0.1"),
]:
    try:
        module.validate(text, plist, tag)
    except ValueError:
        pass
    else:
        raise AssertionError("Invalid release identity accepted")
subprocess.run(
    [sys.executable, str(ROOT / "Tools/Build/release_metadata.py")], check=True
)
print("PASS tag/version mismatch and pending release rejection")
print("PASS CI lipo verification argument order")
print(
    "PASS PR host/native builds, push/manual artifacts, tag/main-ancestry release gates, existing release protection and API failure rejection"
)
