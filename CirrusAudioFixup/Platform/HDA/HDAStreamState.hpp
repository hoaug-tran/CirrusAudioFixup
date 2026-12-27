// SPDX-License-Identifier: GPL-2.0-only
// State observed by the service's HDA stream scanner.
// RUN, tag and format checks describe controller activity. They do not prove
// that PCM reaches the speaker pin or that the speakers produce sound.
#pragma once

#include <stdint.h>

namespace cirrus::platform::hda {

    // Value of lastDescriptor while no output stream runs.
    constexpr uint8_t kNoStreamDescriptor = 0xFF;

    struct HDAStreamState {
        bool observed{false};
        bool streamActive{false};
        bool converterPrepared{false};
        bool topologyLogged{false};
        uint8_t lastDescriptor{kNoStreamDescriptor};
        uint8_t lastStreamTag{0};
        uint16_t lastFormat{0};
        uint32_t missCount{0};

        /* Forgets the last observed stream. The topology log flag and the miss counter are kept. */
        void clearStream() {
            observed = streamActive = converterPrepared = false;
            lastDescriptor = kNoStreamDescriptor;
            lastStreamTag = 0;
            lastFormat = 0;
        }
    };

}
