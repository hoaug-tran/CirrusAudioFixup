// SPDX-License-Identifier: GPL-2.0-only
#include "Devices/Amplifiers/CS35L41/CS35L41Internal.hpp"

namespace cirrus::devices::amplifiers::cs35l41 {
    void CS35L41Driver::probeAmplifier(AmplifierState& amp) {
        if (amp.model != core::AmplifierModel::CS35L41) {
            CIRRUS_LOG("endpoint %s model=%u cached ID=0x%08X; diagnostic registers belong to its driver", amp.name, unsigned(amp.model),
                       amp.deviceId);
            return;
        }
        UInt32 deviceId = 0;
        UInt32 revisionId = 0;

        if (amp.registerIO && amp.endpoint.transport == core::BusTransportType::SPI) {
            CIRRUS_LOG("amp %s probe SPI controller=%s CS=%u", amp.name, amp.endpoint.controllerPath, amp.endpoint.spiChipSelect);
        } else {
            CIRRUS_LOG("amp %s probe address=0x%02X", amp.name, amp.address);
        }

        if (!readRegister(amp, registers::kRegDeviceId, &deviceId, TRACE_PROBE)) {
            CIRRUS_ERR("amp %s device-id read failed", amp.name);
            return;
        }

        if (!readRegister(amp, registers::kRegRevisionId, &revisionId, TRACE_PROBE)) {
            CIRRUS_ERR("amp %s revision read failed", amp.name);
            return;
        }

        amp.deviceId = deviceId;
        amp.revisionId = revisionId;
        amp.present = (deviceId == registers::kValDeviceId);
        if (!amp.present) {
            CIRRUS_ERR("Amplifier device-id 0x%08X on %s is not handled by this driver; add -cirrusdbg and report hardware profile",
                       deviceId, amp.name);
        }

        if (amp.present) {
            dumpAllRegisters(amp);
        }

        CIRRUS_LOG("amp %s devid=0x%08X revision=0x%08X present=%s", amp.name, amp.deviceId, amp.revisionId, amp.present ? "yes" : "no");
    }

