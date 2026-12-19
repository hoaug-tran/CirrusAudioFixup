"""Import a pinned linux-firmware Git tree without changing board authorization.

WHENCE owns file membership, aliases and licensing. Git objects own payload bytes
and symlink types, including on Windows checkouts with core.symlinks=false.
"""

import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import posixpath
import re
import shutil
import struct
import subprocess
import tempfile

from import_firmware import format_c_array, resource_entries, validate_bin, validate_bincfg, validate_wmfw

ROOT = Path(__file__).resolve().parents[2]
FAMILIES = ("cs35l41", "cs35l56")
UPSTREAM = "https://gitlab.com/kernel-firmware/linux-firmware"
MANIFEST = Path("docs/firmware/linux_firmware.json")
SELECTION_REVISION = "b6a9fa34ce4187cb69d3c588a4bbffc31ce5db8f"


def safe_path(name):
    if not name or len(name) > 255 or not re.fullmatch(r"[A-Za-z0-9_./+-]+", name) or name.startswith("/"):
        raise ValueError(f"Invalid firmware path: {name!r}")
    normalized = posixpath.normpath(name)
    if normalized == ".." or normalized.startswith("../") or normalized == ".":
        raise ValueError(f"Firmware path escapes repository: {name!r}")
    return normalized


def alias_target(name, target):
    return safe_path(posixpath.join(posixpath.dirname(name), target)) if not target.startswith("/") else safe_path(target)


def parse_whence(text):
    text = text.replace("\r\n", "\n")
    entries, notices = {}, {}
    for section in re.split(r"\n-{10,}\n", text):
        match = re.search(r"^Driver: (cs35l41|cs35l56) -", section, re.M)
        if not match:
            continue
        family = match[1]
        licenses = re.findall(r"^SPDX-License-Identifier: (.*)$", section, re.M)
        if licenses != ["LicenseRef-LICENSE.cirrus"]:
            raise ValueError(f"Unreviewed firmware license for {family}")
        notices[family] = notices.get(family, "") + section.strip() + "\n"
        for kind, name, target in re.findall(r"^(File|Link): (.+?)(?: -> (.+))?$", section, re.M):
            if (kind == "Link") != bool(target):
                raise ValueError(f"Malformed WHENCE {kind} declaration: {name}")
            name = safe_path(name)
            value = {"family": family, "target": alias_target(name, target) if kind == "Link" else None}
            if name in entries:
                raise ValueError(f"Conflicting or duplicate WHENCE name: {name}")
            entries[name] = value
    if set(notices) != set(FAMILIES):
        raise ValueError("Missing firmware WHENCE sections")
    return entries, notices


def resolve_aliases(entries, objects):
    resolved, active = {}, set()

    def resolve(name):
        if name in resolved:
            return resolved[name]
        if name in active:
            raise ValueError(f"Firmware alias cycle at {name}")
        active.add(name)
        entry = entries.get(name)
        obj = objects.get(name)
        if entry is None and obj is None:
            raise ValueError(f"Missing firmware alias target: {name}")
        target = entry["target"] if entry else None
        if obj and obj[0] == "120000":
            git_target = alias_target(name, obj[1].decode("utf-8"))
            if target and target != git_target:
                raise ValueError(f"Git/WHENCE symlink conflict: {name}")
            target = git_target
        if target:
            if obj and obj[0] != "120000":
                raise ValueError(f"WHENCE alias shadows regular Git file: {name}")
            result = resolve(target)
        else:
            if not obj or obj[0] not in ("100644", "100755"):
                raise ValueError(f"Missing regular firmware file: {name}")
            result = (name, obj[1])
        active.remove(name)
        resolved[name] = result
        return result

    for name in entries:
        resolve(name)
    return {name: resolved[name] for name in entries}


