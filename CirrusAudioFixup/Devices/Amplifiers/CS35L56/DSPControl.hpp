// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2023 Cirrus Logic, Inc. and Cirrus Logic International Semiconductor Ltd.
//
#pragma once

#include "Core/RegisterIO.hpp"
#include "Devices/Amplifiers/CS35L56/Hardware/Registers.hpp"
#include "Firmware/WMFW/WMFWParser.hpp"
#include "Firmware/WMFW/WMFWUploadPlan.hpp"
#include "Support/BitUtils.hpp"
#include "Support/TimeUnits.hpp"

namespace cirrus::devices::amplifiers::cs35l56 {
    /* DSP commands and polls
     *
     * Functions that wait take a *delayUs* callback with a delay in microseconds. They fail when it
     * is null. Time limits include the time spent in transfers.
     */
    class DSPControl {
      public:
        /* Reads the unique ID used to match calibration records
         * @io  Register access for the amplifier
         * @uid Receives the lot number in the upper and the die position in the lower 32 bits, or 0 on failure
         *
         * @return *true* if the ID was read, *false* otherwise
         */
        static bool readSiliconUid(core::RegisterIO& io, uint64_t& uid) {
            uid = 0;
            uint8_t pte[kOtpUidBytes]{};
            if (!io.bulkRead(registers::kRegOtpMemory53, pte, sizeof(pte))) {
                return false;
            }
            // Byte positions from struct cs35l56_pte in Linux.
            const uint32_t lot = uint32_t(pte[6]) | uint32_t(pte[5]) << 8 | uint32_t(pte[4]) << 16;
            const uint32_t die = uint32_t(pte[0]) | uint32_t(pte[7]) << 8 | uint32_t(pte[1]) << 16 | uint32_t(pte[11]) << 24;
            uid = (uint64_t(lot) << 32) | die;
            return true;
        }
        /* Reads the algorithm table of the running firmware
         * @io              Register access for the amplifier
         * @image           Receives the firmware ID, version and algorithm list; other fields are kept
         * @firmwareId      Firmware ID that must be running
         * @firmwareVersion Required version, or 0 to accept every supported version
         *
         * @return *true* if the table is valid and matches, *false* otherwise. The counters are 0 on failure.
         */
        static bool readAlgorithms(core::RegisterIO& io, FirmwareImage& image, uint32_t firmwareId, uint32_t firmwareVersion = 0) {
            using namespace firmware::wmfw;
            image.algorithmCount = image.algorithmTotal = image.firmwareId = image.haloFirmwareVersion = 0;
            // Reading in batches keeps the buffer small and below kMaxTransferBytes.
            constexpr uint32_t kBatchEntries = 10;
            static_assert(kBatchEntries * kTableEntryBytes <= kMaxTransferBytes, "A batch must fit in one transfer");
            uint8_t buffer[kBatchEntries * kTableEntryBytes]{};
            if (!io.bulkRead(registers::kRegDspXMemory, buffer, kTableHeaderBytes)) {
                return false;
            }
            const uint32_t count = WMFWParser::readUnpacked32BE(buffer, kTableCountWord);
            const uint32_t version = WMFWParser::readUnpacked32BE(buffer, kTableFirmwareEntryWord + kEntryVersionWord);
            const bool supported = firmwareVersion ? version == firmwareVersion : registers::isSupportedFirmwareVersion(version);
            if (!count || count >= kMaxAlgorithms || !supported ||
                !WMFWParser::readAlgorithmEntry(buffer, kTableFirmwareEntryWord, image.algorithms[0]) ||
                image.algorithms[0].id != firmwareId) {
                return false;
            }
            for (uint32_t read = 0; read < count;) {
                const uint32_t batch = count - read < kBatchEntries ? count - read : kBatchEntries;
                const uint32_t address = registers::kRegDspXMemory + uint32_t(kTableHeaderBytes + read * kTableEntryBytes);
                if (!io.bulkRead(address, buffer, batch * kTableEntryBytes)) {
                    return false;
                }
                for (uint32_t i = 0; i < batch; ++i) {
                    const uint32_t index = read + i + 1;
                    auto& algorithm = image.algorithms[index];
                    if (!WMFWParser::readAlgorithmEntry(buffer, i * kTableEntryWords, algorithm) ||
                        WMFWParser::containsAlgorithm(image, index, algorithm.id)) {
                        return false;
                    }
                }
                read += batch;
            }
            image.firmwareId = firmwareId;
            image.haloFirmwareVersion = version;
            image.algorithmTotal = count;
            image.algorithmCount = count + 1;
            return true;
        }
        /* Waits until the transducer is idle. @return *true* on success, *false* on timeout or a failed read */
        static bool waitForIdle(core::RegisterIO& io, void (*delayUs)(uint32_t)) {
            return poll(io, registers::kRegTransducerState, registers::kTransducerIdle, registers::kHaloStateLast, registers::kPS3TimeoutUs,
                        registers::kPS3PollUs, delayUs);
        }
        /* Waits until the firmware has booted. Failed reads are retried until the time limit.
         *
         * @return *true* on success, *false* on timeout
         */
        static bool waitForBoot(core::RegisterIO& io, void (*delayUs)(uint32_t)) {
            return poll(io, registers::kRegDspHaloState, registers::kHaloStateBooted, registers::kHaloStateLast,
                        registers::kHaloStateTimeoutUs, registers::kHaloStatePollUs, delayUs, true);
        }
        /* Wakes a hibernating chip
         *
         * The reads can fail while the control port wakes, so their results are ignored.
         */
        static void wake(core::RegisterIO& io, void (*delayUs)(uint32_t)) {
            uint32_t ignored = 0;
            io.read(registers::kRegIrqStatus, &ignored);
            delayUs(registers::kWakeHoldTimeUs);
            io.read(registers::kRegIrqStatus, &ignored);
            delayUs(registers::kControlPortReadyUs);
        }
        /* Resets the chip and waits until the firmware has booted again
         *
         * The bus is held from the reset command to the end of the restart delay, because other
         * traffic could disturb the restarting control port.
         *
         * @return *true* on success, *false* if a write failed or the chip did not come back in time
         */
        static bool resetSPI(core::RegisterIO& io, void (*delayUs)(uint32_t)) {
            if (!delayUs) {
                return false;
            }
            const uint32_t addresses[]{registers::kRegDspVirtualMailbox1, registers::kRegDspRawMailbox1};
            const uint32_t values[]{registers::kCommandSystemReset, registers::kCommandPing};
            return io.writeSequence(addresses, values, support::arraySize(addresses), registers::kSPIResetToPortReadyUs) &&
                   poll(io, registers::kRegDspVirtualMailbox2, 1, kLastReadableValue, registers::kHaloStateTimeoutUs,
                        registers::kHaloStatePollUs, delayUs, true) &&
                   waitForBoot(io, delayUs);
        }
        /* Sends a mailbox command and waits for the acknowledgement
         * @command One of the *kCommand* values
         *
         * @return *true* if the firmware cleared the mailbox in time, *false* otherwise
         */
        static bool sendMailbox(core::RegisterIO& io, uint32_t command, void (*delayUs)(uint32_t)) {
            return delayUs && io.write(registers::kRegDspVirtualMailbox1, command) &&
                   poll(io, registers::kRegDspVirtualMailbox1, 0, 0, registers::kMailboxTimeoutUs, registers::kMailboxPollUs, delayUs);
        }
        /* Stops the firmware before a download. @return *true* if the DSP reports shutdown, *false* otherwise */
        static bool shutdown(core::RegisterIO& io, void (*delayUs)(uint32_t)) {
            return sendMailbox(io, registers::kCommandShutdown, delayUs) &&
                   poll(io, registers::kRegDspPowerState, registers::kPowerStateShutdown, registers::kPowerStateShutdown,
                        registers::kHaloStateTimeoutUs, registers::kHaloStatePollUs, delayUs);
        }