    void CS35L41Driver::captureCS35L41FailureSnapshot(AmplifierState& amp, DiagnosticFailure failure) {
        if (mCapturingFailureSnapshot) {
            return;
        }
        mCapturingFailureSnapshot = true;
        mHost.beginDiagnosticCapture();
        uint32_t devid = 0, revid = 0, pwr1 = 0, pwr2 = 0, pwr3 = 0, pwrSts = 0;
        uint32_t irq1 = 0, irq2 = 0, irq3 = 0, irq4 = 0, pll = 0;
        uint32_t spEn = 0, spRate = 0, spFmt = 0, spHiz = 0, rxSlot = 0, dac = 0;
        uint32_t core = 0, halo = 0, mbox1 = 0, mbox2 = 0, scratch1 = 0;
        readRegister(amp, registers::kRegDeviceId, &devid, TRACE_DUMP);
        readRegister(amp, registers::kRegRevisionId, &revid, TRACE_DUMP);
        readRegister(amp, registers::kRegPowerControl1, &pwr1, TRACE_DUMP);
        readRegister(amp, registers::kRegPowerControl2, &pwr2, TRACE_DUMP);
        readRegister(amp, registers::kRegPowerControl3, &pwr3, TRACE_DUMP);
        readRegister(amp, registers::kRegPowerManagementStatus, &pwrSts, TRACE_DUMP);
        readRegister(amp, registers::kRegIrq1Status1, &irq1, TRACE_DUMP);
        readRegister(amp, registers::kRegIrq1Status2, &irq2, TRACE_DUMP);
        readRegister(amp, registers::kRegIrq1Status3, &irq3, TRACE_DUMP);
        readRegister(amp, registers::kRegIrq1Status4, &irq4, TRACE_DUMP);
        readRegister(amp, registers::kRegIrq1RawStatus3, &pll, TRACE_DUMP);
        readRegister(amp, registers::kRegSerialPortEnables, &spEn, TRACE_DUMP);
        readRegister(amp, registers::kRegSerialPortRateControl, &spRate, TRACE_DUMP);
        readRegister(amp, registers::kRegSerialPortFormat, &spFmt, TRACE_DUMP);
        readRegister(amp, registers::kRegSerialPortHighImpedanceControl, &spHiz, TRACE_DUMP);
        readRegister(amp, registers::kRegSerialPortFrameRxSlot, &rxSlot, TRACE_DUMP);
        readRegister(amp, registers::kRegDacPcm1Source, &dac, TRACE_DUMP);
        readRegister(amp, registers::kRegDsp1CcmCoreControl, &core, TRACE_DUMP);
        bool haloReadable = amp.haloStateRegister && readRegister(amp, amp.haloStateRegister, &halo, TRACE_DUMP);
        CIRRUS_LOG("HALO snapshot on %s: address=0x%08X readable=%d", amp.name, amp.haloStateRegister, haloReadable);
        readRegister(amp, registers::kRegDspVirtual1Mailbox1, &mbox1, TRACE_DUMP);
        readRegister(amp, registers::kRegDspMailbox2, &mbox2, TRACE_DUMP);
        readRegister(amp, registers::kRegDsp1Scratch1, &scratch1, TRACE_DUMP);
        mCapturingFailureSnapshot = false;
        mHost.endDiagnosticCapture();

        CIRRUS_ERR("DIAG_SNAPSHOT amp=%s code=%s hda_observed=%d hda_run=%d sd=%u tag=%u fmt=0x%04X", amp.name, failureName(failure),
                   mHdaState.observed, mHdaState.streamActive, mHdaState.lastDescriptor, mHdaState.lastStreamTag, mHdaState.lastFormat);
        CIRRUS_ERR("DIAG_SNAPSHOT amp=%s id=0x%08X rev=0x%08X pwr=[0x%08X 0x%08X 0x%08X] pwr_sts=0x%08X", amp.name, devid, revid, pwr1,
                   pwr2, pwr3, pwrSts);
        CIRRUS_ERR("DIAG_SNAPSHOT amp=%s irq=[0x%08X 0x%08X 0x%08X 0x%08X] pll_lock=%d asp=[en=0x%08X rate=0x%08X fmt=0x%08X hiz=0x%08X "
                   "slot=0x%08X dac=0x%08X]",
                   amp.name, irq1, irq2, irq3, irq4, (pll & registers::kMaskPllLock) != 0, spEn, spRate, spFmt, spHiz, rxSlot, dac);
        CIRRUS_ERR("DIAG_SNAPSHOT amp=%s dsp=[core=0x%08X halo=0x%08X mbox1=0x%08X mbox2=0x%08X scratch1=0x%08X]", amp.name, core, halo,
                   mbox1, mbox2, scratch1);
    }

    uint32_t CS35L41Driver::calculateRegistersCRC32(AmplifierState& amp) {
        uint32_t crc = 0;
        for (const auto& descriptor : kRegisterDescriptors) {
            uint32_t val = 0;
            if (descriptor.readable && readRegister(amp, descriptor.addr, &val, TRACE_DUMP)) {
                crc = addRegisterToChecksum(crc, descriptor.addr, val);
            }
        }
        return crc;
    }

