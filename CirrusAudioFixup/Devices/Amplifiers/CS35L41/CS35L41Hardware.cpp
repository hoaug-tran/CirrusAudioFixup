// SPDX-License-Identifier: GPL-2.0-only
#include "Devices/Amplifiers/CS35L41/CS35L41Internal.hpp"
#include "Devices/Amplifiers/CS35L41/Hardware/Errata.hpp"

namespace cirrus::devices::amplifiers::cs35l41 {
    bool CS35L41Driver::initializeCS35L41Device(AmplifierState& amp) {
        setDiagnosticStage(amp, STAGE_PROBE);
        amp.present = false;

        DriverRegisterIO io(this, amp);
        CS35L41Device device(amp.name, amp.endpoint);

        if (!device.probe(io)) {
            CIRRUS_ERR("failed to identify %s before reset", amp.name);
            return false;
        }

        amp.deviceId = device.deviceId();
        amp.revisionId = device.revisionId();
        amp.present = device.isPresent();

        if (!amp.present) {
            CIRRUS_ERR("Amplifier device-id 0x%08X on %s is not handled by this driver; add -cirrusdbg and report hardware profile",
                       amp.deviceId, amp.name);
            recordDiagnosticFailure(amp, DIAG_DEVICE_ID, registers::kRegDeviceId, registers::kValDeviceId, amp.deviceId);
            return false;
        }

        bool deepDiag = bootArgEnabled("-cirrusdiag");
        UInt32 crcBefore = deepDiag ? calculateRegistersCRC32(amp) : 0;

        CIRRUS_LOG("amplifier %s status before reset: devid=0x%08X revid=0x%08X%s", amp.name, amp.deviceId, amp.revisionId,
                   deepDiag ? " (deep diagnostics enabled)" : "");
        CIRRUS_LOG("sending soft reset to %s", amp.name);

        setDiagnosticStage(amp, STAGE_RESET);

        if (amp.power.switched() && (!stopPlayback(amp) || !amp.power.safeReset(io, [](uint32_t ms) { IOSleep(ms); }))) {
            recordDiagnosticFailure(amp, DIAG_RESET_WRITE, registers::kRegSwitchedBoostReset);
            return false;
        }
        auto result = device.initialize(io);
        if (result == core::AmplifierDevice::InitResult::ResetFailed) {
            CIRRUS_ERR("failed to send soft reset to %s", amp.name);
            recordDiagnosticFailure(amp, DIAG_RESET_WRITE, registers::kRegSoftwareReset, registers::kValSoftwareReset, 0,
                                    mLastTransferReturn);
            return false;
        }

        setDiagnosticStage(amp, STAGE_OTP_BOOT);
        if (result == core::AmplifierDevice::InitResult::BootTimeout) {
            CIRRUS_ERR("otp boot complete polling failed on %s", amp.name);
            recordDiagnosticFailure(amp, DIAG_OTP_TIMEOUT, registers::kRegIrq1Status4, registers::kMaskOtpBootDone, 0);
            return false;
        }

        if (result == core::AmplifierDevice::InitResult::BootError) {
            UInt32 otpStatus = 0;
            readRegister(amp, registers::kRegIrq1Status3, &otpStatus, TRACE_PROBE);
            recordDiagnosticFailure(amp, DIAG_OTP_BOOT_ERROR, registers::kRegIrq1Status3, 0, otpStatus);
            return false;
        }

        if (result != core::AmplifierDevice::InitResult::Success) {
            CIRRUS_ERR("failed to initialize %s", amp.name);
            return false;
        }

        UInt32 devIdAfter = 0, revIdAfter = 0;
        if (!readRegister(amp, registers::kRegDeviceId, &devIdAfter) || !readRegister(amp, registers::kRegRevisionId, &revIdAfter)) {
            CIRRUS_ERR("failed to identify %s after reset", amp.name);
            return false;
        }

        amp.deviceId = devIdAfter;
        amp.revisionId = revIdAfter;
        amp.present = (devIdAfter == registers::kValDeviceId);
        if (!amp.present) {
            CIRRUS_ERR(
                "Amplifier device-id 0x%08X on %s is not handled by this driver after reset; add -cirrusdbg and report hardware profile",
                devIdAfter, amp.name);
            recordDiagnosticFailure(amp, DIAG_DEVICE_ID, registers::kRegDeviceId, registers::kValDeviceId, devIdAfter);
            return false;
        }

        UInt32 crcAfter = deepDiag ? calculateRegistersCRC32(amp) : 0;

        if (deepDiag) {
            publishRegisterChecksum(amp, "Before", crcBefore);
            publishRegisterChecksum(amp, "After", crcAfter);
            CIRRUS_LOG("amplifier %s status after reset: devid=0x%08X revid=0x%08X crc=0x%08X", amp.name, devIdAfter, revIdAfter, crcAfter);
        } else {
            CIRRUS_LOG("amplifier %s status after reset: devid=0x%08X revid=0x%08X", amp.name, devIdAfter, revIdAfter);
        }

        return true;
    }

