// SPDX-License-Identifier: GPL-2.0-only
#include "Devices/Amplifiers/CS35L41/CS35L41Internal.hpp"

namespace cirrus::devices::amplifiers::cs35l41 {
    bool CS35L41Driver::configureCS35L41Interrupt(AmplifierState& amp, bool enabled) {
        using namespace registers;
        if (!enabled) {
            return writeRegister(amp, kRegIrq1Mask1, kValAllIrqsMasked, TRACE_PLAYBACK);
        }
        if (amp.gpio2Function != kGpio2FunctionInterruptOpenDrain) {
            return false;
        }
        return amp.initialized && !amp.playbackFaulted && checkProtectionStatus(amp) &&
               updateRegisterBits(amp, kRegGpioPadControl, kMaskGpio2Function,
                                  uint32_t(kGpio2FunctionInterruptOpenDrain) << kShiftGpio2Function, TRACE_PLAYBACK) &&
               updateRegisterBits(amp, kRegGpio2Control1, kMaskGpioDirectionAndPolarity, kGpioDirectionInput, TRACE_PLAYBACK) &&
               writeRegister(amp, kRegIrq1Mask1, kMaskIrq1ProtectionUnmasked, TRACE_PLAYBACK);
    }

    bool CS35L41Driver::checkProtectionStatus(AmplifierState& amp) {
        uint32_t status = 0;
        if (!readRegister(amp, registers::kRegIrq1Status1, &status, TRACE_PLAYBACK)) {
            return false;
        }
        const uint32_t faults = status & registers::kMaskProtectionFault;
        if (amp.publishedProtectionFaults != faults) {
            publish(amp, "Cirrus_Protection_Fault", registers::protectionFaultName(faults));
            amp.publishedProtectionFaults = faults;
        }
        if (faults) {
            recordDiagnosticFailure(amp, DIAG_AMP_PROTECTION, registers::kRegIrq1Status1, 0, status);
        }
        return !faults;
    }

    void CS35L41Driver::updateSharedSupply(const AmplifierState& amp, bool active) {
        auto* supply = mContext.supply;
        if (!supply) {
            return;
        }
        if (amp.usesPeerSupply) {
            supply->user = active ? this : nullptr;
        } else if (amp.power.switched()) {
            supply->enabled = active;
        }
    }

