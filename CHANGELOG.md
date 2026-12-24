# Changelog

## [1.2.2] - 2026-12-24

This release adds the Lenovo Legion 7 16IAX7, support for third-party HDA drivers on macOS 26 and a built-in catalog of Cirrus firmware. It also fixes SPI amplifiers that stayed silent after sleep and shortens boot, wake and playback start.

**I2C users must update VoodooI2C.** This version needs a `VoodooI2C.kext` with `VoodooI2CTransfer`; the older `VoodooI2CTransferToAddress` is no longer used. See [the I2C provider guide](docs/hardware/i2c_provider.md).

### Added

- Lenovo Legion 7 16IAX7 (2022), `17AA:386F`, CS35L41 over I2C ([#28](https://github.com/hoaug-tran/CirrusAudioFixup/issues/28)).
- `-cirrushda` for HDA drivers other than AppleHDA: `NMXAudio`, `VoodooHDA` 3.7.0x LE/BL, `WTLAudio`, `VoodooHDA-SOF`, `HDAUniversal` and other `IOAudioFamily` drivers. `NMXAudio` is confirmed working; the others are experimental. Without the argument their speakers stay muted. AppleHDA with AppleALC and SimpleHDA work as before.
- `Cirrus_Audio_Driver`, `Cirrus_Audio_Event_Mode` and `Cirrus_Playback_Route_Policy` in IORegistry, which show the detected HDA driver and why playback is allowed or blocked.
- Firmware catalog with the CS35L41 and CS35L56 files of `linux-firmware`, embedded in the kext. A file in the catalog does not enable an unlisted laptop, and the tuning of supported laptops is unchanged ([details](docs/firmware/README.md)).

### Performance

- Boot and wake: DSP memory is no longer copied before each firmware upload. XM and YM writes are still read back and compared, and a failed upload keeps the speakers disabled.
- Playback: a start through the CS35L41 DSP takes at least 3 monitor passes instead of 6, and a stop takes 2 instead of 4. The register order and the wait after each DSP command are unchanged.
- Reset and DSP boot sleep instead of blocking a CPU core for waits of 1 ms and more.
- The playback monitor no longer publishes unchanged properties or parses boot arguments on every pass, and a GPIO controller shared by several SPI chip selects is checked once per transfer.
- Release builds print the module start messages and allocate the transfer trace only with `-cirrusdbg` or `-cirrusdumptrace`.

### Fixed

#### CS35L41

- Left and right calibration were swapped on boards whose first amplifier is the right speaker, such as `17AA:38F9` and `103C:89C6`.
- Five of the six fault names in `Cirrus_Protection_Fault_<channel>` were wrong. Fault detection and the shutdown that follows were not affected.
- Negative calibration temperatures failed verification.
- Boards whose ACPI data describes external boost without a VSPK switch were configured as if they had one.
- OTP values with a high bit position were unpacked with an undefined shift.

#### CS35L56

- Changing the output while playback was starting could mark a working amplifier as faulted.
- A failed read of the silicon ID was reported as missing calibration instead of a bus error.
- Mailbox, boot and power-state waits now follow the clock, so a slow bus cannot extend them.

#### Sleep, wake and playback

- SPI amplifiers stayed silent after wake because the controller was already powered down when the amplifiers were suspended ([#25](https://github.com/hoaug-tran/CirrusAudioFixup/issues/25)).
- If the output changed while a pair of amplifiers was starting, the one already started is now muted again.

#### Buses and ACPI

- I2C uses the `VoodooI2CTransfer` interface submitted in [VoodooI2C/VoodooI2C#601](https://github.com/VoodooI2C/VoodooI2C/pull/601). A VoodooI2C build without it is reported as `I2C_ADDRESSED_FUNCTION_UNSUPPORTED` and no longer stalls startup.
- Access to the HDA, Intel SPI, AMD SPI and AMD GPIO registers uses aligned 32-bit operations, and AMD GPIO status bits are cleared correctly during reset.
- Malformed ACPI GPIO data and PCI IDs read from a sleeping device are rejected.
- Register polls hold their lock correctly and report timeouts, and delays below 1 ms are no longer rounded up.

### Tools and CI

- The collectors reject symlinks and unsafe paths. The Windows collector reads UTF-16 INF files, and the macOS collector checks the build manifest of the supplied kext.
- `sync_hardware_catalog.py --fetch` replaced all of `BoardProperties.hpp` when Linux added a board. It now updates only the board rows.
- Releases are published only from tags on `main`, and CI checks the pinned dependencies.
- A new test replays a complete stereo session for all 15 supported laptops.

### Thanks

- [@vorobevv910-cpu](https://github.com/vorobevv910-cpu) for the hardware dumps and for testing the Legion 7 16IAX7 with `NMXAudio` on macOS 26 ([#28](https://github.com/hoaug-tran/CirrusAudioFixup/issues/28)).

## [1.2.1] - 2026-11-24

### CS35L41

- Added Lenovo ThinkBook 16P G5 IRX support (`CSC3551`, subsystem `17AA:38F9` / PCI `17AA:3D3B`) over I2C with switched external boost topology and embedded Rev B2 speaker protection tuning ([#24](https://github.com/hoaug-tran/CirrusAudioFixup/issues/24)).
- Added ASUS ROG Flow X13 GV302 support (`CSC3551`, subsystem `1043:1533`) over AMD I2C with internal boost topology and embedded Rev B2 speaker protection tuning ([#26](https://github.com/hoaug-tran/CirrusAudioFixup/issues/26)).
- Added Lenovo Legion Slim 7 Gen 7 (2022) support (`CSC3551`, subsystem `17AA:3877` / PCI `17AA:385C`) over I2C with switched external boost topology ([#21](https://github.com/hoaug-tran/CirrusAudioFixup/issues/21)).
- Added ASUS ROG Strix G17 G713PI/PU/PV/PVN support (`CSC3551`, subsystem `1043:1D1F`) over AMD I2C with internal boost topology, using the G733 (`1043:1503`) speaker protection tuning that the Cirrus Windows package assigns to the same configuration ([#22](https://github.com/hoaug-tran/CirrusAudioFixup/pull/22)).
- Added support for external boost topologies (switched and unswitched), active-low GPIO reset (`resetResource = 0` on `17AA:3877`), and optional software-only reset fallback over I2C on CS35L41 amplifiers.
- Corrected external boost switch playback/quiesce sequencing while preserving `CLSA0100` external boost idle and quiesce compatibility, and resolved AMD GPIO reset collisions.

### Platform & Infrastructure

- Added ACPI `_CID` fallback for Intel GPIO controller identification (`INTC1085`) when OEM custom `_HID` (e.g. `LEN0001`) is present, hardened Intel ACPI GPIO reset error handling, and enforced 32-bit MMIO alignment on AMD GPIO register accesses.
- Enforced ACPI D0 (`_PS0`/`_PSC`) readiness on ACPI-backed I2C amplifier devices during setup and wake, and surfaced wake/communication failures as `COMMUNICATION_FAILED`.
- Accepted `IoRestrictionNoneAndPreserve` ACPI `GpioIo` descriptors for shared GPIO resources and separated `NO_GPIO_RESET_REQUIRED` from `ACPI_GPIO_PREPARED` reset reporting.
- Enforced fail-closed power management transitions on startup failure and fixed transient `FAILED_INIT` driver verdicts emitted during clean sleep transitions.
- Hardened service lifecycle teardown idempotency, diagnostics snapshot locking, and null guards for audio event observers and HDA controller references.
- Fixed `RegisterMap` non-incrementing FIFO transfers to properly evaluate bounds without scalar permission rejection.
- Quietened per-transaction and per-control WMFW info logs so Debug and `-cirrusdbg` boot logs stay within `dmesg` buffer limits without dropping error reporting.
- Improved macOS, Linux, and Windows evidence collectors: removed duplicate 49 MB `services-payload.plist` in macOS ZIPs, fixed `AppleHDADriver` and `kern.msgbuf` queries, added `CS35L56`/`CSC3556`/`CLSA010` filters and HP `SmartAmpCalibrationData` capture across platforms, and captured multi-card ALSA mixer controls on Linux.
- Enabled develop push builds and automatic kext artifact uploads in CI workflows.
- Added a read-only CS35L41/CS35L56 hardware candidate catalog (`Cirrus_Candidate_*` IORegistry diagnostics, `BoardProperties` upstream sync, and `Tools/Hardware/onboard_board.py` staging workflow); candidate recognition does not authorize unverified hardware or bypass protection checks.

### Acknowledgments

- Thanks to [@wjjkld](https://github.com/wjjkld) for contributing ASUS ROG Strix G17 G713P support ([#22](https://github.com/hoaug-tran/CirrusAudioFixup/pull/22)).
- Thanks to [@yshen22](https://github.com/yshen22) ([#21](https://github.com/hoaug-tran/CirrusAudioFixup/issues/21)), [@zenghongfei1](https://github.com/zenghongfei1) ([#24](https://github.com/hoaug-tran/CirrusAudioFixup/issues/24)), and [@DrLinjiu](https://github.com/DrLinjiu) ([#26](https://github.com/hoaug-tran/CirrusAudioFixup/issues/26)) for hardware dumps and on-device testing.

## [1.2.0] - 2026-11-06

### CS35L41

- Added HP ENVY x360 15-ey0xxx support (`CSC3551`, subsystem `103C:8A31`) over I2C with internal boost topology.
- Added Alienware x17 R2 / Dell Horizon 17 support (`CSC3551`, subsystem `1028:0B28`) over SPI with Tiger Lake-LP GPIO chip select.
- Added ASUS Zenbook 14 UM3402Y support (`CSC3551`, subsystem `1043:1683`) over I2C with switched external boost.
- Added Tiger Lake-LP GPIO controller support (`INTC1055`, `INT34C5`) for native and GPIO-driven SPI chip select lines.
- Fixed ACPI `_DSD` metadata evaluation to handle `kIOReturnLockedWrite` (`0xE00002C4`) and `kIOReturnUnsupported`, ensuring clean fallback to verified board metadata.
- Corrected HP ZBook Fury 16 G9 GPIO resources in board tests.
- Added clock wait recovery on cold start power-up timeout.
- Added authorized AMD GPIO reset preparation before I2C amplifier identity reads.
- Corrected AMD GPIO reset pulse polarity to assert low and release high for active-low lines.
- Synchronized GPIO debounce revision threshold to `0x92` to match Linux driver specifications.

Implementation: [PR #11](https://github.com/hoaug-tran/CirrusAudioFixup/pull/11), [PR #13](https://github.com/hoaug-tran/CirrusAudioFixup/pull/13) (closes [#12](https://github.com/hoaug-tran/CirrusAudioFixup/issues/12)), [PR #15](https://github.com/hoaug-tran/CirrusAudioFixup/pull/15) (closes [#14](https://github.com/hoaug-tran/CirrusAudioFixup/issues/14)).

### CS35L56

- Added initial CS35L56 B0 smart amplifier family driver for both SPI and I2C buses.
- Added ASUS ROG Zephyrus G16 GU605MV (2024) support (`CSC3556`, subsystem `1043:1C63`) over SPI.
- Added Lenovo ThinkBook 16p G6 IAX support (`CSC3556`, subsystem `17AA:391E`) over I2C (`0x31` Left, `0x30` Right) with software register reset.
- Added ASUS ROG Zephyrus G14 GA403UV support (`CSC3556`, subsystem `1043:1B13`) over I2C with 4-channel HDA stream support.
- Added multi-frame sequence write (`writeSequence`) on `I2CRegisterBus` for chunked WMFW uploads over I2C.
- Filtered broadcast I2C addresses (`0x3A`, `0x3C`) from endpoint discovery.
- Added dynamic ASP RX channel routing based on amplifier binding index.
- Added per-amplifier EFI calibration decoding (`CirrusSmartAmpCalibrationData`) and runtime verification.
- Fixed firmware-boot ordering before device identification and IRQ mask readback validation.

Implementation: [PR #10](https://github.com/hoaug-tran/CirrusAudioFixup/pull/10) (closes [#8](https://github.com/hoaug-tran/CirrusAudioFixup/issues/8)), [PR #17](https://github.com/hoaug-tran/CirrusAudioFixup/pull/17) (closes [#16](https://github.com/hoaug-tran/CirrusAudioFixup/issues/16)), [PR #19](https://github.com/hoaug-tran/CirrusAudioFixup/pull/19) (closes [#18](https://github.com/hoaug-tran/CirrusAudioFixup/issues/18)).

### Platform & Infrastructure

- Added native ACPI `_DSD` reference evaluation and `_CRS` serial-bus/GPIO resource discovery.
- Supported 4-channel HDA stream formats (`0x0033`: 48 kHz, 24-bit, 4 channels) in `HDAStreamWatcher` and playback validation.
- Deferred startup for dynamic ACPI profiles (`CSC3551`, `CSC3556`) when PCI subsystem ID publication is pending.
- Added Meteor Lake-P GPIO controller support (`INTC1083`, `INTC105E`).
- Extended bounded WMFW uploads for larger images and region counts, keeping workspaces off the kernel stack.
- Automated release publishing and draft management in CI workflows.
- Added native macOS Debug and Release builds to pull request verification.
- Documented quad-speaker codec routing and HDA verb sequences in `docs/hardware/codec_route.md`.

## [1.1.1] - 2026-10-21

[Pull request #9](https://github.com/hoaug-tran/CirrusAudioFixup/pull/9)

### Added

- Added CS35L41 support for ASUS ROG Strix G16 G614JI (`1043:1C9F`) over SPI.
- Added automatic board configuration using ACPI resources and built-in metadata, without requiring a custom SSDT.
- Added GPIO-based speaker ID detection and validation.
- Improved diagnostic logs for amplifier initialization, firmware loading and SPI errors.

### Fixed

- Fixed Intel SPI power management, including PCI D3hot handling and delayed power requests.
- Improved SPI controller initialization, chip-select handling and transfer error detection.
- Fixed playback handling when the HDA stream changes or uses an unsupported format.
- Improved amplifier startup, mute, shutdown and wake handling.

### Changed

- Reorganized the driver into separate service, platform, transport and amplifier modules.
- Moved embedded firmware data into a single compilation unit.
- Updated build tools, diagnostics and regression tests.

## [1.1.0] - 2026-10-19

Released in [#7](https://github.com/hoaug-tran/CirrusAudioFixup/pull/7), including native SPI support from [#6](https://github.com/hoaug-tran/CirrusAudioFixup/pull/6).

### Added

- Native SPI support for profiled Intel LPSS SPT/BXT/CNL/TGL controllers and AMD AMDI0061/AMDI0062 controllers.
- ACPI I2C/SPI detection, SPI endpoint parsing, native/GPIO chip select and supported reset-GPIO handling.
- Added HP ZBook Fury 16 G9 (`103C:89C6`) support over SPI with internal boost topology.
- Shared amplifier registration and runtime for I2C and SPI, with separate silicon, board and controller modules.
- Per-channel speaker ID overrides and an explicit distinction between generic tuning and physical speaker ID 0.
- Linux and Windows audio collectors for device identity, ACPI, controller and OEM firmware data, including the general `collect_audio_amp_linux.sh` and `Collect-AudioAMP-Windows.ps1` tools.
- Attachment status, boot-flow markers and per-channel diagnostics that retain the original failure and native I/O result.

### Fixed

#### Initialization and firmware

- Require an authorized board identity and the complete configured amplifier topology before initialization; probing no longer invents missing endpoints.
- Keep read-only startup free of platform reset and amplifier writes.
- Reject unsupported amplifier models before CS35L41 register access.
- Wait for late codec/board identity publication before selecting firmware; stop at a bounded timeout when identity remains unavailable.
- Preserve the explicit Lenovo speaker ID without requiring a boot argument, and keep the legacy firmware alias from replacing an explicit board firmware identity.
- Reject missing, empty, dummy or misaligned channel coefficients instead of substituting left tuning for right.
- Validate firmware upload bounds, calibration records and UID reads; keep measured calibration separate from speaker tuning.
- Enforce named debug phase stops, reject unknown phases before reset and release the parsed image when stopping before DSP boot.
- Reject malformed or duplicate ACPI property packages and handle retained invalid pairs without a null dereference.

#### Playback and power

- Advance runtime power, PLL and mailbox waits through timed phases; keep synchronous shutdown for power management.
- Prepare both speakers before unmute, cancel stale transitions and roll back the group after a failed commit.
- Restore and verify the complete playback signal path, including RX6 and the unused outputs in DSP bypass.
- Select DSP supply-monitor sources by boost topology.
- Remove undefined mailbox command 8; use supported pause commands and check the actual acknowledgment bank and error states.
- Correct the low-level stop helper to mute and clear AMP_EN; prevent the start helper from bypassing the verified lifecycle.
- Check power-down readback and silicon identity instead of reporting success from incomplete helper checks.
- Recover from supported transient PLL loss after headphone switching, including prolonged clock absence; retain protection, I/O and clock-present power-up faults.
- Keep the original playback failure when later checks or cleanup also fail.
- Convert Mach absolute time before reporting reset duration.

#### Controllers and HDA

- Limit CS35L41 register access to 0x03804FE8 and reject bulk transfers that cross the limit.
- Bound SPI polling and keep firmware evaluation outside transaction locks.
- Acquire Intel PCI ownership and power before MMIO, check memory decoding, and prepare LPSS reset and clocks before SSP access.
- Use ACPI chip-select/reset resources and retain failed endpoint responses for diagnosis.
- Apply AMD SPI polling, lock-order and power-state checks to the native controller lifecycle.
- Keep HDA controller/BAR ownership until suspend or removal and release it on failed mappings or teardown.
- Retry an unknown output route without replacing a newer audio event; wait for a fresh route after wake.
- Bound diagnostic register snapshots and preserve partial results after a bus failure.

### Changed

- Target macOS 11.0 and newer on x86_64. Ventura 13 and Sequoia 15 are confirmed working on the supported configurations.
- Enable routine logs by default in Debug and with `-cirrusdbg` in Release; keep essential checks in both builds.
- Remove `-cirrusprobe`, which only recorded a flag and did not enable a separate probe mode.
- Save macOS diagnostic captures on the invoking user's Desktop with readable ownership; retain failed commands and empty results.
- Limit Windows collection to matching audio devices/packages, preserve matching SetupAPI sections and apply a payload size budget.
- Require explicit speaker identity and right-channel tuning during firmware import; allow symmetric tuning only when requested.
- Fix the importer's default resource path, reject duplicate/conflicting entries and handle filenames containing punctuation.
- Rewrite installation and bus-detection instructions; add Linux codec-dump and AppleALC route checks, with advanced boot options in a separate reference.
- Update bug, hardware and improvement forms and the PR template for I2C/SPI, exact build identity and collector evidence; document first-boot values and stop conditions.
- Remove the old prebuilt dependency archive from the source tree.

### Build and tests

- Pin MacKernelSDK and Lilu headers, verify kernel class metadata, and build Debug/Release artifacts for every branch.
- Keep matching dSYMs in both configurations and verify their UUIDs against the kext executable.
- Check version tags, bundle versions, changelog and main-branch ancestry before publishing; include checksums and build metadata and reject release replacement.
- Correct the `lipo -verify_arch` argument order in build verification.
- Add regressions for native Intel/AMD SPI, ACPI/GPIO ownership, firmware identity, calibration, grouped playback, fault rollback, PM and collectors.
- Allow host fixtures to run on Windows while explicitly skipping unavailable sanitizer runtimes; retain sanitizer variants on supported hosts.

## [1.0.0] - 2026-10-07

Initial driver implementation: [#1](https://github.com/hoaug-tran/CirrusAudioFixup/pull/1).

### Added

- Initial release of CirrusAudioFixup with a macOS Ventura deployment target.
- Driver support for dual Cirrus Logic CS35L41 digital smart amplifiers over I2C (`CLSA0100`).
- Hardware platform reset quirk for AMD GPIO controllers (`AMDI0030`) asserting and releasing amplifier reset lines via MMIO.
- Non-invasive PCI BAR0 snooping engine monitoring host HD Audio controller DMA stream descriptors (`SDnCTL` run bit and format decoding).
- Silicon initialization flow with OTP trim unpacking and Cirrus revision B2 errata sequence under test key locks.
- Power rail sequencing for external boost converters (`0x742C` and `0x7438`).
- Phase-Locked Loop (PLL) configuration locking to Realtek High Definition Audio bit clock (BCLK).
- Audio Serial Port (ASP) setup with fixed slot timing; the HDA format gate accepts 48 kHz stereo, not a 44.1 kHz hardware stream.
- WMFW v2 container parsing and firmware bytecode staging into Halo DSP core memory (Program Memory, Data Memory, Zero Memory).
- Per-channel tuning coefficient injection (`.bin`) for left (`l0`) and right (`r0`) speakers with CRC32 checks; measured calibration is separate.
- Playback lifecycle using Halo DSP speaker-output mailbox commands; these commands alone do not establish pop-free hardware behavior.
- Dynamic power management integrated with macOS `IOPowerManagement` for sleep and wake cycles.
- Direct DAC bypass mode available via `-cirrusnodsp` for bring-up and hardware verification.
- Real-time IORegistry telemetry publishing driver verdicts, playback states, and circular I2C transaction trace buffers.
- Reference platform support for Lenovo Legion 7 16ACHg6 (`17AA:3847`) with Realtek ALC287 layout 16.
- Automatic Subsystem ID (SSID) mapping Lenovo Legion 5 Pro 16ACH6H (`17AA:382B`) to Legion 7 firmware resources; physical speaker/boost equivalence requires validation.
- Host-side Python validation harness in `Tests/` with 8 regression test suites.
- Diagnostic collection tool (`Tools/collect_macos.sh`) and firmware conversion utility (`Tools/import_firmware.py`).
