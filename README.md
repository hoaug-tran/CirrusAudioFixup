<div align="center">

# CirrusAudioFixup

**Cirrus Logic smart amplifier support for macOS**

I2C and SPI · Intel and AMD · x86_64

[![Build](https://github.com/hoaug-tran/CirrusAudioFixup/actions/workflows/build.yml/badge.svg?branch=develop)](https://github.com/hoaug-tran/CirrusAudioFixup/actions/workflows/build.yml)
[![Release](https://img.shields.io/github/v/release/hoaug-tran/CirrusAudioFixup?style=flat-square&color=5865a0)](https://github.com/hoaug-tran/CirrusAudioFixup/releases)
[![macOS](https://img.shields.io/badge/macOS-Ventura_13_%E2%80%94_Tahoe_26-2f6f91?style=flat-square)](#macos-compatibility)
[![License](https://img.shields.io/badge/license-GPL--2.0--only-555555?style=flat-square)](LICENSE)

[Download](https://github.com/hoaug-tran/CirrusAudioFixup/releases) · [Installation](#installation) · [Supported hardware](#supported-hardware) · [Troubleshooting](#troubleshooting) · [Build from source](#build-from-source)

</div>

CirrusAudioFixup enables internal speakers driven by Cirrus Logic CS35L41 and CS35L56 smart amplifiers on macOS. It starts the amplifiers over I2C or native SPI, loads their DSP firmware and speaker tuning, and manages playback, sleep and wake.

The audio itself still passes through the Realtek codec, which is handled by AppleHDA with AppleALC or by [another HDA driver](#hda-drivers). Firmware and tuning are built into the kext, so there is nothing else to install and no background service.

> [!WARNING]
> Use at your own risk. The software is provided without warranty, and the authors accept no liability for damage or data loss arising from its use. See [LICENSE](LICENSE).

## Contents

- [Supported hardware](#supported-hardware)
- [macOS compatibility](#macos-compatibility)
- [Requirements](#requirements)
- [Installation](#installation)
- [Update or remove](#update-or-remove)
- [How it works](#how-it-works)
- [Boot arguments](#boot-arguments)
- [Status and diagnostics](#status-and-diagnostics)
- [Troubleshooting](#troubleshooting)
- [Sound compared with Windows](#sound-compared-with-windows)
- [Adding hardware support](#adding-hardware-support)
- [Build from source](#build-from-source)
- [Sources and acknowledgments](#sources-and-acknowledgments)
- [License](#license)

## Supported hardware

### Working laptops

| Laptop | Subsystem ID | Amplifier | Bus | Codec |
| --- | --- | --- | --- | --- |
| Alienware x17 R2 | `1028:0B28` | CS35L41 | SPI | ALC289 |
| ASUS ROG Flow X13 GV302 (2023) | `1043:1533` | CS35L41 | I2C | ALC294 |
| ASUS ROG Strix G16 G614JI | `1043:1C9F` | CS35L41 | SPI | ALC285 |
| ASUS ROG Strix G17 G713P (2023) | `1043:1D1F` | CS35L41 | I2C | ALC294 |
| ASUS ROG Zephyrus G14 GA403UV | `1043:1B13` | CS35L56 | I2C | ALC285 |
| ASUS ROG Zephyrus G16 GU605MV | `1043:1C63` | CS35L56 | SPI | ALC285 |
| ASUS Zenbook 14 UM3402Y | `1043:1683` | CS35L41 | I2C | ALC294 |
| HP Elite x360 830 G10 | `103C:8B43` | CS35L41 | SPI | ALC245 |
| HP ENVY x360 15-ey0xxx | `103C:8A31` | CS35L41 | I2C | ALC245 |
| HP ZBook Fury 16 G9 | `103C:89C6` | CS35L41 | SPI | ALC245 |
| Lenovo Legion 5 Pro 16ACH6H (2021) | `17AA:382B` | CS35L41 | I2C | ALC287 |
| Lenovo Legion 7 16ACHg6 (2021) | `17AA:3847` | CS35L41 | I2C | ALC287 |
| Lenovo Legion 7 16IAX7 (2022) | `17AA:386F` | CS35L41 | I2C | ALC287 |
| Lenovo Legion Slim 7 Gen 7 (2022) | `17AA:3877` | CS35L41 | I2C | ALC287 |
| Lenovo ThinkBook 16P G5 IRX | `17AA:38F9` | CS35L41 | I2C | ALC287 |
| Lenovo ThinkBook 16p G6 IAX | `17AA:391E` | CS35L56 | I2C | ALC287 |

### Untested laptops

The driver also starts the amplifiers of laptops whose wiring and firmware it knows, but nobody has confirmed the sound on them yet. List them with `python3 Tools/Hardware/onboard_board.py --list-ready`. Other laptops work the same way if ACPI describes the wiring and the [firmware catalog](docs/firmware/README.md) has their files.

On any other laptop, including those with four amplifiers, the driver leaves the amplifiers off and reports `UNSUPPORTED_PLATFORM`. See [adding hardware support](#adding-hardware-support).

### Amplifiers and controllers

| Component | Support |
| --- | --- |
| CS35L41 | Revision B2, over I2C and SPI |
| CS35L56 | Revision B0, over I2C and SPI |
| Other Cirrus amplifiers | Not supported, including CS35L45 and CS35L51 |
| I2C | Through [VoodooI2C](docs/hardware/i2c_provider.md) with `VoodooI2CTransfer` |
| Intel SPI | Built-in driver for LPSS controllers: SPT, BXT, CNL, TGL and MTL |
| AMD SPI | Built-in driver for `AMDI0061`, `AMDI0062` and `AMDI0063`. It cannot drive the reset GPIO yet, which both amplifiers need on SPI, so they do not start |
| SPI chip select | Native or GPIO, as described in ACPI |
| Boost | Internal, or external with or without a switch. One amplifier may control the switch for both. The shared boost modes of the CS35L41 are not supported |
| Number of amplifiers | Two, one for each channel. Laptops with four are not supported |
| SoundWire, Apple silicon | Not supported |

### Audio outputs and inputs

| Device | Handled by |
| --- | --- |
| Internal speakers | CirrusAudioFixup and the HDA driver |
| 3.5 mm headphones and jack detection | HDA driver |
| Internal microphone and its gain | HDA driver |
| HDMI and DisplayPort | HDA driver and GPU configuration |

## macOS compatibility

| macOS | Status |
| --- | --- |
| Tahoe 26, Sequoia 15, Sonoma 14, Ventura 13 | Confirmed working |
| Monterey 12, Big Sur 11 | Untested |

### HDA drivers

| HDA driver | Boot&nbsp;argument | Status |
| --- | --- | --- |
| AppleHDA with AppleALC | None | Confirmed working |
| SimpleHDA with AppleALC | None | Supported on macOS 26 |
| NMXAudio | `-cirrushda` | Confirmed on macOS 26 with the Legion 7 16IAX7 |
| VoodooHDA 3.7.0x (LE and BL), WTLAudio, VoodooHDA-SOF | `-cirrushda` | Experimental |
| HDAUniversal and other `IOAudioFamily` drivers | `-cirrushda` | Experimental |

macOS 26 no longer includes AppleHDA. Use SimpleHDA, restore AppleHDA through OpenCore, or choose one of the other drivers. Drivers that need `-cirrushda` leave the speakers muted without it.

## Requirements

- OpenCore and a working macOS installation.
- [Lilu](https://github.com/acidanthera/Lilu) 1.7.2 or newer.
- One of the [HDA drivers](#hda-drivers) above, with a route to the codec pin that feeds the amplifiers.
- **I2C laptops only:** a VoodooI2C build with `VoodooI2CTransfer`. It is merged in [VoodooI2C/VoodooI2C#601](https://github.com/VoodooI2C/VoodooI2C/pull/601) and will be in the next VoodooI2C release. Until then, use the [VoodooI2C build from GitHub Actions](https://github.com/VoodooI2C/VoodooI2C/actions/runs/49455138626) or a build from [hoaug-tran/VoodooI2C](https://github.com/hoaug-tran/VoodooI2C/actions). See the [VoodooI2C guide](docs/hardware/i2c_provider.md).

### Identify I2C or SPI

The [laptop table](#working-laptops) lists the bus of each model. For another laptop, boot Linux with working speakers and run:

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

Each line shows the bus and name of an amplifier. If nothing is printed, Linux has not loaded a driver for them. The CPU and the ACPI name `CSC3551` or `CSC3556` do not tell you the bus.

## Installation

Keep a backup EFI that boots before you change anything.

### 1. Add the kext

Download the **Release** build from [Releases](https://github.com/hoaug-tran/CirrusAudioFixup/releases). Copy `CirrusAudioFixup.kext` to `EFI/OC/Kexts` and add it under `Kernel -> Add` in `config.plist`:

| Key | Value |
| --- | --- |
| `Arch` | `x86_64` |
| `BundlePath` | `CirrusAudioFixup.kext` |
| `Enabled` | `True` |
| `ExecutablePath` | `Contents/MacOS/CirrusAudioFixup` |
| `PlistPath` | `Contents/Info.plist` |

Keep the kexts in this order:

- **I2C:** Lilu → AppleALC or your HDA driver → VoodooI2C and its dependencies → CirrusAudioFixup
- **SPI:** Lilu → AppleALC or your HDA driver → CirrusAudioFixup

### 2. Set the audio route

- **AppleHDA or SimpleHDA:** set an AppleALC `layout-id` that reaches the internal speakers. The [codec route guide](docs/hardware/codec_route.md) lists the known layouts and explains how to find one. To try a layout without changing `DeviceProperties`, use `alcid=<id>`.
- **Other HDA drivers:** add `-cirrushda` to `boot-args`.

### 3. Restart and check

Open **Audio MIDI Setup**, select the internal speakers and set the format to **48,000 Hz**. Play something at low volume, then check both channels, headphones, and sound after sleep.

To see the state of the driver:

```bash
ioreg -lw0 -p IOService -r -c CirrusAudioFixup
```

| Property | Expected value |
| --- | --- |
| `Cirrus_Driver_Verdict` | `READY_DSP` |
| `Cirrus_Detected_Amplifiers` | `2` |
| `Cirrus_Bus` | `I2C` or `SPI`, as in the laptop table |
| `Cirrus_Playback_Route_Policy` | `SPEAKER_OUTPUT_SELECTED` while the speakers are selected |

`READY_DSP` means that the amplifiers have started. If you hear nothing, check the [codec route](docs/hardware/codec_route.md).

## Update or remove

To update, replace the whole `CirrusAudioFixup.kext` and restart.

To turn the driver off, add `-cirrusoff` or set its `Kernel -> Add` entry to `Enabled = False`, then restart. Disable the entry before you delete the kext. The driver cannot be unloaded while macOS is running.

## How it works

```mermaid
flowchart TD
    A[Applications and system audio] --> B[CoreAudio]
    B --> C[Host HDA audio driver]
    C --> D[HDA controller and codec]
    D -->|ASP / I2S audio samples| E[Cirrus smart amplifiers]
    E --> F[Internal speakers]
    D -.->|Output stream and route state| G[CirrusAudioFixup runtime]
    G --> H[Amplifier driver]
    H --> I[I2C via VoodooI2C]
    H --> J[Native Intel or AMD SPI]
    I -->|Registers and firmware| E
    J -->|Registers and firmware| E
```

Audio samples travel from the codec to the amplifiers over I2S. I2C and SPI carry only register access and firmware. The driver follows the HDA stream and the selected output, and starts or stops the amplifiers to match.

### Startup and playback

| Stage | What the driver does |
| --- | --- |
| Discover | Reads the ACPI resources and subsystem ID, and continues only on a known board with both amplifiers present |
| Initialize | Resets the amplifiers, checks the chip ID and revision, and applies OTP trim and errata |
| Configure | Sets up the PLL, audio port, GPIOs and boost converter for the board |
| Load the DSP | Uploads the firmware and the tuning of each channel, applies the factory calibration and starts the DSP |
| Start playback | Powers up both amplifiers while muted, checks their registers, then unmutes them. If one fails, both are muted |
| Stop playback | Mutes, pauses the DSP, powers down and checks the idle state |
| Sleep and wake | Shuts the amplifiers down for sleep and starts them again on wake |

On a protection fault or a bus error the output is turned off and the first error is kept for diagnosis. The driver recovers by itself only from a brief loss of the audio clock, such as when switching from headphones.

### Audio format

The driver accepts **48 kHz** streams with 16, 20 or 24 bits, in stereo or in the four-channel HDA format `0x0033`. The amplifiers receive a 3.072 MHz bit clock with 32-bit slots and 24-bit samples. CoreAudio converts music with other sample rates, as long as the output itself is set to 48,000 Hz.

## Boot arguments

The working laptops need none of these with AppleHDA or SimpleHDA.

| Argument&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp; | Use |
| --- | --- |
| `-cirrushda` | Follow the speaker output of an HDA driver other than AppleHDA |
| `-cirrusdbg` | Log in detail in a Release build, for a bug report |
| `-cirrusoff` | Keep the driver from attaching, to rule it out as the cause of a boot problem |
| `-cirrusro` | Identify the amplifiers and read their registers without starting them. The speakers stay silent |
| `-cirrusnodsp` | Play through the CS35L41 without its DSP, which also removes the DSP speaker protection |
| `-cirrusphase` | Stop the startup after a named phase, for example `-cirrusphase=probe` |
| `-cirrusnocal` | Ignore the factory calibration of a CS35L41 |

The [boot argument reference](docs/diagnostics/boot_arguments.md) covers all of them, including speaker ID, manual calibration and register dumps.

## Status and diagnostics

These properties of the `CirrusAudioFixup` service answer most questions:

| Property | Shows |
| --- | --- |
| `Cirrus_Driver_Verdict` | Overall state |
| `Cirrus_Attach_First_Reason` | Why the driver could not attach |
| `Cirrus_Diag_FirstFailure_<channel>` | First failure of an amplifier |
| `Cirrus_Playback_Verdict_<channel>` | Playback state of a CS35L41 |
| `Cirrus_CS35L56_<index>_State` | State of a CS35L56 |
| `Cirrus_Audio_Driver` | Detected HDA driver |
| `Cirrus_Calibration_Status_<channel>` | Whether factory calibration was applied to a CS35L41 |

The [diagnostics guide](docs/diagnostics/diagnostics.md) explains every verdict and failure code, and how to read the logs.

To report a problem, add `-cirrusdbg`, restart, reproduce it, and run this from a copy of the repository:

```bash
sudo bash Tools/Collectors/collect_macos.sh
```

Attach the ZIP from your Desktop to a [bug report](https://github.com/hoaug-tran/CirrusAudioFixup/issues/new/choose). It contains your serial number and hardware UUID, so review it first.

## Troubleshooting

| Problem | What to check |
| --- | --- |
| No sound, or distorted sound | The output format is 48,000 Hz in Audio MIDI Setup |
| Headphones work, speakers are silent | The AppleALC layout may not reach the amplifiers. See the [codec route guide](docs/hardware/codec_route.md) |
| Thin sound without bass | The layout may route only the tweeters. See [sound without bass](docs/hardware/codec_route.md#sound-without-bass) |
| Route policy is `ALT_AUDIO_DRIVER_OPT_IN_REQUIRED` | The HDA driver needs `-cirrushda` |
| I2C amplifiers are not found | The VoodooI2C build and kext order. See the [VoodooI2C guide](docs/hardware/i2c_provider.md) |
| SPI amplifiers are not found | `Cirrus_Attach_First_Reason`, and ACPI patches that change the SPI controller or its GPIOs |
| Verdict is not `READY_DSP` | The [verdict list](docs/diagnostics/diagnostics.md#driver-verdicts) |
| No sound after wake, or only one speaker works | Run the collector while it happens and report it |
| Distorted microphone | Input gain in the codec driver. This kext does not control the microphone |

## Sound compared with Windows

The kext uses the manufacturer's amplifier firmware, speaker tuning and factory calibration. It does not include the effects that run in Windows itself, such as Dolby Atmos, Waves MaxxAudio or Nahimic, so the same laptop can sound different in macOS. A system-wide equalizer can narrow the gap. Compare the two at the same loudness.

## Adding hardware support

Boost settings and tuning differ between laptops, and wrong values can damage the speakers. Do not set another laptop's subsystem ID to get around the board check.

To ask for support, open a [hardware request](https://github.com/hoaug-tran/CirrusAudioFixup/issues/new/choose) with data from both Windows and Linux. Run these from a copy of the repository, in PowerShell as Administrator and in a Linux terminal:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\Tools\Collectors\Collect-AudioAMP-Windows.ps1 -IncludeDriverFiles
```

```bash
sudo bash Tools/Collectors/collect_audio_amp_linux.sh --include-firmware
```

The [collector guide](docs/guides/audio_collectors.md) lists the options. To see whether a laptop is already in the hardware catalog, run `python3 Tools/Hardware/onboard_board.py --inspect 103C:8A28` with its subsystem ID.

To add a laptop yourself, follow [CONTRIBUTING](CONTRIBUTING.md#add-a-laptop). The [firmware catalog](docs/firmware/README.md) describes the firmware that is already included.

## Build from source

You need macOS with Xcode, Git and Python 3. MacKernelSDK and Lilu must be at these commits:

```bash
git clone https://github.com/hoaug-tran/CirrusAudioFixup.git
cd CirrusAudioFixup

git clone https://github.com/acidanthera/MacKernelSDK.git MacKernelSDK
git -C MacKernelSDK checkout 7af1933c27aefcbdf4809ee44478829aad30f9c1

git clone https://github.com/acidanthera/Lilu.git Lilu
git -C Lilu checkout e4748cc081bf060302c7d3c44a643ce1d11b7e1d

bash Tools/Build/build_macos.sh
```

The script runs the tests, builds both configurations and checks the bundles. It does not install or load them.

| Configuration | Optimization | Detailed logs | Output |
| --- | --- | --- | --- |
| Release | `-Os` | With `-cirrusdbg` | `build/Local-Release` |
| Debug | `-O0` | Always | `build/Local-Debug` |

To run only the tests, on macOS, Linux or Windows:

```bash
python3 Tests/run.py
```

## Sources and acknowledgments

Thanks to Cirrus Logic, the Linux ALSA and ASoC contributors, Acidanthera, the VoodooI2C team, and everyone who sent hardware dumps, tested builds and contributed fixes.

| Source | Used for |
| --- | --- |
| [Linux CS35L41 HDA driver](https://github.com/torvalds/linux/blob/v6.12/sound/pci/hda/cs35l41_hda.c) | Firmware selection and HDA amplifier lifecycle |
| [Linux CS35L41 board properties](https://github.com/torvalds/linux/blob/v6.12/sound/pci/hda/cs35l41_hda_property.c) | Board identities, speaker configuration and property corrections |
| [Linux CS35L41 library](https://github.com/torvalds/linux/blob/v6.12/sound/soc/codecs/cs35l41-lib.c) and [register definitions](https://github.com/torvalds/linux/blob/v6.12/include/sound/cs35l41.h) | OTP trims, B2 errata, boost and register definitions |
| [Linux CS35L56 HDA driver](https://github.com/torvalds/linux/blob/v6.12/sound/pci/hda/cs35l56_hda.c) | CS35L56 firmware selection and HDA amplifier lifecycle |
| [Linux CS35L56 library and registers](https://github.com/torvalds/linux/blob/v6.12/sound/soc/codecs/cs35l56.c) and [header](https://github.com/torvalds/linux/blob/v6.12/include/sound/cs35l56.h) | CS35L56 registers, mailbox controls and power sequences |
| [Linux Cirrus DSP support](https://github.com/torvalds/linux/tree/v6.12/drivers/firmware/cirrus) | WMFW formats and DSP control/memory handling |
| [Intel LPSS](https://github.com/torvalds/linux/blob/v6.12/drivers/mfd/intel-lpss-pci.c), [SPI drivers](https://github.com/torvalds/linux/tree/v6.12/drivers/spi) and [AMD SPI](https://github.com/torvalds/linux/blob/v6.12/drivers/spi/spi-amd.c) | Native controller profiles and transfer behavior |
| [linux-firmware](https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git/tree/cirrus) and matching OEM packages | Program firmware and board/speaker coefficients |

The kext is built with [Lilu](https://github.com/acidanthera/Lilu) and [MacKernelSDK](https://github.com/acidanthera/MacKernelSDK), and works with [AppleALC](https://github.com/acidanthera/AppleALC), [VoodooI2C](https://github.com/VoodooI2C/VoodooI2C) and [OpenCore](https://github.com/acidanthera/OpenCorePkg).

## License

Copyright (c) 2026 Tran Kinh Hoang (hoaug-tran) and contributors. The source code is licensed under the [GNU General Public License, version 2 only](LICENSE) (`GPL-2.0-only`). Parts of it are adapted from the Linux kernel, Copyright Cirrus Logic, Inc. and other Linux contributors; the source files name their origin.

Releases up to 1.2.2 were published under the earlier non-commercial license.

CirrusAudioFixup is free. If you paid for it, you were scammed: download it from [GitHub Releases](https://github.com/hoaug-tran/CirrusAudioFixup/releases).

The Cirrus Logic firmware is a separate work and is not covered by the GPL. It is included unmodified under [LICENSE.cirrus](LICENSE.cirrus); [WHENCE.cirrus](docs/firmware/WHENCE.cirrus) lists its origin. All three files are also inside the kext.
