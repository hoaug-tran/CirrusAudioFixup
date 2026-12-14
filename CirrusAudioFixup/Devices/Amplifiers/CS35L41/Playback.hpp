// CS35L41 muted preparation and playback commit.
// Each advance performs one bounded phase and returns to the workloop.
// The caller owns route cancellation, stereo coordination and rollback.
// See LICENSE for distribution terms.
#pragma once

#include "Core/RegisterIO.hpp"
#include "Devices/Amplifiers/CS35L41/Hardware/Registers.hpp"
#include "Devices/Amplifiers/CS35L41/PowerConfiguration.hpp"
#include "Diagnostics/DiagnosticTypes.hpp"

namespace cirrus::devices::amplifiers::cs35l41 {

    enum class PlaybackPhase : uint8_t { Idle, Resume, Power, Pup, Output, Pll, Prepared, Active, Failed };
    enum class PlaybackProgress : uint8_t { Pending, Prepared, Failed };
    enum class ShutdownPhase : uint8_t { Idle, Pdn, Pause, Finish, Complete, Failed };

    struct ShutdownTransition {
        ShutdownPhase phase{ShutdownPhase::Idle};
        uint64_t deadlineMs{0};
        bool ok{true};
        bool pdnDone{false};
        bool haltDsp{false};
        diagnostics::DiagnosticFailure failure{diagnostics::DIAG_OK};
        uint32_t failureRegister{0};
        uint32_t actual{0};

        bool pending() const { return phase != ShutdownPhase::Idle && phase != ShutdownPhase::Complete && phase != ShutdownPhase::Failed; }
    };

    struct PlaybackTransition {
        uint64_t prepareStartedMs{0};
        PlaybackPhase phase{PlaybackPhase::Idle};
        uint64_t deadlineMs{0};
        uint32_t generation{0};
        uint32_t streamTag{0};
        uint32_t streamFormat{0};
        diagnostics::DiagnosticFailure failure{diagnostics::DIAG_OK};
        uint32_t failureRegister{0};
        uint32_t expected{0};
        uint32_t actual{0};

        bool pending() const { return phase != PlaybackPhase::Idle && phase != PlaybackPhase::Active && phase != PlaybackPhase::Failed; }
    };

    // Absolute monotonic deadlines are supplied by the service. Retry counts
    // cannot account for a slow addressed transfer or a delayed timer callback.
    class Playback final {
        static uint64_t sampleTime(uint64_t fallback, uint64_t (*clock)()) { return clock ? clock() : fallback; }
        static PlaybackProgress fail(PlaybackTransition& state, diagnostics::DiagnosticFailure failure, uint32_t reg = 0,
                                     uint32_t expected = 0, uint32_t actual = 0) {
            state.phase = PlaybackPhase::Failed;
            state.failure = failure;
            state.failureRegister = reg;
            state.expected = expected;
            state.actual = actual;
            return PlaybackProgress::Failed;
        }

        static bool closeKeys(core::RegisterIO& io) {
            // Attempt both lock writes even when the first transfer fails.
            bool first = io.write(registers::kRegTestKeyControl, registers::kValTestKeyLock1);
            bool second = io.write(registers::kRegTestKeyControl, registers::kValTestKeyLock2);
            return first && second;
        }

        static PlaybackProgress failLocked(core::RegisterIO& io, bool lockKeys, PlaybackTransition& state,
                                           diagnostics::DiagnosticFailure failure, uint32_t reg = 0, uint32_t expected = 0,
                                           uint32_t actual = 0) {
            if (lockKeys) {
                closeKeys(io);
            }
            return fail(state, failure, reg, expected, actual);
        }

