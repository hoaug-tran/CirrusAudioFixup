#pragma once
// See LICENSE for distribution terms.

#include "AudioTypes.hpp"
#include <string.h>
namespace cirrus::core {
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
                return i2cAddress <= (tenBitAddress ? 0x3ff : 0x7f);
            }
            if (transport == BusTransportType::SPI) {
                return spiClockHz && spiMode <= 3;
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
