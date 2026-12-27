// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2023 Cirrus Logic, Inc. and Cirrus Logic International Semiconductor Ltd.
//
#pragma once
#include "Devices/Amplifiers/CS35L56/Hardware/Registers.hpp"
#include "Transport/SPI/SPIRegisterIO.hpp"
namespace cirrus::devices::amplifiers::cs35l56 {

    // Register formats of the control port, from Linux cs35l56-shared.c at 7be4bc52fd9e.
    // Addresses and values are big-endian on both buses.
    class CS35L56SPIRegisterIO final : public transport::SPIRegisterIO {
      public:
        CS35L56SPIRegisterIO(transport::SPIController* controller, transport::SPIEndpoint endpoint, bool allowWrites = false,
                             core::RegisterOperationLock* lock = nullptr)
            : transport::SPIRegisterIO(controller, endpoint, config(), allowWrites, lock) {}
        bool writeSequence(const uint32_t* registers, const uint32_t* values, size_t count, uint32_t delayUs) override {
            return writeLockedSequence(registers, values, count, delayUs);
        }
        /* @return *true* for the registers this driver writes, *false* for all others */
        static constexpr bool writableRegister(uint32_t reg) {
            using namespace registers;
            return dspMemoryRegister(reg) || reg == kRegAspEnables || reg == kRegAspControl1 || reg == kRegAspControl2 ||
                   reg == kRegAspControl3 || reg == kRegAspFrame1 || reg == kRegAspFrame5 || reg == kRegAspData1 || reg == kRegAspData5 ||
                   (reg >= kRegAspTx1 && reg <= kRegAspTx4) || (reg >= kRegSoundWireInput1 && reg <= kRegSoundWireInput4) ||
                   reg == kRegIrqMask18 || reg == kRegIrqMask20 || reg == kRegDspRawMailbox1 || reg == kRegDspVirtualMailbox1;
        }
        /* @return *true* for writable registers and the read-only ones this driver uses, *false* for all others */
        static constexpr bool readableRegister(uint32_t reg) {
            using namespace registers;
            return writableRegister(reg) || reg == kRegDeviceId || reg == kRegRevisionId || reg == kRegReleaseId || reg == kRegOtpId ||
                   reg == kRegIrqStatus || reg == kRegRestricted ||
                   (reg >= kRegOtpMemory53 && reg <= kRegOtpMemory53 + 2 * sizeof(uint32_t)) || reg == kRegDspVirtualMailbox2 ||
                   reg == kRegIrqFault1 || reg == kRegIrqFault8;
        }
        static constexpr core::RegisterMapConfig i2cConfig() {
            core::RegisterMapConfig c{};
            c.maxRegister = registers::kLastRegister;
            c.readable = readableRegister;
            c.writable = writableRegister;
            return c;
        }
        // SPI frames add a read flag to the address and two padding bytes after it.
        static constexpr core::RegisterMapConfig config() {
            auto c = i2cConfig();
            c.paddingBytes = transport::kCirrusSPIPaddingBytes;
            c.readFlag = transport::kCirrusSPIReadFlag;
            return c;
        }
    };
}
