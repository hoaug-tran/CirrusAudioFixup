# SPDX-License-Identifier: GPL-2.0-only
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
REG_HPP = ROOT / "CirrusAudioFixup/Devices/Amplifiers/CS35L41/Hardware/Registers.hpp"
# Linux v6.12 name, local constant, expected value.
# Tools/Audit/audit_linux_reference.py reads this table, so keep it a plain literal.
LINUX_REGISTERS = [
    ("CS35L41_SFT_RESET", "kRegSoftwareReset", 0x00000020),
    ("CS35L41_SOFTWARE_RESET", "kValSoftwareReset", 0x5A000000),
    ("CS35L41_TEST_KEY_CTL", "kRegTestKeyControl", 0x00000040),
    ("CS35L41_IRQ1_STATUS4", "kRegIrq1Status4", 0x0001001C),
    ("CS35L41_OTP_BOOT_DONE", "kMaskOtpBootDone", 0x00000002),
    ("CS35L41_IRQ1_STATUS3", "kRegIrq1Status3", 0x00010018),
    ("CS35L41_OTP_BOOT_ERR", "kMaskOtpBootError", 0x80000000),
    ("CS35L41_IRQ1_RAW_STATUS3", "kRegIrq1RawStatus3", 0x00010098),
    ("CS35L41_BST_EN_MASK", "kMaskBoostEnable", 0x00000030),
    ("CS35L41_PROTECTION_MASK", "kMaskProtectionFault", 0x800281C0),
    ("CS35L41_IRQ1_MASK1", "kRegIrq1Mask1", 0x00010110),
    ("CS35L41_IRQ1_MASK2", "kRegIrq1Mask2", 0x00010114),
    ("CS35L41_IRQ1_MASK3", "kRegIrq1Mask3", 0x00010118),
    ("CS35L41_IRQ1_MASK4", "kRegIrq1Mask4", 0x0001011C),
    ("CS35L41_IRQ2_MASK1", "kRegIrq2Mask1", 0x00010910),
    ("CS35L41_IRQ2_MASK2", "kRegIrq2Mask2", 0x00010914),
    ("CS35L41_IRQ2_MASK3", "kRegIrq2Mask3", 0x00010918),
    ("CS35L41_IRQ2_MASK4", "kRegIrq2Mask4", 0x0001091C),
    ("CS35L41_PLL_CLK_CTRL", "kRegPllClockControl", 0x00002C04),
    ("CS35L41_DSP_CLK_CTRL", "kRegDspClockControl", 0x00002C08),
    ("CS35L41_GLOBAL_CLK_CTRL", "kRegGlobalClockControl", 0x00002C0C),
    ("CS35L41_SP_RATE_CTRL", "kRegSerialPortRateControl", 0x00004804),
    ("CS35L41_SP_FORMAT", "kRegSerialPortFormat", 0x00004808),
    ("CS35L41_SP_FRAME_TX_SLOT", "kRegSerialPortFrameTxSlot", 0x00004810),
    ("CS35L41_SP_FRAME_RX_SLOT", "kRegSerialPortFrameRxSlot", 0x00004820),
    ("CS35L41_SP_TX_WL", "kRegSerialPortTxWordLength", 0x00004830),
    ("CS35L41_SP_RX_WL", "kRegSerialPortRxWordLength", 0x00004840),
    ("CS35L41_DAC_PCM1_SRC", "kRegDacPcm1Source", 0x00004C00),
    ("CS35L41_ASP_TX1_SRC", "kRegAspTx1Source", 0x00004C20),
    ("CS35L41_ASP_TX2_SRC", "kRegAspTx2Source", 0x00004C24),
    ("CS35L41_ASP_TX3_SRC", "kRegAspTx3Source", 0x00004C28),
    ("CS35L41_ASP_TX4_SRC", "kRegAspTx4Source", 0x00004C2C),
    ("CS35L41_DSP1_RX1_SRC", "kRegDsp1Rx1Source", 0x00004C40),
    ("CS35L41_DSP1_RX2_SRC", "kRegDsp1Rx2Source", 0x00004C44),
    ("CS35L41_DSP1_RX3_SRC", "kRegDsp1Rx3Source", 0x00004C48),
    ("CS35L41_DSP1_RX4_SRC", "kRegDsp1Rx4Source", 0x00004C4C),
    ("CS35L41_DSP1_RX5_SRC", "kRegDsp1Rx5Source", 0x00004C50),
    ("CS35L41_DSP1_RX6_SRC", "kRegDsp1Rx6Source", 0x00004C54),
    ("CS35L41_SP_HIZ_CTRL", "kRegSerialPortHighImpedanceControl", 0x0000480C),
    ("CS35L41_SP_ENABLES", "kRegSerialPortEnables", 0x00004800),
    ("CS35L41_AMP_DIG_VOL_CTRL", "kRegAmplifierDigitalVolumeControl", 0x00006000),
    ("CS35L41_AMP_GAIN_CTRL", "kRegAmplifierGainControl", 0x00006C04),
    ("CS35L41_GPIO1_CTRL1", "kRegGpio1Control1", 0x00011008),
    ("CS35L41_GPIO2_CTRL1", "kRegGpio2Control1", 0x0001100C),
    ("CS35L41_GPIO_PAD_CONTROL", "kRegGpioPadControl", 0x0000242C),
    ("CS35L41_DSP1_RX1_RATE", "kDspSampleRateRegisters[0]", 0x02B80080),
    ("CS35L41_DSP1_RX2_RATE", "kDspSampleRateRegisters[1]", 0x02B80088),
    ("CS35L41_DSP1_RX3_RATE", "kDspSampleRateRegisters[2]", 0x02B80090),
    ("CS35L41_DSP1_RX4_RATE", "kDspSampleRateRegisters[3]", 0x02B80098),
    ("CS35L41_DSP1_RX5_RATE", "kDspSampleRateRegisters[4]", 0x02B800A0),
    ("CS35L41_DSP1_RX6_RATE", "kDspSampleRateRegisters[5]", 0x02B800A8),
    ("CS35L41_DSP1_RX7_RATE", "kDspSampleRateRegisters[6]", 0x02B800B0),
    ("CS35L41_DSP1_RX8_RATE", "kDspSampleRateRegisters[7]", 0x02B800B8),
    ("CS35L41_DSP1_TX1_RATE", "kDspSampleRateRegisters[8]", 0x02B80280),
    ("CS35L41_DSP1_TX2_RATE", "kDspSampleRateRegisters[9]", 0x02B80288),
    ("CS35L41_DSP1_TX3_RATE", "kDspSampleRateRegisters[10]", 0x02B80290),
    ("CS35L41_DSP1_TX4_RATE", "kDspSampleRateRegisters[11]", 0x02B80298),
    ("CS35L41_DSP1_TX5_RATE", "kDspSampleRateRegisters[12]", 0x02B802A0),
    ("CS35L41_DSP1_TX6_RATE", "kDspSampleRateRegisters[13]", 0x02B802A8),
    ("CS35L41_DSP1_TX7_RATE", "kDspSampleRateRegisters[14]", 0x02B802B0),
    ("CS35L41_DSP1_TX8_RATE", "kDspSampleRateRegisters[15]", 0x02B802B8),
    ("CS35L41_DSP1_CCM_CORE_CTRL", "kRegDsp1CcmCoreControl", 0x02BC1000),
    ("CS35L41_DSP1_CORE_SOFT_RESET", "kRegDsp1CoreSoftReset", 0x02B80010),
    ("CS35L41_DSP1_SYS_ID", "kRegDsp1SystemId", 0x025E0000),
    ("CS35L41_DSP1_SYS_VERSION", "kRegDsp1SystemVersion", 0x025E0004),
    ("CS35L41_DSP1_SYS_CORE_ID", "kRegDsp1SystemCoreId", 0x025E0008),
    ("CS35L41_DSP_MBOX_2", "kRegDspMailbox2", 0x00013004),
    ("CS35L41_DSP_VIRT1_MBOX_1", "kRegDspVirtual1Mailbox1", 0x00013020),
    ("CSPL_MBOX_CMD_RESUME", "kCmdMailboxResume", 2),
    ("CSPL_MBOX_CMD_PAUSE", "kCmdMailboxPause", 1),
    ("CSPL_MBOX_CMD_SPK_OUT_ENABLE", "kCmdMailboxSpeakerOutputEnable", 7),
    ("CSPL_MBOX_STS_RUNNING", "kStatusMailboxRunning", 0),
    ("CSPL_MBOX_STS_PAUSED", "kStatusMailboxPaused", 1),
    ("CSPL_MBOX_STS_RDY_FOR_REINIT", "kStatusMailboxReadyForReinitialization", 2),
    ("CS35L41_IRQ1_STATUS1", "kRegIrq1Status1", 0x00010010),
    ("CS35L41_IRQ1_STATUS2", "kRegIrq1Status2", 0x00010014),
    ("HALO_CORE_EN", "kValHaloCoreEnable", 0x00000001),
    ("CS35L41_HALO_CORE_RESET", "kValHaloCoreReset", 0x00000200),
    ("CS35L41_DSP1_MPU_LOCK_CONFIG", "kRegDsp1MpuLockConfig", 0x02BC3140),
    ("CS35L41_DSP1_MPU_XM_ACCESS0", "kDspMpuAccessRegisters[0]", 0x02BC3000),
    ("CS35L41_DSP1_MPU_YM_ACCESS0", "kDspMpuAccessRegisters[1]", 0x02BC3004),
    ("CS35L41_DSP1_MPU_WNDW_ACCESS0", "kDspMpuAccessRegisters[2]", 0x02BC3008),
    ("CS35L41_DSP1_MPU_XREG_ACCESS0", "kDspMpuAccessRegisters[3]", 0x02BC300C),
    ("CS35L41_DSP1_MPU_YREG_ACCESS0", "kDspMpuAccessRegisters[4]", 0x02BC3014),
    ("CS35L41_DSP1_MPU_XM_ACCESS1", "kDspMpuAccessRegisters[5]", 0x02BC3018),
    ("CS35L41_DSP1_MPU_YM_ACCESS1", "kDspMpuAccessRegisters[6]", 0x02BC301C),
    ("CS35L41_DSP1_MPU_WNDW_ACCESS1", "kDspMpuAccessRegisters[7]", 0x02BC3020),
    ("CS35L41_DSP1_MPU_XREG_ACCESS1", "kDspMpuAccessRegisters[8]", 0x02BC3024),
    ("CS35L41_DSP1_MPU_YREG_ACCESS1", "kDspMpuAccessRegisters[9]", 0x02BC302C),
    ("CS35L41_DSP1_MPU_XM_ACCESS2", "kDspMpuAccessRegisters[10]", 0x02BC3030),
    ("CS35L41_DSP1_MPU_YM_ACCESS2", "kDspMpuAccessRegisters[11]", 0x02BC3034),
    ("CS35L41_DSP1_MPU_WNDW_ACCESS2", "kDspMpuAccessRegisters[12]", 0x02BC3038),
    ("CS35L41_DSP1_MPU_XREG_ACCESS2", "kDspMpuAccessRegisters[13]", 0x02BC303C),
    ("CS35L41_DSP1_MPU_YREG_ACCESS2", "kDspMpuAccessRegisters[14]", 0x02BC3044),
    ("CS35L41_DSP1_MPU_XM_ACCESS3", "kDspMpuAccessRegisters[15]", 0x02BC3048),
    ("CS35L41_DSP1_MPU_YM_ACCESS3", "kDspMpuAccessRegisters[16]", 0x02BC304C),
    ("CS35L41_DSP1_MPU_WNDW_ACCESS3", "kDspMpuAccessRegisters[17]", 0x02BC3050),
    ("CS35L41_DSP1_MPU_XREG_ACCESS3", "kDspMpuAccessRegisters[18]", 0x02BC3054),
    ("CS35L41_DSP1_MPU_YREG_ACCESS3", "kDspMpuAccessRegisters[19]", 0x02BC305C),
    ("CS35L41_DEVID", "kRegDeviceId", 0x00000000),
    ("CS35L41_REVID", "kRegRevisionId", 0x00000004),
    ("CS35L41_PWR_CTRL1", "kRegPowerControl1", 0x00002014),
    ("CS35L41_PWR_CTRL2", "kRegPowerControl2", 0x00002018),
    ("CS35L41_PWR_CTRL3", "kRegPowerControl3", 0x0000201C),
    ("CS35L41_BST_OVP_ERR", "kFaultBoostOvervoltage", 0x00000040),
    ("CS35L41_BST_DCM_UVP_ERR", "kFaultBoostUndervoltage", 0x00000080),
    ("CS35L41_BST_SHORT_ERR", "kFaultBoostShort", 0x00000100),
    ("CS35L41_TEMP_WARN", "kFaultTemperatureWarning", 0x00008000),
    ("CS35L41_TEMP_ERR", "kFaultOvertemperature", 0x00020000),
    ("CS35L41_AMP_SHORT_ERR", "kFaultAmplifierShort", 0x80000000),
]

