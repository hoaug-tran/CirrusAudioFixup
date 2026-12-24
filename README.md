# CirrusAudioFixup

[![Build](https://github.com/hoaug-tran/CirrusAudioFixup/actions/workflows/build.yml/badge.svg?branch=develop)](https://github.com/hoaug-tran/CirrusAudioFixup/actions/workflows/build.yml)
[![Release](https://img.shields.io/github/v/release/hoaug-tran/CirrusAudioFixup?style=flat-square&color=5865a0)](https://github.com/hoaug-tran/CirrusAudioFixup/releases)
[![macOS](https://img.shields.io/badge/macOS-Ventura_13_%E2%80%94_Tahoe_26-2f6f91?style=flat-square)](#requirements)
[![License](https://img.shields.io/badge/license-non--commercial-555555?style=flat-square)](LICENSE)

A macOS kernel extension for laptops whose internal speakers are driven by Cirrus Logic CS35L41 or CS35L56 smart amplifiers.

macOS has no driver for these amplifiers, so the speakers stay silent even when the audio codec works. CirrusAudioFixup starts them over I2C or SPI, loads the DSP firmware and speaker tuning built into the kext, and handles playback, sleep and wake. The codec, headphones, microphone and HDMI audio remain the job of AppleALC or another HDA driver.

> [!WARNING]
> This driver controls amplifier power. Use it at your own risk, and start at low volume. See [LICENSE](LICENSE).

## Working laptops

| Laptop | Subsystem ID | Amplifier | Bus | Codec |
| --- | --- | --- | --- | --- |
| Alienware x17 R2 | `1028:0B28` | CS35L41 | SPI | ALC289 |
| ASUS ROG Flow X13 GV302 (2023) | `1043:1533` | CS35L41 | I2C | ALC294 |
| ASUS ROG Strix G16 G614JI | `1043:1C9F` | CS35L41 | SPI | ALC285 |
| ASUS ROG Strix G17 G713P (2023) | `1043:1D1F` | CS35L41 | I2C | ALC294 |
| ASUS ROG Zephyrus G14 GA403UV | `1043:1B13` | CS35L56 | I2C | ALC285 |
| ASUS ROG Zephyrus G16 GU605MV | `1043:1C63` | CS35L56 | SPI | ALC285 |
| ASUS Zenbook 14 UM3402Y | `1043:1683` | CS35L41 | I2C | ALC294 |
| HP ENVY x360 15-ey0xxx | `103C:8A31` | CS35L41 | I2C | ALC245 |
| HP ZBook Fury 16 G9 | `103C:89C6` | CS35L41 | SPI | ALC245 |
| Lenovo Legion 5 Pro 16ACH6H (2021) | `17AA:382B` | CS35L41 | I2C | ALC287 |
| Lenovo Legion 7 16ACHg6 (2021) | `17AA:3847` | CS35L41 | I2C | ALC287 |
| Lenovo Legion 7 16IAX7 (2022) | `17AA:386F` | CS35L41 | I2C | ALC287 |
| Lenovo Legion Slim 7 Gen 7 (2022) | `17AA:3877` | CS35L41 | I2C | ALC287 |
| Lenovo ThinkBook 16P G5 IRX | `17AA:38F9` | CS35L41 | I2C | ALC287 |
| Lenovo ThinkBook 16p G6 IAX | `17AA:391E` | CS35L56 | I2C | ALC287 |

On the Alienware x17 R2 the amplifiers start, but no codec route with working bass has been confirmed yet. See [known routes](docs/hardware/codec_route.md#known-routes).

On any other laptop the driver leaves the amplifiers off. See [Other laptops](#other-laptops).

## Requirements

- OpenCore and macOS 13 to 26 on an x86_64 machine. The kext is built for macOS 11 and later, but nobody has confirmed 11 or 12 yet.
- [Lilu](https://github.com/acidanthera/Lilu) 1.7.2 or newer.
- An [HDA driver](#hda-drivers) that sends audio to the codec pin feeding the amplifiers.
- On I2C laptops, a VoodooI2C build with `VoodooI2CTransfer`. Until [VoodooI2C/VoodooI2C#601](https://github.com/VoodooI2C/VoodooI2C/pull/601) is part of an official release, use [hoaug-tran/VoodooI2C](https://github.com/hoaug-tran/VoodooI2C). SPI laptops do not need VoodooI2C for sound.

### HDA drivers

AppleHDA with [AppleALC](https://github.com/acidanthera/AppleALC) is the default. macOS 26 no longer ships AppleHDA, so there you need SimpleHDA, an AppleHDA restored through OpenCore, or one of the drivers below.

Drivers that do not use AppleHDA need the boot argument `-cirrushda`. Without it the speakers stay muted.

- `NMXAudio` is confirmed on macOS 26 with the Legion 7 16IAX7.
- `VoodooHDA` 3.7.0x (LE and BL), `WTLAudio`, `VoodooHDA-SOF`, `HDAUniversal` and other `IOAudioFamily` drivers are experimental.

## Installation

Keep a backup EFI that boots before you change anything.

1. Download the Release build from [Releases](https://github.com/hoaug-tran/CirrusAudioFixup/releases) and copy `CirrusAudioFixup.kext` to `EFI/OC/Kexts`.
2. Add it under `Kernel -> Add` in `config.plist`, in this order: Lilu, AppleALC or your HDA driver, VoodooI2C and its dependencies (I2C laptops only), CirrusAudioFixup.
3. Choose the audio route. With AppleALC, set a `layout-id` that reaches the internal speakers; the [codec route guide](docs/hardware/codec_route.md) lists the ones known to work. With a driver that does not use AppleHDA, add `-cirrushda` to `boot-args`.
4. Restart and open **Audio MIDI Setup**. Select the internal speakers and set the format to **48,000 Hz**, the only rate the driver accepts.
5. Play something quietly. Check the left and right channels, headphones, and sound after sleep.

To see what the driver reports:

```bash
ioreg -lw0 -p IOService -r -c CirrusAudioFixup | grep -E 'Cirrus_(Driver_Verdict|Bus|Detected_Amplifiers|Playback_Route_Policy)"'
```

`Cirrus_Driver_Verdict` should be `READY_DSP` and `Cirrus_Detected_Amplifiers` should be `2`. This means the amplifiers have started. It does not check the codec route, so you still have to listen.

To update, replace the whole kext and restart. To turn the driver off, add `-cirrusoff` or disable its entry in `config.plist`.

## Troubleshooting

**No sound, or distorted sound.** Check that the output is still set to 48,000 Hz in Audio MIDI Setup.

**Headphones work but the speakers are silent.** The AppleALC layout probably does not reach the amplifiers, even if the verdict is `READY_DSP`. Follow the [codec route guide](docs/hardware/codec_route.md).

**Sound is thin, without bass.** On many laptops the codec drives the tweeters and the Cirrus amplifiers drive the woofers. The layout has to [route both](docs/hardware/codec_route.md#sound-without-bass).

**`Cirrus_Playback_Route_Policy` is `ALT_AUDIO_DRIVER_OPT_IN_REQUIRED`.** Your HDA driver needs `-cirrushda`.

**The verdict is not `READY_DSP`.** Look it up in the [diagnostics guide](docs/diagnostics/diagnostics.md#driver-verdicts). On I2C laptops, first check that the [right VoodooI2C build](docs/hardware/i2c_provider.md) is loaded.

**The microphone is distorted.** Input gain is set by the codec driver, not by this kext.

If the problem remains, add `-cirrusdbg`, restart, reproduce it, and run this from a copy of the repository:

```bash
sudo bash Tools/Collectors/collect_macos.sh
```

Attach the ZIP from your Desktop to a [bug report](https://github.com/hoaug-tran/CirrusAudioFixup/issues/new/choose). It contains your serial number and hardware UUID, so review it first.

## Sound compared with Windows

The kext uses the manufacturer's amplifier firmware and speaker tuning, but not the effects that run in Windows itself, such as Dolby Atmos, Waves MaxxAudio or Nahimic. The same laptop can therefore sound different in macOS. A system-wide equalizer can narrow the gap.

## Other laptops

An amplifier that works in one laptop can need different boost settings and tuning in another, and wrong values can damage the speakers. The driver therefore reports `UNSUPPORTED_PLATFORM` on a laptop it does not know. Do not set another laptop's subsystem ID to get around this.

To ask for support, open a [hardware request](https://github.com/hoaug-tran/CirrusAudioFixup/issues/new/choose) with [data collected in Windows and Linux](docs/guides/audio_collectors.md). To add a laptop yourself, see [CONTRIBUTING](CONTRIBUTING.md#add-a-laptop).

The driver handles two amplifiers per laptop: CS35L41 revision B2 or CS35L56 revision B0, on I2C, Intel LPSS SPI, or AMD SPI (`AMDI0061`, `AMDI0062`). Laptops with four Cirrus amplifiers, SoundWire, other Cirrus models such as CS35L45 and CS35L51, and Apple silicon are not supported.

## Documentation

- [Codec route](docs/hardware/codec_route.md): AppleALC layouts, missing bass and codec dumps
- [Diagnostics](docs/diagnostics/diagnostics.md): verdicts, failure codes and logs
- [Boot arguments](docs/diagnostics/boot_arguments.md)
- [VoodooI2C](docs/hardware/i2c_provider.md)
- [Collecting data in Windows and Linux](docs/guides/audio_collectors.md)
- [Firmware catalog](docs/firmware/README.md)
- [Changelog](CHANGELOG.md)

## Build from source

You need macOS with Xcode, Git and Python 3. The build checks that MacKernelSDK and Lilu are at these commits:

```bash
git clone https://github.com/hoaug-tran/CirrusAudioFixup.git
cd CirrusAudioFixup

git clone https://github.com/acidanthera/MacKernelSDK.git MacKernelSDK
git -C MacKernelSDK checkout 7af1933c27aefcbdf4809ee44478829aad30f9c1

git clone https://github.com/acidanthera/Lilu.git Lilu
git -C Lilu checkout e4748cc081bf060302c7d3c44a643ce1d11b7e1d

bash Tools/Build/build_macos.sh
```

The script runs the tests and writes both builds to `build/Local-Release` and `build/Local-Debug`. The Debug build is unoptimized and always logs in detail; hardware checks are the same in both.

## Credits

Thanks to everyone who sent hardware dumps, tested builds and contributed fixes.

The amplifier and SPI drivers are based on the behavior of these Linux 6.12 sources:

- CS35L41: [HDA driver](https://github.com/torvalds/linux/blob/v6.12/sound/pci/hda/cs35l41_hda.c), [board properties](https://github.com/torvalds/linux/blob/v6.12/sound/pci/hda/cs35l41_hda_property.c), [library](https://github.com/torvalds/linux/blob/v6.12/sound/soc/codecs/cs35l41-lib.c) and [registers](https://github.com/torvalds/linux/blob/v6.12/include/sound/cs35l41.h)
- CS35L56: [HDA driver](https://github.com/torvalds/linux/blob/v6.12/sound/pci/hda/cs35l56_hda.c), [codec driver](https://github.com/torvalds/linux/blob/v6.12/sound/soc/codecs/cs35l56.c) and [registers](https://github.com/torvalds/linux/blob/v6.12/include/sound/cs35l56.h)
- [Cirrus DSP firmware loader](https://github.com/torvalds/linux/tree/v6.12/drivers/firmware/cirrus)
- [Intel LPSS](https://github.com/torvalds/linux/blob/v6.12/drivers/mfd/intel-lpss-pci.c), [SPI](https://github.com/torvalds/linux/tree/v6.12/drivers/spi) and [AMD SPI](https://github.com/torvalds/linux/blob/v6.12/drivers/spi/spi-amd.c) controllers

Firmware and tuning come from [linux-firmware](https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git/tree/cirrus) and the manufacturers' driver packages. The kext builds on [Lilu](https://github.com/acidanthera/Lilu) and [MacKernelSDK](https://github.com/acidanthera/MacKernelSDK) by Acidanthera, and on [VoodooI2C](https://github.com/VoodooI2C/VoodooI2C).

## License

Free for non-commercial use under the [CirrusAudioFixup License](LICENSE). The Cirrus Logic firmware is included unmodified under [LICENSE.cirrus](LICENSE.cirrus); [WHENCE.cirrus](docs/firmware/WHENCE.cirrus) lists its origin. Both files are also inside the kext.