    bool CS35L41Driver::stopPlayback(AmplifierState& amp) {
        using namespace registers;
        if (amp.model != core::AmplifierModel::CS35L41) {
            amp.playbackFaulted = true;
            recordDiagnosticFailure(amp, DIAG_PLAYBACK_INVARIANT, 0, 0, 0, kIOReturnNotReady, false);
            return false;
        }
        // The other amplifier must be powered down before this one opens the switch of their supply.
        if (!amp.usesPeerSupply && mContext.supply && mContext.supply->user) {
            mContext.supply->user->stopPlayback();
        }
        // Discard a prepared start first, so that it cannot be committed later.
        amp.playbackTransition = {};
        amp.shutdownTransition = {};
        amp.clockWaitAfterCleanup = false;
        ++amp.cleanupAttempts;
        setDiagnosticStage(amp, STAGE_PLAYBACK_CLEANUP);
        bool ok = writeRegister(amp, kRegAmplifierGainControl, 0, TRACE_PLAYBACK);
        ok = writeRegister(amp, kRegAmplifierDigitalVolumeControl, kValMutedDigitalVolume, TRACE_PLAYBACK) && ok;
        uint32_t before = 0;
        bool known = readRegister(amp, kRegPowerControl1, &before, TRACE_PLAYBACK);
        bool needPdn = !known || (before & kMaskGlobalEnable);
        ok = known && ok;
        bool unlocked = !amp.power.internal() && unlockTestKey(amp);
        ok = (amp.power.internal() || unlocked) && ok;
        if (unlocked) {
            ok = writeRegister(amp, kRegTestExternalBoostCtrl3, kValExternalBoostCtrl3Transition, TRACE_PLAYBACK) && ok;
        }
        if (needPdn) {
            ok = writeRegister(amp, kRegIrq1Status1, kMaskIrqPdnDone, TRACE_PLAYBACK) && ok;
        }
        ok = updateRegisterBits(amp, kRegPowerControl1, kMaskGlobalEnable, 0, TRACE_PLAYBACK) && ok;
        if (unlocked) {
            ok = writeRegister(amp, kRegTestExternalBoostCtrl2, kValExternalBoostCtrl2Safe, TRACE_PLAYBACK) && ok;
        }
        bool pdnDone = !needPdn;
        uint32_t irq = 0;
        for (unsigned i = 0; needPdn && i < kPowerTransitionTimeoutMs; ++i) {
            if (!readRegister(amp, kRegIrq1Status1, &irq, TRACE_PLAYBACK)) {
                break;
            }
            if (irq & kMaskIrqPdnDone) {
                pdnDone = true;
                ok = writeRegister(amp, kRegIrq1Status1, kMaskIrqPdnDone, TRACE_PLAYBACK) && ok;
                break;
            }
            IOSleep(1);
        }
        if (!pdnDone) {
            recordDiagnosticFailure(amp, DIAG_POWER_DOWN_TIMEOUT, kRegIrq1Status1, kMaskIrqPdnDone, irq);
        }
        if (unlocked) {
            ok = writeRegister(amp, kRegTestExternalBoostCtrl3, kValExternalBoostCtrl3Settled, TRACE_PLAYBACK) && ok;
        }
        if (!amp.power.internal()) {
            ok = lockTestKey(amp) && ok;
            ok = writeRegister(amp, kRegGpio1Control1, kValGpio1SwitchOff, TRACE_PLAYBACK) && ok;
        }
        ok = updateRegisterBits(amp, kRegPowerControl2, kMaskAmpEnable, 0, TRACE_PLAYBACK) && ok;
        if (amp.dspAlive) {
            bool paused = sendMailboxCommand(amp, kCmdMailboxPause, kStatusMailboxPaused);
            ok = paused && ok;
            if (!paused) {
                amp.firmwareValidated = false;
                stopDSP(amp);
            }
        }
        ok = updateRegisterBits(amp, kRegPowerControl2, kMaskVmonImonEnable | kMaskBoostEnable, 0, TRACE_PLAYBACK) && ok;
        uint32_t pwr1 = 0, pwr2 = 0, volume = 0, gain = 0;
        bool readable = readRegister(amp, kRegPowerControl1, &pwr1, TRACE_PLAYBACK) &&
                        readRegister(amp, kRegPowerControl2, &pwr2, TRACE_PLAYBACK) &&
                        readRegister(amp, kRegAmplifierDigitalVolumeControl, &volume, TRACE_PLAYBACK) &&
                        readRegister(amp, kRegAmplifierGainControl, &gain, TRACE_PLAYBACK);
        bool safe = ok && pdnDone && readable && !(pwr1 & kMaskGlobalEnable) && !(pwr2 & kMaskActivePowerFields) &&
                    volume == kValMutedDigitalVolume && gain == 0;
        amp.playbackActive = !safe;
        if (!safe) {
            amp.playbackFaulted = true;
            recordDiagnosticFailure(amp, DIAG_IDLE_ROLLBACK, kRegPowerControl2, 0, pwr2);
        } else {
            amp.cleanupAttempts = 0;
            if (!amp.playbackFaulted) {
                markDiagnosticSuccess(amp, STAGE_SAFE_IDLE);
            }
        }
        updateSharedSupply(amp, false);
        publish(amp, "Cirrus_Playback_Verdict", shutdownVerdict(safe, amp.playbackFaulted));
        publishDriverVerdict();
        return safe;
    }