        static PlaybackProgress mailbox(core::RegisterIO& io, PlaybackTransition& state, uint64_t now, uint64_t (*clock)()) {
            uint32_t status = 0;
            if (!io.read(registers::kRegDspMailbox2, &status)) {
                return fail(state, diagnostics::DIAG_DSP_MAILBOX, registers::kRegDspMailbox2);
            }
            state.actual = status;
            // Like Linux polling, observe acknowledgement before deciding timeout.
            // A delayed workloop or the other stereo endpoint may consume the wait
            // window while the DSP has already completed the command.
            if (status == 0xFFFFFFFFU || status == 0x00FFFFFFU) {
                return fail(state, diagnostics::DIAG_DSP_MAILBOX, registers::kRegDspMailbox2, 0, status);
            }
            if (status == registers::kStatusMailboxRunning) {
                return PlaybackProgress::Prepared;
            }
            if (sampleTime(now, clock) >= state.deadlineMs) {
                return fail(state, diagnostics::DIAG_DSP_MAILBOX, registers::kRegDspMailbox2, 0, status);
            }
            return PlaybackProgress::Pending;
        }

      public:
        // Runtime shutdown yields for PDN and DSP acknowledgements. The service
        // retains a synchronous quiesce path for IOKit PM acknowledgement and
        // final teardown, where a pending timer cannot outlive the provider.
        static PlaybackProgress shutdown(core::RegisterIO& io, ShutdownTransition& state, uint64_t now, bool dspAlive, uint32_t,
                                         uint64_t (*clock)() = nullptr, const PowerConfiguration& power = kLegacyPowerConfiguration) {
            using namespace diagnostics;
            using namespace registers;
            auto failed = [&](DiagnosticFailure failure, uint32_t reg, uint32_t actual = 0) {
                state.ok = false;
                if (state.failure == DIAG_OK) {
                    state.failure = failure;
                    state.failureRegister = reg;
                    state.actual = actual;
                }
            };
            auto write = [&](uint32_t reg, uint32_t value) {
                if (!io.write(reg, value)) {
                    failed(DIAG_IDLE_ROLLBACK, reg);
                }
            };
            auto update = [&](uint32_t reg, uint32_t mask, uint32_t value) {
                if (!io.updateBits(reg, mask, value)) {
                    failed(DIAG_IDLE_ROLLBACK, reg);
                }
            };
            auto protectedWrite = [&](uint32_t reg, uint32_t value) {
                bool unlocked = io.write(kRegTestKeyControl, kValTestKeyUnlock1) && io.write(kRegTestKeyControl, kValTestKeyUnlock2);
                if (unlocked) {
                    write(reg, value);
                }
                bool locked = closeKeys(io);
                if (!unlocked || !locked) {
                    failed(DIAG_IDLE_ROLLBACK, kRegTestKeyControl);
                }
            };
            switch (state.phase) {
            case ShutdownPhase::Idle: {
                write(kRegAmplifierGainControl, 0);
                write(kRegAmplifierDigitalVolumeControl, kValMutedDigitalVolume);
                uint32_t before = 0;
                bool known = io.read(kRegPowerControl1, &before);
                if (!known) {
                    failed(DIAG_IDLE_ROLLBACK, kRegPowerControl1);
                }
                bool needPdn = !known || (before & kMaskGlobalEnable);
                if (!power.internal()) {
                    protectedWrite(kRegTestExternalBoostCtrl3, 0x00585941);
                }
                if (needPdn) {
                    write(kRegIrq1Status1, kMaskIrqPdnDone);
                }
                update(kRegPowerControl1, kMaskGlobalEnable, 0);
                if (!power.internal()) {
                    protectedWrite(kRegTestExternalBoostCtrl2, 9);
                }
                state.pdnDone = !needPdn;
                state.deadlineMs = sampleTime(now, clock) + 100;
                state.phase = ShutdownPhase::Pdn;
                return PlaybackProgress::Pending;
            }
            case ShutdownPhase::Pdn: {
                if (!state.pdnDone) {
                    uint32_t irq = 0;
                    if (!io.read(kRegIrq1Status1, &irq)) {
                        failed(DIAG_IDLE_ROLLBACK, kRegIrq1Status1);
                    } else if (irq & kMaskIrqPdnDone) {
                        state.pdnDone = true;
                        write(kRegIrq1Status1, kMaskIrqPdnDone);
                    } else if (sampleTime(now, clock) < state.deadlineMs) {
                        return PlaybackProgress::Pending;
                    } else {
                        failed(DIAG_POWER_DOWN_TIMEOUT, kRegIrq1Status1, irq);
                    }
                }
                if (!state.pdnDone && state.failure == DIAG_OK) {
                    failed(DIAG_POWER_DOWN_TIMEOUT, kRegIrq1Status1);
                }
                if (!power.internal()) {
                    protectedWrite(kRegTestExternalBoostCtrl3, 0x00580941);
                    write(kRegGpio1Control1, 1);
                }
                update(kRegPowerControl2, kMaskAmpEnable, 0);
                if (dspAlive) {
                    write(kRegDspVirtual1Mailbox1, kCmdMailboxPause);
                    state.phase = ShutdownPhase::Pause;
                    state.deadlineMs = sampleTime(now, clock) + 5;
                } else {
                    state.phase = ShutdownPhase::Finish;
                }
                return PlaybackProgress::Pending;
            }
            case ShutdownPhase::Pause: {
                uint32_t status = 0;
                uint32_t expected = kStatusMailboxPaused;
                bool readable = io.read(kRegDspMailbox2, &status);
                bool error = status == 0xFFFFFFFFU || status == 0x00FFFFFFU;
                if (readable && !error && status != expected && sampleTime(now, clock) < state.deadlineMs) {
                    return PlaybackProgress::Pending;
                }
                bool acknowledged = readable && !error && status == expected;
                if (!acknowledged) {
                    failed(DIAG_DSP_MAILBOX, kRegDspMailbox2, status);
                }
                state.haltDsp = !acknowledged;
                state.phase = ShutdownPhase::Finish;
                return PlaybackProgress::Pending;
            }
            case ShutdownPhase::Finish: {
                update(kRegPowerControl2, kMaskVmonImonEnable | kMaskBoostEnable, 0);
                uint32_t pwr1 = 0, pwr2 = 0, volume = 0, gain = 0;
                bool readable = io.read(kRegPowerControl1, &pwr1) && io.read(kRegPowerControl2, &pwr2) &&
                                io.read(kRegAmplifierDigitalVolumeControl, &volume) && io.read(kRegAmplifierGainControl, &gain);
                bool safe = state.ok && state.pdnDone && readable && !(pwr1 & kMaskGlobalEnable) && !(pwr2 & kMaskActivePowerFields) &&
                            volume == kValMutedDigitalVolume && gain == 0;
                if (!safe) {
                    failed(DIAG_IDLE_ROLLBACK, kRegPowerControl2, pwr2);
                    state.phase = ShutdownPhase::Failed;
                    return PlaybackProgress::Failed;
                }
                state.phase = ShutdownPhase::Complete;
                return PlaybackProgress::Prepared;
            }
            case ShutdownPhase::Complete:
                return PlaybackProgress::Prepared;
            default:
                return PlaybackProgress::Failed;
            }
        }

