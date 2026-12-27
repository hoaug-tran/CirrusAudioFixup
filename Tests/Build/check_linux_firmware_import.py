# SPDX-License-Identifier: GPL-2.0-only
"""Exercise pinned Git/WHENCE import, aliases, validation and reproducibility."""

import hashlib
import contextlib
import io
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "Tools/Firmware"))
import import_linux_firmware as importer


def rejects(operation):
    try:
        operation()
    except ValueError:
        return
    raise AssertionError("Invalid input accepted")


for name in ("/absolute", "../escape", "a/../../escape", "C:/file", "a\\b", "a\0b", "a\nb"):
    rejects(lambda: importer.safe_path(name))
assert importer.alias_target("cirrus/version/a", "../payload") == "cirrus/payload"

sections = [
    "Driver: cs35l41 - first\nFile: cirrus/cs35l41-first.bin\nCopyright: first\n"
    "SPDX-License-Identifier: LicenseRef-LICENSE.cirrus\n",
    "Driver: cs35l41 - second\nFile: cirrus/cs35l41-second.bin\nCopyright: second\n"
    "SPDX-License-Identifier: LicenseRef-LICENSE.cirrus\n",
    "Driver: cs35l56 - fixture\nFile: cirrus/cs35l56-first.bin\n"
    "SPDX-License-Identifier: LicenseRef-LICENSE.cirrus\n",
]
whence = ("\n" + "-" * 20 + "\n").join(sections)
parsed, notices = importer.parse_whence(whence)
assert len(parsed) == 3
assert "Copyright: first" in notices["cs35l41"] and "Copyright: second" in notices["cs35l41"]
for license_declaration in (
    "SPDX-License-Identifier: LicenseRef-LICENSE.cirrus AND LicenseRef-Restricted",
    "SPDX-License-Identifier: LicenseRef-LICENSE.cirrus-extra",
    "SPDX-License-Identifier: LicenseRef-LICENSE.cirrus\nSPDX-License-Identifier: LicenseRef-Restricted",
    "Comment: SPDX-License-Identifier: LicenseRef-LICENSE.cirrus",
):
    rejects(lambda: importer.parse_whence(whence.replace(
        "SPDX-License-Identifier: LicenseRef-LICENSE.cirrus", license_declaration, 1
    )))
for declaration in ("File: cirrus/cs35l41-first.bin -> other.bin", "Link: cirrus/cs35l41-first.bin"):
    rejects(lambda: importer.parse_whence(whence.replace("File: cirrus/cs35l41-first.bin", declaration)))

objects = {"cirrus/payload": ("100644", b"small"), "cirrus/link": ("120000", b"payload")}
entries = {"cirrus/chain": {"target": "cirrus/link"}, "cirrus/link": {"target": "cirrus/payload"}}
assert importer.resolve_aliases(entries, objects)["cirrus/chain"] == ("cirrus/payload", b"small")
rejects(lambda: importer.resolve_aliases({"a": {"target": "b"}}, {}))
rejects(lambda: importer.resolve_aliases({"a": {"target": "b"}, "b": {"target": "a"}}, {}))
rejects(lambda: importer.resolve_aliases({"cirrus/link": {"target": "cirrus/wrong"}}, objects))
rejects(lambda: importer.resolve_aliases({"cirrus/payload": {"target": "cirrus/link"}}, objects))

wmfw = b"WMFW" + struct.pack("<IHBB", 40, 0x300, 4, 3) + bytes(28)
coefficient = b"WMDR" + struct.pack("<I", 16) + bytes(8) + struct.pack("<HH4I", 0, 5, 1, 0, 0, 4) + bytes(4)
config = struct.pack("<8I", 0x109A4A35, 1, 32, 1, 0, 0, 16, 14)
for kind, data in (("wmfw", wmfw), ("bin", coefficient), ("bincfg", config)):
    importer.validate_container(data, kind)
    rejects(lambda: importer.validate_container(data[:-1], kind))
    rejects(lambda: importer.validate_container(b"bad!" + data[4:], kind))