    void CS35L41Driver::dumpAllRegisters(AmplifierState& amp) {
        // Reading all registers is slow. Do it only for debug builds, read-only mode and the probe stage.
        if (!gCirrusDebug && !bootArgEnabled("-cirrusro") && !bootArgStrEquals("-cirrusphase", "probe")) {
            return;
        }
        bool compact = bootArgEnabled("-cirruscompact");
        CIRRUS_LOG("starting full register dump for %s", amp.name);

        uint32_t successCount = 0;
        uint32_t crc = 0;
        uint32_t failedCount = 0, consecutiveFailures = 0, firstFailedRegister = 0;
        IOReturn firstFailure = kIOReturnSuccess;
        const uint64_t started = playbackTimeMilliseconds();
        const char* status = "COMPLETE";

        constexpr size_t kBufferSize = 16 * 1024;
        char* dumpBuffer = static_cast<char*>(IOMallocData(kBufferSize));
        if (!dumpBuffer) {
            return;
        }
        constexpr uint64_t kTimeBudgetMs = 250;
        constexpr uint32_t kMaximumConsecutiveFailures = 3;
        dumpBuffer[0] = '\0';
        size_t currentLen = 0;

        char lineBuffer[128];

        for (const auto& descriptor : kRegisterDescriptors) {
            if (!descriptor.readable) {
                continue;
            }
            if (playbackTimeMilliseconds() - started >= kTimeBudgetMs) {
                status = "PARTIAL_TIME_BUDGET";
                break;
            }

            uint32_t val = 0;
            if (readRegister(amp, descriptor.addr, &val, TRACE_DUMP)) {
                consecutiveFailures = 0;
                successCount++;
                crc = addRegisterToChecksum(crc, descriptor.addr, val);

                if (compact) {
                    snprintf(lineBuffer, sizeof(lineBuffer), "%07X: %08X\n", descriptor.addr, val);
                } else {
                    snprintf(lineBuffer, sizeof(lineBuffer), "%07X  %-35s = %08X\n", descriptor.addr, descriptor.name, val);
                }

                size_t lineLen = strlen(lineBuffer);
                if (currentLen + lineLen < kBufferSize - 1) {
                    strlcat(dumpBuffer, lineBuffer, kBufferSize);
                    currentLen += lineLen;
                }
            } else {
                if (!failedCount) {
                    firstFailedRegister = descriptor.addr;
                    firstFailure = mLastTransferReturn;
                }
                ++failedCount;
                if (++consecutiveFailures >= kMaximumConsecutiveFailures) {
                    status = "PARTIAL_BUS_FAILURE";
                    break;
                }
            }
        }
        if (failedCount && !strcmp(status, "COMPLETE")) {
            status = "PARTIAL_READ_ERRORS";
        }
        publish(amp, "Cirrus_Dump_Status", status);
        CIRRUS_LOG("BOOT_FLOW CS35L41 DUMP_END amp=%s status=%s reads=%u failures=%u first_reg=0x%08X first_ret=0x%08X", amp.name, status,
                   successCount, failedCount, firstFailedRegister, uint32_t(firstFailure));
        CIRRUS_LOG("dump complete: %u registers successfully read, crc32: 0x%08X", successCount, crc);

        snprintf(lineBuffer, sizeof(lineBuffer), "status: %s; failed: %u; first: 0x%08X/0x%08X; crc32: 0x%08X\n", status, failedCount,
                 firstFailedRegister, uint32_t(firstFailure), crc);
        strlcat(dumpBuffer, lineBuffer, kBufferSize);

        publish(amp, "Cirrus_Dump", dumpBuffer);
        IOFreeData(dumpBuffer, kBufferSize);
    }

    void CS35L41Driver::snapshotRegisters(AmplifierState& amp, UInt32* snapshot) {
        if (!amp.present) {
            return;
        }
        for (size_t i = 0; i < support::arraySize(kRegisterDescriptors); i++) {
            UInt32 val = 0;
            snapshot[i] = readRegister(amp, kRegisterDescriptors[i].addr, &val) ? val : registers::kValRegisterUnreadable;
        }
    }

