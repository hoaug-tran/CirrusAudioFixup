<div align="center">

# CirrusAudioFixup

**Cirrus Logic smart amplifier support for macOS.**

I2C and SPI - Intel and AMD - x86_64

[![Build](https://github.com/hoaug-tran/CirrusAudioFixup/actions/workflows/build.yml/badge.svg?branch=develop)](https://github.com/hoaug-tran/CirrusAudioFixup/actions/workflows/build.yml)
[![Release](https://img.shields.io/github/v/release/hoaug-tran/CirrusAudioFixup?style=flat-square&color=5865a0)](https://github.com/hoaug-tran/CirrusAudioFixup/releases)
[![macOS](https://img.shields.io/badge/macOS-Ventura_13_%E2%80%94_Tahoe_26-2f6f91?style=flat-square)](#macos-compatibility)
[![License](https://img.shields.io/badge/license-non--commercial-555555?style=flat-square)](LICENSE)

[Download](https://github.com/hoaug-tran/CirrusAudioFixup/releases) · [Installation](#installation) · [Supported hardware](#supported-hardware) · [Troubleshooting](#troubleshooting) · [Build from source](#build-from-source)

</div>

> [!NOTE]
> **Supported laptops** work out of the box with no extra boot arguments.
> If you are bringing up an unverified machine or diagnosing a problem, add `-cirrusro -cirrusdbg` to inspect hardware safely in read-only mode.

> [!WARNING]
> **Disclaimer:** Use at your own risk. The software is provided without warranty; the authors and copyright holders accept no liability for damage or data loss arising from its use. See [LICENSE](LICENSE).

CirrusAudioFixup enables internal speakers driven by Cirrus Logic smart amplifiers on macOS. It handles amplifier initialization, DSP firmware, speaker tuning, playback and sleep/wake over I2C or native SPI.

**CS35L41 and CS35L56 are currently supported over I2C and SPI.** See [amplifier families](#amplifier-families) for other models.

AppleHDA and AppleALC provide the default codec route (including `SimpleHDA` on macOS 26+); standalone HDA audio kexts (`NMXAudio`, `VoodooHDA`, `HDAUniversal`, etc.) are also supported via `-cirrushda` — see [supported host HDA audio drivers](#host-hda-audio-drivers). CirrusAudioFixup manages the amplifiers on that route. Firmware and tuning are embedded in the kext, with no separate firmware installation or userspace service.

---

## Contents

- [Supported hardware](#supported-hardware)
- [macOS compatibility](#macos-compatibility)
- [Sound compared with Windows](#sound-compared-with-windows)
- [Identify I2C or SPI](#identify-i2c-or-spi)
- [Requirements](#requirements)
- [Installation](#installation)
- [Update or remove](#update-or-remove)
- [How it works](#how-it-works)
- [Boot arguments](#boot-arguments)
- [Status and diagnostics](#status-and-diagnostics)
- [Troubleshooting](#troubleshooting)
- [Collect Windows or Linux data](#collect-windows-or-linux-data)
- [Adding hardware support](#adding-hardware-support)
- [Build from source](#build-from-source)
- [Sources and acknowledgments](#sources-and-acknowledgments)
- [License](#license)

## Supported hardware

### Amplifier families

| Amplifier               | Status      | Details                                                                                 |
| ----------------------- | ----------- | --------------------------------------------------------------------------------------- |
| **CS35L41**             | **Working** | Revision B2; I2C and SPI; verified board profiles, DSP firmware, tuning and calibration |
| CS35L45                 | Unsupported | Requires a dedicated amplifier driver                                                   |
| CS35L51                 | Unsupported | Requires a dedicated amplifier driver                                                   |
| **CS35L56**             | **Working** | Revision B0; I2C and SPI; verified board profiles, DSP firmware, tuning and calibration |
| Other Cirrus amplifiers | Unsupported | Additional families can use the shared framework                                        |

### Supported laptops

| Laptop                             | Subsystem ID | Amplifier | Bus | Codec  | Status  |
| ---------------------------------- | ------------ | --------- | --- | ------ | ------- |
| Alienware x17 R2                   | `1028:0B28`  | CS35L41   | SPI | ALC289 | Working |
| ASUS ROG Flow X13 GV302 (2023)     | `1043:1533`  | CS35L41   | I2C | ALC294 | Working |
| ASUS ROG Strix G16 G614JI          | `1043:1C9F`  | CS35L41   | SPI | ALC285 | Working |
| ASUS ROG Strix G17 G713P (2023)    | `1043:1D1F`  | CS35L41   | I2C | ALC294 | Working |
| ASUS Zenbook 14 UM3402Y            | `1043:1683`  | CS35L41   | I2C | ALC294 | Working |
| HP ENVY x360 15-ey0xxx             | `103C:8A31`  | CS35L41   | I2C | ALC245 | Working |
| HP ZBook Fury 16 G9                | `103C:89C6`  | CS35L41   | SPI | ALC245 | Working |
| Lenovo Legion 5 Pro 16ACH6H (2021) | `17AA:382B`  | CS35L41   | I2C | ALC287 | Working |
| Lenovo Legion 7 16ACHg6 (2021)     | `17AA:3847`  | CS35L41   | I2C | ALC287 | Working |
| Lenovo Legion 7 16IAX7 (2022)      | `17AA:386F`  | CS35L41   | I2C | ALC287 | Working |
| Lenovo Legion Slim 7 Gen 7 (2022)  | `17AA:3877`  | CS35L41   | I2C | ALC287 | Working |
| Lenovo ThinkBook 16P G5 IRX        | `17AA:38F9`  | CS35L41   | I2C | ALC287 | Working |
| ASUS ROG Zephyrus G14 GA403UV      | `1043:1B13`  | CS35L56   | I2C | ALC285 | Working |
| ASUS ROG Zephyrus G16 GU605MV      | `1043:1C63`  | CS35L56   | SPI | ALC285 | Working |
| Lenovo ThinkBook 16p G6 IAX        | `17AA:391E`  | CS35L56   | I2C | ALC287 | Working |

### Other boards and controller support

| Configuration                                   | Status                                                                                                                          |
| ----------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------- |
| Other `CSC3551` / `CSC3556` boards              | ACPI discovery available for supported properties; matching embedded firmware and board validation required                     |
| `CLSA0101` or an unknown legacy Lenovo identity | Automatic initialization disabled                                                                                               |
| Intel LPSS SPI                                  | Supported SPT, BXT, CNL, TGL and MTL (Meteor Lake) PCI profiles; controller identity selects the register family and root clock |
| AMD SPI                                         | `AMDI0061` and `AMDI0062`, V1/V2 command controllers; mode 0                                                                    |
| SPI chip select                                 | Native or supported GPIO-backed chip select, selected from firmware resources                                                   |
| SoundWire                                       | Not supported                                                                                                                   |
| Apple silicon                                   | Not supported                                                                                                                   |

Native SPI uses the built-in controller drivers and does **not** require VoodooI2C. I2C requires the addressed-transfer interface in the custom provider. Controller support alone does not establish that a laptop's speaker wiring and tuning are supported.

### Audio endpoints and responsibilities

| Endpoint                 | Responsible driver                            | Configuration notes                                                                                      |
| ------------------------ | --------------------------------------------- | -------------------------------------------------------------------------------------------------------- |
| Internal speakers        | CirrusAudioFixup + host codec route           | Requires a supported board profile and codec route; this kext loads DSP firmware and tuning              |
| 3.5 mm headphones        | Host HDA driver (AppleHDA + AppleALC default) | Jack routing and detection belong to the codec driver; CirrusAudioFixup follows the speaker-output state |
| Internal microphone      | Host HDA driver (AppleHDA + AppleALC default) | Input routing and gain are configured by the codec driver                                                |
| HDMI / DisplayPort audio | Host audio stack and GPU configuration        | Independent of the internal speaker amplifier driver                                                     |

The host HDA driver must configure the actual speaker output path for the machine. A matching codec name or a visible audio device alone is not enough: the route must reach the codec output feeding the Cirrus amplifiers.

## macOS compatibility

| macOS          | Status                      |
| -------------- | --------------------------- |
| Big Sur 11     | Supported deployment target |
| Monterey 12    | Supported deployment target |
| **Ventura 13** | **Confirmed working**       |
| **Sonoma 14**  | **Confirmed working**       |
| **Sequoia 15** | **Confirmed working**       |
| **Tahoe 26**   | **Confirmed working**       |

Builds target x86_64. Confirmed OS support applies to the working hardware configurations, not every laptop containing a Cirrus amplifier.

### Host HDA audio drivers

CirrusAudioFixup needs an operational HDA controller and codec route; it does not replace or install AppleHDA. In macOS 26 Tahoe, stock AppleHDA is absent, so choose one of the supported host HDA audio paths below:

| Host HDA driver                                             | Boot argument  | Status                       | Notes                                                                                                           |
| ----------------------------------------------------------- | -------------- | ---------------------------- | --------------------------------------------------------------------------------------------------------------- |
| **AppleHDA + AppleALC**                                     | None (default) | **Confirmed working**        | Native codec path on macOS 13–15, or restored `AppleHDA` via OpenCore injection on macOS 26 Tahoe               |
| **SimpleHDA** (+ AppleALC)                                  | None (default) | **Supported (default path)** | Restored `AppleHDA` stack on macOS 26 Tahoe (with or without its HAL plugin)                                    |
| **NMXAudio**                                                | `-cirrushda`   | **Confirmed working**        | Confirmed on macOS 26 Tahoe (`17AA:386F`); select internal analog output at 48,000 Hz                           |
| **VoodooHDA** (3.7.0x LE / BL, `WTLAudio`, `VoodooHDA-SOF`) | `-cirrushda`   | Opt-in (experimental)        | Supports system `IOAudioFamily` hooks (LE) and embedded `IOAudioFamily` registry sync (BL)                      |
| **HDAUniversal** (stock / aliased `IOAudioFamily`)          | `-cirrushda`   | Opt-in (experimental)        | Supports system `IOAudioFamily` hooks and SIP-injected/aliased `IOAudioFamily` registry sync                    |
| Other `IOAudioFamily`-based HDA kexts                       | `-cirrushda`   | Opt-in (experimental)        | Fail-closed; requires standard `IOAudioSelectorControl` (`ispk`/`hdpn`) and an unambiguous speaker audio engine |

Without `-cirrushda`, non-AppleHDA host drivers stay safely muted (`Cirrus_Playback_Route_Policy = ALT_AUDIO_DRIVER_OPT_IN_REQUIRED`).

## Sound compared with Windows

Windows sound depends on more than the amplifier driver. The manufacturer supplies speaker tuning, device calibration and, on some systems, extra processing such as EQ, loudness control, limiting or Nahimic effects. These can run in the amplifier DSP or in the [Windows audio effects chain](https://learn.microsoft.com/en-us/windows-hardware/drivers/audio/audio-processing-object-architecture).

CirrusAudioFixup loads the matching amplifier firmware and speaker tuning and applies supported calibration when available. It does not reproduce the complete OEM Windows effects chain, so the same laptop can sound different in macOS even with matching amplifier firmware.

Third-party EQ or convolution software on macOS can bring the tonal balance closer to Windows when configured from measured speaker response or correctly decoded OEM filter settings. A raw Windows DSP or calibration dump is not a ready-to-use EQ preset: amplifier calibration belongs in the matching driver/firmware path, and Windows effects need a compatible macOS equivalent.

Compare sound at matched output levels using the same track.

## Identify I2C or SPI

The supported Lenovo configurations (Legion and ThinkBook 16P G5/G6), ASUS Zenbook 14 UM3402Y, ASUS ROG Strix G17 G713P, ASUS ROG Flow X13 GV302, ASUS ROG Zephyrus G14 GA403UV and HP ENVY x360 15-ey0xxx use **I2C**. The listed HP ZBook Fury 16 G9, ASUS ROG Strix G16 G614JI, ASUS ROG Zephyrus G16 GU605MV and Alienware x17 R2 use **SPI**. Other models must be checked; the CPU vendor or `CSC3551`/`CSC3556` name does not tell you the bus.

If CirrusAudioFixup is already attached in macOS, run:

```bash
ioreg -lw0 -p IOService -r -c CirrusAudioFixup | grep '"Cirrus_Bus"'
```

`"Cirrus_Bus" = "I2C"` means I2C; `"SPI"` means SPI. No output means the service was not found or did not publish the property. `ACPI_UNRESOLVED` means resource detection failed, not that either bus was selected.

Before installing, boot Linux with its working Cirrus driver and run:

```bash
for bus in i2c spi; do
    for device in /sys/bus/"$bus"/devices/*; do
        [ -L "$device/driver" ] || continue
        driver=$(readlink -f "$device/driver") || continue
        case "$driver" in
            *cs35l*) printf '%s: %s\n' "$bus" "${device##*/}" ;;
        esac
    done
done
```

The first field identifies the bus of each bound Cirrus device. If nothing appears, the Linux driver may not be bound. Use `sudo bash Tools/Collectors/collect_audio_amp_linux.sh` to collect the device and ACPI information; do not guess which bus to configure. The driver selects the bus automatically once it has valid resources.

## Requirements

| Component                                                                                                       | I2C                                   | SPI                                   |
| --------------------------------------------------------------------------------------------------------------- | ------------------------------------- | ------------------------------------- |
| OpenCore with a working macOS installation                                                                      | Required                              | Required                              |
| Lilu 1.7.2 or newer                                                                                             | Required                              | Required                              |
| Working host HDA audio driver with the correct speaker route (`AppleHDA` + `AppleALC` default, or `-cirrushda`) | Required for the supported audio path | Required for the supported audio path |
| Custom VoodooI2C addressed-transfer provider                                                                    | Required                              | Not required                          |
| Supported serial-bus controller and ACPI resources                                                              | Required                              | Required                              |
| Matching board configuration, firmware and speaker tuning                                                       | Required                              | Required                              |

The I2C provider requires a `VoodooI2C.kext` build that exposes `VoodooI2CTransfer` on `VoodooI2CDeviceNub` (see [`docs/hardware/i2c_provider.md`](docs/hardware/i2c_provider.md)). Support has been submitted upstream in [VoodooI2C/VoodooI2C#601](https://github.com/VoodooI2C/VoodooI2C/pull/601); until an official VoodooI2C release includes it, use a build from [hoaug-tran/VoodooI2C](https://github.com/hoaug-tran/VoodooI2C). Use the compatible provider and controller components for your platform; the VoodooI2C version number alone does not establish compatibility.

> [!IMPORTANT]
> Supported machines do not need an amplifier SSID override, a bus-selection argument or DSP bypass for normal playback. The host HDA driver (`AppleHDA` + `AppleALC` by default, or a standalone kext with `-cirrushda`) must provide the correct speaker route first; CirrusAudioFixup then manages the amplifiers on that path.

## Installation

### 1. Get the kext

Download the appropriate package from **[Releases](https://github.com/hoaug-tran/CirrusAudioFixup/releases)**. Use **Release** for everyday use and **Debug** when collecting detailed diagnostics. Development builds are available from [Actions](https://github.com/hoaug-tran/CirrusAudioFixup/actions/workflows/build.yml).

Firmware is already compiled into `CirrusAudioFixup.kext`. Do not copy `.wmfw`, `.bin` or `.bincfg` files into the EFI partition or macOS filesystem for runtime loading.

### 2. Configure OpenCore

Copy `CirrusAudioFixup.kext` to `EFI/OC/Kexts` and add this entry under `Kernel → Add`:

| Key              | Value                             |
| ---------------- | --------------------------------- |
| `BundlePath`     | `CirrusAudioFixup.kext`           |
| `ExecutablePath` | `Contents/MacOS/CirrusAudioFixup` |
| `PlistPath`      | `Contents/Info.plist`             |
| `Enabled`        | `True`                            |
| `Arch`           | `x86_64`                          |

Load `Lilu.kext` before `AppleALC.kext` and `CirrusAudioFixup.kext`.

| Your amplifier bus | What to load                                                                                           |
| ------------------ | ------------------------------------------------------------------------------------------------------ |
| **I2C**            | Lilu → AppleALC (or standalone HDA kext) → custom VoodooI2C → CirrusAudioFixup                         |
| **SPI**            | Lilu → AppleALC (or standalone HDA kext) → CirrusAudioFixup; VoodooI2C is not needed for the amplifier |

For I2C, install the complete [VoodooI2C package with `VoodooI2CTransfer` support](https://github.com/hoaug-tran/VoodooI2C) and load CirrusAudioFixup after VoodooI2C. See [how to identify the bus](#identify-i2c-or-spi) if you are unsure.

Keep existing ACPI and controller configuration required by the machine. No fixed namespace such as `_SB.I2C0` is required across all supported boards. Remove duplicate CirrusAudioFixup entries and validate the OpenCore configuration after changing it.

### 3. Verify the host HDA driver and speaker route

The host HDA driver must provide the output path feeding the amplifiers. Working headphones or a visible audio device do not prove the internal speaker route is correct.

- **Standalone HDA kexts (`NMXAudio`, `VoodooHDA`, `HDAUniversal`, etc.):** Add `-cirrushda` to OpenCore `boot-args`, select the internal speaker output (for example, `Realtek (0x0287) (Internal Analog)` on `NMXAudio`) at **48,000 Hz** in Audio MIDI Setup, and confirm `Cirrus_Audio_Driver` and `Cirrus_Playback_Route_Policy = SPEAKER_OUTPUT_SELECTED` in `ioreg`.
- **AppleHDA + AppleALC / SimpleHDA (default):** Check the currently active `layout-id`:

```bash
ioreg -lw0 -p IODeviceTree | grep -E 'layout-id|"alc-layout-id"'
```

Convert the returned hex value (e.g. `<15 00 00 00>`) to decimal (`0x15` = 21). You can override it temporarily for testing with the `alcid=<id>` boot argument without editing OpenCore `config.plist`.

Use the **[codec dump and AppleALC route guide](docs/hardware/codec_route.md)** to:

- Save the HDA codec dump from Linux on the same machine.
- Match its converter, selector/mixer and output pin nodes against the active files in [AppleALC Resources](https://github.com/acidanthera/AppleALC/tree/master/Resources).
- Check `Info.plist`, `PathMapRef`, `PathMapID` and `NodeID`, then select the intended output in macOS.
- Distinguish amplifier issues from pin route mismatches (e.g. headphones work but speakers stay silent despite `Cirrus_Driver_Verdict = READY_DSP`).

Choose the route from the machine's connections; do not copy an audio configuration based only on the codec name.

### 4. Verification and playback

If your machine is in [supported laptops](#supported-laptops), no extra boot arguments are needed: restart and test audio directly.

Cirrus smart amplifiers strictly require **48 kHz** hardware audio clocking. If there is no sound or audio is distorted, open **Audio MIDI Setup** (`/Applications/Utilities/Audio MIDI Setup.app`), select **Internal Speakers**, and set the format to **48,000 Hz** (2 ch 16-bit or 24-bit).

For untested machines or troubleshooting, add these arguments to inspect hardware in read-only mode first:

```text
-cirrusro -cirrusdbg
```

In read-only mode, no speaker output is produced yet. Run:

```bash
ioreg -lw0 -p IOService -r -c CirrusAudioFixup
sudo dmesg > ~/Desktop/cirrus-dmesg.txt
```

Inspect the `ioreg` output. For supported two-amplifier configurations, check:

| Field                                                                                                  | Expected result                                                             |
| ------------------------------------------------------------------------------------------------------ | --------------------------------------------------------------------------- |
| Laptop and board identity                                                                              | Match a row in [supported laptops](#supported-laptops)                      |
| `Cirrus_Driver_Verdict`                                                                                | `READY_DSP` (normal) or `READ_ONLY` (with `-cirrusro`)                      |
| `Cirrus_Bus`                                                                                           | `I2C` or `SPI` (matching the [supported laptops](#supported-laptops) table) |
| `Cirrus_Detected_Amplifiers`                                                                           | `2`                                                                         |
| `Cirrus_I2C_0_DeviceID` / `Cirrus_I2C_1_DeviceID`, or the corresponding `Cirrus_SPI_*_DeviceID` fields | Both `0x35A40` (CS35L41) or `0x35A56` (CS35L56)                             |
| The corresponding `_0_Probe_Return` and `_1_Probe_Return` fields                                       | Both `0` (successful reads)                                                 |
| `Cirrus_Attach_First_Reason`                                                                           | Absent or `NONE`                                                            |
| `Cirrus_Diag_FirstFailure_*`                                                                           | Absent or `OK`; any named failure needs investigation                       |

**Stop if a device is missing, an ID differs or a read fails.**

Once verified, remove `-cirrusro` and restart to allow normal playback. Test left/right speaker output at low volume, then verify headphones and sleep/wake. Remove `-cirrusdbg` when Release logging is no longer needed.

## Update or remove

**Update:** save the working kext and OpenCore configuration, replace the complete `CirrusAudioFixup.kext` bundle, then repeat the first-boot checks. Verify the loaded version after restarting; replacing a file does not change the driver already running.

**Disable:** add `-cirrusoff` and restart, or set the CirrusAudioFixup `Kernel → Add` entry to `Enabled = False`. To remove it, disable the entry before deleting its bundle. Internal speakers that depend on this driver will stop working.

Use a restart to change drivers; the Lilu hooks do not support live unloading. If startup fails, boot the backup EFI and restore the previous bundle and configuration.

## How it works

The audio path and the control path serve different purposes:

```mermaid
flowchart TD
    A[Applications and system audio] --> B[CoreAudio]
    B --> C[Host HDA audio driver]
    C --> D[HDA controller and codec]
    D -->|ASP / I2S audio samples| E[Cirrus smart amplifiers]
    E --> F[Internal speakers]
    D -.->|Output stream and route state| G[CirrusAudioFixup runtime]
    G --> H[Amplifier driver]
    H --> I[I2C via custom VoodooI2C]
    H --> J[Native Intel or AMD SPI]
    I -->|Registers and firmware| E
    J -->|Registers and firmware| E
```

I2C and SPI transfer register commands and firmware; they do not carry the speaker PCM stream. The shared runtime coordinates the amplifier group, while dedicated CS35L41 and CS35L56 drivers own their respective register maps, firmware handling and power sequences.

### Initialization and playback sequence

| Stage            | Driver behavior                                                                                             |
| ---------------- | ----------------------------------------------------------------------------------------------------------- |
| Discover         | Match the provider, serial-bus resources and approved board identity; require the configured endpoints      |
| Initialize       | Release authorized reset, verify silicon identity and revision, unpack trims and apply errata               |
| Configure        | Set clocks, ASP, GPIO functions and the board's supported boost topology                                    |
| Load DSP         | Select matching firmware and channel coefficients, parse their memory layout, upload and verify DSP state   |
| Prepare playback | Observe the supported HDA output; prepare the amplifier group while muted                                   |
| Commit playback  | Verify power and signal-path registers before unmuting; roll back the group on failure                      |
| Stop             | Mute, pause the DSP as required, power down and verify idle                                                 |
| Sleep / wake     | Quiesce amplifiers and release controller resources; re-establish initialization and firmware state on wake |

Runtime power, PLL and mailbox waits progress through timed phases. Protection and I/O failures disable output and remain recorded. Recovery is limited to supported transient PLL loss; it does not discard unrelated failures.

### Current audio limits

The HDA format gate accepts **48 kHz PCM (stereo or quad-channel format `0x0033`) with 16-, 20- or 24-bit samples**. ASP uses a **3.072 MHz bit clock, 32-bit slots and 24-bit words**. CoreAudio can resample music or application audio before it reaches the hardware; a 44.1 kHz hardware stream is not accepted.

Current board discovery supports up to two endpoints with distinct left/right channel positions for CS35L41 and CS35L56. Supported power topologies include external boost (continuous and switched) and ACPI internal boost. Quad-amplifier topologies (4 physical Cirrus smart amps), shared boost and external GPIO-controlled VSPK switches are not currently supported. Silicon support requires CS35L41 revision B2 or CS35L56 revision B0.

## Boot arguments

**Supported laptops need no CirrusAudioFixup boot arguments for normal playback** (AppleALC still needs the correct codec route). When bringing up an unverified machine or troubleshooting, start with `-cirrusro -cirrusdbg`.

| Argument       | When to use it                                                                                                                                                                                                    |
| -------------- | ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `-cirrusoff`   | Disable attachment while isolating a boot or driver problem                                                                                                                                                       |
| `-cirrusdbg`   | Enable routine driver logs in a Release build; Debug already enables them                                                                                                                                         |
| `-cirrusro`    | Inspect hardware without amplifier register writes, platform reset or normal initialization; playback stays disabled                                                                                              |
| `-cirrusnodsp` | Test the direct DAC path during controlled bring-up (CS35L41 only); skips DSP firmware and removes DSP acoustic protection                                                                                        |
| `-cirrushda`   | Opt in to non-AppleHDA host audio kexts on macOS 26+ (`NMXAudio`, `VoodooHDA` LE/BL, `WTLAudio`, `VoodooHDA-SOF`, `HDAUniversal`, generic `IOAudioFamily`); not needed for `AppleHDA` + `AppleALC` or `SimpleHDA` |

For a diagnostic capture, start with `-cirrusdbg`. Use `-cirrusdbg -cirrusro` when the board has not been validated. Remove diagnostic arguments after testing.

Stage stops, register-dump options, speaker identity and measured-calibration overrides are documented in the **[complete boot argument reference](docs/diagnostics/boot_arguments.md)**. They are not a recommended preset for normal use.

## Status and diagnostics

### Inspect the driver

```bash
ioreg -lw0 -p IOService -r -c CirrusAudioFixup
sudo kmutil showloaded
system_profiler SPAudioDataType
```

Query the `CirrusAudioFixup` service in **IOService**. A matching ACPI node alone does not establish successful attachment. If the service is absent, inspect loaded kexts, provider attachment and kernel logs first.

| Property                                                             | What to inspect                                                       |
| -------------------------------------------------------------------- | --------------------------------------------------------------------- |
| `Cirrus_Driver_Verdict`                                              | Overall initialization and power state                                |
| `Cirrus_Detected_Amplifiers`                                         | Discovered count; compare with the configured topology                |
| `Cirrus_Communication_Status` / `Cirrus_Amplifier_Status`            | Transport readiness versus amplifier readiness                        |
| `Cirrus_Audio_Driver` / `Cirrus_Playback_Route_Policy`               | Detected host HDA driver and speaker-route gate status                |
| `Cirrus_Playback_Verdict_<channel>`                                  | Per-amplifier playback state                                          |
| `Cirrus_Diag_FirstFailure_<channel>`                                 | Original failure, preserved through later cleanup                     |
| `Cirrus_Attach_First_*` / `Cirrus_Attach_Latest_*`                   | Attachment stage, reason and original return value                    |
| `Cirrus_Speaker_ID_<channel>` / `Cirrus_Speaker_ID_Source_<channel>` | Speaker identity and its source                                       |
| `Cirrus_Calibration_Status_<channel>`                                | Whether measured calibration was applied or unavailable               |
| `Cirrus_Build_Configuration`                                         | Debug or Release; compare the loaded build with the intended artifact |

Use the channel suffixes actually published by the service: legacy CS35L41 profiles use `left` and `right`, discovered CS35L41 endpoints use `i2c0`/`i2c1` or `spi0`/`spi1`, and CS35L56 publishes per-amplifier state under `Cirrus_CS35L56_<index>_State` and `Cirrus_CS35L56_<index>_Calibration`.

See the [verdict reference](docs/diagnostics/diagnostics.md#4-driver-and-playback-verdicts) for initialization and playback states. `READY_DSP` confirms DSP initialization; listen to both channels to check actual output.

### Capture logs and diagnostics

The simplest way to save driver logs:

```bash
sudo dmesg > ~/Desktop/cirrus-dmesg.txt
```

> [!TIP]
> If `dmesg` does not show any `CirrusAudioFixup:` logs (Apple suppresses routine kernel logs on modern macOS), install **[DebugEnhancer](https://github.com/acidanthera/DebugEnhancer)** and add the boot argument `-dbgenhdbg`.

To collect a full evidence archive with IORegistry trees, system details and logs:

```bash
sudo bash Tools/Collectors/collect_macos.sh
```

The collector creates a ZIP archive on your Desktop.

## Troubleshooting

| Problem                                       | Checks                                                                                                                                                                                                                                               |
| --------------------------------------------- | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| No sound or distorted audio                   | In **Audio MIDI Setup** (`/Applications/Utilities/Audio MIDI Setup.app`), set **Internal Speakers** format to **48,000 Hz**.                                                                                                                         |
| No driver logs appear in `dmesg`              | Install **[DebugEnhancer](https://github.com/acidanthera/DebugEnhancer)** and add boot-arg `-dbgenhdbg`.                                                                                                                                             |
| No internal speaker output                    | Confirm the host HDA driver provides the speaker route (add `-cirrushda` if using a non-AppleHDA kext and `Cirrus_Playback_Route_Policy` is `ALT_AUDIO_DRIVER_OPT_IN_REQUIRED`), then check dependencies, driver service and both amplifier verdicts |
| I2C provider missing or transfers fail        | Use the custom provider's `main` branch; check controller components, ACPI resources and native I/O errors                                                                                                                                           |
| SPI initialization fails                      | Check controller identity, PCI association, ACPI endpoint/chip-select/reset resources and transfer failures                                                                                                                                          |
| Only one speaker works                        | Verify endpoint count, channel positions and separate left/right coefficients                                                                                                                                                                        |
| Firmware is missing                           | Check board and speaker identity against embedded resources; an unrelated SSID override does not supply compatible firmware                                                                                                                          |
| Playback is rejected                          | Check the actual HDA stream is supported 48 kHz (stereo or 4-channel `0x0033`) and the speaker output is selected                                                                                                                                    |
| No sound after wake                           | Capture power, communication, HDA and amplifier state immediately after wake; verify firmware initialization repeated                                                                                                                                |
| Click or pop during output/microphone changes | Capture before/after state and timestamps; check codec routing and playback transitions together; stop repeated testing if the pop is loud                                                                                                           |
| DSP bypass changes loudness or tone           | Verify matching program and speaker tuning; bypass is not a sound-quality mode                                                                                                                                                                       |
| Microphone clips                              | Check codec input gain and routing in AppleALC; amplifier gain does not control the microphone                                                                                                                                                       |

For a named failure, use the [failure-code reference](docs/diagnostics/diagnostics.md#5-failure-codes) and keep the first native I/O error.

## Collect Windows or Linux data

Use these tools when checking a new machine, comparing OEM settings or reporting a problem. They collect evidence; they do not install drivers or convert Windows effects into macOS presets.

| System  | Tool                                                                          | Default output                                                 |
| ------- | ----------------------------------------------------------------------------- | -------------------------------------------------------------- |
| Windows | [Collect-AudioAMP-Windows.ps1](Tools/Collectors/Collect-AudioAMP-Windows.ps1) | New folder and ZIP in Documents                                |
| Linux   | [collect_audio_amp_linux.sh](Tools/Collectors/collect_audio_amp_linux.sh)     | New folder and `.tar.gz` in the invoking user's home directory |

**Windows:** open Windows PowerShell as Administrator in the repository folder:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\Tools\Collectors\Collect-AudioAMP-Windows.ps1
```

**Linux:** run from the repository folder:

```bash
sudo bash Tools/Collectors/collect_audio_amp_linux.sh
```

Windows collects audio/AMP devices, installed INF files, selected registry settings, recent events and the named Cirrus/HP EFI calibration variables when available. Linux collects audio devices, codec dumps, bus/controller information, ACPI tables, available amplifier regmap snapshots, EFI calibration variables and audio logs. Neither guarantees a complete DSP-memory dump or every OEM setting.

Add `-IncludeDriverFiles` on Windows or `--include-firmware` on Linux when matching driver/firmware files are needed. Both default to a 24 MiB collection budget and record missing or skipped data in `status.json`. See [collector options](docs/guides/audio_collectors.md) for output paths, limits and optional tracing.

## Adding hardware support

For a new board or amplifier family, follow [the contribution requirements](CONTRIBUTING.md). Include matching Linux/Windows data, firmware and board wiring. Importing firmware alone does not add hardware support.

The [firmware catalog](docs/firmware/README.md) documents pinned upstream coverage, production-resource precedence, reproducible generation and validation limits.

If your laptop is not listed above, you can check whether it is already recognized in the hardware catalog by running `python3 Tools/Hardware/onboard_board.py --inspect <SSID>` (for example, `103C:8A28`) or by inspecting the `Cirrus_Candidate_*` fields in IORegistry (see [checking support status for unlisted laptops](docs/diagnostics/diagnostics.md#checking-support-status-for-unlisted-laptops)). Catalog lookup is informational only and never enables unverified hardware.

## Build from source

### Dependencies and build

Use macOS with Xcode, its command-line developer tools, Python 3 and Git. The project targets x86_64 and pins its kernel SDK and Lilu headers:

```bash
git clone https://github.com/hoaug-tran/CirrusAudioFixup.git
cd CirrusAudioFixup

git clone https://github.com/acidanthera/MacKernelSDK.git MacKernelSDK
git -C MacKernelSDK checkout 7af1933c27aefcbdf4809ee44478829aad30f9c1

git clone https://github.com/acidanthera/Lilu.git Lilu
git -C Lilu checkout e4748cc081bf060302c7d3c44a643ce1d11b7e1d

bash Tools/Build/build_macos.sh
```

Check out the intended CirrusAudioFixup branch or tag before building. The script runs host regressions, builds Debug and Release, verifies bundle metadata, x86_64 architecture, kernel class metadata and matching dSYM UUIDs. It does not install or load the result.

| Configuration | Optimization | Routine logging           | Output                                      |
| ------------- | ------------ | ------------------------- | ------------------------------------------- |
| Release       | `-Os`        | Enabled with `-cirrusdbg` | `build/Local-Release/CirrusAudioFixup.kext` |
| Debug         | `-O0`        | Enabled by default        | `build/Local-Debug/CirrusAudioFixup.kext`   |

Both builds retain diagnostic symbols and matching dSYMs. Essential identity, firmware, protection and playback checks remain enabled in both configurations.

### Host tests

```bash
python3 Tests/run.py
```

Fixtures cover register access, firmware parsing, OTP/errata, controller ownership, ACPI discovery, calibration, playback transitions, PM, failure rollback and full stereo DSP end-to-end replay across all 15 supported laptops. Some tests deliberately inject errors; judge the result by assertions and exit status. C++ compilers and shell tools are required. Sanitizer variants run where supported; Windows explicitly skips unavailable ASan/UBSan runtimes.

Host tests establish tested source behavior. Load compatibility, physical stereo output and sleep/wake must also be checked with the resulting macOS bundle.

## Sources and acknowledgments

Thanks to **Cirrus Logic**, the **Linux ALSA/ASoC contributors**, **Acidanthera**, the **VoodooI2C team**, and everyone contributing hardware tests, logs and fixes.

### Driver and platform references

| Source                                                                                                                                                                                                                                             | Used for                                                         |
| -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | ---------------------------------------------------------------- |
| [Linux CS35L41 HDA driver](https://github.com/torvalds/linux/blob/v6.12/sound/pci/hda/cs35l41_hda.c)                                                                                                                                               | Firmware selection and HDA amplifier lifecycle                   |
| [Linux CS35L41 board properties](https://github.com/torvalds/linux/blob/v6.12/sound/pci/hda/cs35l41_hda_property.c)                                                                                                                                | Board identities, speaker configuration and property corrections |
| [Linux CS35L41 library](https://github.com/torvalds/linux/blob/v6.12/sound/soc/codecs/cs35l41-lib.c) and [register definitions](https://github.com/torvalds/linux/blob/v6.12/include/sound/cs35l41.h)                                              | OTP trims, B2 errata, boost and register definitions             |
| [Linux CS35L56 HDA driver](https://github.com/torvalds/linux/blob/v6.12/sound/pci/hda/cs35l56_hda.c)                                                                                                                                               | CS35L56 firmware selection and HDA amplifier lifecycle           |
| [Linux CS35L56 library and registers](https://github.com/torvalds/linux/blob/v6.12/sound/soc/codecs/cs35l56.c) and [header](https://github.com/torvalds/linux/blob/v6.12/include/sound/cs35l56.h)                                                  | CS35L56 registers, mailbox controls and power sequences          |
| [Linux Cirrus DSP support](https://github.com/torvalds/linux/tree/v6.12/drivers/firmware/cirrus)                                                                                                                                                   | WMFW formats and DSP control/memory handling                     |
| [Intel LPSS](https://github.com/torvalds/linux/blob/v6.12/drivers/mfd/intel-lpss-pci.c), [SPI drivers](https://github.com/torvalds/linux/tree/v6.12/drivers/spi) and [AMD SPI](https://github.com/torvalds/linux/blob/v6.12/drivers/spi/spi-amd.c) | Native controller profiles and transfer behavior                 |
| [linux-firmware](https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git/tree/cirrus) and matching OEM packages                                                                                                                | Program firmware and board/speaker coefficients                  |

### macOS projects

- [Lilu](https://github.com/acidanthera/Lilu) - kernel patching and integration framework.
- [AppleALC](https://github.com/acidanthera/AppleALC) - host codec support.
- [MacKernelSDK](https://github.com/acidanthera/MacKernelSDK) - kernel headers and build support.
- [VoodooI2C](https://github.com/VoodooI2C/VoodooI2C) - I2C controller framework; `VoodooI2CTransfer` support is submitted upstream in [VoodooI2C/VoodooI2C#601](https://github.com/VoodooI2C/VoodooI2C/pull/601) and currently built from [hoaug-tran/VoodooI2C](https://github.com/hoaug-tran/VoodooI2C).
- [OpenCorePkg](https://github.com/acidanthera/OpenCorePkg) - bootloader and kernel extension injection.

## License

Free for non-commercial use. See [LICENSE](LICENSE). Embedded Cirrus Logic firmware payloads are redistributed unmodified for Cirrus devices under [LICENSE.cirrus](LICENSE.cirrus) and [docs/firmware/WHENCE.cirrus](docs/firmware/WHENCE.cirrus), which are packaged inside `CirrusAudioFixup.kext/Contents/Resources/`.
