// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace cirrus::support {

    /* @return A word with only bit *index* set, which must be below 32 */
    constexpr uint32_t bit(uint32_t index) { return 1U << index; }

    /* @return A word with the bits from *low* to *high* set, both included, like GENMASK in Linux */
    constexpr uint32_t genMask(uint32_t high, uint32_t low) { return (~0U >> (31U - high)) & (~0U << low); }

    /* @return Number of elements of an array */
    template <typename T, size_t N> constexpr size_t arraySize(const T (&)[N]) { return N; }

    static_assert(genMask(3, 0) == 0x0000000FU, "genMask must match Linux GENMASK");
    static_assert(genMask(31, 0) == 0xFFFFFFFFU, "genMask must match Linux GENMASK");
    static_assert(genMask(15, 8) == 0x0000FF00U, "genMask must match Linux GENMASK");
}