    void CS35L41Driver::compareRegisterSnapshots(AmplifierState& amp, const UInt32* oldSnapshot, const UInt32* newSnapshot) {
        if (!amp.present) {
            return;
        }
        CIRRUS_LOG("comparing register diffs on %s:", amp.name);
        int diffCount = 0;

        for (size_t i = 0; i < support::arraySize(kRegisterDescriptors); i++) {
            if (oldSnapshot[i] != newSnapshot[i] && oldSnapshot[i] != registers::kValRegisterUnreadable &&
                newSnapshot[i] != registers::kValRegisterUnreadable) {
                CIRRUS_LOG("Amp %s: [DIFF] %s (0x%08X) changed from 0x%08X to 0x%08X", amp.name, kRegisterDescriptors[i].name,
                           kRegisterDescriptors[i].addr, oldSnapshot[i], newSnapshot[i]);
                diffCount++;
            }
        }

        CIRRUS_LOG("Amp %s: Total %d registers changed.", amp.name, diffCount);
    }

    void CS35L41Driver::logASPSnapshot(AmplifierState& amp) {
        uint32_t enables = 0, rate = 0, fmt = 0, hiz = 0;
        uint32_t txWordLength = 0, rxWordLength = 0, txSlot = 0, rxSlot = 0;
        uint32_t rx1Src = 0, rx2Src = 0, rx3Src = 0, rx4Src = 0, rx5Src = 0;

        readRegister(amp, registers::kRegSerialPortEnables, &enables);
        readRegister(amp, registers::kRegSerialPortRateControl, &rate);
        readRegister(amp, registers::kRegSerialPortFormat, &fmt);
        readRegister(amp, registers::kRegSerialPortHighImpedanceControl, &hiz);
        readRegister(amp, registers::kRegSerialPortFrameTxSlot, &txSlot);
        readRegister(amp, registers::kRegSerialPortFrameRxSlot, &rxSlot);
        readRegister(amp, registers::kRegSerialPortTxWordLength, &txWordLength);
        readRegister(amp, registers::kRegSerialPortRxWordLength, &rxWordLength);
        readRegister(amp, registers::kRegDsp1Rx1Source, &rx1Src);
        readRegister(amp, registers::kRegDsp1Rx2Source, &rx2Src);
        readRegister(amp, registers::kRegDsp1Rx3Source, &rx3Src);
        readRegister(amp, registers::kRegDsp1Rx4Source, &rx4Src);
        readRegister(amp, registers::kRegDsp1Rx5Source, &rx5Src);

        CIRRUS_LOG("asp snapshot for %s: enables=0x%08X rate=0x%08X format=0x%08X hiz=0x%08X", amp.name, enables, rate, fmt, hiz);
        CIRRUS_LOG("asp snapshot slots for %s: rx_slot=0x%08X tx_slot=0x%08X rx_wl=0x%08X tx_wl=0x%08X", amp.name, rxSlot, txSlot,
                   rxWordLength, txWordLength);
        CIRRUS_LOG("asp snapshot routing for %s: rx1_src=0x%08X rx2_src=0x%08X rx3_src=0x%08X rx4_src=0x%08X rx5_src=0x%08X", amp.name,
                   rx1Src, rx2Src, rx3Src, rx4Src, rx5Src);

        bool pass = true;
        uint32_t expectedRxSlot = (amp.channel == core::AudioChannel::Right) ? 1 : 0;
        if ((rxSlot & registers::kMaskAspRx1Slot) != expectedRxSlot) {
            CIRRUS_ERR("asp rx slot mismatch on %s", amp.name);
            pass = false;
        }

        const SignalRouting expected = signalRouting(amp.dspMode, amp.power);
        if (rx1Src != expected.dspRx1Source) {
            CIRRUS_ERR("asp rx1 source routing mismatch on %s", amp.name);
            pass = false;
        }
        if (rx2Src != expected.dspRx2Source) {
            CIRRUS_ERR("asp rx2 source routing mismatch on %s", amp.name);
            pass = false;
        }

        if (pass) {
            CIRRUS_LOG("asp validation check: pass on %s", amp.name);
        } else {
            CIRRUS_ERR("asp validation check: fail on %s", amp.name);
        }
    }

