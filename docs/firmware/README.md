# Firmware Catalog

The database embeds applicable CS35L41 and CS35L56 files from linux-firmware
`7d1d3d659ed51dc821c846aefa2fff66e988dca2`. Availability does not authorize a
board, amplifier writes or playback.

## Sources and license

- [Pinned firmware tree](https://gitlab.com/kernel-firmware/linux-firmware/-/tree/7d1d3d659ed51dc821c846aefa2fff66e988dca2)
  and [WHENCE](https://gitlab.com/kernel-firmware/linux-firmware/-/blob/7d1d3d659ed51dc821c846aefa2fff66e988dca2/WHENCE).
- Linux selection reference: `b6a9fa34ce4187cb69d3c588a4bbffc31ce5db8f`:
  [cs35l41_hda.c](https://github.com/torvalds/linux/blob/b6a9fa34ce4187cb69d3c588a4bbffc31ce5db8f/sound/hda/codecs/side-codecs/cs35l41_hda.c#L143),
  [cs35l56_hda.c](https://github.com/torvalds/linux/blob/b6a9fa34ce4187cb69d3c588a4bbffc31ce5db8f/sound/hda/codecs/side-codecs/cs35l56_hda.c#L415),
  [board properties](https://github.com/torvalds/linux/blob/b6a9fa34ce4187cb69d3c588a4bbffc31ce5db8f/sound/hda/codecs/side-codecs/cs35l41_hda_property.c),
  [silicon/security selection](https://github.com/torvalds/linux/blob/b6a9fa34ce4187cb69d3c588a4bbffc31ce5db8f/sound/soc/codecs/cs35l56-shared.c#L1430),
  [DSP loading](https://github.com/torvalds/linux/blob/b6a9fa34ce4187cb69d3c588a4bbffc31ce5db8f/drivers/firmware/cirrus/cs_dsp.c#L2156),
  and [WMFW layout](https://github.com/torvalds/linux/blob/b6a9fa34ce4187cb69d3c588a4bbffc31ce5db8f/include/linux/firmware/cirrus/wmfw.h#L69).
- Both WHENCE sections specify `LicenseRef-LICENSE.cirrus`. Payloads are complete
  and unmodified, for use with Cirrus devices under
  [LICENSE.cirrus](../../LICENSE.cirrus), including its third-party terms.
  Xcode packages the license and [WHENCE.cirrus](WHENCE.cirrus) in the kext.
  Linux driver implementation code was not copied into this project.

## Inventory

[linux_firmware.json](linux_firmware.json) records every name, resolved target,
size, SHA-256, exclusion, production conflict and retained resource hash. Git
objects and WHENCE determine membership; no minimum file-size filter is used.

| Metric                                                     |   CS35L41 |   CS35L56 |
| ---------------------------------------------------------- | --------: | --------: |
| System identifiers                                         |       231 |        75 |
| Hexadecimal SSIDs                                          |       230 |        75 |
| Physical WMFW names                                        |        11 |        17 |
| Physical BIN names                                         |       368 |       244 |
| Physical BINCFG names                                      |         4 |         0 |
| Aliases                                                    |       642 |       168 |
| Embedded resolved names                                    |     1,025 |       429 |
| Unique SHA-256 blobs                                       |       313 |       261 |
| Physical file bytes                                        | 2,176,796 | 3,113,944 |
| Deduplicated applicable bytes                              | 1,830,232 | 3,106,204 |
| Reused existing blobs                                      |        33 |         8 |
| Added payload bytes                                        | 1,586,528 | 2,993,636 |
| Names whose bytes already existed                          |       206 |        38 |
| Names with newly embedded bytes                            |       819 |       391 |
| Representable two-channel bundles                          |       375 |        49 |
| Bundles within current program/revision contract           |       375 |        24 |
| Numeric fallback bundles outside retained board identities |       356 |        18 |

CS35L41 includes `vlv1776` and four 32-byte BINCFG files. The existing numeric
`BoardIdentity` ABI cannot bind `vlv1776`; its exact names and system bundle
remain available as data only.

All 2,304 entries across the two WHENCE sections are accounted for: 1,454
embedded names and 850 exclusions. Exclusions comprise 843 CS35L54/57/63 names
and seven physical WMFW images referenced only by other silicon. Two excluded
CS35L54 physical names supply bytes through explicit CS35L56 upstream aliases;
their exact alias payloads are embedded without enabling CS35L54. No aliases
are unresolved and no entries in these sections are excluded for licensing.

CS35L56 B2 names remain data-only under the driver's B0 contract. Other naming
forms and amplifier indices are preserved without converting them into an
unsupported topology. Unrepresentable/missing bundles are listed per
system/speaker. A generic program alone does not establish a generic speaker
bundle. No secure CS35L56 names occur in the pinned input; restricted-device
rejection remains unchanged.

## Architecture and selection

ACPI/HDA discovery supplies endpoints, codec/board identity and speaker evidence.
Per-family board discovery creates `BoardConfiguration`; `permits()` checks
exact SSID/HID, verified wiring/power/tuning and distinct valid endpoints.
`AmplifierDriverRegistry` selects drivers and `AmplifierManager` owns instances
and lifecycle coordination. Identification, authorization, initialization,
firmware loading, verification and playback remain separate stages.

CS35L41 retains B2 errata checks. CS35L56 retains device/B0 checks and rejects
restricted devices. WMFW parsing/mapping, bounded uploads, algorithm validation,
calibration, playback authorization, rollback, power transitions and teardown
keep their existing responsibilities. Static payload views are borrowed with no
runtime allocation, decompression, userspace service or download.

Each existing `FirmwareData.cpp` includes its original `FirmwareData.inc`, then
generated `FirmwareCatalog.inc`. Identical SHA-256 content reuses an array in that
translation unit, including existing symbols when possible. Sorted name tables
support binary search. Generated bundles reuse `FirmwareResource` and its
independent left/right BINCFG fields inside the existing `FirmwareData.cpp`
translation units. `FirmwareFile` describes one named byte view; `FirmwareCatalogEntry` describes
a system/speaker resource entry. Shared selection, lookup and resolution
templates live in `CirrusAudioFixup/Firmware/FirmwareCatalog.hpp`, while each
family's `FirmwareSelection.hpp` and `FirmwareResolver.hpp` supply silicon-specific
types, tables and revision policy.
`runtimeEligible` means eligible under the driver contract, not hardware-verified.
Both Xcode configurations retain `DEAD_CODE_STRIPPING = NO`, preserving the
complete file database even when a file is outside an active runtime bundle.

Resolution policy:

1. A retained production board owns all speaker choices for that identity.
   Missing/ambiguous production selection cannot fall through to upstream.
2. New resolution requires the supported revision, exact SSID and exact speaker.
   Generic upstream tuning requires an unknown speaker ID, matching Linux's
   separate request path. Existing production generic behavior is preserved.
3. WMFW specificity controls eligible accompanying coefficients. Amp-specific
   programs cannot acquire less-specific coefficients. Both channels must use
   the same program to fit the existing paired schema.
4. Extra amplifier indices, missing channels or missing coefficients prevent a
   runtime bundle. Individual applicable names remain embedded.
5. Global default coefficient fallback is unavailable to board resolution.
   Vendor-only, neighboring-SSID and guessed speaker matches are never used.
6. CS35L56 runtime bundles must use retained programs byte-for-byte. Other
   versions/firmware IDs remain data-only. A newly resolved bundle requires its
   exact preloaded version before writes and its exact algorithm-table version
   during loading. Existing OEM resources retain their previous version policy.

Board discovery checks only the production tables. Catalog levels, onboarding
policy and verified profiles remain separate from upstream availability. A
separately verified explicit board binding can use an exact catalog bundle;
availability alone never creates that binding. Debug and Release retain the same
safety checks.

## Existing hardware and conflicts

The 15 CS35L41 and three CS35L56 production resource rows, 47 original payload
arrays, 12 CS35L41 and three CS35L56 verified working board profiles, and
existing SSID translations remain authoritative. The unselected
`cs35l41_dsp1_spk_prot_17aa382b_wmfw` payload sits outside this upstream
inventory and is retained in the production file. Byte matches establish content
identity, not historical OEM origin; existing source notices remain authoritative
for provenance.

Both `1043:1D1F` production speaker entries have a different WMFW from upstream,
so their production program and coefficients take precedence over the catalog.
CS35L56 production profiles continue to use programs 3.11.16 and 3.11.21.

## Reproduction and updates

From the project root with a local checkout containing the required Git objects:

```bash
python3 Tools/Firmware/import_linux_firmware.py --upstream /path/to/linux-firmware --revision 7d1d3d659ed51dc821c846aefa2fff66e988dca2
python3 Tools/Firmware/import_linux_firmware.py --upstream /path/to/linux-firmware --revision 7d1d3d659ed51dc821c846aefa2fff66e988dca2 --check
python3 Tests/run.py
```

The importer uses Git modes/blob bytes, including Windows symlink placeholders.
Aliases resolve before deduplication. Missing targets, cycles, conflicting names,
unsafe paths, unlisted family files, changed licenses and malformed containers
fail generation. A partial clone can use the local reviewed license only when
its Git object hash matches the pinned tree. Firmware objects must be local;
ordinary kext builds need neither the upstream checkout nor network access.

`--check` compares every generated output. A different revision must first use
`--output-dir /path/to/review`; it cannot directly overwrite the source database.
Review mappings/exclusions/conflicts before replacing outputs. Changes to
original resources also fail the retained baseline check.

Generation stages complete outputs before replacement and restores earlier
outputs after a replacement error. If restoration also fails, the error names
the retained backups. After a process interruption, rerun `--check` and regenerate
the pinned revision before building.

## Validation

Run `python3 Tests/run.py` for the maintained host regressions. The catalog
checks exercise Git modes and Windows symlink placeholders, alias resolution,
malformed containers, deterministic generation and retained production hashes.
They compare compiled payloads against the manifest, check shared alias storage,
and execute the production firmware, algorithm-table and coefficient mappers.
Driver/lifecycle fixtures cover production precedence, revision/version/speaker
rejection, the separation between catalog availability and board authorization,
and full stereo DSP end-to-end replay across all 15 supported laptops
(`Tests/Platform/check_all_machines_e2e.py`).

Host tests require Python 3, Bash and a C++17 compiler. Windows runs ordinary
fixtures without ASan/UBSan; supported macOS/Linux fixtures also run sanitizers.
Host results do not establish loaded-kext compatibility or physical playback.

At this pinned revision, added payloads total 4,580,164 bytes (4.37 MiB). The
catalog uses no compression engine. Measure linked Debug/Release kext sections
and bundle sizes with the native build; object sizes include toolchain-dependent
symbol/debug metadata and are not the linked kext size.

## Hardware validation

Firmware availability and host resolver/parser results do not prove board
compatibility, loaded-kext behavior or physical speaker safety.

1. Build Debug and Release with pinned dependencies using
   `bash Tools/Build/build_macos.sh`; inspect bundle metadata, x86_64, kernel
   class metadata, linked sizes and matching binary/dSYM UUIDs.
2. Keep a known-good EFI. Start with `-cirrusro -cirrusdbg`; capture exact SSID,
   silicon/revision/security state, endpoints and speaker IDs. Imported-only
   identities must remain output-disabled.
3. Compare resource names/hashes on each available existing supported profile,
   including both `1043:1D1F` speaker variants, SSID aliases and CS35L56 versions.
4. Validate cold boot, bounded failure/rollback, low-volume playback start/stop,
   headphone switching, microphone activation after idle/wake, sleep/wake and
   shutdown. Collect both-channel calibration and first/latest errors with
   `Tools/Collectors/collect_macos.sh`.
5. Test available I2C/SPI and Intel/AMD configurations separately. A new board
   requires its own wiring, power, reset/boost, speaker tuning, calibration
   and route evidence before adding an explicit verified binding.