    bool CS35L41Driver::unlockTestKey(AmplifierState& amp) {
        bool ret1 = writeRegister(amp, registers::kRegTestKeyControl, registers::kValTestKeyUnlock1);
        bool ret2 = writeRegister(amp, registers::kRegTestKeyControl, registers::kValTestKeyUnlock2);

        if (!ret1 || !ret2) {
            CIRRUS_ERR("failed to unlock test keys on %s", amp.name);
            return false;
        }

        CIRRUS_LOG("test keys unlocked successfully on %s", amp.name);
        return true;
    }

    bool CS35L41Driver::lockTestKey(AmplifierState& amp) {
        bool ret1 = writeRegister(amp, registers::kRegTestKeyControl, registers::kValTestKeyLock1);
        bool ret2 = writeRegister(amp, registers::kRegTestKeyControl, registers::kValTestKeyLock2);

        if (!ret1 || !ret2) {
            CIRRUS_ERR("failed to lock test keys on %s", amp.name);
            return false;
        }

        CIRRUS_LOG("test keys locked successfully on %s", amp.name);
        return true;
    }

    void CS35L41Driver::publishRegisterChecksum(AmplifierState& amp, const char* step, uint32_t checksum) {
        char property[64];
        snprintf(property, sizeof(property), "Cirrus_CRC_%s_%s", step, amp.name);
        setProperty(property, checksum, 32);
    }

    void CS35L41Driver::publishConfigurationEvidence(AmplifierState& amp, const char* block, uint64_t startTime) {
        uint64_t elapsedNs = 0;
        absolutetime_to_nanoseconds(mach_absolute_time() - startTime, &elapsedNs);
        const uint32_t checksum = bootArgEnabled("-cirrusdiag") ? calculateRegistersCRC32(amp) : 0;
        const char* side = amp.channel == cirrus::core::AudioChannel::Right ? "right" : "left";

        char property[64];
        snprintf(property, sizeof(property), "Cirrus_%s_CRC_%s", block, side);
        setProperty(property, checksum, 32);
        snprintf(property, sizeof(property), "Cirrus_%s_TimeUS_%s", block, side);
        setProperty(property, elapsedNs / kNanosecondsPerMicrosecond, 32);
    }