    bool CS35L41Driver::stopRuntimePlayback(AmplifierState& amp) {
        if (amp.model != core::AmplifierModel::CS35L41) {
            amp.playbackFaulted = true;
            recordDiagnosticFailure(amp, DIAG_PLAYBACK_INVARIANT, 0, 0, 0, kIOReturnNotReady, false);
            return false;
        }
        auto& state = amp.shutdownTransition;
        if (!state.pending()) {
            state = {};
            amp.playbackTransition = {};
            if (!amp.usesPeerSupply) {
                // The other amplifier stops on its next tick.
                updateSharedSupply(amp, false);
            }
            ++amp.cleanupAttempts;
            setDiagnosticStage(amp, STAGE_PLAYBACK_CLEANUP);
        }
        DriverRegisterIO io(this, amp, TRACE_PLAYBACK);
        const bool supplyInUse = !amp.usesPeerSupply && mContext.supply && mContext.supply->user;
        auto result =
            Playback::shutdown(io, state, playbackTimeMilliseconds(), amp.dspAlive, playbackTimeMilliseconds, amp.power, supplyInUse);
        if (result == PlaybackProgress::Pending) {
            // Stays set until the shutdown is verified.
            amp.playbackActive = true;
            return false;
        }
        updateSharedSupply(amp, false);
        if (state.haltDsp) {
            amp.firmwareValidated = false;
            stopDSP(amp);
        }
        bool safe = result == PlaybackProgress::Prepared;
        amp.playbackActive = !safe;
        if (safe && amp.clockWaitAfterCleanup && amp.diagnostic.latestFailure == DIAG_POWER_UP_TIMEOUT) {
            if (amp.pllRecoveryAttempts > 0) {
                --amp.pllRecoveryAttempts;
            }
            amp.pllRecoveryPending = true;
            amp.pllRetryCooldown = kPowerUpRetryCooldown;
            recordDiagnosticFailure(amp, DIAG_PLL_UNLOCKED, registers::kRegIrq1RawStatus3, registers::kMaskPllLock, 0);
        }
        amp.clockWaitAfterCleanup = false;
        if (!safe) {
            amp.playbackFaulted = true;
            recordDiagnosticFailure(amp, state.failure, state.failureRegister, 0, state.actual, mLastTransferReturn);
        } else {
            amp.cleanupAttempts = 0;
            if (!amp.playbackFaulted) {
                markDiagnosticSuccess(amp, STAGE_SAFE_IDLE);
            }
        }
        publish(amp, "Cirrus_Playback_Verdict", shutdownVerdict(safe, amp.playbackFaulted));
        publishDriverVerdict();
        return safe;
    }

    bool CS35L41Driver::validateCS35L41Playback(AmplifierState& amp, const core::PlaybackContext& context) {
        if (amp.playbackTransition.streamTag != mHdaState.lastStreamTag || amp.playbackTransition.streamFormat != mHdaState.lastFormat ||
            (mAudioEvents && !mAudioEvents->unchanged(context.generation))) {
            return false;
        }
        uint32_t pll = 0;
        bool readable = checkProtectionStatus(amp) && readRegister(amp, registers::kRegIrq1RawStatus3, &pll, TRACE_PLAYBACK);
        if (readable && (pll & registers::kMaskPllLock)) {
            return true;
        }
        amp.playbackFaulted = true;
        if (readable) {
            amp.pllRecoveryPending = true;
            recordDiagnosticFailure(amp, DIAG_PLL_UNLOCKED, registers::kRegIrq1RawStatus3, registers::kMaskPllLock, pll);
        }
        return false;
    }

