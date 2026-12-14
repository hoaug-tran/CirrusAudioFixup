#pragma once

#include "Core/RegisterIO.hpp"
#include "Devices/Amplifiers/CS35L56/Hardware/Registers.hpp"
#include "Firmware/WMFW/WMFWParser.hpp"

namespace cirrus::devices::amplifiers::cs35l56 {
    class DSPControl {
      public:
        static bool readSiliconUid(core::RegisterIO& io, uint64_t& uid) {
            uid = 0;
            uint8_t pte[12]{};
            if (!io.bulkRead(registers::kRegOtpMemory53, pte, sizeof(pte))) {
                return false;
            }
            const uint32_t lot = uint32_t(pte[6]) | uint32_t(pte[5]) << 8 | uint32_t(pte[4]) << 16;
            const uint32_t die = uint32_t(pte[0]) | uint32_t(pte[7]) << 8 | uint32_t(pte[1]) << 16 | uint32_t(pte[11]) << 24;
            uid = (uint64_t(lot) << 32) | die;
            return true;
        }
        static bool readAlgorithms(core::RegisterIO& io, FirmwareImage& image, uint32_t firmwareId, uint32_t firmwareVersion = 0) {
            image.algorithmCount = image.algorithmTotal = image.firmwareId = image.haloFirmwareVersion = 0;
            // Stream the live algorithm table in 10-entry (240 B) stack batches
            // to stay within the kernel stack budget and the 252 B transfer limit.
            constexpr size_t kHeaderBytes = 40;
            constexpr size_t kEntryBytes = 24;
            constexpr size_t kBatchEntries = 10;
            uint8_t buffer[kBatchEntries * kEntryBytes]{};
            if (!io.bulkRead(registers::kRegDspXMemory, buffer, kHeaderBytes)) {
                return false;
            }
            const uint32_t count = WMFWParser::readUnpacked32BE(buffer, 9);
            const uint32_t headerId = WMFWParser::readUnpacked32BE(buffer, 3);
            const uint32_t version = WMFWParser::readUnpacked32BE(buffer, 4);
            const uint32_t base = WMFWParser::readUnpacked32BE(buffer, 5);
            const uint32_t size = WMFWParser::readUnpacked32BE(buffer, 6);
            const uint32_t ymBase = WMFWParser::readUnpacked32BE(buffer, 7);
            if (!count || count > 63 || headerId != firmwareId || !headerId || headerId > 0xFFFFFF || base > 0xFFFFFF ||
                ymBase > 0xFFFFFF || (firmwareVersion ? (version != firmwareVersion) : !registers::isSupportedFirmwareVersion(version))) {
                return false;
            }
            auto& coreAlg = image.algorithms[0];
            coreAlg.id = headerId;
            coreAlg.version = version;
            coreAlg.baseWordOffset = base;
            coreAlg.size = size;
            coreAlg.ymBaseWordOffset = ymBase;
            coreAlg.region = RegionType::XM_PACKED;

            for (uint32_t read = 0; read < count;) {
                const uint32_t batch = (count - read) < kBatchEntries ? (count - read) : uint32_t(kBatchEntries);
                const size_t chunk = size_t(batch) * kEntryBytes;
                const uint32_t address = registers::kRegDspXMemory + uint32_t(kHeaderBytes + size_t(read) * kEntryBytes);
                if (!io.bulkRead(address, buffer, chunk)) {
                    return false;
                }
                for (uint32_t k = 0; k < batch; ++k) {
                    const uint32_t index = read + k + 1;
                    const uint32_t word = k * 6;
                    const uint32_t id = WMFWParser::readUnpacked32BE(buffer, word);
                    const uint32_t entryBase = WMFWParser::readUnpacked32BE(buffer, word + 2);
                    const uint32_t entryYmBase = WMFWParser::readUnpacked32BE(buffer, word + 4);
                    if (!id || id > 0xFFFFFF || entryBase > 0xFFFFFF || entryYmBase > 0xFFFFFF) {
                        return false;
                    }
                    for (uint32_t j = 0; j < index; ++j) {
                        if (image.algorithms[j].id == id) {
                            return false;
                        }
                    }
                    auto& alg = image.algorithms[index];
                    alg.id = id;
                    alg.version = WMFWParser::readUnpacked32BE(buffer, word + 1);
                    alg.baseWordOffset = entryBase;
                    alg.size = WMFWParser::readUnpacked32BE(buffer, word + 3);
                    alg.ymBaseWordOffset = entryYmBase;
                    alg.region = RegionType::XM_PACKED;
                }
                read += batch;
            }
            image.firmwareId = headerId;
            image.haloFirmwareVersion = version;
            image.algorithmTotal = count;
            image.algorithmCount = count + 1;
            return true;
        }
        static bool waitForIdle(core::RegisterIO& io, void (*delayUs)(uint32_t)) {
            return poll(io, registers::kRegTransducerState, 3, 0xFFFE, registers::kPS3TimeoutUs, registers::kPS3PollUs, delayUs);
        }
        static bool waitForBoot(core::RegisterIO& io, void (*delayUs)(uint32_t)) {
            return poll(io, registers::kRegDspHaloState, 2, 0xFFFE, registers::kHaloStateTimeoutUs, registers::kHaloStatePollUs, delayUs,
                        true);
        }
        static bool resetSPI(core::RegisterIO& io, void (*delayUs)(uint32_t)) {
            if (!delayUs) {
                return false;
            }
            const uint32_t addresses[]{registers::kRegDspVirtualMailbox1, registers::kRegDspRawMailbox1};
            const uint32_t values[]{registers::kCommandSystemReset, registers::kCommandPing};
            return io.writeSequence(addresses, values, 2, registers::kSPIResetToPortReadyUs) &&
                   poll(io, registers::kRegDspVirtualMailbox2, 1, 0xFFFFFFFE, registers::kHaloStateTimeoutUs, registers::kHaloStatePollUs,
                        delayUs, true) &&
                   waitForBoot(io, delayUs);
        }
        static bool sendMailbox(core::RegisterIO& io, uint32_t command, void (*delayUs)(uint32_t)) {
            return delayUs && io.write(registers::kRegDspVirtualMailbox1, command) &&
                   poll(io, registers::kRegDspVirtualMailbox1, 0, 0, registers::kMailboxTimeoutUs, registers::kMailboxPollUs, delayUs);
        }
        static bool shutdown(core::RegisterIO& io, void (*delayUs)(uint32_t)) {
            return sendMailbox(io, registers::kCommandShutdown, delayUs) &&
                   poll(io, registers::kRegDspPowerState, 1, 1, registers::kHaloStateTimeoutUs, registers::kHaloStatePollUs, delayUs);
        }

      private:
        static bool poll(core::RegisterIO& io, uint32_t reg, uint32_t minimum, uint32_t maximum, uint32_t timeoutUs, uint32_t intervalUs,
                         void (*delayUs)(uint32_t), bool retryReadFailure = false) {
            if (!delayUs) {
                return false;
            }
            const uint64_t started = mach_absolute_time();
            for (uint32_t elapsed = 0;; elapsed += intervalUs) {
                uint32_t value = 0;
                const bool readable = io.read(reg, &value);
                // Linux retries boot/MBOX2 reads; regmap mailbox, shutdown and idle polls fail on transport errors.
                if (!readable && !retryReadFailure) {
                    return false;
                }
                if (readable && value >= minimum && value <= maximum) {
                    return true;
                }
                uint64_t elapsedNs = 0;
                absolutetime_to_nanoseconds(mach_absolute_time() - started, &elapsedNs);
                // Count transfer time too; retain the iteration bound if the clock stalls.
                if (elapsedNs / 1000 >= timeoutUs || elapsed >= timeoutUs) {
                    return false;
                }
                delayUs(intervalUs);
            }
        }
    };
}
