// SPDX-License-Identifier: GPL-2.0-only
#pragma once
// CRC-32 used to identify firmware payloads and register sets in diagnostics.

#include <stddef.h>
#include <stdint.h>

namespace cirrus::support {

    // Reflected IEEE 802.3 polynomial, as used by zlib.
    constexpr uint32_t kCrc32Polynomial = 0xEDB88320;

    /* Extends a CRC-32 with more bytes
     * @crc    Result of the previous call, or 0 for the first block
     * @data   Bytes to add; may be null only when length is 0
     * @length Number of bytes to add
     *
     * Hashing two blocks in sequence gives the same result as hashing their concatenation.
     *
     * @return CRC-32 of every byte added so far, equal to zlib crc32() for the same input
     */
    inline uint32_t updateCrc32(uint32_t crc, const uint8_t* data, size_t length) {
        crc = ~crc;
        for (size_t i = 0; i < length; ++i) {
            crc ^= data[i];
            for (int bit = 0; bit < 8; ++bit) {
                crc = (crc >> 1) ^ (kCrc32Polynomial & (0U - (crc & 1U)));
            }
        }
        return ~crc;
    }

}