rejects(lambda: importer.validate_container(wmfw[:4] + struct.pack("<I", 44) + wmfw[8:], "wmfw"))
rejects(lambda: importer.validate_container(wmfw + struct.pack("<II", 0x11000000, 400), "wmfw"))
# The packed XM region is word-aligned; its first five 24-bit words include
# the HALO ID and version (wmfw.h::wmfw_v3_id_hdr).
packed_identity = bytes.fromhex("00040000000203001a00d60078030b10")
identity_wmfw = wmfw + struct.pack("<II", 0x11000000, len(packed_identity)) + packed_identity
assert importer.halo_identity(identity_wmfw) == (0x1A00D6, 0x030B10)
assert importer.halo_identity(wmfw) is None
rejects(lambda: importer.halo_identity(identity_wmfw + identity_wmfw[40:]))

for family in importer.FAMILIES:
    base = "cirrus/cs35l41-dsp1-spk-prot" if family == "cs35l41" else "cirrus/cs35l56-b0-dsp1-misc"
    channels = ("l0", "r0") if family == "cs35l41" else ("amp1", "amp2")
    shared = f"{base}-12345678-spkid1"
    names = {shared + ".wmfw", *(f"{shared}-{channel}.bin" for channel in channels)}
    selected = importer.select_pair(family, names, "12345678", 1)
    assert selected and selected["wmfw"] == shared + ".wmfw"
    assert not importer.select_pair(family, names, "12345678", 0)
    assert not importer.select_pair(family, names, "12345678", None)
    assert not importer.select_pair(family, names - {f"{shared}-{channels[1]}.bin"}, "12345678", 1)
    assert not importer.select_pair(family, {base + ".wmfw", base + ".bin"}, "12345678", 1)
    # An amp-specific WMFW stops less-specific coefficient lookup. Different
    # channel programs cannot be expressed by the existing paired schema.
    specific = names | {f"{shared}-{channels[0]}.wmfw"}
    assert not importer.select_pair(family, specific, "12345678", 1)
    assert not importer.select_pair(family, names | {shared + "-amp3.bin" if family == "cs35l56" else shared + "-l1.bin"}, "12345678", 1)
    assert not importer.select_pair(family, names | {shared + "-ampl.bin"}, "12345678", 1)
    assert not importer.select_pair(family, names | {shared + "-l1u0.bin"}, "12345678", 1)
    assert importer.resource_identity(family, f"{base}-12345678-spkid255-{channels[0]}.bin") == ("12345678", 255, channels[0], "bin")
    assert importer.resource_identity(family, f"{base}-12345678-spkid256-{channels[0]}.bin") is None
rejects(lambda: importer.generate_family("cs35l41", ([], {}, {}, [])))

with tempfile.TemporaryDirectory(prefix="cirrus-firmware-output-") as directory:
    root = Path(directory)
    outputs = {Path("manifest.json"): "new manifest", Path("generated/new.inc"): "new file", Path("catalog.inc"): "new catalog"}
    originals = {Path("manifest.json"): b"old manifest", Path("catalog.inc"): b"old catalog"}
    for relative, data in originals.items():
        (root / relative).write_bytes(data)

    # Fail every preparation/replacement position, including a newly created
    # output. Earlier source files must retain their complete original bytes.
    for operation in ("write_bytes", "replace"):
        original = Path.write_bytes if operation == "write_bytes" else importer.os.replace
        for fail_at in range(1, len(outputs) + 1):
            calls = [0]

            def failing(*args, **kwargs):
                calls[0] += 1
                if calls[0] == fail_at:
                    raise OSError("injected output failure")
                return original(*args, **kwargs)

            owner = Path if operation == "write_bytes" else importer.os
            with patch.object(owner, operation, failing):
                try:
                    importer.write_outputs(root, outputs)
                except OSError as error:
                    assert str(error) == "injected output failure"
                else:
                    raise AssertionError("Output failure was ignored")
            assert {p.relative_to(root): p.read_bytes() for p in root.rglob("*") if p.is_file()} == originals
            assert not list(root.glob(".firmware-*"))

    original_replace = importer.os.replace
    calls = [0]

    def failed_recovery(*args, **kwargs):
        calls[0] += 1
        if calls[0] >= 2:
            raise OSError("injected persistent failure")
        return original_replace(*args, **kwargs)

    with patch.object(importer.os, "replace", failed_recovery):
        try:
            importer.write_outputs(root, outputs)
        except OSError as error:
            assert "rollback failed" in str(error) and "recovery files retained at" in str(error)
        else:
            raise AssertionError("Rollback failure was ignored")
    recovery = next(root.glob(".firmware-*"))
    assert (recovery / "0.old").read_bytes() == originals[Path("manifest.json")]
    assert (recovery / "2.old").read_bytes() == originals[Path("catalog.inc")]