      private:
        static constexpr size_t kOtpUidBytes = 12;
        // All ones is what an absent device returns.
        static constexpr uint32_t kLastReadableValue = 0xFFFFFFFE;

        /* Polls a register until it holds a value from *minimum* to *maximum*
         * @retryReadFailure *true* to keep polling after a failed read, *false* to give up at once
         */
        static bool poll(core::RegisterIO& io, uint32_t reg, uint32_t minimum, uint32_t maximum, uint32_t timeoutUs, uint32_t intervalUs,
                         void (*delayUs)(uint32_t), bool retryReadFailure = false) {
            if (!delayUs) {
                return false;
            }
            const uint64_t started = mach_absolute_time();
            for (uint32_t elapsed = 0;; elapsed += intervalUs) {
                uint32_t value = 0;
                const bool readable = io.read(reg, &value);
                if (!readable && !retryReadFailure) {
                    return false;
                }
                if (readable && value >= minimum && value <= maximum) {
                    return true;
                }
                uint64_t elapsedNs = 0;
                absolutetime_to_nanoseconds(mach_absolute_time() - started, &elapsedNs);
                // The iteration count still ends the loop if the clock does not advance.
                if (elapsedNs / support::kNanosecondsPerMicrosecond >= timeoutUs || elapsed >= timeoutUs) {
                    return false;
                }
                delayUs(intervalUs);
            }
        }
    };
}
