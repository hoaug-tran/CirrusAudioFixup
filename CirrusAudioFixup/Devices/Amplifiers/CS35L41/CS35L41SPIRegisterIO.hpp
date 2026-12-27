// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Devices/Amplifiers/CS35L41/Hardware/Registers.hpp"
#include "Transport/SPI/SPIRegisterIO.hpp"
namespace cirrus::devices::amplifiers::cs35l41 {
    /* Register access to a CS35L41 on SPI
     *
     * As in Linux cs35l41-lib.c, address and value are 32-bit big-endian words
     * with 16 padding bits between them. Bit 7 of the first byte marks a read.
     */
    class CS35L41SPIRegisterIO final : public transport::SPIRegisterIO {
      public:
        CS35L41SPIRegisterIO(transport::SPIController* controller, transport::SPIEndpoint endpoint, bool allowWrites = false,
                             core::RegisterOperationLock* lock = nullptr)
            : transport::SPIRegisterIO(controller, endpoint, config(), allowWrites, lock) {}
        static constexpr core::RegisterMapConfig config() {
            core::RegisterMapConfig c{};
            c.paddingBytes = transport::kCirrusSPIPaddingBytes;
            c.maxRegister = registers::kLastRegister;
            c.readFlag = transport::kCirrusSPIReadFlag;
            return c;
        }
    };
}