test_cpp = """
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "Devices/Amplifiers/CS35L41/Hardware/Registers.hpp"
#include "Devices/Amplifiers/CS35L56/Hardware/Registers.hpp"
using namespace cirrus::devices::amplifiers::cs35l41;
namespace cs35l56 = cirrus::devices::amplifiers::cs35l56::registers;
int main() {
"""
for linux, local, value in LINUX_REGISTERS:
    test_cpp += f'    static_assert(registers::{local} == {value:#010x}, "{linux}");\n'

# Independent policy expectations from Linux v6.12 include/sound/cs35l41.h
# and sound/pci/hda/cs35l41_hda.{c,h}.
test_cpp += """
    static_assert(registers::kRegSoftwareReset != registers::kRegDeviceId);
    static_assert(registers::kPlaybackDigitalVolume == 0x8000);
    static_assert(registers::kPlaybackBypassGain == 0x84);
"""
test_cpp += """
    const struct { uint32_t status; const char* name; } faults[] = {
        {0, "OK"}, {0x40, "BOOST_OVERVOLTAGE"}, {0x80, "BOOST_UNDERVOLTAGE"},
        {0x100, "BOOST_SHORT_CIRCUIT"}, {0x8000, "TEMPERATURE_WARNING"},
        {0x20000, "CRITICAL_OVERTEMPERATURE"}, {0x80000000, "SPEAKER_SHORT_CIRCUIT"},
        {0x80008040, "SPEAKER_SHORT_CIRCUIT"}, {0x00000002, "OK"},
    };
    for (const auto& fault : faults) {
        assert(!strcmp(registers::protectionFaultName(fault.status), fault.name));
    }
"""
# Independent CS35L56 B0 definitions from Linux 7be4bc52fd9e cs35l56.h.
test_cpp += """
    static_assert(cs35l56::kRegDeviceId == 0x00000000);
    static_assert(cs35l56::kRegRevisionId == 0x00000004);
    static_assert(cs35l56::kRegReleaseId == 0x0000000C);
    static_assert(cs35l56::kRegOtpId == 0x00000010);
    static_assert(cs35l56::kDeviceIdMask == 0x00FFFFFF);
    static_assert(cs35l56::kRevisionB0 == 0x000000B0);
    static_assert(cs35l56::kRegDspRawMailbox1 == 0x00011000);
    static_assert(cs35l56::kRegDspVirtualMailbox1 == 0x00011020);
    static_assert(cs35l56::kRegDspVirtualMailbox2 == 0x00011024);
    static_assert(cs35l56::kRegDspHaloState == 0x028021E0);
    static_assert(cs35l56::kRegDspPowerState == 0x02804308);
    static_assert(cs35l56::kRegDspXMemory == 0x02800000);
    static_assert(cs35l56::kCommandSystemReset == 0x02000007);
    static_assert(cs35l56::kCommandPing == 0x0A000000);
    static_assert(cs35l56::kCommandShutdown == 0x02000005);
    static_assert(cs35l56::kSPIResetToPortReadyUs == 0x0000125C);
    static_assert(cs35l56::kRegIrqStatus == 0x0000E004);
    static_assert(cs35l56::kRegIrqMask20 == 0x0000E0DC);
    static_assert(cs35l56::kRegIrqMask18 == 0x0000E0D4);
    static_assert(cs35l56::kRegIrqFault1 == 0x0000E010);
    static_assert(cs35l56::kRegIrqFault8 == 0x0000E02C);
    static_assert(cs35l56::kRegOtpMemory53 == 0x000300D4);
    static_assert(cs35l56::kRegRestricted == 0x000190F0);
    static_assert(cs35l56::kRegFirmwareVersion == 0x02800010);
    static_assert(cs35l56::kRegProtectionStatus == 0x034000D8);
    static_assert(cs35l56::kRegUserMute == 0x03400024);
    static_assert(cs35l56::kRegUserVolume == 0x0340002C);
    static_assert(cs35l56::kRegPosture == 0x03400094);
    static_assert(cs35l56::kRegTransducerState == 0x03400150);
    static_assert(cs35l56::kRegAspEnables == 0x00004800);
    static_assert(cs35l56::kRegAspControl1 == 0x00004804);
    static_assert(cs35l56::kRegAspControl2 == 0x00004808);
    static_assert(cs35l56::kRegAspControl3 == 0x0000480C);
    static_assert(cs35l56::kRegAspFrame1 == 0x00004810);
    static_assert(cs35l56::kRegAspFrame5 == 0x00004820);
    static_assert(cs35l56::kRegAspData1 == 0x00004830);
    static_assert(cs35l56::kRegAspData5 == 0x00004840);
    static_assert(cs35l56::kRegAspTx1 == 0x00004C20);
    static_assert(cs35l56::kRegAspTx2 == 0x00004C24);
    static_assert(cs35l56::kRegAspTx3 == 0x00004C28);
    static_assert(cs35l56::kRegAspTx4 == 0x00004C2C);
    static_assert(cs35l56::kRegSoundWireInput1 == 0x00004C70);
    static_assert(cs35l56::kRegSoundWireInput2 == 0x00004C74);
    static_assert(cs35l56::kRegSoundWireInput3 == 0x00004C78);
    static_assert(cs35l56::kRegSoundWireInput4 == 0x00004C7C);
    static_assert(cs35l56::kFirmwareMissingMask == 0x00000001);
    static_assert(cs35l56::kCommandPreventHibernate == 0x02000003);
    static_assert(cs35l56::kCommandAudioPlay == 0x0B000001);
    static_assert(cs35l56::kCommandAudioPause == 0x0B000002);
    static_assert(cs35l56::kCommandAudioReinit == 0x0B000003);
    static_assert(cs35l56::kControlPortReadyUs == 0x00000898);
    static_assert(cs35l56::kWakeHoldTimeUs == 0x000003E8);
    static_assert(cs35l56::kHaloStatePollUs == 0x000003E8);
    static_assert(cs35l56::kHaloStateTimeoutUs == 0x0003D090);
    static_assert(cs35l56::kMailboxPollUs == 0x000000FA);
    static_assert(cs35l56::kMailboxTimeoutUs == 0x00001388);
    static_assert(cs35l56::kPS0PollUs == 0x000001F4);
    static_assert(cs35l56::kPS0TimeoutUs == 0x0000C350);
    static_assert(cs35l56::kPS3PollUs == 0x000001F4);
    static_assert(cs35l56::kPS3TimeoutUs == 0x000493E0);
    static_assert(cs35l56::kRestrictedMask == 0x00000007);
    static_assert(cs35l56::kProtectionFaultMask == 0x80000000);
    static_assert(cs35l56::kLastRegister == 0x03804FE8);
    static_assert(cs35l56::kRevisionIdMask == 0xFF);
    static_assert(cs35l56::kAspReceiveMask == 0x30000);
    static_assert(cs35l56::dspMemoryRange(0x02000000, 0x6000));
    static_assert(!cs35l56::dspMemoryRange(0x02006000, 4));
    static_assert(cs35l56::dspMemoryRange(0x02800000, 0x8000));
    static_assert(!cs35l56::dspMemoryRange(0x02808000, 4));
    static_assert(cs35l56::dspMemoryRange(0x02C00000, 0x47F4));
    static_assert(!cs35l56::dspMemoryRange(0x02C047F4, 4));
    static_assert(cs35l56::dspMemoryRange(0x03400000, 0x5FF8));
    static_assert(!cs35l56::dspMemoryRange(0x03405FF8, 4));
    static_assert(cs35l56::dspMemoryRange(0x03800000, 0x4FEC));
    static_assert(!cs35l56::dspMemoryRange(0x03804FEC, 4));
"""

test_cpp += """
    std::puts("PASS CS35L41 constants, protection fault names and CS35L56 registers against Linux");
    return 0;
}
"""

with tempfile.TemporaryDirectory() as tmpdir:
    tmp = Path(tmpdir)
    src_file = tmp / "verify.cpp"
    exe_file = tmp / "verify.exe"
    src_file.write_text(test_cpp, encoding="utf-8")
    cmd = [
        "g++",
        "-std=c++17",
        "-I" + str(ROOT / "CirrusAudioFixup"),
        str(src_file),
        "-o",
        str(exe_file),
    ]
    res = subprocess.run(cmd, capture_output=True, text=True)
    if res.returncode != 0:
        print("Compilation failed:\n", res.stderr)
        sys.exit(1)
    run_res = subprocess.run([str(exe_file)], capture_output=True, text=True)
    print(run_res.stdout.strip())
    if run_res.returncode != 0:
        print(run_res.stderr, file=sys.stderr)
        sys.exit(run_res.returncode)
