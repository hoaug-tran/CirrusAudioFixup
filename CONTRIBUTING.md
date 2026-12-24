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

---

## Report a problem or ask for a laptop

Use the [issue forms](https://github.com/hoaug-tran/CirrusAudioFixup/issues/new/choose).

- **Bug report**: something fails on a supported laptop. Add `-cirrusdbg`, reproduce the problem and attach the archive from `collect_macos.sh`.
- **Hardware support**: the laptop or amplifier is not listed. Attach archives from both the Windows and the Linux collector. See [collector options](docs/guides/audio_collectors.md).
- **Improvement**: a change to the driver, tools or documentation.

If headphones work and the speakers do not, check the [codec route](docs/hardware/codec_route.md) first. The AppleALC layout is a common cause.

Archives can contain serial numbers, paths and event logs. Review them before posting, and never attach a whole EFI folder.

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

2. Validate and import the firmware. Add `--spkid <id>` if the tuning belongs to one speaker ID, or `--generic-speaker` if it does not:

    ```bash
    python3 Tools/Firmware/import_firmware.py --codec cs35l41 --ssid 17AA386F --wmfw <file.wmfw> \
        --bin-l <left.bin> --bin-r <right.bin> --generic-speaker --validate-only
    ```

    Run it again without `--validate-only` to write the files.

3. Check the board data in `Devices/Amplifiers/CS35L41/Board/` or `Devices/Amplifiers/CS35L56/Board/`. Add it if it is missing and name its source.
4. Add the laptop to [supported laptops](README.md#supported-laptops). The tests compare this table with the embedded firmware.
5. Update the hardware catalog and check it:

    ```bash
    python3 Tools/Hardware/sync_hardware_catalog.py --fetch
    python3 Tools/Hardware/sync_hardware_catalog.py --verify
    ```

6. Add the laptop to `Tests/Platform/check_machine_matrix.py` and `Tests/Platform/check_all_machines_e2e.py`, then run all tests.
7. Describe the codec route in [codec_route.md](docs/hardware/codec_route.md) and add a line to CHANGELOG.
8. Test the built kext on the laptop. It is listed as working only after that.

The [firmware catalog](docs/firmware/README.md) already contains the files published in `linux-firmware`, but a file in the catalog does not enable a laptop.

---

## Code conventions

### C++ and the kernel

- **Standard**: C++17.
- **Constraints**:
    - No C++ exceptions (`-fno-exceptions`).
    - No RTTI (`-fno-rtti`).
    - No STL containers in kernel code (`std::vector`, `std::map`, etc. are forbidden in kernel space; use IOKit collections or fixed-size structures).
    - Use `#pragma once` for all internal header files.
    - Use IOKit allocation and ownership rules: pair `IOMalloc` with `IOFree`, and release reference-counted objects with `release()`.

### Style and naming

| Element | Convention | Example |
| --- | --- | --- |
| **Classes / Structs** | `PascalCase` | `AmplifierState`, `CS35L41Device` |
| **Methods / Functions** | `lowerCamelCase` | `synchronizeHdaStream()`, `stopPlayback()` |
| **Member Variables** | `m` + `PascalCase` | `mPowerAvailable`, `mProbeTimer` |
| **Constants** | `k` + `PascalCase` | `kMaxAmplifiers`, `kRegPowerControl1` |
| **Enum types / values** | `PascalCase` | `AmplifierModel::CS35L41`, `AmplifierStage::Ready` |
| **Namespaces** | `lowercase` | `cirrus::devices::amplifiers::cs35l41` |
| **Macros** | `UPPER_SNAKE_CASE` | `CIRRUS_LOG`, `CIRRUS_ERR` |

### Source layout and naming

Use PascalCase `.hpp` / `.cpp` filenames describing the main type or narrowly
scoped responsibility. Keep acronym spelling consistent: `I2C`, `SPI`, `ACPI`,
`HDA`, `WMFW`, `CS35L41`. Public record fields and local variables use
lowerCamelCase; private class state uses `mPascalCase`. Name functions for their
operation: `bringUpAmplifiers`, `synchronizeHdaStream`, `stopPlayback`.
Avoid vague names such as `Real` or `FixupAdapter`. Small related types may share
one header.

| Directory | Responsibility | Examples |
| --- | --- | --- |
| `Core/` | Bus-independent register and amplifier contracts | `RegisterIO`, `RegisterMap`, `BusEndpoint`, `AmplifierLifecycle` |
| `Transport/` | Bus/provider transactions and controller ownership | `I2CController`, `I2CRegisterBus`, `VoodooI2CProvider`, `NativeSPIHost` |
| `Transport/SPI/Intel/`, `Transport/SPI/AMD/` | Documented controller families | `IntelLPSSSPIController`, `AMDSPIController` |
| `Platform/` | ACPI resources, board identity and HDA integration | `BoardConfiguration`, `BoardDiscovery`, `AudioEventSource` |
| `Runtime/` | Registered driver selection and owned amplifier coordination | `AmplifierDriverRegistry`, `AmplifierManager` |
| `Service/` | IOService lifecycle, attachment, power and runtime observation | `CirrusAudioFixup` |
| `Devices/Amplifiers/<Model>/` | Silicon registers, framing, errata, lifecycle and resources | `CS35L41DriverFactory`, `CS35L41SPIRegisterIO` |
| `Firmware/` | Shared firmware catalog selection, calibration parsing and format-specific uploaders (`WMFW/`) | `FirmwareCatalog`, `EFICalibration`, `WMFWParser`, `WMFWMemoryMapper`, `WMFWUploader` |
| `Diagnostics/`, `Support/` | Transfer evidence, property publishing and small kernel utilities | `DiagnosticTypes`, `PropertyPublishing`, `Logging`, `Delay` |

Shared code must not depend on the name or register layout of one amplifier. A
firmware parser keeps the name of its format, such as WMFW. `AmplifierModel` names
the speaker amplifier, not the Realtek codec. `AmplifierManager` and the amplifier
drivers own the lifecycle; `AmplifierDevice` only has register helpers.

Outside the kext sources, `Tests/` holds the host tests and fixtures, `Tools/` the build, collection, import and release tools, and `docs/` the guides.

In an amplifier namespace, `RuntimeState` holds silicon, firmware and playback state, and `InstanceState` adds the endpoint and resource bindings. Board data belongs in that amplifier's `Board/` directory. Python and shell files use snake_case, PowerShell scripts use Verb-Noun. Add new `.cpp` files to the Xcode project.

### Driver boundaries

Keep silicon registers, firmware and lifecycle in the amplifier module. Keep controller ownership, framing and PM in transport modules. The service supplies discovery, verified board bindings and serialized runtime coordination.

Factories and destructors perform no hardware I/O. Shutdown completes before drivers and their borrowed register ports are released. Preserve the original failure when cleanup also fails.

Keep published boot arguments, IORegistry properties and provider ABI stable unless the change includes a migration. IOKit entry classes retain the names used by their metaclasses and personalities.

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
- Do not leave commented-out code, fix history, progress notes or comments that repeat the statement. Use the same plain wording in documentation; keep changelog entries in CHANGELOG.md.

---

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

- The project uses the [CirrusAudioFixup Non-Commercial License](LICENSE). Contributions are published under it.
- Cirrus Logic firmware stays unmodified under [LICENSE.cirrus](LICENSE.cirrus).
- When you adapt logic or register sequences from Linux, name the file and version and keep the copyright notices.
