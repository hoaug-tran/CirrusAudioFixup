// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Devices/Amplifiers/CS35L56/RuntimeState.hpp"
#include <IOKit/IOLib.h>
#include <stdint.h>

namespace cirrus::devices::amplifiers::cs35l56 {

    // Identity registers of one amplifier and the result of reading them.
    struct InstanceState : RuntimeState {
        uint32_t deviceId{0};
        uint32_t revisionId{0};
        uint32_t releaseId{0};
        uint32_t otpId{0};
        uint32_t failedRegister{0};
        IOReturn result{kIOReturnNotReady};
        // Bit n is set when the n-th identity register was read, in the order above.
        uint8_t readMask{0};
        bool identified{false};
        bool revisionSupported{false};
    };
}
