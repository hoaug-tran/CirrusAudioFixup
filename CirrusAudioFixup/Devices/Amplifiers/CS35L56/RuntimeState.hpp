// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Core/AmplifierLifecycle.hpp"

namespace cirrus::devices::amplifiers::cs35l56 {

    // Bring-up and playback progress of one amplifier.
    struct RuntimeState {
        // Board, endpoint and firmware were accepted; register writes are allowed.
        bool authorized{false};
        // A write was attempted, so shutdown has to run.
        bool hardwareTouched{false};
        // The DSP program is running and answers mailbox commands.
        bool booted{false};
        // Only the ROM program is running and the firmware must be downloaded.
        bool firmwareMissing{false};
        bool firmwareValidated{false};
        bool calibrated{false};
        bool initialized{false};
        bool faulted{false};
        bool playbackActive{false};
        // The last start was abandoned because the route changed. This is not a fault.
        bool playbackStartCancelled{false};
        bool routePrepared{false};
        uint32_t firmwareVersion{0};
        // Route generation that was checked by validatePlayback.
        uint32_t routeGeneration{0};
        IOReturn firstFailure{kIOReturnSuccess};
        IOReturn latestFailure{kIOReturnSuccess};
        core::BringUpDisposition bringUpDisposition{core::BringUpDisposition::Continue};

        /* Returns to the state before bring-up but keeps the failure history */
        void resetSession() {
            const IOReturn first = firstFailure, latest = latestFailure;
            *this = {};
            firstFailure = first;
            latestFailure = latest;
        }
    };
}