with tempfile.TemporaryDirectory(prefix="cirrus-linux-firmware-") as directory:
    root = Path(directory)
    checkout = root / "upstream"
    checkout.mkdir()

    def git(*args, **kwargs):
        return subprocess.check_output(["git", "-C", str(checkout), *args], stderr=subprocess.DEVNULL, **kwargs)

    git("init", "-q")
    git("config", "core.symlinks", "false")
    git("config", "core.autocrlf", "false")
    license_bytes = (ROOT / "LICENSE.cirrus").read_bytes().replace(b"\r\n", b"\n")
    (root / "LICENSE.cirrus").write_bytes(license_bytes)
    (checkout / "LICENSES").mkdir()
    (checkout / "LICENSES/LICENSE.cirrus").write_bytes(license_bytes)
    cirrus = checkout / "cirrus"
    cirrus.mkdir()
    sections = []
    for family in importer.FAMILIES:
        base = f"cirrus/{family}-dsp1-spk-prot" if family == "cs35l41" else "cirrus/cs35l56-b0-dsp1-misc"
        left_ch, right_ch = ("l0", "r0") if family == "cs35l41" else ("amp1", "amp2")
        files = {f"{base}-vlv1776.wmfw": wmfw, f"{base}-vlv1776-{left_ch}.bin": coefficient, f"{base}-vlv1776-{right_ch}.bin": coefficient}
        if family == "cs35l41":
            files[f"{base}-vlv1776-{left_ch}.bincfg"] = config
        for name, data in files.items():
            (checkout / name).write_bytes(data)
        section = [f"Driver: {family} - fixture", *(f"File: {n}" for n in files)]
        section += [f"Link: {base}-alias.wmfw -> {Path(base).name}-vlv1776.wmfw",
                    f"Link: {base}-chain.wmfw -> {Path(base).name}-alias.wmfw",
                    "License: Redistributable. See LICENSE.cirrus for details.",
                    "SPDX-License-Identifier: LicenseRef-LICENSE.cirrus"]
        sections.append("\n".join(section))
        path = root / f"CirrusAudioFixup/Devices/Amplifiers/{family.upper()}/Resources/Generated/FirmwareData.inc"
        path.parent.mkdir(parents=True)
        path.write_text("const uint8_t retained[] = {0x00};\nconst FirmwareResource test[] = {};\n")
    (checkout / "WHENCE").write_text("\n--------------------------------------------------------------------------\n".join(sections))
    git("add", ".")
    # Git stores the link type, while Windows checks out its target as plain
    # text. The importer must never treat that placeholder as firmware bytes.
    link_name = "cirrus/cs35l41-dsp1-spk-prot-alias.wmfw"
    link_bytes = b"cs35l41-dsp1-spk-prot-vlv1776.wmfw"
    oid = git("hash-object", "-w", "--stdin", input=link_bytes).decode().strip()
    git("update-index", "--add", "--cacheinfo", f"120000,{oid},{link_name}")
    (checkout / link_name).write_bytes(link_bytes)
    git("-c", "user.name=Fixture", "-c", "user.email=fixture@example.invalid", "-c", "commit.gpgsign=false", "commit", "-qm", "fixture")
    revision = git("rev-parse", "HEAD").decode().strip()
    first, inventory = importer.generate(checkout, revision, root)
    assert importer.generate(checkout, revision, root)[0] == first
    assert inventory["families"]["cs35l41"]["summary"]["unique_blobs"] == 3
    assert inventory["families"]["cs35l41"]["summary"]["aliases"] == 2
    assert "vlv1776" in inventory["families"]["cs35l41"]["systems"]
    pair = next(p for p in inventory["families"]["cs35l41"]["bundles"] if p["system"] == "vlv1776")
    assert pair["tuning_left"] and not pair["tuning_right"]
    assert importer.resource_identity("cs35l41", pair["left"])[1] is None
    rejects(lambda: importer.generate(checkout, "HEAD", root))
    # Dirty bytes and Windows placeholder changes cannot affect a pinned import.
    (checkout / link_name).write_bytes(b"wrong-working-tree-target")
    (checkout / pair["left"]).write_bytes(b"corrupt-working-tree-payload")
    assert importer.generate(checkout, revision, root)[0] == first
    text = (checkout / "WHENCE").read_text()
    rejects(lambda: importer.parse_whence(text.replace("LicenseRef-LICENSE.cirrus", "GPL-2.0")))
    rejects(lambda: importer.parse_whence(text.replace("Driver: cs35l56", "File: " + pair["left"] + "\nDriver: cs35l56")))
    # CLI protects the pinned source database, but permits a review directory.
    for relative, content in first.items():
        target = root / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(content, encoding="utf-8")
    git("-c", "user.name=Fixture", "-c", "user.email=fixture@example.invalid", "-c", "commit.gpgsign=false", "commit", "--allow-empty", "-qm", "new revision")
    updated = git("rev-parse", "HEAD").decode().strip()
    arguments = ["import_linux_firmware.py", "--upstream", str(checkout), "--revision", updated]
    with patch.object(importer, "ROOT", root), patch.object(sys, "argv", arguments), contextlib.redirect_stderr(io.StringIO()):
        try:
            importer.main()
        except SystemExit as error:
            assert error.code == 1
        else:
            raise AssertionError("Revision update overwrote source outputs")
    review = root / "review"
    with patch.object(importer, "ROOT", root), patch.object(sys, "argv", arguments + ["--output-dir", str(review)]), contextlib.redirect_stdout(io.StringIO()):
        importer.main()
    assert json.loads((review / importer.MANIFEST).read_text())["revision"] == updated
    assert json.loads((root / importer.MANIFEST).read_text())["revision"] == revision