def read_git_tree(checkout, revision, license_path):
    checkout = Path(checkout).resolve()
    command = ["git", "-c", f"safe.directory={checkout.as_posix()}", "-C", str(checkout)]
    environment = dict(os.environ, GIT_NO_LAZY_FETCH="1", GIT_TERMINAL_PROMPT="0")

    def git(*args):
        return subprocess.check_output(command + list(args), env=environment)

    if not re.fullmatch(r"[0-9a-f]{40}", revision):
        raise ValueError("Supply a full pinned commit ID, not a movable branch or tag")
    if git("rev-parse", revision + "^{commit}").decode().strip() != revision:
        raise ValueError("Upstream revision is not the requested commit")
    metadata = []
    for record in git("ls-tree", "-rz", revision).split(b"\0"):
        if record:
            header, name = record.split(b"\t", 1)
            mode, kind, oid = header.decode().split()
            name = name.decode("utf-8")
            if kind == "blob" and (re.match(r"cirrus/cs35l(?:41|54|56|57|63)(?:[-/])", name) or name in ("WHENCE", "LICENSES/LICENSE.cirrus")):
                metadata.append((name, mode, oid))
    # One bounded batch avoids thousands of Git processes and never dereferences
    # working-tree symlinks or their Windows placeholder representations.
    license_bytes = license_path.read_bytes().replace(b"\r\n", b"\n")
    license_oid = hashlib.sha1(b"blob " + str(len(license_bytes)).encode() + b"\0" + license_bytes).hexdigest()
    if ("LICENSES/LICENSE.cirrus", "100644", license_oid) not in metadata:
        raise ValueError("Upstream license differs from reviewed LICENSE.cirrus Git object")
    oids = sorted({oid for _, _, oid in metadata} - {license_oid})
    data = subprocess.check_output(command + ["cat-file", "--batch"], input=("\n".join(oids) + "\n").encode(), env=environment)
    blobs, offset = {license_oid: license_bytes}, 0
    for oid in oids:
        end = data.index(b"\n", offset)
        object_id, kind, size = data[offset:end].split()
        size = int(size)
        if object_id.decode() != oid or kind != b"blob" or size > 16 * 1024 * 1024:
            raise ValueError(f"Unexpected Git object: {oid}")
        offset = end + 1
        blobs[oid] = data[offset:offset + size]
        if len(blobs[oid]) != size or data[offset + size:offset + size + 1] != b"\n":
            raise ValueError(f"Truncated Git object: {oid}")
        offset += size + 1
    if offset != len(data):
        raise ValueError("Unclaimed Git batch bytes")
    return {name: (mode, blobs[oid]) for name, mode, oid in metadata}


def existing_resources(root, family):
    path = root / f"CirrusAudioFixup/Devices/Amplifiers/{family.upper()}/Resources/Generated/FirmwareData.inc"
    text = path.read_text(encoding="utf-8")
    arrays = {}
    for symbol, body in re.findall(r"const uint8_t (\w+)\[\]\s*=\s*\{(.*?)\};", text, re.S):
        if symbol in arrays:
            raise ValueError(f"Duplicate existing resource symbol: {symbol}")
        arrays[symbol] = bytes(int(h, 16) for h in re.findall(r"0x([0-9a-fA-F]{2})", body))
    rows = list(resource_entries(text[text.index("const FirmwareResource"):]))
    baseline = {"arrays": {s: {"size": len(b), "sha256": hashlib.sha256(b).hexdigest()} for s, b in arrays.items()}, "entries": rows}
    return arrays, baseline


def resource_identity(family, name):
    base = "cirrus/cs35l41-dsp1-spk-prot" if family == "cs35l41" else "cirrus/cs35l56-b0-dsp1-misc"
    if not name.startswith(base + "-"):
        return None
    suffix = name[len(base) + 1:]
    match = re.fullmatch(r"([a-z0-9]+)(?:-spkid(\d+))?(?:-(l\d+|r\d+|amp\d+))?\.(wmfw|bin|bincfg)", suffix)
    if not match:
        return None
    speaker = int(match[2]) if match[2] is not None else None
    if speaker is not None and speaker > 255:
        return None
    return match[1], speaker, match[3], match[4]


def system_identifier(family, name):
    prefix = r"cirrus/cs35l41-dsp1-spk-prot-" if family == "cs35l41" else r"cirrus/cs35l56-[0-9a-f]{2}(?:-s)?(?:-[0-9a-f]{6})?-dsp1-misc-"
    match = re.match(prefix + r"([a-z0-9]+)(?:-|\.)", name)
    return match[1] if match else None


def validate_container(data, kind):
    validator = {"wmfw": validate_wmfw, "bin": validate_bin, "bincfg": validate_bincfg}.get(kind)
    if validator is None:
        raise ValueError(f"Unreviewed firmware type: {kind}")
    valid, reason = validator(data)
    if not valid:
        raise ValueError(reason)
    if kind == "bincfg":
        return
    offset = struct.unpack_from("<I", data, 4)[0]
    if offset < (40 if kind == "wmfw" else 16) or offset > len(data) or offset % 4:
        raise ValueError("Invalid container header length")
    while offset < len(data):
        header = 8 if kind == "wmfw" else 20
        if len(data) - offset < header:
            raise ValueError("Truncated container record")
        length = struct.unpack_from("<I", data, offset + header - 4)[0]
        offset += header
        length = length if kind == "wmfw" else (length + 3) & ~3
        if length > len(data) - offset:
            raise ValueError("Container record exceeds file")
        offset += length