    bool CS35L41Driver::initializeHardwareErrata(AmplifierState& amp) {
        CIRRUS_LOG("starting hardware errata initialization for %s", amp.name);

        enum Snapshot : size_t { Unlocked, Patched, Trimmed, SnapshotCount };
        const size_t snapshotSize = support::arraySize(kRegisterDescriptors) * sizeof(UInt32);
        const bool deepDiag = bootArgEnabled("-cirrusdiag");
        UInt32* snapshots[SnapshotCount]{};
        bool ready = true;
        for (size_t i = 0; deepDiag && i < SnapshotCount; ++i) {
            snapshots[i] = static_cast<UInt32*>(IOMallocData(snapshotSize));
            ready = snapshots[i] && ready;
        }

        const auto checkpoint = [&](const char* step, size_t snapshot) {
            if (!deepDiag) {
                return;
            }
            if (snapshot < SnapshotCount) {
                snapshotRegisters(amp, snapshots[snapshot]);
                if (snapshot > 0) {
                    CIRRUS_LOG("register diffs after %s on %s:", step, amp.name);
                    compareRegisterSnapshots(amp, snapshots[snapshot - 1], snapshots[snapshot]);
                }
            }
            const uint32_t checksum = calculateRegistersCRC32(amp);
            publishRegisterChecksum(amp, step, checksum);
            CIRRUS_LOG("checksum after %s on %s: 0x%08X", step, amp.name, checksum);
        };

        bool result = false;
        if (!ready) {
            CIRRUS_ERR("failed to allocate memory for register snapshots on %s", amp.name);
        } else if (unlockTestKey(amp)) {
            checkpoint("Unlock", Unlocked);
            if (applyErrataPatch(amp)) {
                checkpoint("Errata", Patched);
                if (unpackOTP(amp)) {
                    checkpoint("OTP", Trimmed);
                    result = true;
                } else {
                    CIRRUS_ERR("otp unpacking failed on %s, locking test key as rollback", amp.name);
                    recordDiagnosticFailure(amp, DIAG_OTP_UNPACK);
                }
            }
            if (!lockTestKey(amp)) {
                if (!result || !lockTestKey(amp)) {
                    amp.playbackFaulted = true;
                }
                result = false;
            }
            if (result) {
                checkpoint("Lock", SnapshotCount);
                CIRRUS_LOG("hardware errata init completed for %s", amp.name);
            }
        }
        for (UInt32* snapshot : snapshots) {
            if (snapshot) {
                IOFreeData(snapshot, snapshotSize);
            }
        }
        return result;
    }

    bool CS35L41Driver::applyErrataPatch(AmplifierState& amp) {
        const ErrataTable errataTables[] = {
            {registers::kRevisionB2, kCs35l41RevB2ErrataPatch, support::arraySize(kCs35l41RevB2ErrataPatch)}};

        UInt32 revOnly = amp.revisionId & registers::kRevisionIdMask;
        const ErrataTable* tableToApply = nullptr;

        for (const auto& table : errataTables) {
            if (table.revid == revOnly) {
                tableToApply = &table;
                break;
            }
        }

        if (!tableToApply) {
            CIRRUS_ERR("no errata patches found for revision 0x%02X on %s", revOnly, amp.name);
            return false;
        }

        CIRRUS_LOG("applying %lu errata patches for revision 0x%02X on %s", static_cast<unsigned long>(tableToApply->numPatches), revOnly,
                   amp.name);

        for (size_t i = 0; i < tableToApply->numPatches; i++) {
            if (!writeRegister(amp, tableToApply->patches[i].reg, tableToApply->patches[i].value)) {
                CIRRUS_ERR("failed to apply errata patch at register 0x%08X on %s", tableToApply->patches[i].reg, amp.name);
                recordDiagnosticFailure(amp, DIAG_ERRATA, tableToApply->patches[i].reg, tableToApply->patches[i].value, 0,
                                        mLastTransferReturn);
                return false;
            }
        }

        if (!updateRegisterBits(amp, registers::kRegDsp1CcmCoreControl, registers::kValHaloCoreEnable, 0)) {
            CIRRUS_ERR("failed to disable dsp core in core ctrl on %s", amp.name);
            return false;
        }

        return true;
    }

    bool CS35L41Driver::unpackOTP(AmplifierState& amp) {
        DriverRegisterIO io(this, amp);
        CS35L41Device device(amp.name, amp.endpoint);
        if (!device.unpackOTP(io)) {
            CIRRUS_ERR("failed to unpack OTP on %s", amp.name);
            return false;
        }
        CIRRUS_LOG("otp unpacking complete on %s", amp.name);
        return true;
    }