        static PlaybackProgress advance(core::RegisterIO& io, PlaybackTransition& state, uint64_t now, bool dsp, uint32_t firmwareVersion,
                                        uint64_t (*clock)() = nullptr, const PowerConfiguration& power = kLegacyPowerConfiguration) {
            using namespace diagnostics;
            using namespace registers;
            switch (state.phase) {
            case PlaybackPhase::Idle: {
                state.prepareStartedMs = sampleTime(now, clock);
                // Keep digital output muted until the service commits the pair.
                const uint32_t common[][2] = {{kRegAmplifierDigitalVolumeControl, kValMutedDigitalVolume},
                                              {kRegAmplifierGainControl, 0},
                                              {kRegPllClockControl, 0x430},
                                              {kRegDspClockControl, 3},
                                              {kRegGlobalClockControl, 3},
                                              {kRegSerialPortEnables, dsp ? 0x10001U : 0x10000U},
                                              {kRegSerialPortRateControl, 0x21},
                                              {kRegSerialPortFormat, 0x20200200},
                                              {kRegSerialPortHighImpedanceControl, dsp ? 3U : 2U},
                                              {kRegSerialPortTxWordLength, 0x18},
                                              {kRegSerialPortRxWordLength, 0x18},
                                              {kRegDacPcm1Source, dsp ? 0x32U : 8U},
                                              {kRegAspTx1Source, 0x18},
                                              {kRegAspTx2Source, 0x19},
                                              {kRegAspTx3Source, dsp ? 0x28U : 0U},
                                              {kRegAspTx4Source, dsp ? 0x29U : 0U},
                                              {kRegDsp1Rx1Source, 8},
                                              {kRegDsp1Rx2Source, dsp ? 8U : 9U},
                                              {kRegDsp1Rx3Source, 0x18},
                                              {kRegDsp1Rx4Source, 0x19},
                                              {kRegDsp1Rx5Source, dsp ? power.dspSupplyMonitorSource() : 0x20U},
                                              {kRegDsp1Rx6Source, dsp ? 0x29U : 0x21U}};
                for (const auto& item : common) {
                    if (!io.write(item[0], item[1])) {
                        return fail(state, DIAG_PLAYBACK_INVARIANT, item[0], item[1]);
                    }
                }
                if (dsp && (!io.write(kRegDsp1Rx7Source, 0x3A) || !io.write(kRegDsp1Rx8Source, 0x3B) ||
                            !io.updateBits(kRegPowerControl2, kMaskVmonImonEnable, kMaskVmonImonEnable))) {
                    return fail(state, DIAG_PLAYBACK_INVARIANT);
                }
                if (dsp) {
                    if (!io.write(kRegDspVirtual1Mailbox1, kCmdMailboxResume)) {
                        return fail(state, DIAG_DSP_MAILBOX, kRegDspVirtual1Mailbox1, kCmdMailboxResume);
                    }
                    state.phase = PlaybackPhase::Resume;
                    state.deadlineMs = sampleTime(now, clock) + 5;
                } else {
                    state.phase = PlaybackPhase::Power;
                }
                return PlaybackProgress::Pending;
            }
            case PlaybackPhase::Resume: {
                auto result = mailbox(io, state, now, clock);
                if (result == PlaybackProgress::Prepared) {
                    state.phase = PlaybackPhase::Power;
                    return PlaybackProgress::Pending;
                }
                return result;
            }
            case PlaybackPhase::Power: {
                if (!io.updateBits(kRegPowerControl2, kMaskAmpEnable | kMaskBoostEnable, power.activePower(false)) ||
                    (!power.internal() && !io.write(kRegGpio1Control1, 0x8001)) || !io.write(kRegIrq1Status1, kMaskIrqPupDone)) {
                    return fail(state, DIAG_PLAYBACK_INVARIANT);
                }
                bool ok = power.internal()
                              ? io.updateBits(kRegPowerControl1, kMaskGlobalEnable, kMaskGlobalEnable)
                              : io.write(kRegTestKeyControl, kValTestKeyUnlock1) && io.write(kRegTestKeyControl, kValTestKeyUnlock2) &&
                                    io.write(kRegTestExternalBoostCtrl2, 0x0F) && io.write(kRegTestExternalBoostCtrl2, 0x79) &&
                                    io.write(kRegTestExternalBoostCtrl3, 0x00585941) &&
                                    io.updateBits(kRegPowerControl1, kMaskGlobalEnable, kMaskGlobalEnable);
                if (!ok) {
                    return failLocked(io, !power.internal(), state, DIAG_PLAYBACK_INVARIANT);
                }
                state.phase = PlaybackPhase::Pup;
                state.deadlineMs = sampleTime(now, clock) + 100;
                return PlaybackProgress::Pending;
            }
            case PlaybackPhase::Pup: {
                uint32_t irq = 0;
                if (!io.read(kRegIrq1Status1, &irq)) {
                    return failLocked(io, !power.internal(), state, DIAG_PLAYBACK_INVARIANT, kRegIrq1Status1);
                }
                state.actual = irq;
                if (irq & kMaskProtectionFault) {
                    return failLocked(io, !power.internal(), state, DIAG_AMP_PROTECTION, kRegIrq1Status1, 0, irq);
                }
                if (!(irq & kMaskIrqPupDone)) {
                    if (sampleTime(now, clock) >= state.deadlineMs) {
                        return failLocked(io, !power.internal(), state, DIAG_POWER_UP_TIMEOUT, kRegIrq1Status1, kMaskIrqPupDone, irq);
                    }
                    return PlaybackProgress::Pending;
                }
                if (!io.write(kRegIrq1Status1, kMaskIrqPupDone)) {
                    return failLocked(io, !power.internal(), state, DIAG_PLAYBACK_INVARIANT, kRegIrq1Status1);
                }
                if (dsp && firmwareVersion > 0x001C00) {
                    if (!io.write(kRegDspVirtual1Mailbox1, kCmdMailboxSpeakerOutputEnable)) {
                        return failLocked(io, !power.internal(), state, DIAG_DSP_MAILBOX, kRegDspVirtual1Mailbox1);
                    }
                    state.phase = PlaybackPhase::Output;
                    state.deadlineMs = sampleTime(now, clock) + 5;
                } else {
                    bool ok = power.internal() ||
                              (io.write(kRegTestExternalBoostCtrl2, 0xF9) && io.write(kRegTestExternalBoostCtrl3, 0x00580941));
                    bool locked = power.internal() || closeKeys(io);
                    if (!ok || !locked) {
                        return fail(state, DIAG_PLAYBACK_INVARIANT);
                    }
                    state.phase = PlaybackPhase::Pll;
                    state.deadlineMs = sampleTime(now, clock) + 20;
                }
                return PlaybackProgress::Pending;
            }
            case PlaybackPhase::Output: {
                auto result = mailbox(io, state, now, clock);
                if (result == PlaybackProgress::Pending) {
                    return result;
                }
                bool locked = power.internal() || closeKeys(io);
                if (result == PlaybackProgress::Failed) {
                    return result;
                }
                if (!locked) {
                    return fail(state, DIAG_PLAYBACK_INVARIANT, kRegTestKeyControl);
                }
                state.phase = PlaybackPhase::Pll;
                state.deadlineMs = sampleTime(now, clock) + 20;
                return PlaybackProgress::Pending;
            }
            case PlaybackPhase::Pll: {
                uint32_t pll = 0;
                if (!io.read(kRegIrq1RawStatus3, &pll)) {
                    return fail(state, DIAG_PLAYBACK_INVARIANT, kRegIrq1RawStatus3);
                }
                state.actual = pll;
                if (!(pll & kMaskPllLock)) {
                    if (sampleTime(now, clock) >= state.deadlineMs) {
                        return fail(state, DIAG_PLL_UNLOCKED, kRegIrq1RawStatus3, kMaskPllLock, pll);
                    }
                    return PlaybackProgress::Pending;
                }
                uint32_t pwr1 = 0, pwr2 = 0, dac = 0, asp = 0;
                if (!io.read(kRegPowerControl1, &pwr1) || !io.read(kRegPowerControl2, &pwr2) || !io.read(kRegDacPcm1Source, &dac) ||
                    !io.read(kRegSerialPortEnables, &asp) || !(pwr1 & kMaskGlobalEnable) ||
                    (pwr2 & kMaskActivePowerFields) != power.activePower(dsp) || dac != (dsp ? 0x32U : 8U) ||
                    asp != (dsp ? 0x10001U : 0x10000U)) {
                    return fail(state, DIAG_PLAYBACK_INVARIANT);
                }
                state.phase = PlaybackPhase::Prepared;
                state.deadlineMs = sampleTime(now, clock) + 100;
                return PlaybackProgress::Prepared;
            }
            case PlaybackPhase::Prepared:
                if (sampleTime(now, clock) >= state.deadlineMs) {
                    return fail(state, diagnostics::DIAG_PLAYBACK_INVARIANT);
                }
                return PlaybackProgress::Prepared;
            case PlaybackPhase::Failed:
                return PlaybackProgress::Failed;
            default:
                return PlaybackProgress::Pending;
            }
        }