    void CS35L41Driver::logDSPBootReport(AmplifierState& amp) {
        uint32_t coreCtrl = 0, sysId = 0, haloState = 0;
        uint32_t mbox1 = 0, mbox2 = 0;
        uint32_t ts0 = 0, ts1 = 0, ts2 = 0;
        DSPFaultRegisters fault{};

        using namespace registers;
        bool readable = readRegister(amp, kRegDsp1CcmCoreControl, &coreCtrl, TRACE_DUMP);
        readable = readRegister(amp, kRegDsp1SystemId, &sysId, TRACE_DUMP) && readable;
        readable = amp.haloStateRegister && readRegister(amp, amp.haloStateRegister, &haloState, TRACE_DUMP) && readable;
        readable = readRegister(amp, kRegDspVirtual1Mailbox1, &mbox1, TRACE_DUMP) && readable;
        readable = readRegister(amp, kRegDspMailbox2, &mbox2, TRACE_DUMP) && readable;
        DriverRegisterIO io(this, amp, TRACE_DUMP);
        readable = DSPControl::readFaultRegisters(io, fault) && readable;

        // The heartbeat is only logged and does not change the published verdict.
        bool hbReadable = false;
        if (gCirrusDebug && amp.haloHeartbeatRegister) {
            constexpr unsigned kHeartbeatSampleUs = 2000;
            hbReadable = readRegister(amp, amp.haloHeartbeatRegister, &ts0, TRACE_DUMP);
            support::delayUs(kHeartbeatSampleUs);
            hbReadable = readRegister(amp, amp.haloHeartbeatRegister, &ts1, TRACE_DUMP) && hbReadable;
            support::delayUs(kHeartbeatSampleUs);
            hbReadable = readRegister(amp, amp.haloHeartbeatRegister, &ts2, TRACE_DUMP) && hbReadable;
        }

        bool coreEn = (coreCtrl & kValHaloCoreEnable) != 0;
        bool coreOutOfReset = (coreCtrl & kValHaloCoreReset) == 0;
        bool sysIdOk = (sysId != 0 && sysId != kValRegisterUnreadable);
        bool runOk = (haloState == kValHaloStateRun);
        bool mboxOk = (mbox2 == kStatusMailboxRunning || mbox2 == kStatusMailboxPaused);
        const bool mpuClean = !fault.accessDenied();
        bool hbAlive = (ts0 != ts1 && ts1 != ts2);

        const char* verdict;
        const char* rootCause;
        if (!readable) {
            verdict = "UNVERIFIED";
            rootCause = "required register read failed or control unresolved";
        } else if (!amp.firmwareValidated || !amp.dspAlive) {
            verdict = "DISABLED";
            rootCause = "initialization failed; current registers may reflect cleanup";
        } else if (coreEn && coreOutOfReset && sysIdOk && runOk && mpuClean && mboxOk) {
            verdict = "HEALTHY";
            rootCause = "HALO RUN and mailbox verified; heartbeat is diagnostic only";
        } else {
            verdict = "FAIL";
            rootCause = "required DSP state invariant failed; inspect raw registers";
        }

        CIRRUS_LOG("===== DSP BOOT REPORT for %s =====", amp.name);
        CIRRUS_LOG("  VERDICT   : %s", verdict);
        CIRRUS_LOG("  ROOT CAUSE: %s", rootCause);
        CIRRUS_LOG("  core      : ctrl=0x%08X en=%s reset_released=%s", coreCtrl, coreEn ? "yes" : "NO", coreOutOfReset ? "yes" : "NO");
        CIRRUS_LOG("  sys_id    : 0x%08X (%s)", sysId, sysIdOk ? "ok" : "BAD");
        CIRRUS_LOG("  halo_state: 0x%08X (%s, want RUN=2)", haloState, runOk ? "RUN" : "not-run");
        CIRRUS_LOG("  mailbox   : mbox1=0x%08X mbox2=0x%08X (%s)", mbox1, mbox2, mboxOk ? "ok" : "not-running");
        CIRRUS_LOG("  mpu       : %s xm_vio=0x%08X@0x%08X ym_vio=0x%08X@0x%08X pm_vio=0x%08X@0x%08X", mpuClean ? "clean" : "FAULT",
                   fault.xmStatus, fault.xmAddress, fault.ymStatus, fault.ymAddress, fault.pmStatus, fault.pmAddress);
        CIRRUS_LOG("  scratch   : [0x%08X 0x%08X 0x%08X 0x%08X] ", fault.scratch[0], fault.scratch[1], fault.scratch[2], fault.scratch[3]);
        CIRRUS_LOG("  heartbeat : t0=0x%08X t1=0x%08X t2=0x%08X (%s)", ts0, ts1, ts2,
                   !hbReadable ? "READ_FAILED"
                   : hbAlive   ? "CHANGING"
                               : "UNCHANGED_NOT_A_BOOT_VERDICT");
        CIRRUS_LOG("===== END DSP BOOT REPORT for %s =====", amp.name);

        publish(amp, "Cirrus_DSP_BOOT_VERDICT", verdict);
        publish(amp, "Cirrus_DSP_BOOT_ROOTCAUSE", rootCause);
    }