    bool CS35L41Driver::applyPLL(AmplifierState& amp) {
        uint64_t startTime = mach_absolute_time();

        DriverRegisterIO io(this, amp);
        CS35L41Device device(amp.name, amp.endpoint);

        bool pllLocked = false;
        if (!device.setupPLL(io, &pllLocked)) {
            return false;
        }

        if (!pllLocked) {
            CIRRUS_LOG("warning: PLL did NOT lock on %s. I2S clocks might be inactive.", amp.name);
        } else {
            CIRRUS_LOG("PLL lock verified successfully on %s", amp.name);
        }

        publishConfigurationEvidence(amp, "PLL", startTime);
        return true;
    }

    bool CS35L41Driver::applyASP(AmplifierState& amp) {
        uint64_t startTime = mach_absolute_time();

        DriverRegisterIO io(this, amp);
        CS35L41Device device(amp.name, amp.endpoint);

        if (!device.setupASP(io, amp.channel == core::AudioChannel::Right, amp.firmwareValidated, amp.power)) {
            return false;
        }

        publishConfigurationEvidence(amp, "ASP", startTime);
        return true;
    }

    bool CS35L41Driver::applyGPIO(AmplifierState& amp) {
        uint64_t startTime = mach_absolute_time();

        DriverRegisterIO io(this, amp);
        CS35L41Device device(amp.name, amp.endpoint);

        if (!device.setupGPIO(io, amp.gpio1Function, amp.gpio2Function, amp.explicitGPIOConfiguration)) {
            return false;
        }

        publishConfigurationEvidence(amp, "GPIO", startTime);
        return true;
    }

    bool CS35L41Driver::configureHardware(AmplifierState& amp) {
        CIRRUS_LOG("configuring generic serial port settings on %s", amp.name);
        DriverRegisterIO io(this, amp);
        bool ok = CS35L41Device::maskInterrupts(io);
        ok = writeRegister(amp, registers::kRegControlOverride, registers::kValControlOverride) && ok;
        ok = amp.power.configure(io) && ok;
        if (ok) {
            CIRRUS_LOG("generic serial port config complete on %s", amp.name);
        }
        return ok;
    }

