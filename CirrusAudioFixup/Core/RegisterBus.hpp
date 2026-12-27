// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <IOKit/IOLib.h>
#include <stddef.h>
#include <stdint.h>
namespace cirrus::core {
    // Longest total delay of one write sequence. Other clients of the bus wait that long.
    inline constexpr uint32_t kMaxSequenceDelayUs = 100000;

    /* Physical transport used by RegisterMap
     *
     * Implementations move bytes only. Register framing belongs to RegisterMap and
     * the caller serializes read-modify-write operations and power transitions.
     */
    class RegisterBus {
      public:
        virtual ~RegisterBus() = default;
        /* Largest payload one transaction can carry
         * @headerBytes Bytes taken by the register address, padding and read flag
         * @read *true* for a register read, *false* for a write
         *
         * @return Payload limit in bytes, *0* if the header alone does not fit
         */
        virtual size_t maxPayloadBytes(size_t headerBytes, bool read) const = 0;
        /* Runs one transaction
         * @tx Bytes to send
         * @txLength Number of bytes in *tx*
         * @rx Receive buffer, may be *nullptr* for a write
         * @rxLength Number of bytes to receive, *0* for a write
         *
         * The bus must not issue a STOP or release chip select between the transmit
         * and receive phases.
         *
         * @return *kIOReturnSuccess* on success, an IOReturn error code otherwise
         */
        virtual IOReturn command(const uint8_t* tx, size_t txLength, uint8_t* rx, size_t rxLength) = 0;
        /* Sends equally sized write frames in order, each followed by a delay
         * @frames Frames stored back to back
         * @frameBytes Size of one frame in bytes
         * @count Number of frames
         * @delayUs Delay after each frame in microseconds
         *
         * Used for writes after which the device stops answering, such as a reset.
         * Both the I2C and the SPI implementation send the remaining frames even if
         * one of them fails.
         *
         * @return *kIOReturnSuccess* on success, *kIOReturnUnsupported* if the bus has
         *         no sequence support, the first transfer error otherwise
         */
        virtual IOReturn writeSequence(const uint8_t*, size_t, size_t, uint32_t) { return kIOReturnUnsupported; }
    };
    /* Lock held by RegisterMap for the duration of one register operation */
    class RegisterOperationLock {
      public:
        virtual ~RegisterOperationLock() = default;
        virtual void lock() = 0;
        virtual void unlock() = 0;
    };
}
