# Changelog

## [1.2.3] - 2026-12-28

### License

- Changed the license from the CirrusAudioFixup non-commercial license to [GPL-2.0-only](https://github.com/hoaug-tran/CirrusAudioFixup/blob/main/LICENSE), because parts of the driver are adapted from Linux. Versions up to 1.2.2 keep the old license, and the Cirrus Logic firmware keeps its own.
- Added the license file to the kext.

### CS35L41

- Fixed the driver starting a single amplifier on laptops known to have two. It now reports `CS35L41_AMPLIFIER_COUNT_MISMATCH` and leaves the amplifier off.

### CS35L56

- Fixed swapped left and right speakers on SPI laptops whose ACPI tables list the amplifiers in the opposite order.
- Fixed I2C amplifiers that could be missed at startup because they were still hibernating.

### Platform

- Changed the boot arguments that take a value: they no longer start with a dash, for example `cirrusspkid=1` instead of `-cirrusspkid=1`. macOS read the old form as `1` whatever the value was, including the speaker resistance and temperature. This affects `cirruscalr0`, `cirruscalr0l`, `cirruscalr0r`, `cirruscalambient`, `cirruscalstatus`, `cirrusspkid`, `cirrusspkidl`, `cirrusspkidr`, `cirrusssid`, `cirrusphase` and `cirrusdelay`.
- Added `Cirrus_Runtime_Suspend_Skipped_Power_Lost`, which shows that the SPI controller was already off when the amplifiers had to be stopped for sleep.
- Fixed waking from sleep taking longer than macOS allows on laptops whose amplifiers use more than one SPI controller. All controllers now share one 30-second limit.
- Fixed an Intel GPIO chip select staying active after sleep, which could address both amplifiers at once.
- Fixed one locked reset pin keeping the other amplifier in reset.
- Fixed the SPI controller staying powered during the next sleep if resetting the amplifiers failed after waking.
- Fixed the speakers staying on when another HDA driver stops reporting its output or engine state.
- Fixed a VoodooI2C build without the required function being reported as a failed transfer.

### Tools and CI

- Fixed `compare_macos_evidence.py` leaving out sleep, wake and HDA driver status, and accepting a build whose UUID contradicts its manifest.
- Fixed `onboard_board.py` suggesting speaker ID 0 for every CS35L56 tuning.
- Fixed the Windows collector losing `status.json` when it reaches its size limit.

## [1.2.2] - 2026-12-25

> [!IMPORTANT]
> This version changes the ABI between CirrusAudioFixup and VoodooI2C. I2C laptops must update `VoodooI2C.kext` together with this version; older builds do not work.
>
> The new ABI is merged into VoodooI2C in [VoodooI2C/VoodooI2C#601](https://github.com/VoodooI2C/VoodooI2C/pull/601). Until the next VoodooI2C release, which will include it, use one of these builds:
>
> - the [VoodooI2C build from GitHub Actions](https://github.com/VoodooI2C/VoodooI2C/actions/runs/49455138626) (sign in to GitHub to download it)
> - a build from [hoaug-tran/VoodooI2C](https://github.com/hoaug-tran/VoodooI2C/actions)
>
> See [the VoodooI2C guide](https://github.com/hoaug-tran/CirrusAudioFixup/blob/main/docs/hardware/i2c_provider.md) for the setup.

### CS35L41

- Added Lenovo Legion 7 16IAX7 (2022) support (`17AA:386F`, I2C) ([#28](https://github.com/hoaug-tran/CirrusAudioFixup/issues/28)).
- Added HP Elite x360 830 G10 support (`103C:8B43`, SPI) ([#32](https://github.com/hoaug-tran/CirrusAudioFixup/issues/32)).
- Added the CS35L41 firmware from `linux-firmware`. Laptops with known wiring use it without being listed in the README, but are untested.
- Fixed swapped left and right calibration on laptops whose first amplifier is the right speaker, such as ThinkBook 16P G5 IRX and HP ZBook Fury 16 G9.
- Fixed swapped left and right speakers on ThinkBook 16P G5 IRX.
- Fixed playback stopping when only one amplifier loses its clock for a moment.
- Fixed calibration being rejected when its temperature is below 0 °C.
- Fixed external boost without a switch being configured as external boost with a switch.
- Fixed wrong fault names in `Cirrus_Protection_Fault_<channel>`.

### CS35L56

- Added the CS35L56 firmware from `linux-firmware`, used in the same way.
- Fixed an amplifier staying in the fault state when the output changed while playback was starting.
- Fixed a bus error while reading the chip ID being reported as missing calibration.

### Platform

- Added `-cirrushda` for HDA drivers other than AppleHDA: NMXAudio, VoodooHDA 3.7.0x, WTLAudio, VoodooHDA-SOF, HDAUniversal and other `IOAudioFamily` drivers. All except NMXAudio are experimental.
- Added `Cirrus_Audio_Driver` to show the detected HDA driver.
- Added more SPI and GPIO controllers: Intel Tiger Lake-H, Alder Lake-N, Meteor Lake-S and Meteor Point-S, and AMD `AMDI0033` and `AMDI0063`.
- Changed I2C transfers from `VoodooI2CTransferToAddress` to `VoodooI2CTransfer` ([VoodooI2C/VoodooI2C#601](https://github.com/VoodooI2C/VoodooI2C/pull/601)).
- Fixed no sound after wake on SPI laptops ([#25](https://github.com/hoaug-tran/CirrusAudioFixup/issues/25)).
- Fixed one speaker staying on when the output changed while playback was starting.
- Reduced boot, wake and playback start time.
- Reduced CPU use while waiting for the amplifiers and monitoring playback.

### Thanks

- [@vorobevv910-cpu](https://github.com/vorobevv910-cpu) for the hardware dumps and for testing the Legion 7 16IAX7 ([#28](https://github.com/hoaug-tran/CirrusAudioFixup/issues/28)).
- [@KrisDeltarune15](https://github.com/KrisDeltarune15) for the hardware dumps and for testing the HP Elite x360 830 G10 ([#32](https://github.com/hoaug-tran/CirrusAudioFixup/issues/32)).

## [1.2.1] - 2026-11-24

### CS35L41

- Added Lenovo ThinkBook 16P G5 IRX (`17AA:38F9`, PCI `17AA:3D3B`) over I2C ([#24](https://github.com/hoaug-tran/CirrusAudioFixup/issues/24)).
- Added ASUS ROG Flow X13 GV302 (`1043:1533`) over I2C ([#26](https://github.com/hoaug-tran/CirrusAudioFixup/issues/26)).
- Added Lenovo Legion Slim 7 Gen 7 (2022) (`17AA:3877`, PCI `17AA:385C`) over I2C ([#21](https://github.com/hoaug-tran/CirrusAudioFixup/issues/21)).
- Added ASUS ROG Strix G17 G713PI/PU/PV/PVN (`1043:1D1F`) over I2C. It uses the tuning of the G733 (`1043:1503`), as the Cirrus Windows package does ([#22](https://github.com/hoaug-tran/CirrusAudioFixup/pull/22)).
- Added external boost with and without a switch, active-low reset GPIOs and a software reset over I2C.
- Fixed the order in which the external boost switch is turned on and off, and a conflict between AMD GPIO resets.

### Platform

- Intel GPIO controllers with a manufacturer-specific `_HID` are recognized by their `_CID`.
- I2C amplifiers are put into ACPI D0 at startup and wake, and a failure is reported as `COMMUNICATION_FAILED`.
- ACPI GPIO descriptors marked `IoRestrictionNoneAndPreserve` are accepted.
- `Cirrus_Reset_Policy` distinguishes `NO_GPIO_RESET_REQUIRED` from `ACPI_GPIO_PREPARED`.
- AMD GPIO registers are accessed with aligned 32-bit operations.
- Fixed a brief `FAILED_INIT` verdict when going to sleep.
- Fixed the bounds check for transfers to FIFO registers.
- Fixed several errors when the driver stops or fails to start.
- Reduced debug logging so that boot messages fit in `dmesg`.
- Added the hardware catalog and the `Cirrus_Candidate_*` properties, which show what is known about an unlisted laptop.

### Tools and CI

- The collectors recognize the CS35L56 and HP calibration data. The Linux collector saves the mixer controls of every sound card, and the macOS archive no longer contains a duplicate 49 MB file.
- CI builds every push to `develop` and uploads the kexts.

### Thanks

- [@wjjkld](https://github.com/wjjkld) for the ROG Strix G17 G713P support ([#22](https://github.com/hoaug-tran/CirrusAudioFixup/pull/22)).
- [@yshen22](https://github.com/yshen22) ([#21](https://github.com/hoaug-tran/CirrusAudioFixup/issues/21)), [@zenghongfei1](https://github.com/zenghongfei1) ([#24](https://github.com/hoaug-tran/CirrusAudioFixup/issues/24)) and [@DrLinjiu](https://github.com/DrLinjiu) ([#26](https://github.com/hoaug-tran/CirrusAudioFixup/issues/26)) for hardware dumps and testing.

## [1.2.0] - 2026-11-06

### CS35L41

- Added HP ENVY x360 15-ey0xxx support (`CSC3551`, subsystem `103C:8A31`) over I2C with internal boost topology.
- Added Alienware x17 R2 / Dell Horizon 17 support (`CSC3551`, subsystem `1028:0B28`) over SPI with Tiger Lake-LP GPIO chip select.
- Added ASUS Zenbook 14 UM3402Y support (`CSC3551`, subsystem `1043:1683`) over I2C with switched external boost.
- Added Tiger Lake-LP GPIO controller support (`INTC1055`, `INT34C5`) for native and GPIO-driven SPI chip select lines.
- Fixed ACPI `_DSD` metadata evaluation to handle `kIOReturnLockedWrite` (`0xE00002C4`) and `kIOReturnUnsupported`, so that the built-in board data is used.
- Added recovery when the audio clock is late on a cold start.
- Reset I2C amplifiers through the AMD GPIO before reading their ID, and fixed the pulse polarity for active-low lines.
- Changed the GPIO debounce revision threshold to `0x92`, as in Linux.

Implementation: [PR #11](https://github.com/hoaug-tran/CirrusAudioFixup/pull/11), [PR #13](https://github.com/hoaug-tran/CirrusAudioFixup/pull/13) (closes [#12](https://github.com/hoaug-tran/CirrusAudioFixup/issues/12)), [PR #15](https://github.com/hoaug-tran/CirrusAudioFixup/pull/15) (closes [#14](https://github.com/hoaug-tran/CirrusAudioFixup/issues/14)).

### CS35L56

- Added a driver for the CS35L56 revision B0 over SPI and I2C.
- Added ASUS ROG Zephyrus G16 GU605MV (2024) support (`CSC3556`, subsystem `1043:1C63`) over SPI.
- Added Lenovo ThinkBook 16p G6 IAX support (`CSC3556`, subsystem `17AA:391E`) over I2C (`0x31` Left, `0x30` Right) with software register reset.
- Added ASUS ROG Zephyrus G14 GA403UV support (`CSC3556`, subsystem `1043:1B13`) over I2C with 4-channel HDA stream support.
- Added multi-frame sequence write (`writeSequence`) on `I2CRegisterBus` for chunked WMFW uploads over I2C.
- Filtered broadcast I2C addresses (`0x3A`, `0x3C`) from endpoint discovery.
- Added dynamic ASP RX channel routing based on amplifier binding index.
- Added per-amplifier EFI calibration decoding (`CirrusSmartAmpCalibrationData`) and runtime verification.
- Fixed firmware-boot ordering before device identification and IRQ mask readback validation.

Implementation: [PR #10](https://github.com/hoaug-tran/CirrusAudioFixup/pull/10) (closes [#8](https://github.com/hoaug-tran/CirrusAudioFixup/issues/8)), [PR #17](https://github.com/hoaug-tran/CirrusAudioFixup/pull/17) (closes [#16](https://github.com/hoaug-tran/CirrusAudioFixup/issues/16)), [PR #19](https://github.com/hoaug-tran/CirrusAudioFixup/pull/19) (closes [#18](https://github.com/hoaug-tran/CirrusAudioFixup/issues/18)).

### Platform and tools

- Added native ACPI `_DSD` reference evaluation and `_CRS` serial-bus/GPIO resource discovery.
- Supported 4-channel HDA stream formats (`0x0033`: 48 kHz, 24-bit, 4 channels) in `HDAStreamWatcher` and playback validation.
- Startup waits until the PCI subsystem ID is available.
- Added Meteor Lake-P GPIO controller support (`INTC1083`, `INTC105E`).
- Added support for larger WMFW firmware files.
- CI builds pull requests on macOS and publishes releases.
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

- Native SPI support for Intel LPSS (SPT, BXT, CNL, TGL) and AMD (`AMDI0061`, `AMDI0062`) controllers, including GPIO chip selects and reset GPIOs described in ACPI.
- HP ZBook Fury 16 G9 (`103C:89C6`) over SPI.
- Speaker ID overrides for each channel.
- Collectors for Windows and Linux.
- Attachment status, boot markers and diagnostics for each channel that keep the first failure.

### Fixed

#### Startup and firmware

- The driver starts only on a known board with all its amplifiers present, and waits for the subsystem ID up to a time limit.
- `-cirrusro` no longer resets or writes to the amplifiers.
- Unsupported amplifier models are rejected before CS35L41 registers are accessed.
- Missing or invalid tuning for the right channel is rejected instead of being replaced by the left one.
- Firmware uploads, calibration records and ACPI properties are checked for invalid sizes and values.
- `-cirrusphase` stops at the named phase and rejects unknown names.

#### Playback and power

- Both speakers are prepared before either is unmuted, and both are muted if one fails.
- Playback recovers when the audio clock is lost while switching from headphones.
- Fixed the DSP bypass path, the DSP supply monitor and the handling of DSP mailbox commands.
- Waits for power, PLL and DSP no longer block the playback monitor.
- Shutdown is verified by reading the registers back, and a later error no longer hides the first one.

#### Controllers and HDA

- Intel SPI controllers are powered on and reset before their registers are accessed.
- SPI polling has a time limit, and register access is limited to the CS35L41 address range.
- The HDA controller is released correctly on sleep, removal and failed startup.
- The output is detected again after wake or when it is unknown.

### Changed

- Requires macOS 11 or later on x86_64. macOS 13 and 15 are confirmed.
- Release builds log in detail only with `-cirrusdbg`.
- Removed `-cirrusprobe`, which had no effect. Use `-cirrusro` to read the hardware without starting it.
- The macOS collector saves to the Desktop, and the Windows collector only reads matching audio devices.
- The firmware importer requires a speaker ID and tuning for the right channel. Using the left tuning for both has to be requested.
- New installation guide, codec route guide and issue forms.

### Build and tests

- MacKernelSDK and Lilu are pinned to fixed commits.
- Every build includes dSYMs that match the kext.
- Releases include checksums and are never replaced.
- Added tests for SPI, ACPI, firmware, calibration, playback, power management and the collectors, which also run on Windows.

## [1.0.0] - 2026-10-07

First release ([#1](https://github.com/hoaug-tran/CirrusAudioFixup/pull/1)).

- Support for two CS35L41 amplifiers over I2C (`CLSA0100`) on macOS 13.
- Lenovo Legion 7 16ACHg6 (`17AA:3847`). The Legion 5 Pro 16ACH6H (`17AA:382B`) uses the same firmware.
- Amplifier reset through the AMD GPIO controller (`AMDI0030`).
- WMFW firmware and separate tuning for the left and right speaker.
- Playback that follows the HDA stream at 48 kHz stereo.
- Sleep and wake.
- `-cirrusnodsp` to play without the DSP.
- Driver state and an I2C transfer trace in the I/O Registry.
- macOS diagnostic collector, firmware importer and host tests.
