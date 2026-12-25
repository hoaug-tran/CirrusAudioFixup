// Playback start and stop as state machines, so that the workloop is not blocked
// while the amplifier powers up or down.
// See LICENSE for distribution terms.
#pragma once

#include "Core/RegisterIO.hpp"
#include "Devices/Amplifiers/CS35L41/Hardware/Registers.hpp"
#include "Devices/Amplifiers/CS35L41/PowerConfiguration.hpp"
#include "Devices/Amplifiers/CS35L41/SignalRouting.hpp"
#include "Diagnostics/DiagnosticTypes.hpp"

namespace cirrus::devices::amplifiers::cs35l41 {

    // Time limits of the single phases. A prepared amplifier has to be unmuted within kPreparedLifetimeMs.
    constexpr uint64_t kPowerTransitionTimeoutMs = 100;
    constexpr uint64_t kMailboxTimeoutMs = 5;
    constexpr uint64_t kPllLockTimeoutMs = 20;
    constexpr uint64_t kPreparedLifetimeMs = 100;
    // Linux CS35L41_FIRMWARE_OLD_VERSION. Later firmware enables the speaker
    // output through a mailbox command instead of the protected registers.
    constexpr uint32_t kLastRegisterControlledFirmware = 0x001C00;

    constexpr uint32_t kMaximumCleanupAttempts = 3;
    constexpr uint32_t kMaximumPllRecoveryAttempts = 3;
    // Monitor passes to wait before retrying without route events.
    constexpr uint32_t kPllRetryCooldown = 4;
    constexpr uint32_t kPowerUpRetryCooldown = 20;
    // Monitor passes between verbose status lines.
    constexpr uint32_t kActiveHeartbeatInterval = 50;
    constexpr uint32_t kIdleHeartbeatInterval = 40;

    /* Steps of a playback start
     *
     * Idle writes the muted signal path, Resume waits for the DSP, Power enables
     * the amplifier, Pup waits for the end of the power-up, Output waits until
     * the DSP has enabled the speaker output and Pll waits for the clock. In
     * Prepared the amplifier runs muted. Active means that it was unmuted.
     */
    enum class PlaybackPhase : uint8_t { Idle, Resume, Power, Pup, Output, Pll, Prepared, Active, Failed };
    /* Result of one step. Prepared also reports a completed shutdown. */
    enum class PlaybackProgress : uint8_t { Pending, Prepared, Failed };
    /* Steps of a playback stop: mute and power down, wait for power-down, wait for the users of a shared
     * supply before it is switched off, wait for the DSP to pause, verify */
    enum class ShutdownPhase : uint8_t { Idle, Pdn, Supply, Pause, Finish, Complete, Failed };

    /* Progress of one playback stop. A default-constructed value starts a new one.
     * @deadlineMs      End of the current wait
     * @ok              *false* after the first error. The remaining steps still run.
     * @pdnDone         The amplifier confirmed the power-down
     * @haltDsp         The DSP did not confirm the pause and has to be stopped by the caller
     * @failure         First error, with the register and value that caused it
     */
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

    /* Progress of one playback start. A default-constructed value starts a new one.
     * @prepareStartedMs Time of the first step
     * @deadlineMs       End of the current wait
     * @generation       Route generation the start belongs to
     * @streamTag        HDA stream the start belongs to, together with *streamFormat*
     * @failure          Reason of a failed start, with the register, expected and actual value
     */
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

    /* Text for the Cirrus_Playback_Verdict property after a stop
     * @safe    The registers were read back as muted and powered down
     * @faulted A fault still blocks playback
     */
    inline const char* shutdownVerdict(bool safe, bool faulted) {
        return !safe ? "CLEANUP_UNVERIFIED" : faulted ? "FAULT_LATCHED_OUTPUT_DISABLED" : "SAFE_IDLE_VERIFIED";
    }

    /* Playback sequences of the CS35L41, based on cs35l41_global_enable in Linux
     *
     * Common parameters:
     * @now   Current time in milliseconds on a monotonic clock
     * @clock Function that returns the current time again after slow transfers. *now* is used if it is *null*.
     * @power Boost converter of the amplifier
     *
     * A call runs until something has to be waited for. After a mailbox command it always
     * returns first: the status register can still hold the answer to the command before,
     * so it must not be read at once. Linux waits 1 ms there.
     */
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
            // Write the second key even if the first write fails.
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

        static bool mailboxUnreadable(uint32_t status) {
            return status == registers::kValRegisterUnreadable || status == registers::kValMailboxUnreadable;
        }