    void CS35L41Driver::snapshotDiagnostics(AmplifierState& amp, const char* stage) {
        // For logging only. The many reads would delay the bring-up of the next amplifier.
        if (!gCirrusDebug) {
            return;
        }
        uint32_t irq1[4] = {0}, irq1Mask[4] = {0};
        uint32_t irq2[4] = {0}, irq2Mask[4] = {0};
        uint32_t spEn = 0, spRate = 0, spFmt = 0, spHiz = 0;
        uint32_t pwrSts = 0, strmErr = 0;

        using namespace registers;
        CIRRUS_LOG("diagnostics dump (%s) for amplifier %s:", stage, amp.name);

        readRegister(amp, kRegIrq1Status1, &irq1[0]);
        readRegister(amp, kRegIrq1Status2, &irq1[1]);
        readRegister(amp, kRegIrq1Status3, &irq1[2]);
        readRegister(amp, kRegIrq1Status4, &irq1[3]);

        uint32_t rawSts3 = 0;
        readRegister(amp, kRegIrq1RawStatus3, &rawSts3);
        bool pupDone = (irq1[0] & kMaskIrqPupDone) != 0;
        bool ampShort = (irq1[0] & kFaultAmplifierShort) != 0;
        bool pllLock = (rawSts3 & kMaskPllLock) != 0;

        CIRRUS_LOG("decoded interrupts on %s: pup_done=%d amp_short=%d pll_lock=%d", amp.name, pupDone, ampShort, pllLock);
        CIRRUS_LOG("irq1 status values on %s: 1=0x%08X 2=0x%08X 3=0x%08X 4=0x%08X raw3=0x%08X", amp.name, irq1[0], irq1[1], irq1[2],
                   irq1[3], rawSts3);

        readRegister(amp, kRegIrq1Mask1, &irq1Mask[0]);
        readRegister(amp, kRegIrq1Mask2, &irq1Mask[1]);
        readRegister(amp, kRegIrq1Mask3, &irq1Mask[2]);
        readRegister(amp, kRegIrq1Mask4, &irq1Mask[3]);
        CIRRUS_LOG("irq1 mask registers on %s: 1=0x%08X 2=0x%08X 3=0x%08X 4=0x%08X", amp.name, irq1Mask[0], irq1Mask[1], irq1Mask[2],
                   irq1Mask[3]);

        readRegister(amp, kRegIrq2Status1, &irq2[0]);
        readRegister(amp, kRegIrq2Status2, &irq2[1]);
        readRegister(amp, kRegIrq2Status3, &irq2[2]);
        readRegister(amp, kRegIrq2Status4, &irq2[3]);
        CIRRUS_LOG("irq2 status registers on %s: 1=0x%08X 2=0x%08X 3=0x%08X 4=0x%08X", amp.name, irq2[0], irq2[1], irq2[2], irq2[3]);

        readRegister(amp, kRegIrq2Mask1, &irq2Mask[0]);
        readRegister(amp, kRegIrq2Mask2, &irq2Mask[1]);
        readRegister(amp, kRegIrq2Mask3, &irq2Mask[2]);
        readRegister(amp, kRegIrq2Mask4, &irq2Mask[3]);
        CIRRUS_LOG("irq2 mask registers on %s: 1=0x%08X 2=0x%08X 3=0x%08X 4=0x%08X", amp.name, irq2Mask[0], irq2Mask[1], irq2Mask[2],
                   irq2Mask[3]);

        readRegister(amp, kRegSerialPortEnables, &spEn);
        readRegister(amp, kRegSerialPortRateControl, &spRate);
        readRegister(amp, kRegSerialPortFormat, &spFmt);
        readRegister(amp, kRegSerialPortHighImpedanceControl, &spHiz);
        CIRRUS_LOG("serial port configuration for %s: enables=0x%08X rate=0x%08X", amp.name, spEn, spRate);
        CIRRUS_LOG("serial port format for %s: format=0x%08X hiz=0x%08X", amp.name, spFmt, spHiz);

        readRegister(amp, kRegPowerManagementStatus, &pwrSts);
        readRegister(amp, kRegDsp1StreamArbError, &strmErr);
        CIRRUS_LOG("power status on %s: power_mgt=0x%08X arb_error=0x%08X", amp.name, pwrSts, strmErr);

        uint32_t dspTs = 0, mdsyncRx = 0;
        readRegister(amp, kRegDsp1TimestampCount, &dspTs);
        readRegister(amp, kRegMdSyncRxStatus, &mdsyncRx);
        CIRRUS_LOG("dsp execution registers on %s: timestamp=0x%08X mdsync=0x%08X", amp.name, dspTs, mdsyncRx);

        uint32_t dspMbox1 = 0, dspMbox2 = 0;
        readRegister(amp, kRegDspVirtual1Mailbox1, &dspMbox1);
        readRegister(amp, kRegDspMailbox2, &dspMbox2);
        CIRRUS_LOG("mailbox states on %s: mbox1=0x%08X mbox2=0x%08X", amp.name, dspMbox1, dspMbox2);

        for (uint32_t i = 0; i < amp.diagnosticControlCount; i++) {
            uint32_t val = 0;
            bool valid = readRegister(amp, amp.diagnosticControls[i].address, &val);
            CIRRUS_LOG("control register on %s: %s (0x%08X) valid=%d value=0x%08X", amp.name, amp.diagnosticControls[i].name,
                       amp.diagnosticControls[i].address, valid, val);
        }
    }

