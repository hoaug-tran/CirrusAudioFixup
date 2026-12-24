# Diagnostics

The driver publishes its state in the I/O Registry:

```bash
ioreg -lw0 -p IOService -r -c CirrusAudioFixup
```

If this prints nothing, the driver did not attach. Check that it is loaded, together with Lilu and, on I2C laptops, VoodooI2C:

```bash
kmutil showloaded | grep -Ei 'Cirrus|Lilu|AppleALC|VoodooI2C'
```

Start with these properties:

- `Cirrus_Driver_Verdict`: the overall state, see [driver verdicts](#driver-verdicts).
- `Cirrus_Attach_First_Reason`: why the driver could not attach. It is absent or `NONE` when nothing went wrong.
- `Cirrus_Diag_FirstFailure_<channel>`: the first [failure](#failure-codes) of an amplifier. Later errors are often a consequence of this one.
- `Cirrus_Playback_Verdict_<channel>`: the [playback state](#playback-verdicts) of a CS35L41.
- `Cirrus_Playback_Route_Policy`: whether the HDA driver has selected the speakers, see [HDA route](#hda-route).
- `Cirrus_Calibration_Status_<channel>`: whether factory calibration was found for a CS35L41.

The channel is `left` or `right` on older Lenovo models, and `i2c0`, `i2c1`, `spi0` or `spi1` on the others. For the CS35L56, playback and calibration are in `Cirrus_CS35L56_<index>_State` and `Cirrus_CS35L56_<index>_Calibration`.

## Driver verdicts

| Verdict | Meaning |
| --- | --- |
| `READY_DSP` | The amplifiers have started and their firmware is running. |
| `READY_DRIVERS` | The amplifiers have started, but do not all report the same state. |
| `READY_BYPASS_EXPLICIT` | The CS35L41 DSP is bypassed by `-cirrusnodsp`, without its speaker protection. |
| `READY_DSP_OUTPUT_DISABLED_CALIBRATION` | The CS35L56 firmware is running, but the output stays off because no valid EFI calibration was found. |
| `OUTPUT_DISABLED_DSP_UNVERIFIED` | The firmware could not be verified, so the output stays off. |
| `WAITING_CONTROLLER_RESOURCES`, `WAITING_FOR_RESOURCES` | The I2C or SPI controller, or another resource, is not ready yet. |
| `WAITING_BOARD_IDENTITY`, `WAITING_FOR_CODEC_IDENTITY` | The subsystem ID is not available yet. |
| `UNSUPPORTED_PLATFORM` | The laptop is not supported, see [unlisted laptops](#unlisted-laptops). |
| `INCOMPLETE_TOPOLOGY` | Not all amplifiers were found. |
| `COMMUNICATION_FAILED` | I2C or SPI communication failed at startup or after wake. |
| `STARTUP_FAILED`, `FAILED_INIT` | The driver or an amplifier could not be started. Check the first failure. |
| `FAULT_LATCHED` | An amplifier reported a fault, and its output stays off. |
| `SUSPENDED` | The amplifiers are off for sleep. |
| `READ_ONLY` | `-cirrusro` is set. |
| `DEBUG_PHASE_HALTED` | `-cirrusphase` stopped the startup. |

A waiting verdict is normal for a moment during boot.

## Playback verdicts

| Verdict | Meaning |
| --- | --- |
| `SAFE_IDLE_VERIFIED` | The amplifier is muted and powered down. |
| `ACTIVE_REGISTERS_VERIFIED_ROUTE_UNCONFIRMED` | The amplifier is playing. If you hear nothing, check the [codec route](../hardware/codec_route.md). |
| `CLEANUP_UNVERIFIED` | The amplifier did not reach its idle state after playback. |
| `FAULT_LATCHED_OUTPUT_DISABLED` | The output is off because of a fault. |

## Failure codes

These are the common ones. [`FailureNames.hpp`](../../CirrusAudioFixup/Diagnostics/FailureNames.hpp) has the full list.

| Code | What to check |
| --- | --- |
| `PROVIDER_MISSING` | The I2C or SPI controller was not found. On I2C, check [VoodooI2C](../hardware/i2c_provider.md). |
| `I2C_TRANSFER`, `SPI_TRANSFER` | A transfer failed. Report it with the collector archive. |
| `RESET_GPIO`, `RESET_WRITE` | The amplifier could not be reset. Check for ACPI patches that change its GPIO. |
| `DEVICE_ID` | The chip is not a supported CS35L41 or CS35L56 revision. |
| `OTP_TIMEOUT`, `OTP_BOOT_ERROR` | The amplifier did not finish its internal startup after a reset. |
| `FIRMWARE_MISSING` | The kext has no firmware for this subsystem ID and speaker ID. |
| `FIRMWARE_PARSE`, `COEFFICIENT_PARSE` | The embedded firmware or tuning could not be read. |
| `DSP_BOOT`, `DSP_MAILBOX` | The DSP did not start or did not answer a command. |
| `HDA_STREAM_FORMAT` | The output format is not supported. Select 48,000 Hz. |
| `PLL_UNLOCKED`, `POWER_UP_TIMEOUT` | The amplifier gets no usable audio clock. Select 48,000 Hz and check the [codec route](../hardware/codec_route.md). |
| `AMP_PROTECTION` | The amplifier detected a condition such as a short circuit or overheating. Stop playback and report it. |
| `PLAYBACK_INVARIANT` | The registers did not match the expected playback state. |

## HDA route

`Cirrus_Audio_Driver` names the HDA driver that was found. The amplifiers play only while `Cirrus_Playback_Route_Policy` is `SPEAKER_OUTPUT_SELECTED`.

- `ALT_AUDIO_DRIVER_OPT_IN_REQUIRED`: the HDA driver needs [`-cirrushda`](boot_arguments.md#everyday-use).
- `AMBIGUOUS_SPEAKER_ENGINE`: the HDA driver offers more than one speaker output, and the driver cannot tell which one feeds the amplifiers.

The driver accepts 48 kHz streams with 16, 20 or 24 bits, in stereo or in the four-channel format `0x0033`. macOS converts music with other sample rates, as long as the output itself is set to 48,000 Hz.

## Unlisted laptops

`Cirrus_Candidate_*` shows what the built-in hardware catalog knows about a laptop. An entry in the catalog does not enable it.

- `Cirrus_Candidate_Subsystem`: the detected subsystem ID. Add `-x` to `ioreg` to print it in hexadecimal.
- `Cirrus_Candidate_Status`: the support level.
    - `PRODUCTION_SUPPORTED`: supported.
    - `TECHNICALLY_SUPPORTABLE_NO_EMBEDDED_FW`: the board data and firmware are known, but support has to be added and tested.
    - `RECOGNIZED_CANDIDATE`: known to Linux, but something is missing or not supported.
    - `UNKNOWN_HARDWARE`: not in the catalog.
- `Cirrus_Candidate_Missing`: what is missing, for example `UNSUPPORTED_QUAD_AMP`.
- `Cirrus_Candidate_Family` and `Cirrus_Candidate_Amp_Count`: the expected amplifier and how many there are.

`python3 Tools/Hardware/onboard_board.py --inspect <SSID>` prints the same information without macOS, for example with `103C:8A28`.

## Logs

A Release build logs errors only. Add `-cirrusdbg` for detailed messages, then collect everything while the problem is happening:

```bash
sudo bash Tools/Collectors/collect_macos.sh
```

This saves `cirrus-evidence.XXXXXX.zip` to your Desktop. It contains the full I/O Registry, including the serial number and hardware UUID, so review it before posting. When you test your own build, add the path of the kext to include its build information.

To read the messages directly:

```bash
sudo dmesg | grep CirrusAudioFixup
```

If this prints nothing, install [DebugEnhancer](https://github.com/acidanthera/DebugEnhancer), add `-dbgenhdbg` and restart.
