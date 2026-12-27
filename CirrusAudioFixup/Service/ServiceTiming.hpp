// SPDX-License-Identifier: GPL-2.0-only
#pragma once
// Delays and poll intervals of the service workloop, in milliseconds.

#include <stdint.h>

namespace cirrus::service {
    // Time between the hardware reset and the first identity read.
    constexpr uint32_t kResetSettleMs = 15;

    // Startup and wake.
    constexpr uint32_t kPowerPollMs = 10;
    constexpr uint32_t kFirstMonitorDelayMs = 50;
    constexpr uint32_t kDefaultReadOnlyProbeDelayMs = 100;
    constexpr uint32_t kBoardIdentityPollMs = 100;
    constexpr uint32_t kBoardIdentityTimeoutMs = 30000;
    constexpr uint32_t kBringUpRetryPollMs = 100;

    // Playback monitor. A register sequence in progress is advanced every kTransitionPollMs.
    constexpr uint32_t kTransitionPollMs = 1;
    constexpr uint32_t kPreparationRetryMs = 5;
    constexpr uint32_t kPreparationRetryLimit = 40;
    constexpr uint32_t kPlaybackPollMs = 100;
    constexpr uint32_t kFormatPollMs = 250;
    constexpr uint32_t kRegistryRoutePollMs = 100;
    constexpr uint32_t kUnusableRoutePollMs = 1000;

    // Without route events the HDA stream itself is polled.
    constexpr uint32_t kActiveStreamPollMs = 100;
    constexpr uint32_t kIdleStreamPollMs = 50;

    // A missing HDA controller is reported as a failure after this many polls.
    constexpr uint32_t kMissingControllerPolls = 20;
}
