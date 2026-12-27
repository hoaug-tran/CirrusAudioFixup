// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2017-2021 Cirrus Logic, Inc.
//
// CS35L41 register addresses, bitfields and diagnostic descriptions.
// The values follow sound/cs35l41.h and cs35l41-lib.c in Linux v6.12.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace cirrus::devices::amplifiers::cs35l41::registers {

    // Linux v6.12 CS35L41_LASTREG, shared by I2C and SPI regmap.
    constexpr uint32_t kLastRegister = 0x03804FE8;

    constexpr uint32_t kRegDeviceId = 0x00000000;
    constexpr uint32_t kRegRevisionId = 0x00000004;
    constexpr uint32_t kRevisionIdMask = 0x000000FF;
    constexpr uint32_t kRevisionB2 = 0x000000B2;
    constexpr uint32_t kRegFabricationId = 0x00000008;
    constexpr uint32_t kRegOtpId = 0x00000010;
    constexpr uint32_t kRegOtpMemory = 0x00000400;

    constexpr uint32_t kRegPowerControl1 = 0x00002014;
    constexpr uint32_t kRegPowerControl2 = 0x00002018;
    constexpr uint32_t kRegPowerControl3 = 0x0000201C;
    constexpr uint32_t kRegControlOverride = 0x00002020;
    constexpr uint32_t kRegPowerManagementStatus = 0x00002908;
    constexpr uint32_t kRegMdSyncRxStatus = 0x00003420;
    constexpr uint32_t kRegBoostPeakCurrent = 0x00003808;
    constexpr uint32_t kRegBoostCoeff = 0x00003810;
    constexpr uint32_t kRegBoostSlopeLbst = 0x00003814;
    constexpr uint32_t kRegSwitchedBoostReset = 0x0000393C;

    // Linux include/sound/cs35l41.h: CS35L41_SFT_RESET is distinct from DEVID.
    constexpr uint32_t kRegSoftwareReset = 0x00000020;
    constexpr uint32_t kRegTestKeyControl = 0x00000040;

    constexpr uint32_t kRegIrq1Status1 = 0x00010010;
    constexpr uint32_t kRegIrq1Status2 = 0x00010014;
    constexpr uint32_t kRegIrq1Status3 = 0x00010018;
    constexpr uint32_t kRegIrq1Status4 = 0x0001001C;
    constexpr uint32_t kRegIrq1RawStatus3 = 0x00010098;
    constexpr uint32_t kRegIrq1Mask1 = 0x00010110;
    constexpr uint32_t kRegIrq1Mask2 = 0x00010114;
    constexpr uint32_t kRegIrq1Mask3 = 0x00010118;
    constexpr uint32_t kRegIrq1Mask4 = 0x0001011C;
    constexpr uint32_t kRegIrq2Status1 = 0x00010810;
    constexpr uint32_t kRegIrq2Status2 = 0x00010814;
    constexpr uint32_t kRegIrq2Status3 = 0x00010818;
    constexpr uint32_t kRegIrq2Status4 = 0x0001081C;
    constexpr uint32_t kRegIrq2Mask1 = 0x00010910;
    constexpr uint32_t kRegIrq2Mask2 = 0x00010914;
    constexpr uint32_t kRegIrq2Mask3 = 0x00010918;
    constexpr uint32_t kRegIrq2Mask4 = 0x0001091C;

    constexpr uint32_t kRegPllClockControl = 0x00002C04;
    constexpr uint32_t kRegDspClockControl = 0x00002C08;
    constexpr uint32_t kRegGlobalClockControl = 0x00002C0C;

    constexpr uint32_t kRegSerialPortRateControl = 0x00004804;
    constexpr uint32_t kRegSerialPortFormat = 0x00004808;
    constexpr uint32_t kRegSerialPortFrameTxSlot = 0x00004810;
    constexpr uint32_t kRegSerialPortFrameRxSlot = 0x00004820;
    constexpr uint32_t kRegSerialPortTxWordLength = 0x00004830;
    constexpr uint32_t kRegSerialPortRxWordLength = 0x00004840;
    constexpr uint32_t kRegDacPcm1Source = 0x00004C00;
    constexpr uint32_t kRegAspTx1Source = 0x00004C20;
    constexpr uint32_t kRegAspTx2Source = 0x00004C24;
    constexpr uint32_t kRegAspTx3Source = 0x00004C28;
    constexpr uint32_t kRegAspTx4Source = 0x00004C2C;
    constexpr uint32_t kRegDsp1Rx1Source = 0x00004C40;
    constexpr uint32_t kRegDsp1Rx2Source = 0x00004C44;
    constexpr uint32_t kRegDsp1Rx3Source = 0x00004C48;
    constexpr uint32_t kRegDsp1Rx4Source = 0x00004C4C;
    constexpr uint32_t kRegDsp1Rx5Source = 0x00004C50;
    constexpr uint32_t kRegDsp1Rx6Source = 0x00004C54;
    constexpr uint32_t kRegDsp1Rx7Source = 0x00004C58;
    constexpr uint32_t kRegDsp1Rx8Source = 0x00004C5C;
    constexpr uint32_t kRegSerialPortHighImpedanceControl = 0x0000480C;
    constexpr uint32_t kRegSerialPortEnables = 0x00004800;

    constexpr uint32_t kRegAmplifierDigitalVolumeControl = 0x00006000;
    constexpr uint32_t kRegAmplifierGainControl = 0x00006C04;
    constexpr uint32_t kRegTestExternalBoostCtrl1 = 0x00007414;
    constexpr uint32_t kRegTestExternalBoostCtrl2 = 0x0000742C;
    constexpr uint32_t kRegTestExternalBoostCtrl3 = 0x00007438;
    constexpr uint32_t kRegDieStatus1 = 0x00017040;
    constexpr uint32_t kRegDieStatus2 = 0x00017044;

    // 0 dB with the PCM high-pass filter enabled, as in the Linux HDA driver. Writing 0 would turn the filter off.
    constexpr uint32_t kPlaybackDigitalVolume = 0x00008000;
    constexpr uint32_t kPlaybackBypassGain = (4U << 5) | 4U;

    constexpr uint32_t kRegGpio1Control1 = 0x00011008;
    constexpr uint32_t kRegGpio2Control1 = 0x0001100C;
    constexpr uint32_t kRegGpioPadControl = 0x0000242C;

    // Sample rate selection of DSP receive ports 1 to 8, then transmit ports 1 to 8.
    // Linux cs35l41_fs_errata_patch writes kValDspSampleRateGlobal to all of them.
    constexpr uint32_t kDspSampleRateRegisters[] = {
        0x02B80080, 0x02B80088, 0x02B80090, 0x02B80098, 0x02B800A0, 0x02B800A8, 0x02B800B0, 0x02B800B8,
        0x02B80280, 0x02B80288, 0x02B80290, 0x02B80298, 0x02B802A0, 0x02B802A8, 0x02B802B0, 0x02B802B8,
    };
    constexpr uint32_t kValDspSampleRateGlobal = 0x00000001;

    constexpr uint32_t kRegDsp1CcmCoreControl = 0x02BC1000;
    constexpr uint32_t kRegDsp1CoreSoftReset = 0x02B80010;
    constexpr uint32_t kValDspCoreSoftReset = 0x00000001;
    constexpr uint32_t kRegDsp1XMemoryPacked = 0x02000000;
    constexpr uint32_t kRegDsp1XMemoryUnpacked = 0x02800000;
    constexpr uint32_t kRegDsp1TimestampCount = 0x025C0800;
    constexpr uint32_t kRegDsp1SystemId = 0x025E0000;
    constexpr uint32_t kRegDsp1SystemVersion = 0x025E0004;
    constexpr uint32_t kRegDsp1SystemCoreId = 0x025E0008;
    constexpr uint32_t kRegDsp1Scratch1 = 0x02B805C0;
    constexpr uint32_t kRegDsp1Scratch2 = 0x02B805C8;
    constexpr uint32_t kRegDsp1Scratch3 = 0x02B805D0;
    constexpr uint32_t kRegDsp1Scratch4 = 0x02B805D8;
    constexpr uint32_t kRegDsp1MpuXmVioAddr = 0x02BC3100;
    constexpr uint32_t kRegDsp1MpuXmVioStatus = 0x02BC3104;
    constexpr uint32_t kRegDsp1MpuYmVioAddr = 0x02BC3108;
    constexpr uint32_t kRegDsp1MpuYmVioStatus = 0x02BC310C;
    constexpr uint32_t kRegDsp1MpuPmVioAddr = 0x02BC3110;
    constexpr uint32_t kRegDsp1MpuPmVioStatus = 0x02BC3114;
    constexpr uint32_t kRegDsp1StreamArbError = 0x02BC5A08;

    constexpr uint32_t kRegDspMailbox2 = 0x00013004;
    constexpr uint32_t kRegDspVirtual1Mailbox1 = 0x00013020;

    constexpr uint32_t kRegDsp1MpuLockConfig = 0x02BC3140;

    // Access windows 0 to 3 of the DSP memory protection unit: XM, YM, WNDW, XREG and YREG in each window.
    constexpr uint32_t kDspMpuAccessRegisters[] = {
        0x02BC3000, 0x02BC3004, 0x02BC3008, 0x02BC300C, 0x02BC3014, 0x02BC3018, 0x02BC301C, 0x02BC3020, 0x02BC3024, 0x02BC302C,
        0x02BC3030, 0x02BC3034, 0x02BC3038, 0x02BC303C, 0x02BC3044, 0x02BC3048, 0x02BC304C, 0x02BC3050, 0x02BC3054, 0x02BC305C,
    };
    constexpr uint32_t kValMpuUnlock1 = 0x00005555;
    constexpr uint32_t kValMpuUnlock2 = 0x0000AAAA;
    constexpr uint32_t kValMpuLock = 0x00000000;
    constexpr uint32_t kValMpuAccessAll = 0xFFFFFFFF;

    constexpr uint32_t kValDeviceId = 0x00035A40;
    constexpr uint32_t kValSoftwareReset = 0x5A000000;
    constexpr uint32_t kValTestKeyUnlock1 = 0x00000055;
    constexpr uint32_t kValTestKeyUnlock2 = 0x000000AA;
    constexpr uint32_t kValTestKeyLock1 = 0x000000CC;
    constexpr uint32_t kValTestKeyLock2 = 0x00000033;
    constexpr uint32_t kValMutedDigitalVolume = 0x0000A678;
    constexpr uint32_t kValAllIrqsMasked = 0xFFFFFFFF;
    constexpr uint32_t kValHaloStateRun = 2;
    constexpr uint32_t kValHaloCoreEnable = 0x00000001;
    constexpr uint32_t kValHaloCoreReset = 0x00000200;

    constexpr uint32_t kValControlOverride = 0x00000006;
    constexpr uint32_t kValRegisterUnreadable = 0xFFFFFFFF;
    constexpr uint32_t kValMailboxUnreadable = 0x00FFFFFF;

    // Linux cs35l41_hda_config: 3.072 MHz BCLK input, 48 kHz sample rate,
    // I2S clock consumer with 32-bit slots carrying 24-bit words.
    constexpr uint32_t kValPllBclkInput = 0x00000430;
    constexpr uint32_t kValDspClockEnable = 0x00000003;
    constexpr uint32_t kValGlobalSampleRate48k = 0x00000003;
    constexpr uint32_t kValSerialPortBclk3072k = 0x00000021;
    constexpr uint32_t kValSerialPortFormatI2S = 0x20200200;
    constexpr uint32_t kValSerialPortWordLength24 = 0x00000018;
    constexpr uint32_t kValSerialPortRx1 = 0x00010000;
    constexpr uint32_t kValSerialPortRx1Tx1 = 0x00010001;
    constexpr uint32_t kValHighImpedanceUnused = 0x00000002;
    constexpr uint32_t kValHighImpedanceUnusedAndDisabled = 0x00000003;

    // Signal mux codes accepted by the DAC, ASP TX and DSP RX source registers.
    constexpr uint32_t kSourceNone = 0x00;
    constexpr uint32_t kSourceAspRx1 = 0x08;
    constexpr uint32_t kSourceAspRx2 = 0x09;
    constexpr uint32_t kSourceVoltageMonitor = 0x18;
    constexpr uint32_t kSourceCurrentMonitor = 0x19;
    constexpr uint32_t kSourceErrorVolume = 0x20;
    constexpr uint32_t kSourceClassH = 0x21;
    constexpr uint32_t kSourceSupplyMonitor = 0x28;
    constexpr uint32_t kSourceBoostMonitor = 0x29;
    constexpr uint32_t kSourceDsp1Tx1 = 0x32;
    constexpr uint32_t kSourceTemperatureMonitor = 0x3A;
    constexpr uint32_t kSourceReserved = 0x3B;

    // GPIO1 drives the external VSPK switch on boards that have one.
    constexpr uint32_t kValGpio1SwitchOff = 0x00000001;
    constexpr uint32_t kValGpio1SwitchOn = 0x00008001;

    // Values from the Linux cs35l41-lib.c external boost sequences. The protected
    // test registers have no public field names, so each constant names its step.
    constexpr uint32_t kValSwitchedBoostResetAssert = 0x000000C0;
    constexpr uint32_t kValSwitchedBoostResetRelease = 0x00000000;
    constexpr uint32_t kValExternalBoostCtrl1Reset = 0x00C82222;
    constexpr uint32_t kValExternalBoostCtrl1Safe = 0x08C82222;
    constexpr uint32_t kValExternalBoostCtrl2Reset = 0x00000000;
    constexpr uint32_t kValExternalBoostCtrl2Safe = 0x00000009;
    constexpr uint32_t kValExternalBoostCtrl2Prepare = 0x0000000F;
    constexpr uint32_t kValExternalBoostCtrl2PowerUp = 0x00000079;
    constexpr uint32_t kValExternalBoostCtrl2SpeakerOn = 0x000000F9;
    constexpr uint32_t kValExternalBoostCtrl3Transition = 0x00585941;
    constexpr uint32_t kValExternalBoostCtrl3Settled = 0x00580941;

    constexpr uint32_t kMaskGlobalEnable = 0x00000001;
    constexpr uint32_t kMaskAmpEnable = 0x00000001;
    constexpr uint32_t kMaskVmonImonEnable = 0x00003000;
    constexpr uint32_t kMaskOtpBootDone = 0x00000002;
    constexpr uint32_t kMaskOtpBootError = 0x80000000;
    constexpr uint32_t kMaskBoostEnable = 0x00000030;
    constexpr uint32_t kMaskBoostCoefficients = 0x0000FFFF;
    constexpr uint32_t kMaskBoostSlopeAndInductor = 0x0000FF03;
    constexpr uint32_t kMaskBoostPeakCurrent = 0x0000007F;
    constexpr uint32_t kMaskActivePowerFields = kMaskAmpEnable | kMaskVmonImonEnable | kMaskBoostEnable;
    constexpr uint32_t kValBoostEnable = 0x00000020;

    constexpr uint32_t kFaultBoostOvervoltage = 0x00000040;
    constexpr uint32_t kFaultBoostUndervoltage = 0x00000080;
    constexpr uint32_t kFaultBoostShort = 0x00000100;
    constexpr uint32_t kFaultTemperatureWarning = 0x00008000;
    constexpr uint32_t kFaultOvertemperature = 0x00020000;
    constexpr uint32_t kFaultAmplifierShort = 0x80000000;
    constexpr uint32_t kMaskProtectionFault = kFaultBoostOvervoltage | kFaultBoostUndervoltage | kFaultBoostShort |
                                              kFaultTemperatureWarning | kFaultOvertemperature | kFaultAmplifierShort;
    constexpr uint32_t kMaskIrq1ProtectionUnmasked = ~kMaskProtectionFault;
    constexpr uint32_t kMaskIrqPdnDone = 0x00800000;
    constexpr uint32_t kMaskIrqPupDone = 0x01000000;
    constexpr uint32_t kMaskPllLock = 0x00000002;
    constexpr uint32_t kMaskDspMpuViolation = 0x007E0000;
    constexpr uint32_t kMaskAspRx1Slot = 0x0000003F;

    constexpr uint32_t kGpioDirectionInput = 0x80000000;
    constexpr uint32_t kMaskGpioDirectionAndPolarity = 0x80001000;
    constexpr uint32_t kMaskGpio1Function = 0x00030000;
    constexpr uint32_t kShiftGpio1Function = 16;
    constexpr uint32_t kMaskGpio2Function = 0x07000000;
    constexpr uint32_t kShiftGpio2Function = 24;
    constexpr uint8_t kGpioFunctionHighImpedance = 0;
    constexpr uint8_t kGpio1FunctionGpio = 1;
    constexpr uint8_t kGpio2FunctionInterruptOpenDrain = 2;

    constexpr uint32_t kCmdMailboxResume = 2;
    constexpr uint32_t kCmdMailboxPause = 1;
    constexpr uint32_t kCmdMailboxSpeakerOutputEnable = 7;

    constexpr uint32_t kStatusMailboxRunning = 0;
    constexpr uint32_t kStatusMailboxPaused = 1;
    constexpr uint32_t kStatusMailboxReadyForReinitialization = 2;

    /* Names the most severe protection fault in kRegIrq1Status1
     *
     * @return The first match in the order of the table, or OK if no fault bit is set
     */
    inline const char* protectionFaultName(uint32_t status) {
        constexpr struct {
            uint32_t mask;
            const char* name;
        } faults[] = {{kFaultAmplifierShort, "SPEAKER_SHORT_CIRCUIT"}, {kFaultOvertemperature, "CRITICAL_OVERTEMPERATURE"},
                      {kFaultBoostShort, "BOOST_SHORT_CIRCUIT"},       {kFaultBoostOvervoltage, "BOOST_OVERVOLTAGE"},
                      {kFaultBoostUndervoltage, "BOOST_UNDERVOLTAGE"}, {kFaultTemperatureWarning, "TEMPERATURE_WARNING"}};
        for (const auto& fault : faults) {
            if (status & fault.mask) {
                return fault.name;
            }
        }
        return "OK";
    }

}

