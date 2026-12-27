// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <IOKit/IOLib.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace cirrus::transport {

    /* Chip select that the controller hardware does not drive itself, such as a GPIO */
    class SPIChipSelect {
      public:
        virtual ~SPIChipSelect() = default;
        /* Selects or releases the device. Must be released even if selecting it failed. */
        virtual IOReturn setActive(bool active) = 0;
    };

    /* Bus settings of one SPI device
     * @chipSelect Number of the chip select on the controller
     * @clockHz Highest clock in Hz
     * @mode SPI mode, *0* to *3*
     */
    struct SPIEndpoint {
        uint32_t chipSelect;
        uint32_t clockHz;
        uint8_t mode;
    };

    /* Synchronous SPI controller
     *
     * Calls may sleep. Implementations serialize the bus and reject transfers while
     * the controller is stopped or suspended.
     */
    class SPIController {
      public:
        virtual ~SPIController() = default;

        /* @return Largest transfer in bytes including the register address, *0* if the controller is unavailable */
        virtual size_t maxTransferBytes() const = 0;

        /* Sends several writes to one device without releasing the bus in between
         * @param2 Frames, stored one after the other
         * @param3 Size of one frame in bytes
         * @param4 Number of frames
         * @param5 Delay after each frame in microseconds
         *
         * @return *kIOReturnSuccess* on success, *kIOReturnUnsupported* if the controller cannot do it
         */
        virtual IOReturn writeSequence(const SPIEndpoint&, const uint8_t*, size_t, size_t, uint32_t) { return kIOReturnUnsupported; }

        /* Sends *txLength* bytes, then receives *rxLength* bytes while the chip select stays active
         *
         * The default uses *exchange*. Half-duplex controllers override it.
         *
         * @return *kIOReturnSuccess* on success, an error code otherwise
         */
        virtual IOReturn command(const SPIEndpoint& endpoint, const uint8_t* tx, size_t txLength, uint8_t* rx, size_t rxLength) {
            constexpr size_t kCommandLimit = 262;
            if (!tx || !txLength || (rxLength && !rx) || txLength > kCommandLimit || rxLength > kCommandLimit - txLength) {
                return kIOReturnBadArgument;
            }
            uint8_t outgoing[kCommandLimit]{};
            uint8_t incoming[kCommandLimit]{};
            memcpy(outgoing, tx, txLength);
            IOReturn result = exchange(endpoint, outgoing, rxLength ? incoming : nullptr, txLength + rxLength);
            if (result == kIOReturnSuccess && rx && rxLength) {
                memcpy(rx, incoming + txLength, rxLength);
            }
            return result;
        }

        /* Sends and receives *length* bytes at the same time
         * @tx Bytes to send
         * @rx Receives the bytes read, *nullptr* to discard them
         *
         * Words are 8 bits, most significant bit first. The chip select stays active for
         * the whole transfer and is released on failure too.
         *
         * @return *kIOReturnSuccess* on success, an error code otherwise
         */
        virtual IOReturn exchange(const SPIEndpoint& endpoint, const uint8_t* tx, uint8_t* rx, size_t length) = 0;
    };

}