        // The caller must recheck route generation, stream identity, protection
        // and readiness of every required peer immediately before this operation.
        static bool commit(core::RegisterIO& io, PlaybackTransition& state, uint32_t gain, bool dsp,
                           const PowerConfiguration& power = kLegacyPowerConfiguration) {
            using namespace registers;
            if (state.phase != PlaybackPhase::Prepared) {
                return false;
            }
            uint32_t volume = 0, actualGain = 0, pwr1 = 0, pwr2 = 0;
            uint32_t pll = 0, irq = 0, dac = 0, asp = 0, mailboxStatus = 0;
            auto powerReady = [&]() {
                return io.read(kRegPowerControl1, &pwr1) && io.read(kRegPowerControl2, &pwr2) && (pwr1 & kMaskGlobalEnable) &&
                       (pwr2 & kMaskActivePowerFields) == power.activePower(dsp);
            };
            // A peer may wait in Prepared while clocks or power change. Read
            // current invariants again immediately before its own unmute write.
            if (!powerReady() || !io.read(kRegIrq1RawStatus3, &pll) || !(pll & kMaskPllLock) || !io.read(kRegIrq1Status1, &irq) ||
                (irq & kMaskProtectionFault) || !io.read(kRegDacPcm1Source, &dac) || dac != (dsp ? 0x32U : 8U) ||
                !io.read(kRegSerialPortEnables, &asp) || asp != (dsp ? 0x10001U : 0x10000U) ||
                (dsp && (!io.read(kRegDspMailbox2, &mailboxStatus) || mailboxStatus != kStatusMailboxRunning))) {
                fail(state, (irq & kMaskProtectionFault) ? diagnostics::DIAG_AMP_PROTECTION : diagnostics::DIAG_PLAYBACK_INVARIANT);
                return false;
            }
            const uint32_t signalPath[][2] = {{kRegSerialPortRateControl, 0x21},
                                              {kRegSerialPortFormat, 0x20200200},
                                              {kRegSerialPortTxWordLength, 0x18},
                                              {kRegSerialPortRxWordLength, 0x18},
                                              {kRegDsp1Rx1Source, 8},
                                              {kRegDsp1Rx2Source, dsp ? 8U : 9U},
                                              {kRegDsp1Rx3Source, 0x18},
                                              {kRegDsp1Rx4Source, 0x19},
                                              {kRegDsp1Rx5Source, dsp ? power.dspSupplyMonitorSource() : 0x20U},
                                              {kRegDsp1Rx6Source, dsp ? 0x29U : 0x21U},
                                              {kRegAspTx3Source, dsp ? 0x28U : 0U},
                                              {kRegAspTx4Source, dsp ? 0x29U : 0U},
                                              {kRegSerialPortHighImpedanceControl, dsp ? 3U : 2U}};
            for (unsigned i = 0; i < sizeof(signalPath) / sizeof(signalPath[0]); ++i) {
                uint32_t actual = 0;
                if (!io.read(signalPath[i][0], &actual) || actual != signalPath[i][1]) {
                    fail(state, diagnostics::DIAG_PLAYBACK_INVARIANT, signalPath[i][0], signalPath[i][1], actual);
                    return false;
                }
            }
            if (!io.write(kRegAmplifierGainControl, gain) || !io.write(kRegAmplifierDigitalVolumeControl, kPlaybackDigitalVolume) ||
                !powerReady() || !io.read(kRegAmplifierDigitalVolumeControl, &volume) || !io.read(kRegAmplifierGainControl, &actualGain) ||
                volume != kPlaybackDigitalVolume || actualGain != gain) {
                fail(state, diagnostics::DIAG_PLAYBACK_INVARIANT);
                return false;
            }
            state.phase = PlaybackPhase::Active;
            return true;
        }
    };

}