    void CS35L41Driver::logPowerSnapshot(AmplifierState& amp) {
        using namespace registers;
        uint32_t pwrCtrl1 = 0, pwrCtrl2 = 0, pwrCtrl3 = 0;
        readRegister(amp, kRegPowerControl1, &pwrCtrl1);
        readRegister(amp, kRegPowerControl2, &pwrCtrl2);
        readRegister(amp, kRegPowerControl3, &pwrCtrl3);

        CIRRUS_LOG("power rails snapshot for %s: ctrl1=0x%08X ctrl2=0x%08X ctrl3=0x%08X", amp.name, pwrCtrl1, pwrCtrl2, pwrCtrl3);

        bool pass = true;

        if ((pwrCtrl1 & kMaskGlobalEnable) != 0) {
            CIRRUS_ERR("global enable unexpectedly active while idle on %s", amp.name);
            pass = false;
        }
        if ((pwrCtrl2 & kMaskAmpEnable) != 0) {
            CIRRUS_ERR("amplifier stage unexpectedly enabled while idle on %s", amp.name);
            pass = false;
        }

        if (pass) {
            CIRRUS_LOG("idle power verify results: pass on %s (GLOBAL_EN safely off)", amp.name);
        } else {
            CIRRUS_ERR("power verify results: fail on %s", amp.name);
        }
    }
}
