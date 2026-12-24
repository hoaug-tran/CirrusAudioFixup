# Firmware catalog

The kext contains the CS35L41 and CS35L56 files of [linux-firmware](https://gitlab.com/kernel-firmware/linux-firmware/-/tree/7d1d3d659ed51dc821c846aefa2fff66e988dca2) at commit `7d1d3d65`. Having the firmware does not enable a laptop: its wiring, boost settings and tuning must also be known and tested.

## Contents

[`linux_firmware.json`](linux_firmware.json) lists every file with its size, SHA-256 and the names that point to it, as well as the files that were left out and why.

- CS35L41: 1,025 names, including BINCFG gain files, for 231 systems.
- CS35L56: 429 names for 75 systems. Files for revision B2 are included but not used, because the driver supports only B0.
- Left out: files for CS35L54, CS35L57 and CS35L63.

Identical files are stored once. The catalog adds 4.37 MiB to the firmware of the supported laptops.

The files are unmodified and licensed under [LICENSE.cirrus](../../LICENSE.cirrus). [WHENCE.cirrus](WHENCE.cirrus) records their origin. The build copies both into the kext.

## How firmware is selected

The firmware of the supported laptops is in `FirmwareData.inc` of each amplifier, and the catalog is in `FirmwareCatalog.inc`. Selection is in `FirmwareSelection.hpp` and `FirmwareResolver.hpp`, on top of the shared code in `CirrusAudioFixup/Firmware/FirmwareCatalog.hpp`.

1. If a laptop has an entry in `FirmwareData.inc`, only that entry is used. If no entry matches the speaker ID, the catalog is not used instead. For `1043:1D1F` the two sources differ, and `FirmwareData.inc` applies.
2. The catalog is used only for a board that has been added to the driver. The subsystem ID, chip revision and speaker ID must match exactly. Generic tuning is used only when the board has no speaker ID.
3. Both channels need their own tuning and must use the same DSP program. Tuning for one amplifier is never combined with a less specific file.
4. For the CS35L56, the program must also be one that a supported laptop already uses, in the same version.

These rules follow the Linux drivers for the [CS35L41](https://github.com/torvalds/linux/blob/b6a9fa34ce4187cb69d3c588a4bbffc31ce5db8f/sound/hda/codecs/side-codecs/cs35l41_hda.c#L143) and the [CS35L56](https://github.com/torvalds/linux/blob/b6a9fa34ce4187cb69d3c588a4bbffc31ce5db8f/sound/hda/codecs/side-codecs/cs35l56_hda.c#L415), but are stricter: Linux can fall back to generic speaker tuning for an unknown board, and this driver does not.

## Update the catalog

The importer reads a local Git checkout of linux-firmware. Building the kext does not need it.

```bash
python3 Tools/Firmware/import_linux_firmware.py --upstream /path/to/linux-firmware \
    --revision 7d1d3d659ed51dc821c846aefa2fff66e988dca2 --check
```

`--check` compares the generated files with the repository. Without it they are written again.

To move to another commit, write the result to a separate folder with `--output-dir <folder>` and review the changed names, exclusions and conflicts before you copy it over. The importer stops if a file is missing or malformed, or if the license has changed.

Then run `python3 Tests/run.py`. The firmware of the supported laptops must stay the same, and the tests check its hashes.