    IOReturn CS35L41Driver::commitCS35L41Playback(AmplifierState& amp) {
        amp.playbackStartCancelled = false;
        if (!amp.initialized || amp.playbackFaulted) {
            return kIOReturnNotPermitted;
        }
        if (amp.playbackTransition.phase != PlaybackPhase::Prepared) {
            return kIOReturnNotReady;
        }
        if (!synchronizeHdaStream() || !mHdaState.observed || amp.playbackTransition.streamTag != mHdaState.lastStreamTag ||
            amp.playbackTransition.streamFormat != mHdaState.lastFormat ||
            (mAudioEvents && !mAudioEvents->unchanged(amp.playbackTransition.generation))) {
            amp.playbackStartCancelled = true;
            return kIOReturnNotReady;
        }
        DriverRegisterIO io(this, amp, TRACE_PLAYBACK);
        uint32_t gain = amp.dspMode ? tuning::encodeGain(amp.tuningPcmGain) : registers::kPlaybackBypassGain;
        if (!Playback::commit(io, amp.playbackTransition, gain, amp.dspMode, amp.power)) {
            amp.playbackFaulted = true;
            recordDiagnosticFailure(amp, amp.playbackTransition.failure);
            return kIOReturnNotReady;
        }
        amp.playbackActive = true;
        amp.pllRecoveryAttempts = 0;
        amp.pllRecoveryPending = false;
        markDiagnosticSuccess(amp, STAGE_PLAYBACK_ACTIVE);
        publish(amp, "Cirrus_Playback_PrepareMs", playbackTimeMilliseconds() - amp.playbackTransition.prepareStartedMs);
        publish(amp, "Cirrus_Playback_Verdict", "ACTIVE_REGISTERS_VERIFIED_ROUTE_UNCONFIRMED");
        return kIOReturnSuccess;
    }

