// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Support/TimeUnits.hpp"
#include <IOKit/IOLib.h>
#include <stdint.h>

namespace cirrus::support {
    /* Waits for at least *us* microseconds
     *
     * Times from one millisecond on are rounded up to milliseconds and spent sleeping,
     * so no simple lock may be held.
     */
    inline void delayUs(uint32_t us) {
        if (us < kMicrosecondsPerMillisecond) {
            IODelay(us);
        } else {
            IOSleep(us / kMicrosecondsPerMillisecond + (us % kMicrosecondsPerMillisecond != 0));
        }
    }
}