def halo_identity(data):
    # wmfw.h::wmfw_halo_id_hdr uses 24-bit DSP words. The existing lifecycle
    # replay decodes the same packed XM representation into unpacked words.
    validate_container(data, "wmfw")
    offset = struct.unpack_from("<I", data, 4)[0]
    identity = None
    while offset < len(data):
        kind, size = struct.unpack_from("<II", data, offset)
        offset += 8
        if kind == 0x11000000 and size >= 16:
            packed = b"".join(data[offset + i:offset + i + 4][::-1] for i in range(0, 16, 4))
            value = (int.from_bytes(packed[9:12], "little"), int.from_bytes(packed[12:15], "little"))
            if identity is not None:
                raise ValueError("Ambiguous packed XM firmware identity")
            identity = value
        offset += size
    return identity


def select_pair(family, names, system, speaker):
    base = "cirrus/cs35l41-dsp1-spk-prot" if family == "cs35l41" else "cirrus/cs35l56-b0-dsp1-misc"
    tag = f"{system}-spkid{speaker}" if speaker is not None else system
    channels = {identity[2] for n in names if (identity := resource_identity(family, n)) and identity[:2] == (system, speaker) and identity[3] == "bin"}
    expected = {"l0", "r0", None} if family == "cs35l41" else {"amp1", "amp2", None}
    if channels - expected:
        return None
    bin_prefix = f"{base}-{tag}-"
    for name in names:
        if name.startswith(bin_prefix) and name.endswith(".bin"):
            suffix = name[len(bin_prefix):-4]
            if speaker is None and re.fullmatch(r"spkid\d+(?:-.*)?", suffix):
                continue
            if suffix not in expected:
                return None

    def select(amp):
        # Linux's paired request semantics: the WMFW specificity determines
        # which coefficients may accompany it. Global coefficient fallback is
        # deliberately excluded by the project's board-specific safety policy.
        if family == "cs35l41":
            attempts = [(f"{tag}-{amp}", [f"{tag}-{amp}"])]
            if speaker is not None:
                attempts += [(f"{system}-{amp}", [f"{tag}-{amp}"])]
            attempts += [(tag, [f"{tag}-{amp}", tag])]
            if speaker is not None:
                attempts += [(system, [f"{tag}-{amp}", tag])]
        else:
            attempts = [(f"{tag}-{amp}", [f"{tag}-{amp}"]), (tag, [f"{tag}-{amp}", tag])]
        for fw_suffix, bin_suffixes in attempts:
            fw = f"{base}-{fw_suffix}.wmfw"
            if fw in names:
                coefficient = next((f"{base}-{s}.bin" for s in bin_suffixes if f"{base}-{s}.bin" in names), None)
                return (fw, coefficient) if coefficient else None
        return None

    left, right = (select(amp) for amp in (("l0", "r0") if family == "cs35l41" else ("amp1", "amp2")))
    if not left or not right or left[0] != right[0]:
        return None
    return {"system": system, "speaker": speaker, "wmfw": left[0], "left": left[1], "right": right[1],
            "tuning_left": left[1] + "cfg" if left[1] + "cfg" in names else None,
            "tuning_right": right[1] + "cfg" if right[1] + "cfg" in names else None}


