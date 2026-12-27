// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <stdint.h>
namespace cirrus::transport {
    // Timing of a reset pulse sent through a GPIO, in milliseconds.
    inline constexpr uint32_t kResetAssertMs = 2;
    inline constexpr uint32_t kResetSettleMs = 2;
}
