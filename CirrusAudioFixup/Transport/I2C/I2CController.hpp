#pragma once
#include "Core/RegisterBus.hpp"
namespace cirrus::transport {
    // Highest valid addresses.
    inline constexpr uint16_t kMaxI2CAddress = 0x7f;
    inline constexpr uint16_t kMaxI2CAddress10Bit = 0x3ff;

    /* Address of an I2C device, without the read/write bit */
    struct I2CEndpoint {
        uint16_t address;
        bool tenBit{false};

        bool valid() const { return address <= (tenBit ? kMaxI2CAddress10Bit : kMaxI2CAddress); }
    };
    /* Synchronous I2C controller. Calls may sleep. */
    class I2CController {
      public:
        virtual ~I2CController() = default;
        virtual size_t maxWriteBytes() const = 0;
        virtual size_t maxReadBytes() const = 0;
        /* Writes *txLength* bytes, then reads *rxLength* bytes after a repeated START
         * @rx May be *nullptr* if *rxLength* is *0*
         *
         * @return *kIOReturnSuccess* on success, an error code otherwise
         */
        virtual IOReturn transfer(const I2CEndpoint& endpoint, const uint8_t* tx, size_t txLength, uint8_t* rx, size_t rxLength) = 0;
    };
}