def build_inventory(objects, existing):
    entries, notices = parse_whence(objects["WHENCE"][1].decode("utf-8"))
    # A new unlisted family file must be reviewed rather than silently omitted.
    for name in objects:
        if re.match(r"cirrus/cs35l(?:41|54|56|57|63)(?:[-/])", name) and name not in entries:
            raise ValueError(f"Relevant Git entry absent from WHENCE: {name}")
    resolved = resolve_aliases(entries, objects)
    inventory = {"families": {}, "excluded": []}
    resources = {}
    for family in FAMILIES:
        prefix = f"cirrus/{family}"
        applicable = {n for n in entries if n.startswith(prefix + "-") or n.startswith(prefix + "/")}
        if family == "cs35l56":
            referenced = {resolved[n][0] for n in applicable if n.startswith(prefix + "-")}
            applicable = {n for n in applicable if not n.startswith(prefix + "/") or n in referenced}
        names = sorted(applicable)
        file_rows, blobs = [], {}
        for name in names:
            target, data = resolved[name]
            kind = PurePosixPath(name).suffix[1:]
            try:
                validate_container(data, kind)
            except ValueError as error:
                raise ValueError(f"Invalid firmware {name}: {error}") from error
            digest = hashlib.sha256(data).hexdigest()
            if digest in blobs and blobs[digest] != data:
                raise ValueError("SHA-256 collision")
            blobs[digest] = data
            runtime_scope = "B2_HDA_DATA"
            if family == "cs35l56":
                runtime_scope = "DATA_ONLY_UNSUPPORTED_REVISION_OR_NAME"
                if "-b0-dsp1-misc-" in name:
                    runtime_scope = "B0_NONSECURE_HDA"
            file_rows.append({"name": name, "target": target, "alias": entries[name]["target"] is not None or objects.get(name, (None,))[0] == "120000",
                              "type": kind, "size": len(data), "sha256": digest,
                              "runtime_scope": runtime_scope})
        identities = sorted({identity[:2] for n in names if (identity := resource_identity(family, n))}, key=lambda p: (p[0], -1 if p[1] is None else p[1]))
        pairs, unavailable = [], []
        for system, speaker in identities:
            pair = select_pair(family, applicable, system, speaker)
            if pair:
                pairs.append(pair)
            else:
                unavailable.append({"system": system, "speaker": speaker, "reason": "NO_REPRESENTABLE_COMPLETE_SAME_PROGRAM_TWO_CHANNEL_BUNDLE"})
        known_programs = {hashlib.sha256(existing[family][0][row[5]]).hexdigest() for row in existing[family][1]["entries"] if row[11] == "false"}
        by_name = {r["name"]: r for r in file_rows}
        for pair in pairs:
            # CS35L56's existing DSP/version contract accepts only its retained
            # programs. Embedding a newer image must not bypass that contract.
            pair["runtime_compatible"] = family == "cs35l41" or by_name[pair["wmfw"]]["sha256"] in known_programs
            if family == "cs35l56":
                identity = halo_identity(resolved[pair["wmfw"]][1])
                pair["program_id"], pair["program_version"] = identity if identity else (0, 0)
        by_hash = {hashlib.sha256(b).hexdigest(): s for s, b in sorted(existing[family][0].items(), reverse=True)}
        names_by_hash = {}
        for row in file_rows:
            names_by_hash.setdefault(row["sha256"], []).append(row["name"])
        retained_coverage = []
        for symbol, data in existing[family][0].items():
            matches = names_by_hash.get(hashlib.sha256(data).hexdigest(), [])
            retained_coverage.append({"symbol": symbol, "upstream_names": matches,
                                      "status": "BYTE_IDENTICAL_UPSTREAM" if matches else "RETAINED_OUTSIDE_PINNED_UPSTREAM"})
        conflicts = []
        pair_by_key = {(p["system"], p["speaker"]): p for p in pairs}
        for row in existing[family][1]["entries"]:
            system = f"{int(row[0], 0):04x}{int(row[1], 0):04x}"
            speaker = None if len(row) >= 19 and row[18] == "true" else int(row[2], 0)
            pair = pair_by_key.get((system, speaker))
            if not pair:
                continue
            differences = []
            for field, key in ((5, "wmfw"), (7, "left"), (9, "right")):
                retained_hash = hashlib.sha256(existing[family][0][row[field]]).hexdigest()
                if retained_hash != by_name[pair[key]]["sha256"]:
                    differences.append(key)
            if differences:
                conflicts.append({"system": system, "speaker": speaker, "different_payloads": differences,
                                  "decision": "RETAIN_EXISTING_PRODUCTION_BOARD_RESOURCES"})
        physical = [r for r in file_rows if not r["alias"]]
        systems = sorted({s for n in names if (s := system_identifier(family, n))})
        production_systems = {f"{int(row[0], 0):04x}{int(row[1], 0):04x}" for row in existing[family][1]["entries"]}
        inventory["families"][family] = {
            "summary": {"system_identifiers": len(systems), "hexadecimal_ssids": sum(bool(re.fullmatch(r"[0-9a-f]{8}", s)) for s in systems),
                        "physical_files": dict(sorted(Counter(r["type"] for r in physical).items())), "aliases": len(names) - len(physical),
                        "resolved_names": len(names), "unique_blobs": len(blobs), "physical_bytes": sum(r["size"] for r in physical),
                        "deduplicated_bytes": sum(map(len, blobs.values())), "reused_existing_blobs": len(set(blobs) & set(by_hash)),
                        "existing_names_covered": sum(r["sha256"] in by_hash for r in file_rows),
                        "new_names_covered": sum(r["sha256"] not in by_hash for r in file_rows),
                        "new_embedded_bytes": sum(len(b) for h, b in blobs.items() if h not in by_hash), "two_channel_bundles": len(pairs),
                        "runtime_compatible_bundles": sum(p["runtime_compatible"] for p in pairs),
                        "numeric_fallback_bundles": sum(p["runtime_compatible"] and p["system"] not in production_systems and
                                                        bool(re.fullmatch(r"[0-9a-f]{8}", p["system"])) for p in pairs),
                        "unresolved_names": 0, "license_excluded_names": 0},
            "systems": systems, "files": file_rows, "bundles": pairs, "unavailable_bundles": unavailable,
            "retained": existing[family][1],
            "retained_coverage": retained_coverage, "production_conflicts": conflicts,
        }
        resources[family] = (file_rows, blobs, by_hash, pairs)
    included = {r["name"] for f in inventory["families"].values() for r in f["files"]}
    for name in sorted(set(entries) - included):
        target, data = resolved[name]
        referenced = sorted(n for n in included if resolved[n][0] == name)
        inventory["excluded"].append({"name": name, "target": target, "size": len(data), "sha256": hashlib.sha256(data).hexdigest(),
                                      "imported_content_references": referenced,
                                      "reason": "OTHER_SILICON_NAME_CONTENT_REUSED_BY_EXPLICIT_UPSTREAM_ALIAS" if referenced else
                                                "DIFFERENT_SILICON_NO_CS35L56_IDENTITY_OR_PROTOCOL_AUTHORIZATION"})
    return inventory, resources, notices