    void CS35L41Driver::monitorCS35L41(AmplifierState& amp, const core::PlaybackContext& context) {
        const bool hasAudio = context.hasAudio, eventRoute = context.eventRoute, routePermitsPlayback = context.routePermitsPlayback;
        const bool hdaStreamActive = context.streamActive;
        const uint32_t routeGeneration = context.generation;
        const uint64_t nowMs = context.nowMs;
        if (!amp.present) {
            return;
        }
        if (amp.model != core::AmplifierModel::CS35L41) {
            amp.playbackFaulted = true;
            recordDiagnosticFailure(amp, DIAG_PLAYBACK_INVARIANT, 0, 0, 0, kIOReturnNotReady, false);
            return;
        }
        const auto failPlayback = [&] {
            amp.playbackFaulted = true;
            stopRuntimePlayback(amp);
        };
        if (amp.shutdownTransition.pending()) {
            stopRuntimePlayback(amp);
            return;
        }
        const bool supplyMissing = amp.usesPeerSupply && (!mContext.supply || !mContext.supply->enabled);
        // The stream can change without an IOAudio event. Playback has to be prepared again then.
        if (((amp.playbackActive && !amp.playbackFaulted) || amp.playbackTransition.pending()) &&
            (!hasAudio || supplyMissing || amp.playbackTransition.generation != routeGeneration ||
             amp.playbackTransition.streamTag != mHdaState.lastStreamTag || amp.playbackTransition.streamFormat != mHdaState.lastFormat)) {
            stopRuntimePlayback(amp);
            return;
        }
        // The output moved away from the speakers. This is not a fault, and a lost PLL lock is forgotten.
        if (eventRoute && !routePermitsPlayback) {
            if (amp.playbackActive && amp.cleanupAttempts < kMaximumCleanupAttempts) {
                stopRuntimePlayback(amp);
            }
            if (amp.pllRecoveryPending && amp.diagnostic.latestFailure == DIAG_PLL_UNLOCKED && !amp.playbackActive) {
                amp.playbackFaulted = false;
                amp.pllRecoveryPending = false;
                amp.pllRecoveryAttempts = 0;
                amp.pllRetryCooldown = 0;
                amp.cleanupAttempts = 0;
            }
            return;
        }
        if (amp.playbackFaulted) {
            if (amp.playbackActive && amp.cleanupAttempts < kMaximumCleanupAttempts) {
                stopRuntimePlayback(amp);
            }
            if (!amp.playbackActive && hasAudio && amp.initialized && amp.pllRecoveryPending &&
                amp.pllRecoveryAttempts < kMaximumPllRecoveryAttempts && amp.diagnostic.latestFailure == DIAG_PLL_UNLOCKED &&
                checkProtectionStatus(amp)) {
                // The PLL can stay unlocked until GLOBAL_EN is set, so its idle state does not decide about a
                // retry. Without route events the retries are spaced out.
                if (!eventRoute && amp.pllRetryCooldown > 0) {
                    --amp.pllRetryCooldown;
                    return;
                }
                amp.pllRetryCooldown = 0;
                amp.playbackFaulted = false;
                amp.pllRecoveryPending = false;
                ++amp.pllRecoveryAttempts;
                amp.cleanupAttempts = 0;
            } else {
                return;
            }
        }

        if (amp.initialized && !amp.playbackActive && mHdaState.observed && !hdaStreamActive) {
            amp.pllRetryCooldown = 0;
            return;
        }

        // A start in progress is polled every millisecond and checks the other registers itself.
        if (amp.playbackTransition.pending()) {
            if (!amp.initialized || !checkProtectionStatus(amp)) {
                failPlayback();
                return;
            }
        } else {
            using namespace registers;
            uint32_t pwrCtrl1 = 0;
            uint32_t pllLockSts = 0;
            uint32_t mbox2 = 0;
            uint32_t timestamp = 0;

            if (!readRegister(amp, kRegPowerControl1, &pwrCtrl1, TRACE_DUMP) ||
                !readRegister(amp, kRegIrq1RawStatus3, &pllLockSts, TRACE_DUMP) ||
                !readRegister(amp, kRegDspMailbox2, &mbox2, TRACE_DUMP) || !amp.initialized || !checkProtectionStatus(amp) ||
                (gCirrusDebug && !readRegister(amp, kRegDsp1TimestampCount, &timestamp, TRACE_DUMP))) {
                failPlayback();
                return;
            }
            const bool globalEn = (pwrCtrl1 & kMaskGlobalEnable) != 0;
            const bool pllLock = (pllLockSts & kMaskPllLock) != 0;

            if (amp.playbackActive && hasAudio) {
                const bool dspMode = amp.dspMode;
                uint32_t pwr2 = 0, core = 0, halo = 0;
                bool powerReadable = readRegister(amp, kRegPowerControl2, &pwr2, TRACE_PLAYBACK);
                bool dspHealthy = false;
                if (!dspMode) {
                    dspHealthy = bootArgEnabled("-cirrusnodsp");
                } else {
                    dspHealthy = amp.dspAlive && amp.firmwareValidated && amp.haloStateRegister &&
                                 readRegister(amp, kRegDsp1CcmCoreControl, &core, TRACE_PLAYBACK) &&
                                 readRegister(amp, amp.haloStateRegister, &halo, TRACE_PLAYBACK) &&
                                 (core & (kValHaloCoreEnable | kValHaloCoreReset)) == kValHaloCoreEnable && halo == kValHaloStateRun &&
                                 mbox2 == kStatusMailboxRunning;
                }
                if (!globalEn || !pllLock || !powerReadable || (pwr2 & kMaskActivePowerFields) != amp.power.activePower(dspMode) ||
                    !dspHealthy) {
                    CIRRUS_ERR("ACTIVE_STATE_LOST amp=%s pwr1=0x%08X pwr2=0x%08X pll=%d mbox=%u core=0x%08X halo=%u", amp.name, pwrCtrl1,
                               pwr2, pllLock, mbox2, core, halo);
                    if (!pllLock) {
                        recordDiagnosticFailure(amp, DIAG_PLL_UNLOCKED, kRegIrq1RawStatus3, kMaskPllLock, pllLockSts);
                        amp.pllRetryCooldown = kPllRetryCooldown;
                        amp.pllRecoveryPending =
                            globalEn && powerReadable && dspHealthy && (pwr2 & kMaskActivePowerFields) == amp.power.activePower(dspMode);
                    } else {
                        recordDiagnosticFailure(amp, DIAG_PLAYBACK_INVARIANT, kRegPowerControl2, amp.power.activePower(dspMode), pwr2);
                    }
                    failPlayback();
                    return;
                }
            }

            bool playbackTransition = hasAudio != amp.playbackActive;
            bool heartbeat = (++amp.monitorLogCountdown >= (hasAudio ? kActiveHeartbeatInterval : kIdleHeartbeatInterval));
            if (gCirrusDebug && (playbackTransition || heartbeat)) {
                uint32_t aspEnables = 0, spRate = 0, spFmt = 0, dacSrc = 0, ampVol = 0;
                bool snapshotReadable = readRegister(amp, kRegSerialPortEnables, &aspEnables, TRACE_DUMP) &&
                                        readRegister(amp, kRegSerialPortRateControl, &spRate, TRACE_DUMP) &&
                                        readRegister(amp, kRegSerialPortFormat, &spFmt, TRACE_DUMP) &&
                                        readRegister(amp, kRegDacPcm1Source, &dacSrc, TRACE_DUMP) &&
                                        readRegister(amp, kRegAmplifierDigitalVolumeControl, &ampVol, TRACE_DUMP);
                if (!snapshotReadable) {
                    failPlayback();
                    return;
                }

                CIRRUS_LOG("background monitor %s: global_en=%d pll_lock=%d mbox2=0x%08X ts=0x%08X->0x%08X audio=%d active=%d "
                           "hda_sd=%u tag=%u fmt=0x%04X sp_en=0x%08X sp_rate=0x%08X sp_fmt=0x%08X dac_src=0x%08X vol=0x%08X mode=%s",
                           amp.name, globalEn, pllLock, mbox2, amp.lastTimestamp, timestamp, hasAudio, amp.playbackActive,
                           mHdaState.lastDescriptor, mHdaState.lastStreamTag, mHdaState.lastFormat, aspEnables, spRate, spFmt, dacSrc,
                           ampVol, amp.dspMode ? "DSP" : "BYPASS");
                amp.monitorLogCountdown = 0;
            }

            amp.lastTimestamp = timestamp;
        }

        if (hasAudio && !amp.playbackActive) {
            auto& transition = amp.playbackTransition;
            const bool dspMode = amp.dspMode;
            if (amp.model != core::AmplifierModel::CS35L41 || (!dspMode && !bootArgEnabled("-cirrusnodsp")) ||
                (dspMode && (!amp.dspAlive || !amp.firmwareValidated))) {
                amp.playbackFaulted = true;
                recordDiagnosticFailure(amp, DIAG_PLAYBACK_INVARIANT);
                stopRuntimePlayback(amp);
                return;
            }
            if (transition.phase == PlaybackPhase::Idle) {
                // Both amplifiers must be powered down while the switch closes, so this one starts after it.
                if (supplyMissing) {
                    return;
                }
                transition.generation = routeGeneration;
                transition.streamTag = mHdaState.lastStreamTag;
                transition.streamFormat = mHdaState.lastFormat;
                setDiagnosticStage(amp, STAGE_PLAYBACK_PREPARE);
            }
            DriverRegisterIO io(this, amp, TRACE_PLAYBACK);
            auto result = Playback::advance(io, transition, nowMs, dspMode, amp.firmwareIdVersion, playbackTimeMilliseconds, amp.power);
            if (result != PlaybackProgress::Failed && (amp.usesPeerSupply || transition.phase > PlaybackPhase::Power)) {
                updateSharedSupply(amp, true);
            }
            if (result == PlaybackProgress::Failed) {
                const auto failure = transition.failure;
                recordDiagnosticFailure(amp, failure, transition.failureRegister, transition.expected, transition.actual,
                                        mLastTransferReturn);
                uint32_t retryPllStatus = 0;
                bool clockWait = failure == DIAG_POWER_UP_TIMEOUT && amp.pllRecoveryAttempts < kMaximumPllRecoveryAttempts &&
                                 readRegister(amp, registers::kRegIrq1RawStatus3, &retryPllStatus, TRACE_PLAYBACK) &&
                                 !(retryPllStatus & registers::kMaskPllLock) && checkProtectionStatus(amp);
                amp.playbackFaulted = true;
                amp.pllRecoveryPending = failure == DIAG_PLL_UNLOCKED;
                amp.pllRetryCooldown = kPllRetryCooldown;
                amp.clockWaitAfterCleanup = clockWait;
                stopRuntimePlayback(amp);
            }
        }
    }
}
