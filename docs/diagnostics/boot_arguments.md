# Boot arguments

Add boot arguments to `boot-args` under `NVRAM -> Add -> 7C436110-AB2A-4BBB-A880-FE41995C9F82` in `config.plist`. The supported laptops need none of them with AppleHDA or SimpleHDA.

Arguments that switch something on start with a dash. Arguments with a value do not, because macOS reads anything that starts with a dash as `1` and ignores its value.

## Everyday use

- `-cirrushda`: follow the speaker output of an HDA driver that does not use AppleHDA, such as `NMXAudio`, `VoodooHDA` or `HDAUniversal`. Without it the speakers stay muted with these drivers.
- `-cirrusdbg`: log in detail in a Release build. Use it when you report a problem.
- `-cirrusoff`: keep the driver from attaching, to find out whether it causes a boot problem.

## Debugging

- `-cirrusro`: identify the amplifiers and read their registers, without a reset, register writes or playback. The verdict becomes `READ_ONLY`, which hides `UNSUPPORTED_PLATFORM` on an unlisted laptop.
- `cirrusdelay=<ms>`: how long to wait before the read-only snapshot. The default is `100`.
- `-cirrusnodsp`: play through the CS35L41 without its DSP. This also removes the DSP speaker protection.
- `cirrusphase=<name>`: stop the startup after a [phase](#startup-phases).
- `-cirrusdiag`: take additional CS35L41 register snapshots and checksums during startup.
- `-cirruscompact`: leave register names out of CS35L41 register dumps.
- `-cirrusdumptrace`: record bus transfers and publish them as `Cirrus_Trace_Dump`.
- `-cirruslegacyprobe`: allow reads at fixed I2C addresses on a laptop without a profile. It does not allow writes.
- `-cirrusirq`: receive protection faults by interrupt on profiles that define one. Experimental; the driver polls by default.

### Startup phases

The CS35L41 accepts `probe`, `otp`, `errata`, `clock`, `asp`, `gpio`, `platform`, `firmware` and `dsp`, in this order. The CS35L56 accepts `probe`, `firmware` and `dsp`. `firmware` stops after the firmware and tuning are loaded, and `dsp` after the DSP has started.

## Identity

These replace a detected value. A wrong one selects the tuning of another laptop, which can damage the speakers.

- `cirrusssid=<id>`: subsystem ID, for example `0x103C89C6`. Without `0x` the number is read as decimal.
- `cirrusspkid=<0-255>`: speaker ID of both CS35L41 channels.
- `cirrusspkidl=<0-255>`: speaker ID of the left CS35L41, instead of `cirrusspkid`.
- `cirrusspkidr=<0-255>`: speaker ID of the right CS35L41, instead of `cirrusspkid`.

## Calibration

The manufacturer measures each speaker and stores the result in an EFI variable, which the driver reads. If a CS35L41 laptop does not provide the variable, `Cirrus_Calibration_Status_<channel>` is `NOT_AVAILABLE` and the driver plays with the speaker tuning alone.

If you have the factory values of your own laptop, you can pass them to the CS35L41. They are used only if the variable is missing. The CS35L56 only uses the EFI variable.

- `cirruscalr0=<1-65535>`: resistance of both speakers.
- `cirruscalr0l=<1-65535>`: resistance of the left speaker, instead of `cirruscalr0`.
- `cirruscalr0r=<1-65535>`: resistance of the right speaker, instead of `cirruscalr0`.
- `cirruscalambient=<-128..127>`: temperature in °C during the measurement. Required with a resistance; without it the status is `INVALID_BOOT_ARG_DATA`.
- `cirruscalstatus=<0-255>`: calibration status. The default is `1`, which means valid.
- `-cirrusnocal`: ignore the calibration and keep the firmware and speaker tuning.

> [!WARNING]
> The resistance is in units of the DSP firmware, not in ohms. Do not measure it yourself, and do not copy it from another laptop.

### Read the factory values

Linux prints `cal_r` and `cal_ambient` for each amplifier when its driver loads:

```bash
sudo dmesg | grep -iE 'cs35l41|cal_r|cal_ambient'
```

You can also read the EFI variable. HP uses the second name:

```bash
xxd /sys/firmware/efi/efivars/CirrusSmartAmpCalibrationData-02f9af02-7734-4233-b43d-93fe5aa35db3
xxd /sys/firmware/efi/efivars/SmartAmpCalibrationData-53559579-8753-4f5c-9130-e82acfb8d893
```

In Windows, the [collector](../guides/audio_collectors.md#windows) saves the variable.

Skip the first 4 bytes of the Linux file, which are EFI attributes. The data starts with its size and the number of records, 4 bytes each. Every record has 20 bytes, with the left speaker first, and all numbers are little-endian:

| Offset | Size | Content |
| --- | --- | --- |
| 0 | 8 | Amplifier ID, `0` for any |
| 8 | 8 | Time of the measurement, `0` for an unused record |
| 16 | 1 | Temperature, signed |
| 17 | 1 | Status |
| 18 | 2 | Resistance |

For example, `17 01 D6 16` at offset 16 is a temperature of 23 °C, status 1 and a resistance of `0x16D6`, or 5846. For the left speaker this gives `cirruscalr0l=5846 cirruscalambient=23`.