def generate_family(family, resources):
    files, blobs, existing, pairs = resources
    if not files or not pairs:
        raise ValueError(f"Empty firmware file or bundle table for {family}")
    symbols = {digest: existing.get(digest, "kFirmwareBlob" + digest) for digest in blobs}
    by_name = {r["name"]: r for r in files}
    lines = ["// Generated by Tools/Firmware/import_linux_firmware.py; do not edit.",
             "// Complete unmodified Cirrus payloads: LICENSE.cirrus; provenance: docs/firmware/linux_firmware.json."]
    if family == "cs35l56":
        lines.append("namespace cirrus::devices::amplifiers::cs35l56 {")
    for digest in sorted(blobs):
        if digest not in existing:
            lines.append(format_c_array(symbols[digest], blobs[digest]))
    lines.append(f"const cirrus::firmware::FirmwareFile {family}FirmwareFiles[] = {{")
    for row in files:
        symbol = symbols[row["sha256"]]
        lines.append(f'    {{{json.dumps(row["name"])}, {symbol}, sizeof({symbol})}},')
    lines += ["};", f"const size_t {family}FirmwareFileCount = sizeof({family}FirmwareFiles) / sizeof({family}FirmwareFiles[0]);"]
    namespace = f"cirrus::devices::amplifiers::{family}::" if family == "cs35l41" else ""
    lines.append(f"const {namespace}FirmwareCatalogEntry {family}FirmwareCatalog[] = {{")
    for pair in pairs:
        system, speaker = pair["system"], pair["speaker"]
        ssid = int(system, 16) if re.fullmatch(r"[0-9a-f]{8}", system) else 0
        fields = [f"0x{ssid >> 16:04X}", f"0x{ssid & 65535:04X}", str(speaker or 0), json.dumps(pair["wmfw"]), json.dumps(pair["left"])]
        for key in ("wmfw", "left", "right"):
            symbol = symbols[by_name[pair[key]]["sha256"]]
            fields += [symbol, f"sizeof({symbol})"]
        fields.append("false")
        for key in ("tuning_left", "tuning_right"):
            symbol = symbols[by_name[pair[key]]["sha256"]] if pair[key] else None
            fields += [symbol, f"sizeof({symbol})"] if symbol else ["nullptr", "0"]
        fields += [json.dumps(pair[key]) if pair[key] else "nullptr" for key in ("tuning_left", "tuning_right")]
        fields.append("true" if speaker is None else "false")
        eligible = str(pair["runtime_compatible"]).lower()
        version = f', 0x{pair["program_version"]:06X}' if family == "cs35l56" else ""
        lines.append(f'    {{{json.dumps(system)}, {{{", ".join(fields)}}}, {eligible}{version}}},')
    lines += ["};", f"const size_t {family}FirmwareCatalogCount = sizeof({family}FirmwareCatalog) / sizeof({family}FirmwareCatalog[0]);"]
    if family == "cs35l56":
        lines.append("}")
    return "\n".join(lines) + "\n"