    bool CS35L41Driver::powerUpAmplifier(AmplifierState& amp) {
        using namespace registers;
        CIRRUS_LOG("starting power up sequence for %s (DSP Mode=%d)", amp.name, amp.dspMode);
        bool ok = writeRegister(amp, kRegAmplifierDigitalVolumeControl, kValMutedDigitalVolume);
        ok = writeRegister(amp, kRegAmplifierGainControl, 0) && ok;
        if (!ok || !checkProtectionStatus(amp)) {
            amp.playbackFaulted = true;
            stopPlayback(amp);
            return false;
        }

        const SignalRouting routing = signalRouting(amp.dspMode, amp.power);
        ok = writeRegister(amp, kRegSerialPortEnables, routing.serialPortEnables) && ok;
        ok = writeRegister(amp, kRegSerialPortHighImpedanceControl, routing.highImpedanceControl) && ok;
        ok = writeRegister(amp, kRegDacPcm1Source, routing.dacSource) && ok;
        ok = writeRegister(amp, kRegAspTx3Source, routing.aspTx3Source) && ok;
        ok = writeRegister(amp, kRegAspTx4Source, routing.aspTx4Source) && ok;
        ok = writeRegister(amp, kRegDsp1Rx1Source, routing.dspRx1Source) && ok;
        ok = writeRegister(amp, kRegDsp1Rx2Source, routing.dspRx2Source) && ok;
        ok = writeRegister(amp, kRegDsp1Rx3Source, routing.dspRx3Source) && ok;
        ok = writeRegister(amp, kRegDsp1Rx4Source, routing.dspRx4Source) && ok;
        ok = writeRegister(amp, kRegDsp1Rx5Source, routing.dspRx5Source) && ok;
        ok = writeRegister(amp, kRegDsp1Rx6Source, routing.dspRx6Source) && ok;

        ok = updateRegisterBits(amp, kRegPowerControl2, kMaskAmpEnable, 0) && ok;

        if (!amp.power.internal()) {
            ok = writeRegister(amp, kRegTestKeyControl, kValTestKeyUnlock1) && ok;
            ok = writeRegister(amp, kRegTestKeyControl, kValTestKeyUnlock2) && ok;
        }
        ok = updateRegisterBits(amp, kRegPowerControl1, kMaskGlobalEnable, 0) && ok;
        if (!amp.power.internal()) {
            ok = writeRegister(amp, kRegTestExternalBoostCtrl3, kValExternalBoostCtrl3Transition) && ok;
            ok = writeRegister(amp, kRegTestExternalBoostCtrl1, kValExternalBoostCtrl1Safe) && ok;
            ok = writeRegister(amp, kRegTestExternalBoostCtrl2, kValExternalBoostCtrl2Safe) && ok;
        }
        ok = updateRegisterBits(amp, kRegPowerControl2, kMaskVmonImonEnable | kMaskBoostEnable, 0) && ok;
        if (!amp.power.internal()) {
            ok = writeRegister(amp, kRegTestKeyControl, kValTestKeyLock1) && ok;
            ok = writeRegister(amp, kRegTestKeyControl, kValTestKeyLock2) && ok;
        }

        uint32_t digVol = 0, gainCtrl = 0;
        ok = readRegister(amp, kRegAmplifierDigitalVolumeControl, &digVol) && ok;
        ok = readRegister(amp, kRegAmplifierGainControl, &gainCtrl) && ok;
        CIRRUS_LOG("default volume states on %s: digital_volume=0x%08X gain=0x%08X", amp.name, digVol, gainCtrl);
        ok = writeRegister(amp, kRegAmplifierDigitalVolumeControl, kValMutedDigitalVolume) && ok;
        ok = writeRegister(amp, kRegAmplifierGainControl, 0) && ok;

        if (!ok) {
            amp.playbackFaulted = true;
            stopPlayback(amp);
        }
        logPowerSnapshot(amp);
        snapshotDiagnostics(amp, "IDLE (POST-BOOT)");
        return ok;
    }

    bool CS35L41Driver::verifyIdleConfiguration(AmplifierState& amp) {
        using namespace registers;
        uint32_t pwr1 = 0, pwr2 = 0, spEn = 0, spFmt = 0;
        uint32_t dacSrc = 0, digVol = 0, gain = 0;
        bool readable =
            readRegister(amp, kRegPowerControl1, &pwr1, TRACE_PROBE) && readRegister(amp, kRegPowerControl2, &pwr2, TRACE_PROBE) &&
            readRegister(amp, kRegSerialPortEnables, &spEn, TRACE_PROBE) && readRegister(amp, kRegSerialPortFormat, &spFmt, TRACE_PROBE) &&
            readRegister(amp, kRegDacPcm1Source, &dacSrc, TRACE_PROBE) &&
            readRegister(amp, kRegAmplifierDigitalVolumeControl, &digVol, TRACE_PROBE) &&
            readRegister(amp, kRegAmplifierGainControl, &gain, TRACE_PROBE);
        bool dspMode = amp.dspMode;
        const SignalRouting expected = signalRouting(dspMode, amp.power);
        bool valid = readable && ((pwr1 & kMaskGlobalEnable) == 0) && ((pwr2 & kMaskActivePowerFields) == 0) &&
                     spEn == expected.serialPortEnables && spFmt == kValSerialPortFormatI2S && dacSrc == expected.dacSource &&
                     digVol == kValMutedDigitalVolume && gain == 0;
        if (!valid) {
            CIRRUS_ERR(
                "idle verify %s: read=%d pwr1=0x%08X pwr2=0x%08X sp_en=0x%08X sp_fmt=0x%08X dac=0x%08X vol=0x%08X gain=0x%08X mode=%s",
                amp.name, readable, pwr1, pwr2, spEn, spFmt, dacSrc, digVol, gain, dspMode ? "DSP" : "BYPASS");
        }
        return valid;
    }
}
