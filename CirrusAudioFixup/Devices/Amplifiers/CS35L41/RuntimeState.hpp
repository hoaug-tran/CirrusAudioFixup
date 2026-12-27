// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include "Core/AmplifierLifecycle.hpp"
#include "Devices/Amplifiers/CS35L41/Playback.hpp"
#include "Devices/Amplifiers/CS35L41/Resources/Tuning.hpp"
#include "Diagnostics/DiagnosticTypes.hpp"

namespace cirrus::devices::amplifiers::cs35l41 {

    /* Bring-up, firmware and playback state of one amplifier. It is only used on the service workloop. */
    struct RuntimeState {
        core::BringUpDisposition bringUpDisposition{core::BringUpDisposition::Continue};
        PlaybackTransition playbackTransition{};
        ShutdownTransition shutdownTransition{};
        bool clockWaitAfterCleanup{false};
        bool present{false};
        uint32_t deviceId{0};
        uint32_t revisionId{0};

        // Embedded firmware (WMFW) and coefficient (WMDR) files. They are not owned.
        const uint8_t* wmfwData{nullptr};
        size_t wmfwSize{0};
        const uint8_t* binData{nullptr};
        size_t binSize{0};
        bool firmwareValidated{false};
        bool firmwareIdentityPending{false};
        uint64_t firmwareIdentityDeadlineMs{0};
        // PCM gain code for DSP playback. A tuning file can replace the default.
        uint32_t tuningPcmGain{tuning::kDefaultPcmGain};

        // Play through the DSP. Set once the firmware runs, otherwise the DSP is bypassed.
        bool dspMode{false};
        bool initialized{false};
        bool dspAlive{false};

        uint32_t lastTimestamp{0};
        // Also set while a shutdown is unverified, so it does not prove that sound plays.
        bool playbackActive{false};
        bool playbackStartCancelled{false};

        // Firmware controls sampled by the playback diagnostics.
        static constexpr uint32_t kMaximumDiagnosticControls = 14;
        struct DiagnosticControl {
            char name[64]{};
            uint32_t address{0};
        } diagnosticControls[kMaximumDiagnosticControls]{};
        uint32_t diagnosticControlCount{0};
        uint32_t firmwareIdVersion{0};
        uint32_t monitorLogCountdown{0};
        // Last published Cirrus_Protection_Fault. The initial value matches no fault mask.
        uint32_t publishedProtectionFaults{UINT32_MAX};
        uint32_t haloStateRegister{0};
        uint32_t haloHeartbeatRegister{0};
        // Blocks playback until the next bring-up. Only the recovery from a lost PLL lock clears it earlier.
        bool playbackFaulted{false};
        uint32_t cleanupAttempts{0};
        uint32_t pllRetryCooldown{0};
        uint32_t pllRecoveryAttempts{0};
        bool pllRecoveryPending{false};
        diagnostics::DiagnosticState diagnostic{};

        /* Forgets the state of the last hardware session
         *
         * Called before bring-up and after a power loss. The device ID, the
         * firmware pointers, the tuning gain and the diagnostics are kept.
         */
        void resetSession() {
            bringUpDisposition = core::BringUpDisposition::Continue;
            initialized = firmwareValidated = dspAlive = false;
            playbackActive = playbackFaulted = playbackStartCancelled = false;
            cleanupAttempts = 0;
            pllRecoveryPending = false;
            pllRecoveryAttempts = 0;
            pllRetryCooldown = 0;
            clockWaitAfterCleanup = false;
            playbackTransition = {};
            shutdownTransition = {};
            dspMode = false;
            haloStateRegister = haloHeartbeatRegister = 0;
            diagnosticControlCount = 0;
            firmwareIdVersion = 0;
        }
    };

}