def generate(checkout, revision, root):
    objects = read_git_tree(checkout, revision, root / "LICENSE.cirrus")
    license_bytes = objects["LICENSES/LICENSE.cirrus"][1]
    existing = {f: existing_resources(root, f) for f in FAMILIES}
    inventory, resources, notices = build_inventory(objects, existing)
    inventory = {"schema_version": 1, "source": UPSTREAM, "revision": revision,
                 "selection_reference": {"repository": "https://github.com/torvalds/linux", "revision": SELECTION_REVISION,
                                         "paths": ["sound/hda/codecs/side-codecs/cs35l41_hda.c", "sound/hda/codecs/side-codecs/cs35l56_hda.c",
                                                   "sound/soc/codecs/cs35l56-shared.c", "drivers/firmware/cirrus/cs_dsp.c"]},
                 "license": "LicenseRef-LICENSE.cirrus", "license_sha256": hashlib.sha256(license_bytes).hexdigest(), **inventory}
    outputs = {MANIFEST: json.dumps(inventory, indent=2) + "\n",
               Path("docs/firmware/WHENCE.cirrus"): "\n".join(notices[f] for f in FAMILIES)}
    for family in FAMILIES:
        outputs[Path(f"CirrusAudioFixup/Devices/Amplifiers/{family.upper()}/Resources/Generated/FirmwareCatalog.inc")] = generate_family(family, resources[family])
    return outputs, inventory


def write_outputs(output_root, outputs):
    output_root.mkdir(parents=True, exist_ok=True)
    # Stage complete files and backups on the destination filesystem before
    # replacing anything, so an interrupted write cannot truncate a catalog.
    staging = Path(tempfile.mkdtemp(prefix=".firmware-", dir=output_root))
    keep_backups = False
    try:
        prepared, replaced = [], []
        for index, (relative, content) in enumerate(outputs.items()):
            target = output_root / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            pending, backup = staging / f"{index}.new", staging / f"{index}.old"
            pending.write_bytes(content.encode("utf-8"))
            if target.exists():
                shutil.copy2(target, backup)
            prepared.append((pending, backup, target))
        try:
            for pending, backup, target in prepared:
                os.replace(pending, target)
                replaced.append((backup, target))
        except OSError as error:
            failures = []
            for backup, target in reversed(replaced):
                try:
                    if backup.exists():
                        os.replace(backup, target)
                    else:
                        target.unlink()
                except OSError as recovery_error:
                    failures.append(f"{target} (backup {backup}): {recovery_error}")
            if failures:
                keep_backups = True
                raise OSError(f"{error}; rollback failed ({'; '.join(failures)}); recovery files retained at {staging}") from error
            raise
    finally:
        if not keep_backups:
            shutil.rmtree(staging)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--upstream", type=Path, required=True)
    parser.add_argument("--revision", required=True)
    parser.add_argument("--check", action="store_true", help="Verify outputs without writing")
    parser.add_argument("--output-dir", type=Path, help="Stage a revision update for review outside the source tree")
    args = parser.parse_args()
    try:
        outputs, inventory = generate(args.upstream, args.revision, ROOT)
        output_root = args.output_dir.resolve() if args.output_dir else ROOT
        previous = ROOT / MANIFEST
        if previous.exists():
            old = json.loads(previous.read_text(encoding="utf-8"))
            for family in FAMILIES:
                if old["families"][family]["retained"] != inventory["families"][family]["retained"]:
                    raise ValueError(f"Existing {family} resources changed; review the retained baseline explicitly")
            if old["revision"] != inventory["revision"] and output_root == ROOT:
                raise ValueError("Pinned revision changed; use --output-dir to stage and review the update before replacing resources")
        if args.check:
            for relative, content in outputs.items():
                target = output_root / relative
                if not target.exists() or target.read_bytes() != content.encode("utf-8"):
                    raise ValueError(f"Generated output differs: {relative}")
        else:
            write_outputs(output_root, outputs)
        print(json.dumps({f: inventory["families"][f]["summary"] for f in FAMILIES}, indent=2))
        print(f'Excluded other-silicon names: {len(inventory["excluded"])}')
    except (ValueError, OSError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"ERROR: {error}\n")


if __name__ == "__main__":
    main()
