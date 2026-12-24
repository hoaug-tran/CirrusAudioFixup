<!-- Target develop. Keep one purpose per pull request and delete sections that do not apply. Write "not run" for a check you did not run. -->

## Summary

<!-- What was wrong or missing, and how does this change fix it? -->

Closes #

## Type

- [ ] Bug fix
- [ ] New laptop or firmware
- [ ] New feature
- [ ] Refactor or performance
- [ ] Tools, tests or CI
- [ ] Documentation

## Checks

| Check | Result |
| --- | --- |
| `python3 Tests/run.py` | |
| `clang-format --dry-run --Werror` on the changed C++ files | |
| `bash Tools/Build/build_macos.sh`, or the CI build | |

## Hardware test

<!-- Required for changes to the driver, a board, firmware or tuning. Start at low volume. Never provoke a protection fault on purpose. -->

- Laptop and subsystem ID:
- Amplifier and bus:
- macOS version and HDA driver (AppleALC layout-id):
- Tested commit, Debug or Release:
- `Cirrus_Driver_Verdict`:

| Case | Result |
| --- | --- |
| Cold boot, both amplifiers found | |
| Left and right channels at low volume | |
| Start, pause and stop several times | |
| Switch between headphones and speakers | |
| First microphone use after idle | |
| Sleep and wake, then playback | |

Attach the archive from `Tools/Collectors/collect_macos.sh`, after removing personal data. If you changed code shared by I2C and SPI, say which of the two you tested.

## Sources

<!-- Required for registers, timing, board data, firmware and tuning. -->

- Linux file, version and line, or the manufacturer's driver package and version:
- Firmware and tuning files, with SHA-256:
- What happens when a transfer fails or times out:

## Checklist

- [ ] The change contains no unrelated formatting, logs, dumps, built files or personal data.
- [ ] A test covers the change, or I explain above why it cannot be tested on the host.
- [ ] README, `docs/` and CHANGELOG match the new behavior.
- [ ] No boot argument or `Cirrus_*` property was renamed or removed without a note in the changelog.
