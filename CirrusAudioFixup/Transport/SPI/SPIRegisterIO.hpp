// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Core/RegisterMap.hpp"
#include "Transport/SPI/SPIRegisterBus.hpp"

namespace cirrus::transport {
    // Control port frame of the Cirrus Logic amplifiers: address, padding, data. The flag in the first address byte marks a read.
    inline constexpr uint8_t kCirrusSPIReadFlag = 0x80;
    inline constexpr uint8_t kCirrusSPIPaddingBytes = 2;

    /* Register access to one SPI device. The driver supplies the framing in *config*. */
    class SPIRegisterIO : public core::RegisterIO {
      public:
        SPIRegisterIO(SPIController* controller, SPIEndpoint endpoint, const core::RegisterMapConfig& config, bool allowWrites,
                      core::RegisterOperationLock* lock)
            : mBus(controller, endpoint), mMap(mBus, config, allowWrites, lock) {}

        IOReturn lastReturn() const { return mMap.lastReturn(); }
        int32_t lastError() const override { return mMap.lastError(); }
        bool read(uint32_t reg, uint32_t* value) override { return mMap.read(reg, value); }
        bool write(uint32_t reg, uint32_t value) override { return mMap.write(reg, value); }
        bool updateBits(uint32_t reg, uint32_t mask, uint32_t value) override { return mMap.updateBits(reg, mask, value); }
        bool bulkRead(uint32_t reg, uint8_t* data, size_t bytes) override { return mMap.bulkRead(reg, data, bytes); }
        bool bulkWrite(uint32_t reg, const uint8_t* data, size_t bytes) override { return mMap.bulkWrite(reg, data, bytes); }
        bool pollBit(uint32_t reg, uint32_t mask, uint32_t value, uint32_t attempts) override {
            return mMap.pollBit(reg, mask, value, attempts);
        }

      protected:
        /* Writes registers in order with a delay after each one. The caller holds the operation lock. */
        bool writeLockedSequence(const uint32_t* registers, const uint32_t* values, size_t count, uint32_t delayUs) {
            return mMap.writeSequence(registers, values, count, delayUs);
        }

      private:
        SPIRegisterBus mBus;
        core::RegisterMap mMap;
    };
}