        static PlaybackProgress mailbox(core::RegisterIO& io, PlaybackTransition& state, uint64_t now, uint64_t (*clock)()) {
            uint32_t status = 0;
            if (!io.read(registers::kRegDspMailbox2, &status)) {
                return fail(state, diagnostics::DIAG_DSP_MAILBOX, registers::kRegDspMailbox2);
            }
            state.actual = status;
            // Check the status before the deadline. The workloop may be late although
            // the DSP has completed the command in time.
            if (mailboxUnreadable(status)) {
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
        /* Runs the next step of a playback stop
         * @dspAlive *true* if the DSP runs and has to be paused
         * @supplyInUse *true* while another amplifier draws from the supply that this one switches
         *
         * Sleep and driver stop cannot wait for a timer. They use
         * CS35L41Driver::stopPlayback, which blocks until the end.
         *
         * @return *Pending* to be called again, *Prepared* if the amplifier is verified as muted and powered down, *Failed* otherwise
         */
        static PlaybackProgress shutdown(core::RegisterIO& io, ShutdownTransition& state, uint64_t now, bool dspAlive,
                                         uint64_t (*clock)() = nullptr, const PowerConfiguration& power = kLegacyPowerConfiguration,
                                         bool supplyInUse = false) {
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
                    protectedWrite(kRegTestExternalBoostCtrl3, kValExternalBoostCtrl3Transition);
                }
                if (needPdn) {
                    write(kRegIrq1Status1, kMaskIrqPdnDone);
                }
                update(kRegPowerControl1, kMaskGlobalEnable, 0);
                if (!power.internal()) {
                    protectedWrite(kRegTestExternalBoostCtrl2, kValExternalBoostCtrl2Safe);
                }
                state.pdnDone = !needPdn;
                state.deadlineMs = sampleTime(now, clock) + kPowerTransitionTimeoutMs;
                state.phase = ShutdownPhase::Pdn;
                [[fallthrough]];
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
                    protectedWrite(kRegTestExternalBoostCtrl3, kValExternalBoostCtrl3Settled);
                }
                state.phase = ShutdownPhase::Supply;
                [[fallthrough]];
            }
            case ShutdownPhase::Supply: {
                // Switch off at the deadline in any case, so that a failed user cannot keep the supply on.
                if (supplyInUse && sampleTime(now, clock) < state.deadlineMs) {
                    return PlaybackProgress::Pending;
                }
                if (!power.internal()) {
                    write(kRegGpio1Control1, kValGpio1SwitchOff);
                }
                update(kRegPowerControl2, kMaskAmpEnable, 0);
                if (dspAlive) {
                    write(kRegDspVirtual1Mailbox1, kCmdMailboxPause);
                    state.phase = ShutdownPhase::Pause;
                    state.deadlineMs = sampleTime(now, clock) + kMailboxTimeoutMs;
                } else {
                    state.phase = ShutdownPhase::Finish;
                }
                return PlaybackProgress::Pending;
            }
            case ShutdownPhase::Pause: {
                uint32_t status = 0;
                uint32_t expected = kStatusMailboxPaused;
                bool readable = io.read(kRegDspMailbox2, &status);
                bool error = mailboxUnreadable(status);
                if (readable && !error && status != expected && sampleTime(now, clock) < state.deadlineMs) {
                    return PlaybackProgress::Pending;
                }
                bool acknowledged = readable && !error && status == expected;
                if (!acknowledged) {
                    failed(DIAG_DSP_MAILBOX, kRegDspMailbox2, status);
                }
                state.haltDsp = !acknowledged;
                state.phase = ShutdownPhase::Finish;
                [[fallthrough]];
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

        /* Runs the next step of a playback start. The amplifier stays muted.
         * @dsp             *true* to play through the DSP, *false* to bypass it
         * @firmwareVersion Version of the DSP firmware, which decides how the speaker output is enabled
         *
         * @return *Pending* to be called again, *Prepared* if *commit* may be called, *Failed* with the reason in *state*
         */
        static PlaybackProgress advance(core::RegisterIO& io, PlaybackTransition& state, uint64_t now, bool dsp, uint32_t firmwareVersion,
                                        uint64_t (*clock)() = nullptr, const PowerConfiguration& power = kLegacyPowerConfiguration) {
            using namespace diagnostics;
            using namespace registers;
            switch (state.phase) {
            case PlaybackPhase::Idle: {
                state.prepareStartedMs = sampleTime(now, clock);
                const SignalRouting routing = signalRouting(dsp, power);
                const uint32_t common[][2] = {{kRegAmplifierDigitalVolumeControl, kValMutedDigitalVolume},
                                              {kRegAmplifierGainControl, 0},
                                              {kRegPllClockControl, kValPllBclkInput},
                                              {kRegDspClockControl, kValDspClockEnable},
                                              {kRegGlobalClockControl, kValGlobalSampleRate48k},
                                              {kRegSerialPortEnables, routing.serialPortEnables},
                                              {kRegSerialPortRateControl, kValSerialPortBclk3072k},
                                              {kRegSerialPortFormat, kValSerialPortFormatI2S},
                                              {kRegSerialPortHighImpedanceControl, routing.highImpedanceControl},
                                              {kRegSerialPortTxWordLength, kValSerialPortWordLength24},
                                              {kRegSerialPortRxWordLength, kValSerialPortWordLength24},
                                              {kRegDacPcm1Source, routing.dacSource},
                                              {kRegAspTx1Source, kSourceVoltageMonitor},
                                              {kRegAspTx2Source, kSourceCurrentMonitor},
                                              {kRegAspTx3Source, routing.aspTx3Source},
                                              {kRegAspTx4Source, routing.aspTx4Source},
                                              {kRegDsp1Rx1Source, routing.dspRx1Source},
                                              {kRegDsp1Rx2Source, routing.dspRx2Source},
                                              {kRegDsp1Rx3Source, routing.dspRx3Source},
                                              {kRegDsp1Rx4Source, routing.dspRx4Source},
                                              {kRegDsp1Rx5Source, routing.dspRx5Source},
                                              {kRegDsp1Rx6Source, routing.dspRx6Source}};
                for (const auto& item : common) {
                    if (!io.write(item[0], item[1])) {
                        return fail(state, DIAG_PLAYBACK_INVARIANT, item[0], item[1]);
                    }
                }
                if (dsp && (!io.write(kRegDsp1Rx7Source, kSourceTemperatureMonitor) || !io.write(kRegDsp1Rx8Source, kSourceReserved) ||
                            !io.updateBits(kRegPowerControl2, kMaskVmonImonEnable, kMaskVmonImonEnable))) {
                    return fail(state, DIAG_PLAYBACK_INVARIANT);
                }
                if (dsp) {
                    if (!io.write(kRegDspVirtual1Mailbox1, kCmdMailboxResume)) {
                        return fail(state, DIAG_DSP_MAILBOX, kRegDspVirtual1Mailbox1, kCmdMailboxResume);
                    }
                    state.phase = PlaybackPhase::Resume;
                    state.deadlineMs = sampleTime(now, clock) + kMailboxTimeoutMs;
                } else {
                    state.phase = PlaybackPhase::Power;
                }
                return PlaybackProgress::Pending;
            }
            case PlaybackPhase::Resume: {
                auto result = mailbox(io, state, now, clock);
                if (result != PlaybackProgress::Prepared) {
                    return result;
                }
                state.phase = PlaybackPhase::Power;
                [[fallthrough]];
            }
            case PlaybackPhase::Power: {
                if (!io.updateBits(kRegPowerControl2, kMaskAmpEnable | kMaskBoostEnable, power.activePower(false)) ||
                    (!power.internal() && !io.write(kRegGpio1Control1, kValGpio1SwitchOn)) || !io.write(kRegIrq1Status1, kMaskIrqPupDone)) {
                    return fail(state, DIAG_PLAYBACK_INVARIANT);
                }
                bool ok = power.internal()
                              ? io.updateBits(kRegPowerControl1, kMaskGlobalEnable, kMaskGlobalEnable)
                              : io.write(kRegTestKeyControl, kValTestKeyUnlock1) && io.write(kRegTestKeyControl, kValTestKeyUnlock2) &&
                                    io.write(kRegTestExternalBoostCtrl2, kValExternalBoostCtrl2Prepare) &&
                                    io.write(kRegTestExternalBoostCtrl2, kValExternalBoostCtrl2PowerUp) &&
                                    io.write(kRegTestExternalBoostCtrl3, kValExternalBoostCtrl3Transition) &&
                                    io.updateBits(kRegPowerControl1, kMaskGlobalEnable, kMaskGlobalEnable);
                if (!ok) {
                    return failLocked(io, !power.internal(), state, DIAG_PLAYBACK_INVARIANT);
                }
                state.phase = PlaybackPhase::Pup;
                state.deadlineMs = sampleTime(now, clock) + kPowerTransitionTimeoutMs;
                [[fallthrough]];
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
                if (dsp && firmwareVersion > kLastRegisterControlledFirmware) {
                    if (!io.write(kRegDspVirtual1Mailbox1, kCmdMailboxSpeakerOutputEnable)) {
                        return failLocked(io, !power.internal(), state, DIAG_DSP_MAILBOX, kRegDspVirtual1Mailbox1);
                    }
                    state.phase = PlaybackPhase::Output;
                    state.deadlineMs = sampleTime(now, clock) + kMailboxTimeoutMs;
                } else {
                    bool ok = power.internal() || (io.write(kRegTestExternalBoostCtrl2, kValExternalBoostCtrl2SpeakerOn) &&
                                                   io.write(kRegTestExternalBoostCtrl3, kValExternalBoostCtrl3Settled));
                    bool locked = power.internal() || closeKeys(io);
                    if (!ok || !locked) {
                        return fail(state, DIAG_PLAYBACK_INVARIANT);
                    }
                    state.phase = PlaybackPhase::Pll;
                    state.deadlineMs = sampleTime(now, clock) + kPllLockTimeoutMs;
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
                state.deadlineMs = sampleTime(now, clock) + kPllLockTimeoutMs;
                [[fallthrough]];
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
                const SignalRouting routing = signalRouting(dsp, power);
                uint32_t pwr1 = 0, pwr2 = 0, dac = 0, asp = 0;
                if (!io.read(kRegPowerControl1, &pwr1) || !io.read(kRegPowerControl2, &pwr2) || !io.read(kRegDacPcm1Source, &dac) ||
                    !io.read(kRegSerialPortEnables, &asp) || !(pwr1 & kMaskGlobalEnable) ||
                    (pwr2 & kMaskActivePowerFields) != power.activePower(dsp) || dac != routing.dacSource ||
                    asp != routing.serialPortEnables) {
                    return fail(state, DIAG_PLAYBACK_INVARIANT);
                }
                state.phase = PlaybackPhase::Prepared;
                state.deadlineMs = sampleTime(now, clock) + kPreparedLifetimeMs;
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

        /* Unmutes a prepared amplifier
         * @gain Value of kRegAmplifierGainControl
         * @dsp  Same value as for *advance*
         *
         * Before the call, the caller must check again that the route and the
         * stream are unchanged and that all other amplifiers are prepared.
         *
         * @return *true* if the amplifier plays, *false* with the reason in *state* if a check or a transfer failed
         */
        static bool commit(core::RegisterIO& io, PlaybackTransition& state, uint32_t gain, bool dsp,
                           const PowerConfiguration& power = kLegacyPowerConfiguration) {
            using namespace registers;
            if (state.phase != PlaybackPhase::Prepared) {
                return false;
            }
            const SignalRouting routing = signalRouting(dsp, power);
            uint32_t volume = 0, actualGain = 0, pwr1 = 0, pwr2 = 0;
            uint32_t pll = 0, irq = 0, dac = 0, asp = 0, mailboxStatus = 0;
            auto powerReady = [&]() {
                return io.read(kRegPowerControl1, &pwr1) && io.read(kRegPowerControl2, &pwr2) && (pwr1 & kMaskGlobalEnable) &&
                       (pwr2 & kMaskActivePowerFields) == power.activePower(dsp);
            };
            // Clocks and power may have changed while this amplifier waited for the others.
            if (!powerReady() || !io.read(kRegIrq1RawStatus3, &pll) || !(pll & kMaskPllLock) || !io.read(kRegIrq1Status1, &irq) ||
                (irq & kMaskProtectionFault) || !io.read(kRegDacPcm1Source, &dac) || dac != routing.dacSource ||
                !io.read(kRegSerialPortEnables, &asp) || asp != routing.serialPortEnables ||
                (dsp && (!io.read(kRegDspMailbox2, &mailboxStatus) || mailboxStatus != kStatusMailboxRunning))) {
                fail(state, (irq & kMaskProtectionFault) ? diagnostics::DIAG_AMP_PROTECTION : diagnostics::DIAG_PLAYBACK_INVARIANT);
                return false;
            }
            const uint32_t signalPath[][2] = {{kRegSerialPortRateControl, kValSerialPortBclk3072k},
                                              {kRegSerialPortFormat, kValSerialPortFormatI2S},
                                              {kRegSerialPortTxWordLength, kValSerialPortWordLength24},
                                              {kRegSerialPortRxWordLength, kValSerialPortWordLength24},
                                              {kRegDsp1Rx1Source, routing.dspRx1Source},
                                              {kRegDsp1Rx2Source, routing.dspRx2Source},
                                              {kRegDsp1Rx3Source, routing.dspRx3Source},
                                              {kRegDsp1Rx4Source, routing.dspRx4Source},
                                              {kRegDsp1Rx5Source, routing.dspRx5Source},
                                              {kRegDsp1Rx6Source, routing.dspRx6Source},
                                              {kRegAspTx3Source, routing.aspTx3Source},
                                              {kRegAspTx4Source, routing.aspTx4Source},
                                              {kRegSerialPortHighImpedanceControl, routing.highImpedanceControl}};
            for (const auto& item : signalPath) {
                uint32_t actual = 0;
                if (!io.read(item[0], &actual) || actual != item[1]) {
                    fail(state, diagnostics::DIAG_PLAYBACK_INVARIANT, item[0], item[1], actual);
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
