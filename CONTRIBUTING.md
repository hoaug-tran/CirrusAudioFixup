# Contributing to CirrusAudioFixup

This driver controls amplifier power and speaker output. A wrong register value or tuning file can damage speakers, so changes need a source and a test on real hardware.

- [Report a problem or ask for a laptop](#report-a-problem-or-ask-for-a-laptop)
- [Set up and send a change](#set-up-and-send-a-change)
- [Add a laptop](#add-a-laptop)
- [Code conventions](#code-conventions)
- [Tests and builds](#tests-and-builds)
- [Hardware tests](#hardware-tests)
- [Releases](#releases)
- [License and attribution](#license-and-attribution)

## Report a problem or ask for a laptop

Use the [issue forms](https://github.com/hoaug-tran/CirrusAudioFixup/issues/new/choose).

- **Bug report**: something fails on a supported laptop. Add `-cirrusdbg`, reproduce the problem and attach the archive from `collect_macos.sh`.
- **Hardware support**: the laptop or amplifier is not listed. Attach archives from both the Windows and the Linux collector. See [collector options](docs/guides/audio_collectors.md).
- **Improvement**: a change to the driver, tools or documentation.

If headphones work and the speakers do not, check the [codec route](docs/hardware/codec_route.md) first. The AppleALC layout is a common cause.

Review the archives before you post them, because they can contain serial numbers. Never attach a whole EFI folder.

## Set up and send a change

1. Fork the repository and create a branch from `develop`, for example `fix/spi-wake` or `feature/cs35l41-<laptop>`.
2. Make one change per pull request. Leave out unrelated formatting.
3. Run the [tests](#tests-and-builds) and format the changed C++ files with `clang-format`.
4. Update README, `docs/` and the newest section of CHANGELOG if behavior changed.
5. Open the pull request against `develop` and fill in the template. Write "not run" for checks you did not run.

Commit subjects follow the existing history: `type(scope): summary`, such as `fix(hda): recheck speaker ambiguity after registry-polled binding`. Common types are `feat`, `fix`, `refactor`, `docs`, `test`, `ci` and `style`.

CI builds Debug and Release for every pull request, so you can work on the host tests without a Mac. Changes to the documentation need no hardware test.

A pull request is not accepted if it:

- adds firmware, gain or boost values without a source;
- uses another laptop's subsystem ID or tuning because it is similar;
- weakens a protection, identity or calibration check;
- broadens the matching in `Info.plist` without IORegistry data from the affected laptop.

## Add a laptop

Start with the Windows and Linux archives from that laptop. You need its subsystem ID, bus, endpoints, channel order, reset GPIO, boost type, speaker ID, firmware and one tuning file per channel. Leave unknown values out instead of guessing them.

1. Check what the catalog knows:

    ```bash
    python3 Tools/Hardware/onboard_board.py --inspect 17AA:386F
    ```

2. Validate and import the firmware. Files from `linux-firmware` are already in the [firmware catalog](docs/firmware/README.md). Add `--spkid <id>` if the tuning belongs to one speaker ID, or `--generic-speaker` if it does not:

    ```bash
    python3 Tools/Firmware/import_firmware.py --codec cs35l41 --ssid 17AA386F --wmfw <file.wmfw> \
        --bin-l <left.bin> --bin-r <right.bin> --generic-speaker --validate-only
    ```

    Run it again without `--validate-only` to write the files, then [update the firmware catalog](docs/firmware/README.md#update-the-catalog), which lists them.

3. Check the board data in `Devices/Amplifiers/CS35L41/Board/` or `Devices/Amplifiers/CS35L56/Board/`. Add it if it is missing and name its source.
4. Update the hardware catalog and check it:

    ```bash
    python3 Tools/Hardware/sync_hardware_catalog.py --fetch
    python3 Tools/Hardware/sync_hardware_catalog.py --verify
    ```

5. Add the laptop to `Tests/Platform/check_machine_matrix.py` and `Tests/Platform/check_all_machines_e2e.py`, then run all tests.
6. Test the built kext on the laptop. Add it to [working laptops](README.md#working-laptops) only after that. The tests compare this table with the embedded firmware.
7. Add the tested layout to [known routes](docs/hardware/codec_route.md#known-routes) and a line to CHANGELOG.

## Code conventions

### C++

The kext is C++17 without exceptions, RTTI or STL containers. Use IOKit collections or fixed-size structures, pair `IOMalloc` with `IOFree`, and `release()` what you retain. Headers use `#pragma once`.

- Types, enum values and file names: `PascalCase`, such as `AmplifierState` in a `.hpp` or `.cpp` file.
- Functions, local variables and public fields: `lowerCamelCase`, such as `stopPlayback`.
- Private members: `mPowerAvailable`. Constants: `kMaxAmplifiers`. Macros: `CIRRUS_LOG`.
- Namespaces: lowercase, such as `cirrus::platform`.
- Acronyms keep their capitals: `I2CController`, `WMFWParser`.

Python and shell files use `snake_case`, PowerShell scripts use `Verb-Noun`.

### Where code belongs

- `Core/`: register and amplifier interfaces that do not depend on a bus or chip.
- `Transport/`: I2C and SPI transfers. `SPI/Intel/` and `SPI/AMD/` hold the native controllers.
- `Platform/`: ACPI resources, board identity and the HDA integration.
- `Runtime/`: `AmplifierDriverRegistry` picks the amplifier driver, and `AmplifierManager` owns the drivers and keeps the channels in step.
- `Devices/Amplifiers/<Model>/`: registers, errata, firmware and power sequences of one chip. Board data goes in its `Board/` directory.
- `Firmware/`: firmware catalog, EFI calibration and the WMFW parser and uploader.
- `Service/`: the IOService, including attachment, power management and the playback monitor.
- `Diagnostics/` and `Support/`: published properties, logging and small helpers.

Shared code must not depend on the name or registers of one amplifier. Constructors, destructors and factories do not access the hardware. Shut the amplifiers down before you release their drivers, and keep the first failure if the cleanup fails too.

Boot arguments, `Cirrus_*` properties, IOKit class names and the VoodooI2C request layout are public. If you change one, say so in the changelog. Add new `.cpp` files to the Xcode project.

### Documentation and comments

- Document declarations in headers in the style used by VoodooI2C: one summary sentence, the parameters whose meaning or unit is not obvious, any constraints, and the return values.

    ```cpp
    /* Waits for a register bit to be set
     * @timeoutUs Longest wait in microseconds
     *
     * Sleeps between reads, so no simple lock may be held.
     *
     * @return *kIOReturnSuccess* once the bit is set, *kIOReturnTimeout* otherwise
     */
    ```

- In `.cpp` files comment only on what needs attention: ownership, thread context, hardware ordering, errata or failure behavior. Use `TODO` only for unfinished work.
- Put comments on their own lines above the relevant code. Keep source and revision references next to hardware constants, and keep upstream attribution intact.
- Do not leave commented-out code, fix history, progress notes or comments that repeat the code.
- In the documentation, explain each thing in one place and link to it. Describe what the driver does now.

## Tests and builds

The host tests need Python 3, Bash and a C++17 compiler: `clang++`, or `g++` on Windows and Linux.

```bash
python3 Tests/run.py
```

Some tests inject errors on purpose, so `ERROR` lines in the output are normal. The run passed if it exits with `0`. Add `--audit` when you change the Windows package audit tool. Register new suites in `Tests/run.py`.

Format changed C++ files with the repository's `.clang-format`:

```bash
clang-format -i <files>
```

To build on macOS, prepare MacKernelSDK and Lilu as described in [Build from source](README.md#build-from-source), then run:

```bash
bash Tools/Build/build_macos.sh
```

The script runs the tests, builds Debug and Release and checks the bundles. Release only turns off detailed logs; both builds must make the same hardware checks.

## Hardware tests

Keep a backup EFI that boots, and start at low volume. Test the build you are submitting:

1. Cold boot: both amplifiers are found and `Cirrus_Driver_Verdict` is `READY_DSP`.
2. Left and right channels, one at a time.
3. Start, pause and stop playback several times.
4. Switch between headphones and speakers.
5. First use of the microphone after idle and after wake.
6. Sleep, wake and play again.

Collect the result with `Tools/Collectors/collect_macos.sh`. If you hear a pop, note the time and what triggered it. When you compare sound, compare at the same loudness. Never provoke a protection fault on purpose.

## Releases

For maintainers:

1. Set the version in `CirrusAudioFixup/Info.plist` and `MODULE_VERSION` in the Xcode project. The newest CHANGELOG section must have the same version and the release date.
2. Test the Release build on hardware, on I2C and on SPI if shared code changed.
3. Merge `develop` into `main` and wait for CI to pass.
4. Tag the commit on `main` as `vX.Y.Z` and push the tag.

CI then builds the kext again, compares the tag, CHANGELOG and bundle versions, and publishes both ZIPs with the CHANGELOG section and checksums. It does not replace an existing release.

## License and attribution

- The source code is licensed under [GPL-2.0-only](LICENSE). Contributions are published under it. Start every new source file with `SPDX-License-Identifier: GPL-2.0-only`.
- Cirrus Logic firmware stays unmodified under [LICENSE.cirrus](LICENSE.cirrus).
- When you adapt logic or register sequences from Linux, name the file and version and keep the copyright notices. The Linux file must allow use under GPL-2.0-only.
