// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2023 Cirrus Logic, Inc. and Cirrus Logic International Semiconductor Ltd.
//
#pragma once
// CS35L56 registers and firmware commands, from Linux sound/cs35l56.h at 7be4bc52fd9e.
// Addresses of firmware controls are valid for the B0 firmware versions listed here only.

#include <stdint.h>

namespace cirrus::devices::amplifiers::cs35l56::registers {

    constexpr uint32_t kRegDeviceId = 0x00000000;
    constexpr uint32_t kRegRevisionId = 0x00000004;
    constexpr uint32_t kRegReleaseId = 0x0000000C;
    constexpr uint32_t kRegOtpId = 0x00000010;
    constexpr uint32_t kRegOtpMemory53 = 0x000300D4;
    constexpr uint32_t kRegRestricted = 0x000190F0;
    constexpr uint32_t kLastRegister = 0x03804FE8;

    constexpr uint32_t kValDeviceId = 0x00035A56;
    constexpr uint32_t kDeviceIdMask = 0x00FFFFFF;
    constexpr uint32_t kRevisionB0 = 0x000000B0;
    constexpr uint32_t kRevisionIdMask = 0x000000FF;
    // Any set bit marks a secured part, which the driver does not support.
    constexpr uint32_t kRestrictedMask = 7;

    constexpr uint32_t kRegAspEnables = 0x00004800;
    constexpr uint32_t kRegAspControl1 = 0x00004804;
    constexpr uint32_t kRegAspControl2 = 0x00004808;
    constexpr uint32_t kRegAspControl3 = 0x0000480C;
    constexpr uint32_t kRegAspFrame1 = 0x00004810;
    constexpr uint32_t kRegAspFrame5 = 0x00004820;
    constexpr uint32_t kRegAspData1 = 0x00004830;
    constexpr uint32_t kRegAspData5 = 0x00004840;
    constexpr uint32_t kRegAspTx1 = 0x00004C20;
    constexpr uint32_t kRegAspTx2 = 0x00004C24;
    constexpr uint32_t kRegAspTx3 = 0x00004C28;
    constexpr uint32_t kRegAspTx4 = 0x00004C2C;
    constexpr uint32_t kRegSoundWireInput1 = 0x00004C70;
    constexpr uint32_t kRegSoundWireInput2 = 0x00004C74;
    constexpr uint32_t kRegSoundWireInput3 = 0x00004C78;
    constexpr uint32_t kRegSoundWireInput4 = 0x00004C7C;

    // Linux cs35l56_hda_dai_config: 3.072 MHz BCLK, I2S with 32-bit slots and 24-bit samples.
    constexpr uint32_t kValAspBclk3072k = 0x00000021;
    constexpr uint32_t kValAspFormatI2S = 0x20200200;
    constexpr uint32_t kValAspHighImpedanceUnused = 0x00000003;
    constexpr uint32_t kValAspTxSlots = 0x03020100;
    constexpr uint32_t kValAspRxSlots = 0x00020100;
    constexpr uint32_t kValAspWordLength24 = 0x00000018;
    // Enables both receive ports. Transmit port enables start at bit 0.
    constexpr uint32_t kAspReceiveMask = 0x00030000;

    // Mux codes of the monitor signals sent to the ASP and SoundWire outputs.
    constexpr uint32_t kSourceVoltageMonitor = 0x18;
    constexpr uint32_t kSourceCurrentMonitor = 0x19;
    constexpr uint32_t kSourceErrorVolume = 0x20;
    constexpr uint32_t kSourceSupplyMonitor = 0x28;
    constexpr uint32_t kSourceBoostMonitor = 0x29;

    constexpr uint32_t kRegIrqStatus = 0x0000E004;
    constexpr uint32_t kRegIrqFault1 = 0x0000E010;
    constexpr uint32_t kRegIrqFault8 = 0x0000E02C;
    constexpr uint32_t kRegIrqMask18 = 0x0000E0D4;
    constexpr uint32_t kRegIrqMask20 = 0x0000E0DC;
    constexpr uint32_t kProtectionFaultMask = 0x80000000;
    constexpr uint32_t kValIrqMask18 = 0x1F7DF0FF;
    constexpr uint32_t kValAllIrqsMasked = 0xFFFFFFFF;