namespace cirrus::devices::amplifiers::cs35l41 {

    struct RegisterDesc {
        uint32_t addr;
        const char* name;
        bool readable;
    };

    static const RegisterDesc kRegisterDescriptors[] = {
        {0x00000, "CS35L41_DEVID", true},
        {0x00004, "CS35L41_REVID", true},
        {0x00008, "CS35L41_FABID", true},
        {0x0000C, "CS35L41_RELID", true},
        {0x00010, "CS35L41_OTPID", true},
        {0x00020, "CS35L41_SFT_RESET", true},
        {0x00040, "CS35L41_TEST_KEY_CTL", true},
        {0x00044, "CS35L41_USER_KEY_CTL", true},
        {0x00500, "CS35L41_OTP_CTRL0", true},
        {0x00508, "CS35L41_OTP_CTRL3", true},
        {0x0050C, "CS35L41_OTP_CTRL4", true},
        {0x00510, "CS35L41_OTP_CTRL5", true},
        {0x00514, "CS35L41_OTP_CTRL6", true},
        {0x00518, "CS35L41_OTP_CTRL7", true},
        {0x0051C, "CS35L41_OTP_CTRL8", true},
        {0x02014, "CS35L41_PWR_CTRL1", true},
        {0x02018, "CS35L41_PWR_CTRL2", true},
        {0x0201C, "CS35L41_PWR_CTRL3", true},
        {0x02020, "CS35L41_CTRL_OVRRIDE", true},
        {0x02024, "CS35L41_AMP_OUT_MUTE", true},
        {0x02030, "CS35L41_OTP_TRIM_36", true},
        {0x02034, "CS35L41_PROTECT_REL_ERR_IGN", true},
        {0x0208C, "CS35L41_OTP_TRIM_1", true},
        {0x02090, "CS35L41_OTP_TRIM_2", true},
        {0x0242C, "CS35L41_GPIO_PAD_CONTROL", true},
        {0x02438, "CS35L41_JTAG_CONTROL", true},
        {0x02900, "CS35L41_PWRMGT_CTL", true},
        {0x02904, "CS35L41_WAKESRC_CTL", true},
        {0x02908, "CS35L41_PWRMGT_STS", true},
        {0x02C04, "CS35L41_PLL_CLK_CTRL", true},
        {0x02C08, "CS35L41_DSP_CLK_CTRL", true},
        {0x02C0C, "CS35L41_GLOBAL_CLK_CTRL", true},
        {0x02C10, "CS35L41_DATA_FS_SEL", true},
        {0x02D10, "CS35L41_TST_FS_MON0", true},
        {0x0300C, "CS35L41_OTP_TRIM_4", true},
        {0x03010, "CS35L41_OTP_TRIM_3", true},
        {0x03018, "CS35L41_PLL_OVR", true},
        {0x03400, "CS35L41_MDSYNC_EN", true},
        {0x03408, "CS35L41_MDSYNC_TX_ID", true},
        {0x0340C, "CS35L41_MDSYNC_PWR_CTRL", true},
        {0x03410, "CS35L41_MDSYNC_DATA_TX", true},
        {0x03414, "CS35L41_MDSYNC_TX_STATUS", true},
        {0x0341C, "CS35L41_MDSYNC_DATA_RX", true},
        {0x03420, "CS35L41_MDSYNC_RX_STATUS", true},
        {0x03424, "CS35L41_MDSYNC_ERR_STATUS", true},
        {0x03528, "CS35L41_MDSYNC_SYNC_PTE2", true},
        {0x0352C, "CS35L41_MDSYNC_SYNC_PTE3", true},
        {0x0353C, "CS35L41_MDSYNC_SYNC_MSM_STATUS", true},
        {0x03800, "CS35L41_BSTCVRT_VCTRL1", true},
        {0x03804, "CS35L41_BSTCVRT_VCTRL2", true},
        {0x03808, "CS35L41_BSTCVRT_PEAK_CUR", true},
        {0x0380C, "CS35L41_BSTCVRT_SFT_RAMP", true},
        {0x03810, "CS35L41_BSTCVRT_COEFF", true},
        {0x03814, "CS35L41_BSTCVRT_SLOPE_LBST", true},
        {0x03818, "CS35L41_BSTCVRT_SW_FREQ", true},
        {0x0381C, "CS35L41_BSTCVRT_DCM_CTRL", true},
        {0x03820, "CS35L41_BSTCVRT_DCM_MODE_FORCE", true},
        {0x03830, "CS35L41_BSTCVRT_OVERVOLT_CTRL", true},
        {0x03900, "CS35L41_BST_TEST_DUTY", true},
        {0x0394C, "CS35L41_OTP_TRIM_5", true},
        {0x03950, "CS35L41_OTP_TRIM_6", true},
        {0x03954, "CS35L41_OTP_TRIM_7", true},
        {0x03958, "CS35L41_OTP_TRIM_8", true},
        {0x0395C, "CS35L41_OTP_TRIM_9", true},
        {0x04000, "CS35L41_VI_VOL_POL", true},
        {0x0400C, "CS35L41_OTP_TRIM_35", true},
        {0x0410C, "CS35L41_OTP_TRIM_34", true},
        {0x04160, "CS35L41_OTP_TRIM_11", true},
        {0x0416C, "CS35L41_OTP_TRIM_10", true},
        {0x04170, "CS35L41_OTP_TRIM_12", true},
        {0x04220, "CS35L41_DTEMP_WARN_THLD", true},
        {0x04224, "CS35L41_DTEMP_CFG", true},
        {0x04308, "CS35L41_DTEMP_EN", true},
        {0x04360, "CS35L41_OTP_TRIM_13", true},
        {0x04400, "CS35L41_VPVBST_FS_SEL", true},
        {0x04448, "CS35L41_OTP_TRIM_14", true},
        {0x0444C, "CS35L41_OTP_TRIM_15", true},
        {0x04800, "CS35L41_SP_ENABLES", true},
        {0x04804, "CS35L41_SP_RATE_CTRL", true},
        {0x04808, "CS35L41_SP_FORMAT", true},
        {0x0480C, "CS35L41_SP_HIZ_CTRL", true},
        {0x04810, "CS35L41_SP_FRAME_TX_SLOT", true},
        {0x04820, "CS35L41_SP_FRAME_RX_SLOT", true},
        {0x04830, "CS35L41_SP_TX_WL", true},
        {0x04840, "CS35L41_SP_RX_WL", true},
        {0x04C00, "CS35L41_DAC_PCM1_SRC", true},
        {0x04C20, "CS35L41_ASP_TX1_SRC", true},
        {0x04C24, "CS35L41_ASP_TX2_SRC", true},
        {0x04C28, "CS35L41_ASP_TX3_SRC", true},
        {0x04C2C, "CS35L41_ASP_TX4_SRC", true},
        {0x04C40, "CS35L41_DSP1_RX1_SRC", true},
        {0x04C44, "CS35L41_DSP1_RX2_SRC", true},
        {0x04C48, "CS35L41_DSP1_RX3_SRC", true},
        {0x04C4C, "CS35L41_DSP1_RX4_SRC", true},
        {0x04C50, "CS35L41_DSP1_RX5_SRC", true},
        {0x04C54, "CS35L41_DSP1_RX6_SRC", true},
        {0x04C58, "CS35L41_DSP1_RX7_SRC", true},
        {0x04C5C, "CS35L41_DSP1_RX8_SRC", true},
        {0x04C60, "CS35L41_NGATE1_SRC", true},
        {0x04C64, "CS35L41_NGATE2_SRC", true},
        {0x06000, "CS35L41_AMP_DIG_VOL_CTRL", true},
        {0x06404, "CS35L41_VPBR_CFG", true},
        {0x06408, "CS35L41_VBBR_CFG", true},
        {0x0640C, "CS35L41_VPBR_STATUS", true},
        {0x06410, "CS35L41_VBBR_STATUS", true},
        {0x06414, "CS35L41_OVERTEMP_CFG", true},
        {0x06418, "CS35L41_AMP_ERR_VOL", true},
        {0x06450, "CS35L41_VOL_STATUS_TO_DSP", true},
        {0x06800, "CS35L41_CLASSH_CFG", true},
        {0x06804, "CS35L41_WKFET_CFG", true},
        {0x06808, "CS35L41_NG_CFG", true},
        {0x06C04, "CS35L41_AMP_GAIN_CTRL", true},
        {0x06E30, "CS35L41_OTP_TRIM_16", true},
        {0x06E34, "CS35L41_OTP_TRIM_17", true},
        {0x06E38, "CS35L41_OTP_TRIM_18", true},
        {0x06E3C, "CS35L41_OTP_TRIM_19", true},
        {0x06E40, "CS35L41_OTP_TRIM_20", true},
        {0x06E44, "CS35L41_OTP_TRIM_21", true},
        {0x06E48, "CS35L41_OTP_TRIM_22", true},
        {0x06E4C, "CS35L41_OTP_TRIM_23", true},
        {0x06E50, "CS35L41_OTP_TRIM_24", true},
        {0x06E54, "CS35L41_OTP_TRIM_25", true},
        {0x06E58, "CS35L41_OTP_TRIM_26", true},
        {0x06E5C, "CS35L41_OTP_TRIM_27", true},
        {0x06E60, "CS35L41_OTP_TRIM_28", true},
        {0x06E64, "CS35L41_OTP_TRIM_29", true},
        {0x07068, "CS35L41_OTP_TRIM_33", true},
        {0x0706C, "CS35L41_DIGPWM_IOCTRL", true},
        {0x07400, "CS35L41_DAC_MSM_CFG", true},
        {0x07418, "CS35L41_OTP_TRIM_30", true},
        {0x0741C, "CS35L41_OTP_TRIM_31", true},
        {0x07434, "CS35L41_OTP_TRIM_32", true},
        {0x10000, "CS35L41_IRQ1_CFG", true},
        {0x10004, "CS35L41_IRQ1_STATUS", true},
        {0x10010, "CS35L41_IRQ1_STATUS1", true},
        {0x10014, "CS35L41_IRQ1_STATUS2", true},
        {0x10018, "CS35L41_IRQ1_STATUS3", true},
        {0x1001C, "CS35L41_IRQ1_STATUS4", true},
        {0x10090, "CS35L41_IRQ1_RAW_STATUS1", true},
        {0x10094, "CS35L41_IRQ1_RAW_STATUS2", true},
        {0x10098, "CS35L41_IRQ1_RAW_STATUS3", true},
        {0x1009C, "CS35L41_IRQ1_RAW_STATUS4", true},
        {0x10110, "CS35L41_IRQ1_MASK1", true},
        {0x10114, "CS35L41_IRQ1_MASK2", true},
        {0x10118, "CS35L41_IRQ1_MASK3", true},
        {0x1011C, "CS35L41_IRQ1_MASK4", true},
        {0x10190, "CS35L41_IRQ1_FRC1", true},
        {0x10194, "CS35L41_IRQ1_FRC2", true},
        {0x10198, "CS35L41_IRQ1_FRC3", true},
        {0x1019C, "CS35L41_IRQ1_FRC4", true},
        {0x10210, "CS35L41_IRQ1_EDGE1", true},
        {0x1021C, "CS35L41_IRQ1_EDGE4", true},
        {0x10290, "CS35L41_IRQ1_POL1", true},
        {0x10294, "CS35L41_IRQ1_POL2", true},
        {0x10298, "CS35L41_IRQ1_POL3", true},
        {0x1029C, "CS35L41_IRQ1_POL4", true},
        {0x10318, "CS35L41_IRQ1_DB3", true},
        {0x10800, "CS35L41_IRQ2_CFG", true},
        {0x10804, "CS35L41_IRQ2_STATUS", true},
        {0x10810, "CS35L41_IRQ2_STATUS1", true},
        {0x10814, "CS35L41_IRQ2_STATUS2", true},
        {0x10818, "CS35L41_IRQ2_STATUS3", true},
        {0x1081C, "CS35L41_IRQ2_STATUS4", true},
        {0x10890, "CS35L41_IRQ2_RAW_STATUS1", true},
        {0x10894, "CS35L41_IRQ2_RAW_STATUS2", true},
        {0x10898, "CS35L41_IRQ2_RAW_STATUS3", true},
        {0x1089C, "CS35L41_IRQ2_RAW_STATUS4", true},
        {0x10910, "CS35L41_IRQ2_MASK1", true},
        {0x10914, "CS35L41_IRQ2_MASK2", true},
        {0x10918, "CS35L41_IRQ2_MASK3", true},
        {0x1091C, "CS35L41_IRQ2_MASK4", true},
        {0x10990, "CS35L41_IRQ2_FRC1", true},
        {0x10994, "CS35L41_IRQ2_FRC2", true},
        {0x10998, "CS35L41_IRQ2_FRC3", true},
        {0x1099C, "CS35L41_IRQ2_FRC4", true},
        {0x10A10, "CS35L41_IRQ2_EDGE1", true},
        {0x10A1C, "CS35L41_IRQ2_EDGE4", true},
        {0x10A90, "CS35L41_IRQ2_POL1", true},
        {0x10A94, "CS35L41_IRQ2_POL2", true},
        {0x10A98, "CS35L41_IRQ2_POL3", true},
        {0x10A9C, "CS35L41_IRQ2_POL4", true},
        {0x10B18, "CS35L41_IRQ2_DB3", true},
        {0x11000, "CS35L41_GPIO_STATUS1", true},
        {0x11008, "CS35L41_GPIO1_CTRL1", true},
        {0x1100C, "CS35L41_GPIO2_CTRL1", true},
        {0x12000, "CS35L41_MIXER_NGATE_CFG", true},
        {0x12004, "CS35L41_MIXER_NGATE_CH1_CFG", true},
        {0x12008, "CS35L41_MIXER_NGATE_CH2_CFG", true},
        {0x14000, "CS35L41_CLOCK_DETECT_1", true},
        {0x17040, "CS35L41_DIE_STS1", true},
        {0x17044, "CS35L41_DIE_STS2", true},
        {0x17048, "CS35L41_TEMP_CAL1", true},
        {0x1704C, "CS35L41_TEMP_CAL2", true},
        {0x25C0800, "CS35L41_DSP1_TIMESTAMP_COUNT", true},
        {0x25E0000, "CS35L41_DSP1_SYS_ID", true},
        {0x25E0004, "CS35L41_DSP1_SYS_VERSION", true},
        {0x25E0008, "CS35L41_DSP1_SYS_CORE_ID", true},
        {0x25E000C, "CS35L41_DSP1_SYS_AHB_ADDR", true},
        {0x25E0010, "CS35L41_DSP1_SYS_XSRAM_SIZE", true},
        {0x25E0018, "CS35L41_DSP1_SYS_YSRAM_SIZE", true},
        {0x25E0020, "CS35L41_DSP1_SYS_PSRAM_SIZE", true},
        {0x25E0028, "CS35L41_DSP1_SYS_PM_BOOT_SIZE", true},
        {0x25E002C, "CS35L41_DSP1_SYS_FEATURES", true},
        {0x25E0030, "CS35L41_DSP1_SYS_FIR_FILTERS", true},
        {0x25E0034, "CS35L41_DSP1_SYS_LMS_FILTERS", true},
        {0x25E0038, "CS35L41_DSP1_SYS_XM_BANK_SIZE", true},
        {0x25E003C, "CS35L41_DSP1_SYS_YM_BANK_SIZE", true},
        {0x25E0040, "CS35L41_DSP1_SYS_PM_BANK_SIZE", true},
        {0x2B80080, "CS35L41_DSP1_RX1_RATE", true},
        {0x2B80088, "CS35L41_DSP1_RX2_RATE", true},
        {0x2B80090, "CS35L41_DSP1_RX3_RATE", true},
        {0x2B80098, "CS35L41_DSP1_RX4_RATE", true},
        {0x2B800A0, "CS35L41_DSP1_RX5_RATE", true},
        {0x2B800A8, "CS35L41_DSP1_RX6_RATE", true},
        {0x2B800B0, "CS35L41_DSP1_RX7_RATE", true},
        {0x2B800B8, "CS35L41_DSP1_RX8_RATE", true},
        {0x2B80280, "CS35L41_DSP1_TX1_RATE", true},
        {0x2B80288, "CS35L41_DSP1_TX2_RATE", true},
        {0x2B80290, "CS35L41_DSP1_TX3_RATE", true},
        {0x2B80298, "CS35L41_DSP1_TX4_RATE", true},
        {0x2B802A0, "CS35L41_DSP1_TX5_RATE", true},
        {0x2B802A8, "CS35L41_DSP1_TX6_RATE", true},
        {0x2B802B0, "CS35L41_DSP1_TX7_RATE", true},
        {0x2B802B8, "CS35L41_DSP1_TX8_RATE", true},
        {0x2B805C0, "CS35L41_DSP1_SCRATCH1", true},
        {0x2B805C8, "CS35L41_DSP1_SCRATCH2", true},
        {0x2B805D0, "CS35L41_DSP1_SCRATCH3", true},
        {0x2B805D8, "CS35L41_DSP1_SCRATCH4", true},
        {0x2BC1000, "CS35L41_DSP1_CCM_CORE_CTRL", true},
        {0x2B80010, "CS35L41_DSP1_CORE_SOFT_RESET", true},
        {0x2BC1008, "CS35L41_DSP1_CCM_CLK_OVERRIDE", true},
        {0x2BC2000, "CS35L41_DSP1_XM_MSTR_EN", true},
        {0x2BC2008, "CS35L41_DSP1_XM_CORE_PRI", true},
        {0x2BC2010, "CS35L41_DSP1_XM_AHB_PACK_PL_PRI", true},
        {0x2BC2018, "CS35L41_DSP1_XM_AHB_UP_PL_PRI", true},
        {0x2BC2020, "CS35L41_DSP1_XM_ACCEL_PL0_PRI", true},
        {0x2BC2078, "CS35L41_DSP1_XM_NPL0_PRI", true},
        {0x2BC20C0, "CS35L41_DSP1_YM_MSTR_EN", true},
        {0x2BC20C8, "CS35L41_DSP1_YM_CORE_PRI", true},
        {0x2BC20D0, "CS35L41_DSP1_YM_AHB_PACK_PL_PRI", true},
        {0x2BC20D8, "CS35L41_DSP1_YM_AHB_UP_PL_PRI", true},
        {0x2BC20E0, "CS35L41_DSP1_YM_ACCEL_PL0_PRI", true},
        {0x2BC2138, "CS35L41_DSP1_YM_NPL0_PRI", true},
        {0x2BC3000, "CS35L41_DSP1_MPU_XM_ACCESS0", true},
        {0x2BC3004, "CS35L41_DSP1_MPU_YM_ACCESS0", true},
        {0x2BC3008, "CS35L41_DSP1_MPU_WNDW_ACCESS0", true},
        {0x2BC300C, "CS35L41_DSP1_MPU_XREG_ACCESS0", true},
        {0x2BC3014, "CS35L41_DSP1_MPU_YREG_ACCESS0", true},
        {0x2BC3018, "CS35L41_DSP1_MPU_XM_ACCESS1", true},
        {0x2BC301C, "CS35L41_DSP1_MPU_YM_ACCESS1", true},
        {0x2BC3020, "CS35L41_DSP1_MPU_WNDW_ACCESS1", true},
        {0x2BC3024, "CS35L41_DSP1_MPU_XREG_ACCESS1", true},
        {0x2BC302C, "CS35L41_DSP1_MPU_YREG_ACCESS1", true},
        {0x2BC3030, "CS35L41_DSP1_MPU_XM_ACCESS2", true},
        {0x2BC3034, "CS35L41_DSP1_MPU_YM_ACCESS2", true},
        {0x2BC3038, "CS35L41_DSP1_MPU_WNDW_ACCESS2", true},
        {0x2BC303C, "CS35L41_DSP1_MPU_XREG_ACCESS2", true},
        {0x2BC3044, "CS35L41_DSP1_MPU_YREG_ACCESS2", true},
        {0x2BC3048, "CS35L41_DSP1_MPU_XM_ACCESS3", true},
        {0x2BC304C, "CS35L41_DSP1_MPU_YM_ACCESS3", true},
        {0x2BC3050, "CS35L41_DSP1_MPU_WNDW_ACCESS3", true},
        {0x2BC3054, "CS35L41_DSP1_MPU_XREG_ACCESS3", true},
        {0x2BC305C, "CS35L41_DSP1_MPU_YREG_ACCESS3", true},
        {0x2BC3100, "CS35L41_DSP1_MPU_XM_VIO_ADDR", true},
        {0x2BC3104, "CS35L41_DSP1_MPU_XM_VIO_STATUS", true},
        {0x2BC3108, "CS35L41_DSP1_MPU_YM_VIO_ADDR", true},
        {0x2BC310C, "CS35L41_DSP1_MPU_YM_VIO_STATUS", true},
        {0x2BC3110, "CS35L41_DSP1_MPU_PM_VIO_ADDR", true},
        {0x2BC3114, "CS35L41_DSP1_MPU_PM_VIO_STATUS", true},
        {0x2BC3140, "CS35L41_DSP1_MPU_LOCK_CONFIG", true},
        {0x2BC3180, "CS35L41_DSP1_MPU_WDT_RST_CTRL", true},
    };

}