manifest = json.loads((ROOT / importer.MANIFEST).read_text())
for family in importer.FAMILIES:
    _, retained = importer.existing_resources(ROOT, family)
    assert retained == manifest["families"][family]["retained"], family
    rows = manifest["families"][family]["files"]
    names = [r["name"] for r in rows]
    assert names == sorted(set(names))
    by_name = {r["name"]: r for r in rows + manifest["excluded"]}
    for row in rows:
        assert row["sha256"] == by_name[row["target"]]["sha256"]
    assert len({r["sha256"] for r in rows}) == manifest["families"][family]["summary"]["unique_blobs"]
assert len(manifest["excluded"]) == len({r["name"] for r in manifest["excluded"]})
assert hashlib.sha256((ROOT / "LICENSE.cirrus").read_bytes().replace(b"\r\n", b"\n")).hexdigest() == manifest["license_sha256"]
sys.path.insert(0, str(ROOT / "Tests/Fixtures"))
from xcode_project import parse_project

project = parse_project((ROOT / "CirrusAudioFixup.xcodeproj/project.pbxproj").read_text())
objects = project["objects"]
packaged = {
    objects[objects[file]["fileRef"]]["path"]
    for phase in objects.values() if phase.get("isa") == "PBXResourcesBuildPhase"
    for file in phase["files"]
}
assert {"LICENSE", "LICENSE.cirrus", "docs/firmware/WHENCE.cirrus"} <= packaged
configurations = objects[objects["CAFE00000040"]["buildConfigurationList"]]["buildConfigurations"]
assert all(objects[key]["buildSettings"]["DEAD_CODE_STRIPPING"] == "NO" for key in configurations), "Complete embedded name tables must survive linking"
print("PASS pinned Git/WHENCE, aliases, malformed inputs, deduplication, deterministic output, retained hashes and output failure recovery")