    // Writes to a virtual mailbox are acknowledged when the register reads 0.
    constexpr uint32_t kRegDspRawMailbox1 = 0x00011000;
    constexpr uint32_t kRegDspVirtualMailbox1 = 0x00011020;
    constexpr uint32_t kRegDspVirtualMailbox2 = 0x00011024;
    constexpr uint32_t kCommandPreventHibernate = 0x02000003;
    constexpr uint32_t kCommandShutdown = 0x02000005;
    constexpr uint32_t kCommandSystemReset = 0x02000007;
    constexpr uint32_t kCommandPing = 0x0A000000;
    constexpr uint32_t kCommandAudioPlay = 0x0B000001;
    constexpr uint32_t kCommandAudioPause = 0x0B000002;
    constexpr uint32_t kCommandAudioReinit = 0x0B000003;

    // Controls and state published by the DSP firmware.
    constexpr uint32_t kRegDspXMemory = 0x02800000;
    constexpr uint32_t kRegFirmwareVersion = 0x02800010;
    constexpr uint32_t kRegDspHaloState = 0x028021E0;
    constexpr uint32_t kRegDspPowerState = 0x02804308;
    constexpr uint32_t kRegUserMute = 0x03400024;
    constexpr uint32_t kRegUserVolume = 0x0340002C;
    constexpr uint32_t kRegPosture = 0x03400094;
    constexpr uint32_t kRegProtectionStatus = 0x034000D8;
    constexpr uint32_t kRegTransducerState = 0x03400150;
    // Set in the protection status when only the ROM program is running.
    constexpr uint32_t kFirmwareMissingMask = 1;
    // HALO states from 2 upwards mean the firmware has booted. 0xFFFF is an unreadable register.
    constexpr uint32_t kHaloStateBooted = 2;
    constexpr uint32_t kHaloStateLast = 0xFFFE;
    constexpr uint32_t kPowerStateShutdown = 1;
    // Transducer states follow the SoundWire power states PS0 (active) to PS3 (idle).
    constexpr uint32_t kTransducerActive = 0;
    constexpr uint32_t kTransducerIdle = 3;

    constexpr uint32_t kFirmwareId = 0x001A00D6;
    constexpr uint32_t kFirmwareVersion = 0x00030B10;
    constexpr uint32_t kFirmwareVersionRev3_11_21 = 0x00030B15;
    constexpr uint32_t kCalibrationAlgorithmId = 0x0009F210;

    // Delays, poll intervals and time limits in microseconds.
    constexpr uint32_t kControlPortReadyUs = 2200;
    constexpr uint32_t kWakeHoldTimeUs = 1000;
    constexpr uint32_t kSPIResetToPortReadyUs = 4700;
    constexpr uint32_t kHaloStatePollUs = 1000;
    constexpr uint32_t kHaloStateTimeoutUs = 250000;
    constexpr uint32_t kMailboxPollUs = 250;
    constexpr uint32_t kMailboxTimeoutUs = 5000;
    constexpr uint32_t kPS0PollUs = 500;
    constexpr uint32_t kPS0TimeoutUs = 50000;
    constexpr uint32_t kPS3PollUs = 500;
    constexpr uint32_t kPS3TimeoutUs = 300000;

    /* @return *true* for the firmware versions whose control addresses match this file, *false* otherwise */
    constexpr bool isSupportedFirmwareVersion(uint32_t version) {
        return version == kFirmwareVersion || version == kFirmwareVersionRev3_11_21;
    }

    // Half-open address range [first, end).
    struct MemoryRange {
        uint32_t first, end;
    };
    inline constexpr MemoryRange kDspMemoryRanges[]{
        {0x02000000, 0x02006000}, {0x02800000, 0x02808000}, {0x02C00000, 0x02C047F4}, {0x03400000, 0x03405FF8}, {0x03800000, 0x03804FEC}};

    /* Checks a DSP memory transfer
     * @reg   First register address
     * @bytes Transfer size in bytes
     *
     * @return *true* if the transfer is word-aligned and lies in one memory range, *false* otherwise
     */
    constexpr bool dspMemoryRange(uint32_t reg, uint32_t bytes) {
        if (!bytes || (reg & 3) || (bytes & 3)) {
            return false;
        }
        for (const auto& range : kDspMemoryRanges) {
            if (reg >= range.first && uint64_t(reg) + bytes <= range.end) {
                return true;
            }
        }
        return false;
    }
    constexpr bool dspMemoryRegister(uint32_t reg) { return dspMemoryRange(reg, 4); }
}
