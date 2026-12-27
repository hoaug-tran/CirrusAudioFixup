// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include "AudioTypes.hpp"
#include <string.h>
namespace cirrus::core {
    // Highest 7-bit and 10-bit I2C addresses.
    inline constexpr uint16_t kMaxI2CAddress = 0x7f;
    inline constexpr uint16_t kMaxI2CAddress10Bit = 0x3ff;
    // SPI modes combine clock polarity and phase.
    inline constexpr uint8_t kMaxSPIMode = 3;

    /* @return *true* if the address fits the addressing mode */
    constexpr bool isI2CAddress(uint32_t address, bool tenBit) { return address <= (tenBit ? kMaxI2CAddress10Bit : kMaxI2CAddress); }

    /* Address of one amplifier on its bus
     *
     * The i2c fields apply to I2C and the spi fields to SPI. *controllerPath* is the ACPI path of
     * the bus controller. It is borrowed and must outlive the endpoint.
     */
    struct BusEndpoint {
        BusTransportType transport{BusTransportType::I2C};
        const char* controllerPath{nullptr};
        uint16_t i2cAddress{0};
        bool tenBitAddress{false};
        uint32_t spiChipSelect{0};
        uint32_t spiClockHz{0};
        // SPI mode 0 to 3: clock polarity in bit 1, clock phase in bit 0.
        uint8_t spiMode{0};

        /* @return *true* if the fields describe an I2C or SPI device, *false* otherwise and for SoundWire */
        bool valid() const {
            if (!controllerPath || !*controllerPath) {
                return false;
            }
            if (transport == BusTransportType::I2C) {
                return isI2CAddress(i2cAddress, tenBitAddress);
            }
            if (transport == BusTransportType::SPI) {
                return spiClockHz && spiMode <= kMaxSPIMode;
            }
            return false;
        }

        /* Compares controller and address. Clock and mode are ignored.
         *
         * @return *true* if both are valid and refer to the same device, *false* otherwise
         */
        bool sameDevice(const BusEndpoint& other) const {
            if (!valid() || !other.valid() || transport != other.transport || strcmp(controllerPath, other.controllerPath)) {
                return false;
            }
            return transport == BusTransportType::I2C ? i2cAddress == other.i2cAddress && tenBitAddress == other.tenBitAddress
                                                      : spiChipSelect == other.spiChipSelect;
        }
    };
}
