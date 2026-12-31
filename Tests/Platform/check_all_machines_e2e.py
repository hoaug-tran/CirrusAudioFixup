# SPDX-License-Identifier: GPL-2.0-only
"""Full end-to-end stereo replay across all 16 supported laptops (13 CS35L41 + 3 CS35L56).

Compiles and links the real production CS35L41Driver, CS35L56Driver, AmplifierManager,
AmplifierGroup, BoardDiscovery, FirmwareResolver, WMFWParser, WMFWUploader, EFICalibration,
and embedded WMFW/BIN/tuning assets against realistic virtual silicon models.

Verifies per machine:
  1. Board discovery & channel/boost/GPIO wiring (including empty-_DSD fallback & SSID quirks)
  2. Cold boot bringUp() with real WMFW upload, live DSP algorithm table readback, distinct L/R
     coefficients, EFI calibration (UID & swapped-address channel mapping), and DSP boot
  3. Active playback (48 kHz stereo 0x0031 & 4-ch 0x0033) and invalid-format rejection
  4. Mid-startPlayback() headphone route cancellation: verifies AmplifierGroup rolls back
     already-started peer 0 without latching Faulted, followed by clean speaker recovery
  5. Clean stopPlayback(), suspend/resume, and Issue #25 offline SPI powerLost() wake recovery
  6. Protection fault latching (speaker short / overtemperature)
  7. Read-only (-cirrusro) zero-write invariant and zero leaked kernel allocations
  8. Negative rejection of unsupported, quad-amp, incomplete, and catalog-only boards
"""

import json
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "Tests/Fixtures"))
from driver_kernel_fixture import install
from host_build import sanitizer_flags
from production_source_fixture import cs35l56_sources, driver_sources

CPP = r"""
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "IOKit/IOService.h"
#include "Core/AmplifierGroup.hpp"
#include "Devices/AmplifierDriverModules.hpp"
#include "Devices/Amplifiers/CS35L41/Board/CS35L41BoardDiscovery.hpp"
#include "Devices/Amplifiers/CS35L41/CS35L41Driver.hpp"
#include "Devices/Amplifiers/CS35L41/CS35L41DriverFactory.hpp"
#include "Devices/Amplifiers/CS35L41/DeviceConfiguration.hpp"
#include "Devices/Amplifiers/CS35L41/Hardware/Registers.hpp"
#include "Devices/Amplifiers/CS35L41/Resources/FirmwareData.hpp"
#include "Devices/Amplifiers/CS35L41/Resources/FirmwareResolver.hpp"
#include "Devices/Amplifiers/CS35L56/Board/CS35L56BoardDiscovery.hpp"
#include "Devices/Amplifiers/CS35L56/CS35L56Driver.hpp"
#include "Devices/Amplifiers/CS35L56/DSPControl.hpp"
#include "Devices/Amplifiers/CS35L56/Hardware/Registers.hpp"
#include "Devices/Amplifiers/CS35L56/Resources/FirmwareData.hpp"
#include "Firmware/Calibration/EFICalibration.hpp"
#include "Firmware/WMFW/WMFWParser.hpp"
#include "Platform/Board/PlatformProfile.hpp"
#include "Runtime/AmplifierManager.hpp"

using namespace cirrus;
namespace l41 = cirrus::devices::amplifiers::cs35l41;
namespace l56 = cirrus::devices::amplifiers::cs35l56;

bool gCirrusDebug = false;

static void writeLe32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(uint8_t(v & 0xFF));
    out.push_back(uint8_t((v >> 8) & 0xFF));
    out.push_back(uint8_t((v >> 16) & 0xFF));
    out.push_back(uint8_t((v >> 24) & 0xFF));
}

static void writeLe16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(uint8_t(v & 0xFF));
    out.push_back(uint8_t((v >> 8) & 0xFF));
}

static std::vector<uint8_t> buildEfiCalibration(uint64_t uid0, uint16_t r0, int8_t amb0, uint64_t uid1, uint16_t r1, int8_t amb1) {
    std::vector<uint8_t> bytes;
    const uint32_t totalSize = 8 + 2 * 20;
    writeLe32(bytes, totalSize);
    writeLe32(bytes, 2);
    auto append = [&](uint64_t uid, uint16_t r, int8_t amb) {
        writeLe32(bytes, uint32_t(uid & 0xFFFFFFFFULL));
        writeLe32(bytes, uint32_t(uid >> 32));
        writeLe32(bytes, 0x20260101U);
        writeLe32(bytes, 0x00001200U);
        bytes.push_back(uint8_t(amb));
        bytes.push_back(1);
        writeLe16(bytes, r);
    };
    append(uid0, r0, amb0);
    append(uid1, r1, amb1);
    return bytes;
}

struct MockProperties final : platform::PlatformProperties {
    std::map<std::string, std::vector<uint32_t>> values;
    bool contains(const char* key) const override { return values.count(key) != 0; }
    bool array(const char* key, uint32_t* out, size_t count) const override {
        auto it = values.find(key);
        if (it == values.end() || it->second.size() != count) {
            return false;
        }
        std::copy(it->second.begin(), it->second.end(), out);
        return true;
    }
};

struct MockGPIO final : platform::BoardDiscoveryContext::GPIOAccess {
    uint32_t speakerId{0};
    unsigned resets{0};
    int32_t lastResetResource{-1};
    bool read(const char*, size_t, uint32_t& value) override {
        value = speakerId;
        return true;
    }
    bool readResource(uint32_t, uint32_t, bool, uint32_t& value) override {
        value = speakerId;
        return true;
    }
    bool reset(const char*, int32_t resource) override {
        ++resets;
        lastResetResource = resource;
        return true;
    }
};

struct VirtualCS35L41 final : core::RegisterIO {
    std::map<uint32_t, uint32_t> regs;
    std::set<uint32_t> writtenRegs;
    std::map<uint32_t, uint8_t> dspMem;
    std::vector<uint8_t> coeffLog;
    uint32_t haloStateAddr{0};
    uint32_t haloHeartbeatAddr{0};
    uint32_t calAmbientAddr{0}, calRAddr{0}, calStatusAddr{0}, calChecksumAddr{0};
    uint32_t heartbeatTick{1};
    uint64_t siliconUid{0};
    unsigned reads{0}, writes{0}, bulkWrites{0};
    bool offline{false};
    int error{0};
    bool holdPowerDown{false};
    unsigned switchOpenings{0};
    // The amplifier that shares the boost switch, set only on boards where one of them controls it.
    const VirtualCS35L41* supplyUser{nullptr};
    const VirtualCS35L41* supplyOwner{nullptr};

    uint32_t value(uint32_t reg) const {
        const auto it = regs.find(reg);
        return it != regs.end() ? it->second : 0;
    }
    bool powered() const { return value(l41::registers::kRegPowerControl1) & l41::registers::kMaskGlobalEnable; }
    bool switchClosed() const { return value(l41::registers::kRegGpio1Control1) == l41::registers::kValGpio1SwitchOn; }

    explicit VirtualCS35L41(uint64_t uid) : siliconUid(uid) { resetSilicon(); }

    void resetSilicon() {
        using namespace l41::registers;
        regs.clear();
        writtenRegs.clear();
        dspMem.clear();
        coeffLog.clear();
        regs[kRegDeviceId] = kValDeviceId;
        regs[kRegRevisionId] = kRevisionB2;
        regs[kRegFabricationId] = 0x1;
        regs[kRegOtpId] = 3;
        regs[kRegIrq1Status4] = kMaskOtpBootDone;
        regs[kRegIrq1RawStatus3] = kMaskPllLock;
        regs[kRegDieStatus1] = uint32_t(siliconUid & 0xFFFFFFFFULL);
        regs[kRegDieStatus2] = uint32_t(siliconUid >> 32);
        // The last field of otp_map_2 in Linux cs35l41-lib.c is the UID, 56 bits from bit 712.
        // Unpacking the OTP overwrites the die status registers with it.
        for (unsigned i = 0; i < 7; ++i) {
            const unsigned octet = 712 / 8 + i;
            dspMem[kRegOtpMemory + (octet / 4) * 4 + 3 - octet % 4] = uint8_t(siliconUid >> (8 * i));
        }
        regs[kRegDsp1SystemId] = 0x001A00D6;
        regs[kRegDsp1SystemVersion] = 0x00010000;
        regs[kRegDsp1SystemCoreId] = 0x00000001;
        regs[kRegDspMailbox2] = kStatusMailboxRunning;
    }

    void bindFirmwareAddresses(const FirmwareResource& res) {
        auto img = std::make_unique<FirmwareImage>();
        assert(WMFWParser::parseWMFW(res.wmfw, res.wmfwSize, img.get()));
        auto mapped = std::make_unique<MappedImage>();
        assert(WMFWMemoryMapper::mapFirmwareImage(*img, *mapped));
        // Find packed XM at offset 0 to resolve live control addresses identically to silicon.
        for (uint32_t i = 0; i < mapped->regionCount; ++i) {
            const auto& r = mapped->regions[i];
            if (r.regionType == RegionType::XmPacked && r.firmwareAddress == 0) {
                std::vector<uint8_t> packed;
                for (size_t k = 0; k < r.size; k += 4) {
                    for (int b = 3; b >= 0; --b) {
                        packed.push_back(r.data.begin[k + b]);
                    }
                }
                std::vector<uint8_t> unpacked;
                for (size_t k = 0; k + 3 <= packed.size(); k += 3) {
                    unpacked.push_back(0);
                    unpacked.push_back(packed[k + 2]);
                    unpacked.push_back(packed[k + 1]);
                    unpacked.push_back(packed[k]);
                }
                assert(WMFWParser::parseAlgorithmTable(unpacked.data(), unpacked.size(), *img));
                WMFWControlRef st{}, hb{}, ca{}, cr{}, cs{}, cc{};
                assert(WMFWParser::findControl(img.get(), "HALO_STATE", st) && WMFWParser::resolveControl(*img, st, haloStateAddr));
                assert(WMFWParser::findControl(img.get(), "HALO_HEARTBEAT", hb) &&
                       WMFWParser::resolveControl(*img, hb, haloHeartbeatAddr));
                assert(WMFWParser::findControl(img.get(), "CAL_AMBIENT", ca) && WMFWParser::resolveControl(*img, ca, calAmbientAddr));
                assert(WMFWParser::findControl(img.get(), "CAL_R", cr) && WMFWParser::resolveControl(*img, cr, calRAddr));
                assert(WMFWParser::findControl(img.get(), "CAL_STATUS", cs) && WMFWParser::resolveControl(*img, cs, calStatusAddr));
                assert(WMFWParser::findControl(img.get(), "CAL_CHECKSUM", cc) && WMFWParser::resolveControl(*img, cc, calChecksumAddr));
                break;
            }
        }
        assert(haloStateAddr && haloHeartbeatAddr && calRAddr);
    }

    int32_t lastError() const override { return error; }

    bool read(uint32_t reg, uint32_t* out) override {
        ++reads;
        if (offline) {
            error = kIOReturnNotReady;
            return false;
        }
        error = 0;
        if (reg == haloHeartbeatAddr && haloHeartbeatAddr) {
            regs[reg] = ++heartbeatTick;
        }
        auto it = regs.find(reg);
        *out = (it != regs.end()) ? it->second : 0;
        return true;
    }

    bool write(uint32_t reg, uint32_t value) override {
        using namespace l41::registers;
        ++writes;
        if (offline) {
            error = kIOReturnNotReady;
            return false;
        }
        error = 0;
        writtenRegs.insert(reg);
        if (reg == kRegSoftwareReset && value == kValSoftwareReset) {
            regs[kRegIrq1Status4] = kMaskOtpBootDone;
            regs[kRegIrq1Status3] = 0;
            regs[kRegPowerControl1] = 0;
            regs[kRegPowerControl2] = 0;
            return true;
        }
        if (reg == kRegIrq1Status1 || reg == kRegIrq1Status3 || reg == kRegIrq1Status4) {
            regs[reg] &= ~value;
            return true;
        }
        if (supplyUser && reg == kRegGpio1Control1 && (value == kValGpio1SwitchOn) != switchClosed()) {
            assert(!supplyUser->powered());
            assert(!(supplyUser->value(kRegPowerControl2) & kMaskAmpEnable));
            switchOpenings += value == kValGpio1SwitchOff;
        }
        if (supplyOwner && reg == kRegPowerControl1 && (value & kMaskGlobalEnable)) {
            assert(supplyOwner->switchClosed());
        }
        regs[reg] = value;
        if (reg == kRegPowerControl1) {
            if (value & kMaskGlobalEnable) {
                regs[kRegIrq1Status1] |= kMaskIrqPupDone;
            } else if (!holdPowerDown) {
                regs[kRegIrq1Status1] |= kMaskIrqPdnDone;
            }
        } else if (reg == kRegDsp1CcmCoreControl) {
            const bool running = (value & (kValHaloCoreEnable | kValHaloCoreReset)) == kValHaloCoreEnable;
            if (haloStateAddr) {
                regs[haloStateAddr] = running ? kValHaloStateRun : 0;
            }
            if (running) {
                regs[kRegDspMailbox2] = kStatusMailboxRunning;
            }
        } else if (reg == kRegDspVirtual1Mailbox1) {
            if (value == kCmdMailboxPause) {
                regs[kRegDspMailbox2] = kStatusMailboxPaused;
            } else if (value == kCmdMailboxResume || value == kCmdMailboxSpeakerOutputEnable) {
                regs[kRegDspMailbox2] = kStatusMailboxRunning;
            }
        }
        return true;
    }

    bool updateBits(uint32_t reg, uint32_t mask, uint32_t value) override {
        uint32_t old = 0;
        return read(reg, &old) && write(reg, (old & ~mask) | (value & mask));
    }

    bool bulkRead(uint32_t reg, uint8_t* out, size_t n) override {
        ++reads;
        if (offline) {
            error = kIOReturnNotReady;
            return false;
        }
        error = 0;
        for (size_t i = 0; i < n; ++i) {
            auto it = dspMem.find(reg + uint32_t(i));
            out[i] = (it != dspMem.end()) ? it->second : 0;
        }
        return true;
    }

    bool bulkWrite(uint32_t reg, const uint8_t* data, size_t n) override {
        using namespace l41::registers;
        ++writes;
        ++bulkWrites;
        if (offline) {
            error = kIOReturnNotReady;
            return false;
        }
        error = 0;
        for (size_t i = 0; i < n; ++i) {
            dspMem[reg + uint32_t(i)] = data[i];
        }
        // Mirror XM_PACKED header words into XM_UNPACKED just like Halo DSP hardware.
        if (reg >= kRegDsp1XMemoryPacked && reg < kRegDsp1XMemoryPacked + 0x2000) {
            std::vector<uint8_t> packed;
            for (uint32_t a = kRegDsp1XMemoryPacked; a < kRegDsp1XMemoryPacked + 0x1000; a += 4) {
                if (!dspMem.count(a)) {
                    break;
                }
                for (int b = 3; b >= 0; --b) {
                    packed.push_back(dspMem[a + uint32_t(b)]);
                }
            }
            uint32_t dst = kRegDsp1XMemoryUnpacked;
            for (size_t i = 0; i + 3 <= packed.size(); i += 3) {
                dspMem[dst++] = 0;
                dspMem[dst++] = packed[i + 2];
                dspMem[dst++] = packed[i + 1];
                dspMem[dst++] = packed[i];
            }
        }
        // Record YM coefficient writes to verify distinct L vs R tuning payloads.
        if (reg >= 0x02C00000 && reg < 0x03600000) {
            coeffLog.insert(coeffLog.end(), data, data + n);
        }
        return true;
    }

    bool pollBit(uint32_t reg, uint32_t mask, uint32_t target, uint32_t) override {
        uint32_t val = 0;
        return read(reg, &val) && (val & mask) == target;
    }
};

struct VirtualCS35L56 final : core::RegisterIO {
    std::map<uint32_t, uint32_t> regs;
    std::set<uint32_t> writtenRegs;
    std::map<uint32_t, uint8_t> dspMem;
    std::vector<uint8_t> coeffLog;
    uint32_t programVersion{0};
    unsigned reads{0}, writes{0}, uploads{0}, sequences{0};
    bool offline{false};
    int error{0};

    VirtualCS35L56(uint64_t uid, const l56::FirmwareResource& res) {
        using namespace l56::registers;
        regs[kRegDeviceId] = kValDeviceId;
        regs[kRegRevisionId] = 0xB0;
        regs[kRegOtpId] = 3;
        regs[kRegDspHaloState] = 2;
        regs[kRegDspVirtualMailbox2] = 1;
        regs[kRegDspPowerState] = 1;
        regs[kRegProtectionStatus] = 1;
        regs[kRegFirmwareVersion] = 0x030404;
        regs[kRegUserMute] = 1;
        regs[kRegAspEnables] = 0;
        regs[kRegTransducerState] = 0;
        // Encode 64-bit silicon UID into OTP/PTE bytes (matches DSPControl::readSiliconUid).
        const uint32_t lot = uint32_t(uid >> 32);
        const uint32_t die = uint32_t(uid & 0xFFFFFFFFULL);
        uint8_t pte[12]{};
        pte[0] = uint8_t(die & 0xFF);
        pte[7] = uint8_t((die >> 8) & 0xFF);
        pte[1] = uint8_t((die >> 16) & 0xFF);
        pte[11] = uint8_t((die >> 24) & 0xFF);
        pte[6] = uint8_t(lot & 0xFF);
        pte[5] = uint8_t((lot >> 8) & 0xFF);
        pte[4] = uint8_t((lot >> 16) & 0xFF);
        for (size_t i = 0; i < sizeof(pte); ++i) {
            dspMem[kRegOtpMemory53 + uint32_t(i)] = pte[i];
        }
        // Pre-compute target firmware version from embedded WMFW.
        auto img = std::make_unique<FirmwareImage>();
        auto mapped = std::make_unique<MappedImage>();
        assert(WMFWParser::parseWMFW(res.wmfw, res.wmfwSize, img.get()));
        assert(WMFWMemoryMapper::mapFirmwareImage(*img, *mapped));
        const auto& r = mapped->regions[1];
        assert(r.regionType == RegionType::XmPacked && r.firmwareAddress == 0);
        std::vector<uint8_t> packed;
        for (size_t i = 0; i < r.size; i += 4) {
            for (int b = 3; b >= 0; --b) {
                packed.push_back(r.data.begin[i + b]);
            }
        }
        std::vector<uint8_t> unpacked;
        for (size_t i = 0; i + 3 <= packed.size(); i += 3) {
            unpacked.push_back(0);
            unpacked.push_back(packed[i + 2]);
            unpacked.push_back(packed[i + 1]);
            unpacked.push_back(packed[i]);
        }
        programVersion = uint32_t(unpacked[17]) << 16 | uint32_t(unpacked[18]) << 8 | uint32_t(unpacked[19]);
    }

    int32_t lastError() const override { return error; }

    bool read(uint32_t reg, uint32_t* out) override {
        ++reads;
        if (offline) {
            error = kIOReturnNotReady;
            return false;
        }
        error = 0;
        *out = regs[reg];
        return true;
    }

    bool write(uint32_t reg, uint32_t value) override {
        using namespace l56::registers;
        ++writes;
        if (offline) {
            error = kIOReturnNotReady;
            return false;
        }
        error = 0;
        regs[reg] = (reg == kRegIrqMask20) ? (value & CAPTURED_IRQ_MASK20_READBACK) : value;
        if (reg == kRegDspVirtualMailbox1) {
            if (value == kCommandShutdown) {
                regs[kRegDspPowerState] = 1;
            } else if (value == kCommandAudioPause) {
                regs[kRegTransducerState] = 3;
            } else if (value == kCommandAudioPlay) {
                regs[kRegTransducerState] = 0;
            }
            regs[reg] = 0;
        }
        return true;
    }

    bool updateBits(uint32_t reg, uint32_t mask, uint32_t value) override {
        uint32_t old = 0;
        return read(reg, &old) && write(reg, (old & ~mask) | (value & mask));
    }

    bool writeSequence(const uint32_t* addresses, const uint32_t* values, size_t count, uint32_t delay) override {
        using namespace l56::registers;
        assert(count == 2 && addresses[0] == kRegDspVirtualMailbox1 && addresses[1] == kRegDspRawMailbox1 &&
               delay == kSPIResetToPortReadyUs);
        assert(values[0] == kCommandSystemReset && values[1] == kCommandPing);
        ++sequences;
        if (offline) {
            error = kIOReturnNotReady;
            return false;
        }
        error = 0;
        regs[kRegDspHaloState] = 2;
        regs[kRegDspVirtualMailbox2] = 1;
        return true;
    }

    bool bulkRead(uint32_t reg, uint8_t* out, size_t n) override {
        ++reads;
        if (offline) {
            error = kIOReturnNotReady;
            return false;
        }
        error = 0;
        assert(n && n <= 252 && !(reg & 3) && !(n & 3));
        for (size_t i = 0; i < n; ++i) {
            auto it = dspMem.find(reg + uint32_t(i));
            out[i] = (it != dspMem.end()) ? it->second : 0;
        }
        return true;
    }

    bool bulkWrite(uint32_t reg, const uint8_t* data, size_t n) override {
        using namespace l56::registers;
        assert(n && n <= 252 && dspMemoryRegister(reg) && dspMemoryRegister(reg + uint32_t(n) - 4));
        if (offline) {
            error = kIOReturnNotReady;
            return false;
        }
        error = 0;
        ++writes;
        ++uploads;
        for (size_t i = 0; i < n; ++i) {
            dspMem[reg + uint32_t(i)] = data[i];
        }
        if (reg >= 0x02000000 && reg < 0x02001000) {
            std::vector<uint8_t> packed;
            for (uint32_t a = 0x02000000; a < 0x02001000; a += 4) {
                if (!dspMem.count(a)) {
                    break;
                }
                for (int b = 3; b >= 0; --b) {
                    packed.push_back(dspMem[a + uint32_t(b)]);
                }
            }
            uint32_t dst = kRegDspXMemory;
            for (size_t i = 0; i + 3 <= packed.size(); i += 3) {
                dspMem[dst++] = 0;
                dspMem[dst++] = packed[i + 2];
                dspMem[dst++] = packed[i + 1];
                dspMem[dst++] = packed[i];
            }
            if (reg == 0x02000000) {
                regs[kRegFirmwareVersion] = programVersion;
                regs[kRegProtectionStatus] = 0;
            }
        }
        coeffLog.insert(coeffLog.end(), data, data + n);
        return true;
    }

    bool pollBit(uint32_t, uint32_t, uint32_t, uint32_t) override {
        assert(false);
        return false;
    }
};

struct E2EHost final : platform::AmplifierHost {
    std::string ampName;
    uint8_t idx{0};
    bool allow{true};
    bool readOnly{false};
    bool routeValid{true};
    bool streamObserved{true};
    bool streamActive{true};
    uint16_t format{0x0031};
    uint16_t streamTag{1};
    diagnostics::DiagnosticState diag{};
    std::map<std::string, std::string> textProps;
    std::map<std::string, uint64_t> numProps;

    E2EHost(const char* n, uint8_t i) : ampName(n), idx(i) {}
    bool authorized() const override { return allow; }
    const char* name() const override { return ampName.c_str(); }
    bool supportsResources() const override { return true; }
    uint8_t endpointIndex() const override { return idx; }
    const diagnostics::DiagnosticState& diagnostics() const override { return diag; }
    bool bootArgEnabled(const char* key) const override { return readOnly && !strcmp(key, "-cirrusro"); }
    bool bootArgStrEquals(const char*, const char*) const override { return false; }
    bool parseBootArgument(const char*, void*, size_t) const override { return false; }
    void setDiagnosticStage(diagnostics::DriverStage s) override { diag.stage = s; }
    void markDiagnosticSuccess(diagnostics::DriverStage s) override { diag.stage = diag.lastGoodStage = s; }
    void recordDiagnosticFailure(diagnostics::DiagnosticFailure f, uint32_t r, uint32_t e, uint32_t a, IOReturn ret, bool) override {
        if (diag.firstFailure == diagnostics::DIAG_OK) {
            diag.firstFailure = f;
        }
        diag.latestFailure = f;
        ++diag.failureCount;
        diag.reg = r;
        diag.expected = e;
        diag.actual = a;
        diag.ioReturn = ret;
    }
    void publish(const char* key, const char* value) override { textProps[key] = value ? value : ""; }
    void publish(const char* key, uint64_t value, unsigned) override { numProps[key] = value; }
    void publish(const char* key, OSObject* value) override {
        if (auto* s = dynamic_cast<OSString*>(value)) {
            textProps[key] = s->value;
        }
    }
    void publishVerdict() override {}
    platform::hda::HDAStreamState streamObservation() const override {
        platform::hda::HDAStreamState s{};
        s.observed = streamObserved;
        s.streamActive = streamActive;
        s.converterPrepared = streamActive;
        s.lastStreamTag = streamTag;
        s.lastFormat = format;
        return s;
    }
    bool hasRouteEvents() const override { return true; }
    bool routeUnchanged(uint32_t) const override { return routeValid; }
    bool synchronizeRoute() override { return streamActive; }
};

struct CS35L41Machine {
    const char* label;
    uint16_t vendor;
    uint16_t device;
    uint16_t firmwareDevice; // differs for SSID quirk 17AA:3864 -> 17AA:386F
    const char* hid;
    core::BusTransportType bus;
    uint16_t ep0;
    uint16_t ep1;
    uint32_t speakerId;
    bool legacyClsa;
    bool emptyDsdFallback;
    bool explicitDsd;
    l41::BoostTopology expectedBoost;
    uint32_t expectedPeakMa;
    uint32_t ch0;
    uint32_t ch1;
    bool distinctLR;
    bool sharedSwitch{false}; // only the second amplifier controls the switch of the external boost
    bool provideEfiCalibration{true};
};

static bool cs35l41ResourceCheck(uint16_t v, uint16_t d, uint32_t spk) {
    return l41::protectionResourceAvailable(v, d, spk);
}

static void runCS35L41Machine(const CS35L41Machine& m, const platform::AmplifierDriverRegistry& registry) {
    using namespace l41::registers;

    // 1. Verify board discovery / platform profile authorization
    std::unique_ptr<platform::DiscoveredBoard> discovered;
    platform::BoardConfiguration legacyBoard{};
    platform::AmplifierBinding legacyBindings[2]{};
    const platform::BoardConfiguration* boardCfg = nullptr;
    MockGPIO gpio;
    gpio.speakerId = m.speakerId == UINT32_MAX ? 0 : m.speakerId;

    if (m.legacyClsa) {
        const auto* profile = platform::findPlatformProfile("CLSA0100");
        assert(profile && platform::permitsHardwareInitialization(*profile, (uint32_t(m.vendor) << 16) | m.device));
        for (size_t i = 0; i < 2; ++i) {
            core::BusEndpoint ep{core::BusTransportType::I2C, "\\_SB.I2C0", i == 0 ? m.ep0 : m.ep1};
            legacyBindings[i] = {ep, kValDeviceId, uint32_t(i), m.speakerId, i == 0 ? "left" : "right", "CLSA0100", 2};
        }
        legacyBoard = {{m.vendor, m.device, "CLSA0100"}, legacyBindings, 2, true, true, true, false};
        boardCfg = &legacyBoard;
    } else {
        core::BusEndpoint endpoints[2]{};
        for (size_t i = 0; i < 2; ++i) {
            if (m.bus == core::BusTransportType::SPI) {
                endpoints[i] = {core::BusTransportType::SPI, "\\_SB.PC00.SPI0", 0, false, uint32_t(i == 0 ? m.ep0 : m.ep1), 4000000, 0};
            } else {
                endpoints[i] = {core::BusTransportType::I2C, "\\_SB.PC00.I2C0", uint16_t(i == 0 ? m.ep0 : m.ep1)};
            }
        }
        MockProperties props;
        if (m.explicitDsd) {
            props.values["cirrus,dev-index"] = {m.ep0, m.ep1};
            props.values["cirrus,speaker-position"] = {m.ch0, m.ch1};
            const uint32_t boostVal = m.expectedBoost == l41::BoostTopology::Internal             ? 0U
                                      : m.expectedBoost == l41::BoostTopology::ExternalWithSwitch ? 1U
                                                                                                  : 2U;
            props.values["cirrus,boost-type"] = {boostVal, boostVal};
            props.values["cirrus,gpio1-func"] = {boostVal == 1U && !m.sharedSwitch ? 1U : 0U, boostVal == 1U ? 1U : 0U};
            props.values["cirrus,gpio2-func"] = {2U, 2U};
            if (m.expectedBoost == l41::BoostTopology::Internal) {
                props.values["cirrus,boost-ind-nanohenry"] = {1000U, 1000U};
                props.values["cirrus,boost-peak-milliamp"] = {m.expectedPeakMa, m.expectedPeakMa};
                props.values["cirrus,boost-cap-microfarad"] = {24U, 24U};
            }
            if (m.speakerId != UINT32_MAX) {
                props.values["spk-id-gpios"] = {1U};
            }
        }
        const char* reason = nullptr;
        const uint16_t discoveryDevice = m.firmwareDevice;
        platform::BoardDiscoveryContext dctx{{m.vendor, discoveryDevice, m.hid}, endpoints, 2, props, &gpio};
        discovered.reset(l41::resolveBoardConfiguration(dctx, cs35l41ResourceCheck, reason));
        if (!discovered) {
            fprintf(stderr, "FAIL discovery for %s (%04X:%04X): %s\n", m.label, m.vendor, m.device, reason ? reason : "null");
            fflush(stderr);
        }
        assert(discovered && discovered->configuration.count == 2);
        assert(discovered->prepareHardware(gpio));
        boardCfg = &discovered->configuration;
        assert(boardCfg->amplifiers[0].channelIndex == m.ch0);
        assert(boardCfg->amplifiers[1].channelIndex == m.ch1);
    }

    // Resolve embedded firmware asset to bind live control addresses in virtual silicon.
    const auto* res = l41::resolveFirmwareResource(m.vendor, m.firmwareDevice, m.speakerId, kRevisionB2);
    assert(res && !res->isDummy);

    // 2. Setup unique silicon UIDs + EFI calibration (test both UID match AND swapped-channel index fallback!)
    const uint64_t uidEp0 = 0x0011223344550000ULL | uint64_t(m.device);
    const uint64_t uidEp1 = 0x0011223344560000ULL | uint64_t(m.device);
    const uint16_t r0Left = 0x16A0, r0Right = 0x17B0;
    const int8_t ambLeft = 24, ambRight = 26;

    // On swapped-channel boards (ch0==1, ch1==0), test ZERO-UID index fallback so we prove
    // CS35L41Driver::applyCalibration maps amp.channel (Left=0, Right=1), NOT endpoint/I2C address!
    const bool swappedChannels = (m.ch0 == 1 && m.ch1 == 0);
    std::vector<uint8_t> calBytes = swappedChannels
                                        ? buildEfiCalibration(0, r0Left, ambLeft, 0, r0Right, ambRight)
                                        : buildEfiCalibration(uidEp1, r0Right, ambRight, uidEp0, r0Left, ambLeft);
    IORegistryEntry optionsEntry;
    OSData calDataObj;
    if (m.provideEfiCalibration) {
        calDataObj.bytes = calBytes;
        optionsEntry.properties["1f81d000-0000-0000-0000-000000000000:CirrusSmartAmpCalibrationData"] = &calDataObj;
        // Also populate canonical Cirrus EFI GUID key used by copyEFICalibrationProperty.
        optionsEntry.properties["c0466c49-003b-4c5b-999d-d1f3a60e2a89:CirrusSmartAmpCalibrationData"] = &calDataObj;
        optionsEntry.properties["CirrusSmartAmpCalibrationData"] = &calDataObj;
        fixtureOptions = &optionsEntry;
    } else {
        fixtureOptions = nullptr;
    }

    // Provide codec subsystem ID via fixtureCodecs (exercising SSID quirk for 17AA:3864 -> 17AA:386F too!)
    IOService codec;
    OSNumber codecSsid;
    codecSsid.value = (uint32_t(m.vendor) << 16) | m.device;
    codec.properties["subsystem-id"] = &codecSsid;
    fixtureCodecs = {&codec};

    // 3. Construct stereo pair of virtual CS35L41 chips & bind via real AmplifierManager
    VirtualCS35L41 chip0(uidEp0), chip1(uidEp1);
    chip0.bindFirmwareAddresses(*res);
    chip1.bindFirmwareAddresses(*res);
    if (m.sharedSwitch) {
        chip1.supplyUser = &chip0;
        chip0.supplyOwner = &chip1;
        assert(boardCfg->amplifiers[0].usesPeerSupply && !boardCfg->amplifiers[1].usesPeerSupply);
    } else {
        assert(!boardCfg->amplifiers[0].usesPeerSupply && !boardCfg->amplifiers[1].usesPeerSupply);
    }

    E2EHost host0(m.ch0 == 0 ? "left" : "right", 0);
    E2EHost host1(m.ch1 == 0 ? "left" : "right", 1);

    platform::BoardConfiguration effectiveBoard = *boardCfg;
    if (m.device != m.firmwareDevice) {
        // Exercise live codec SSID quirk translation (17AA:3864 -> 17AA:386F) in CS35L41Driver::discoverFirmware.
        effectiveBoard.useBoardFirmwareIdentity = false;
    }

    firmware::FirmwareBundle bundle0{{kValDeviceId, effectiveBoard.identity.subsystemVendor, effectiveBoard.identity.subsystemDevice,
                                      effectiveBoard.amplifiers[0].speakerId, effectiveBoard.amplifiers[0].channelIndex,
                                      effectiveBoard.amplifiers[0].tuningResource},
                                     firmware::FirmwareFormat::Deferred};
    firmware::FirmwareBundle bundle1{{kValDeviceId, effectiveBoard.identity.subsystemVendor, effectiveBoard.identity.subsystemDevice,
                                      effectiveBoard.amplifiers[1].speakerId, effectiveBoard.amplifiers[1].channelIndex,
                                      effectiveBoard.amplifiers[1].tuningResource},
                                     firmware::FirmwareFormat::Deferred};

    platform::AmplifierDriverContext ctx[2] = {
        {chip0, effectiveBoard.amplifiers[0].endpoint, effectiveBoard, effectiveBoard.identity, 0, bundle0, m.hid, nullptr, nullptr, &host0},
        {chip1, effectiveBoard.amplifiers[1].endpoint, effectiveBoard, effectiveBoard.identity, 1, bundle1, m.hid, nullptr, nullptr, &host1},
    };

    // 3a. Read-only (-cirrusro) check: ZERO writes allowed!
    {
        host0.readOnly = host1.readOnly = true;
        l41::CS35L41Driver ro0(ctx[0]), ro1(ctx[1]);
        ro0.inspect();
        ro1.inspect();
        assert(chip0.writes == 0 && chip1.writes == 0);
        assert(chip0.reads > 0 && chip1.reads > 0);
        host0.readOnly = host1.readOnly = false;
    }

    // 3b. Full stereo bringUp() with REAL WMFW + BIN + EFI calibration + HALO DSP boot
    platform::AmplifierManager manager(false);
    assert(manager.bind(registry, ctx, 2) == kIOReturnSuccess);
    assert(manager.bringUp() == kIOReturnSuccess);
    assert(manager.stage() == core::AmplifierStage::Ready);
    for (size_t i = 0; i < 2; ++i) {
        const auto rep = manager.report(i);
        assert(rep.initialized && !rep.faulted);
        assert(std::string(rep.readyVerdict) == "READY_DSP");
    }

    // Verify exact channel calibration landed on the logical Left/Right amplifier,
    // or that absent EFI calibration reports NOT_AVAILABLE without blocking DSP boot.
    auto& leftChip = (m.ch0 == 0) ? chip0 : chip1;
    auto& rightChip = (m.ch0 == 0) ? chip1 : chip0;
    if (m.provideEfiCalibration) {
        assert(leftChip.regs[leftChip.calRAddr] == r0Left);
        assert(rightChip.regs[rightChip.calRAddr] == r0Right);
        assert(leftChip.regs[leftChip.calAmbientAddr] == uint32_t(ambLeft));
        assert(rightChip.regs[rightChip.calAmbientAddr] == uint32_t(ambRight));
        assert(leftChip.regs[leftChip.calChecksumAddr] == r0Left + 1);
        assert(rightChip.regs[rightChip.calChecksumAddr] == r0Right + 1);
    } else {
        auto& leftHost = (m.ch0 == 0) ? host0 : host1;
        auto& rightHost = (m.ch0 == 0) ? host1 : host0;
        assert(leftHost.textProps["Cirrus_Calibration_Status_left"] == "NOT_AVAILABLE");
        assert(rightHost.textProps["Cirrus_Calibration_Status_right"] == "NOT_AVAILABLE");
        assert(!leftChip.writtenRegs.count(leftChip.calRAddr));
        assert(!rightChip.writtenRegs.count(rightChip.calRAddr));
    }

    // Verify distinct L/R coefficients were uploaded when the board ships distinct L/R BINs!
    if (m.distinctLR) {
        assert(!leftChip.coeffLog.empty() && !rightChip.coeffLog.empty());
        assert(leftChip.coeffLog != rightChip.coeffLog);
    }

    // Verify electrical boost topology invariants & test keys left LOCKED!
    for (auto* chip : {&chip0, &chip1}) {
        if (m.expectedBoost == l41::BoostTopology::Internal) {
            const uint32_t expectedPeakCode = (m.expectedPeakMa - 1600) / 50 + 0x10;
            assert((chip->regs[kRegBoostPeakCurrent] & 0x7F) == expectedPeakCode);
            assert(!chip->writtenRegs.count(kRegTestExternalBoostCtrl1));
        } else {
            assert(!chip->writtenRegs.count(kRegBoostCoeff));
            assert(!chip->writtenRegs.count(kRegBoostSlopeLbst));
            assert(chip->regs[kRegTestExternalBoostCtrl1] == 0x08C82222);
            assert(chip->regs[kRegTestExternalBoostCtrl2] == 9);
            assert(chip->regs[kRegTestKeyControl] == kValTestKeyLock2);
        }
        // Safe muted idle invariant
        assert((chip->regs[kRegPowerControl1] & kMaskGlobalEnable) == 0);
        assert((chip->regs[kRegPowerControl2] & kMaskActivePowerFields) == 0);
        assert(chip->regs[kRegAmplifierDigitalVolumeControl] == kValMutedDigitalVolume);
        assert(chip->regs[kRegAmplifierGainControl] == 0);
    }

    // 4. Drive real Playback::advance state machine -> validatePlayback -> startPlayback (48kHz stereo 0x0031)
    auto drivePrepare = [&](uint16_t fmt, uint32_t gen) {
        host0.format = host1.format = fmt;
        for (unsigned step = 0; step < 16; ++step) {
            fixtureTimeMs += 2;
            core::PlaybackContext pb{true, true, true, true, gen, 1, fmt, fixtureTimeMs};
            assert(manager.runtimeTick(0, pb) == kIOReturnSuccess);
            assert(manager.runtimeTick(1, pb) == kIOReturnSuccess);
            if (manager.playbackPrepared(0) && manager.playbackPrepared(1)) {
                break;
            }
        }
        assert(manager.playbackPrepared(0) && manager.playbackPrepared(1));
        core::PlaybackContext pb{true, true, true, true, gen, 1, fmt, fixtureTimeMs};
        assert(manager.validatePlayback(0, pb) && manager.validatePlayback(1, pb));
    };

    drivePrepare(0x0031, 1);
    assert(manager.startPlayback() == kIOReturnSuccess);
    assert(manager.stage() == core::AmplifierStage::Playing);
    for (auto* chip : {&chip0, &chip1}) {
        assert((chip->regs[kRegPowerControl1] & kMaskGlobalEnable) != 0);
        assert(chip->regs[kRegAmplifierDigitalVolumeControl] == kPlaybackDigitalVolume);
        assert(chip->regs[kRegAmplifierGainControl] != 0);
        if (m.expectedBoost != l41::BoostTopology::Internal) {
            assert(chip->regs[kRegTestKeyControl] == kValTestKeyLock2);
        }
    }

    // Clean stopPlayback() -> verified safe muted idle
    assert(manager.stopPlayback() == kIOReturnSuccess);
    assert(manager.stage() == core::AmplifierStage::Ready);
    for (auto* chip : {&chip0, &chip1}) {
        assert((chip->regs[kRegPowerControl1] & kMaskGlobalEnable) == 0);
        assert(chip->regs[kRegAmplifierDigitalVolumeControl] == kValMutedDigitalVolume);
        assert(chip->regs[kRegAmplifierGainControl] == 0);
    }

    // 5. Headphone plug mid-startPlayback(): member 0 starts, member 1 cancels cleanly ->
    //    AmplifierGroup MUST roll back member 0 to muted Ready without latching Faulted,
    //    and runtime cancelPlayback(1) MUST drive member 1 cleanly back to GLOBAL_EN=0!
    drivePrepare(0x0031, 2);
    host1.routeValid = false; // Simulate headphone plugged after member 0 unmutes
    assert(manager.startPlayback() == kIOReturnNotReady);
    assert(manager.stage() == core::AmplifierStage::Ready);
    assert(!manager.report(0).faulted && !manager.report(1).faulted);
    assert(chip0.regs[kRegAmplifierDigitalVolumeControl] == kValMutedDigitalVolume);
    assert((chip0.regs[kRegPowerControl1] & kMaskGlobalEnable) == 0);
    assert(manager.cancelPlayback(1) == kIOReturnSuccess);
    for (unsigned step = 0; step < 16 && manager.playbackPending(1); ++step) {
        fixtureTimeMs += 2;
        core::PlaybackContext cancelPb{false, true, false, false, 2, 1, 0x0031, fixtureTimeMs};
        assert(manager.runtimeTick(1, cancelPb) == kIOReturnSuccess);
    }
    assert(!manager.playbackPending(1) && !manager.report(1).faulted);
    assert(chip1.regs[kRegAmplifierDigitalVolumeControl] == kValMutedDigitalVolume);
    assert((chip1.regs[kRegPowerControl1] & kMaskGlobalEnable) == 0);
    host1.routeValid = true;
    // Replugging speakers must work cleanly on 4-ch HDA format 0x0033!
    drivePrepare(0x0033, 3);
    assert(manager.startPlayback() == kIOReturnSuccess);
    assert(manager.stage() == core::AmplifierStage::Playing);
    assert(manager.stopPlayback() == kIOReturnSuccess);

    // A prepared amplifier waits for the other one, also when the monitor runs late.
    host0.format = host1.format = 0x0031;
    chip1.regs[kRegIrq1RawStatus3] = 0;
    for (unsigned step = 0; step < 16 && !manager.playbackPrepared(0); ++step) {
        const core::PlaybackContext waiting{true, true, true, true, 6, 1, 0x0031, ++fixtureTimeMs};
        assert(manager.runtimeTick(0, waiting) == kIOReturnSuccess && manager.runtimeTick(1, waiting) == kIOReturnSuccess);
    }
    assert(manager.playbackPrepared(0) && !manager.playbackPrepared(1));
    chip1.regs[kRegIrq1RawStatus3] = kMaskPllLock;
    fixtureTimeMs += 200;
    drivePrepare(0x0031, 6);
    assert(manager.startPlayback() == kIOReturnSuccess);
    assert(manager.stopPlayback() == kIOReturnSuccess);

    // One amplifier loses its clock for a moment while the other one plays: both start again together.
    drivePrepare(0x0031, 6);
    assert(manager.startPlayback() == kIOReturnSuccess);
    chip1.regs[kRegIrq1RawStatus3] = 0;
    bool restarted = false;
    for (unsigned step = 0; step < 200 && !restarted; ++step) {
        fixtureTimeMs += 2;
        if (step == 4) {
            chip1.regs[kRegIrq1RawStatus3] = kMaskPllLock;
        }
        const core::PlaybackContext playing{true, true, true, true, 6, 1, 0x0031, fixtureTimeMs};
        assert(manager.runtimeTick(0, playing) == kIOReturnSuccess && manager.runtimeTick(1, playing) == kIOReturnSuccess);
        manager.refreshPlaybackState();
        if (manager.playbackSplit()) {
            assert(manager.cancelPlayback(0) == kIOReturnSuccess && manager.cancelPlayback(1) == kIOReturnSuccess);
        } else if (manager.stage() == core::AmplifierStage::Ready && manager.playbackPrepared(0) && manager.playbackPrepared(1)) {
            assert(manager.startPlayback() == kIOReturnSuccess);
            restarted = true;
        }
        manager.refreshPlaybackState();
    }
    assert(restarted && chip0.powered() && chip1.powered() && !manager.playbackFaulted(0) && !manager.playbackFaulted(1));
    assert(manager.stopPlayback() == kIOReturnSuccess);

    // 5b. The stream ends while the user of a shared switch is slow to power down: the switch opens after it.
    if (m.sharedSwitch) {
        drivePrepare(0x0031, 7);
        assert(manager.startPlayback() == kIOReturnSuccess);
        chip0.regs[kRegIrq1Status1] = 0;
        chip0.holdPowerDown = true;
        const unsigned openings = chip1.switchOpenings;
        for (unsigned step = 0; step < 24; ++step) {
            fixtureTimeMs += 2;
            if (step == 8) {
                assert(chip1.switchClosed() && !chip1.powered() && manager.playbackPending(1));
                chip0.holdPowerDown = false;
                chip0.regs[kRegIrq1Status1] |= kMaskIrqPdnDone;
            }
            const core::PlaybackContext ended{false, true, true, false, 7, 1, 0x0031, fixtureTimeMs};
            assert(manager.runtimeTick(1, ended) == kIOReturnSuccess);
            assert(manager.runtimeTick(0, ended) == kIOReturnSuccess);
        }
        manager.refreshPlaybackState();
        assert(manager.stage() == core::AmplifierStage::Ready);
        assert(!manager.playbackPending(0) && !manager.playbackPending(1));
        assert(!manager.report(0).faulted && !manager.report(1).faulted);
        assert(!chip1.switchClosed() && chip1.switchOpenings == openings + 1);
        // The user must not start on its own while the switch is open.
        const unsigned idleWrites = chip0.writes;
        for (unsigned step = 0; step < 4; ++step) {
            fixtureTimeMs += 2;
            const core::PlaybackContext early{true, true, true, true, 8, 1, 0x0031, fixtureTimeMs};
            assert(manager.runtimeTick(0, early) == kIOReturnSuccess);
        }
        assert(chip0.writes == idleWrites && !manager.playbackPending(0));

        // The route changes while the user is being unmuted.
        drivePrepare(0x0031, 9);
        host0.routeValid = false;
        assert(manager.startPlayback() == kIOReturnNotReady);
        assert(manager.cancelPlayback(0) == kIOReturnSuccess && manager.cancelPlayback(1) == kIOReturnSuccess);
        for (unsigned step = 0; step < 16 && (manager.playbackPending(0) || manager.playbackPending(1)); ++step) {
            fixtureTimeMs += 2;
            const core::PlaybackContext cancelled{false, true, false, false, 9, 1, 0x0031, fixtureTimeMs};
            assert(manager.runtimeTick(0, cancelled) == kIOReturnSuccess);
            assert(manager.runtimeTick(1, cancelled) == kIOReturnSuccess);
        }
        host0.routeValid = true;
        assert(!chip0.powered() && !chip1.powered() && !chip1.switchClosed());

        // A blocking stop while the user is prepared again but does not play yet.
        drivePrepare(0x0031, 10);
        assert(manager.startPlayback() == kIOReturnSuccess);
        assert(manager.cancelPlayback(0) == kIOReturnSuccess);
        for (unsigned step = 0; step < 16 && !manager.playbackPrepared(0); ++step) {
            fixtureTimeMs += 2;
            const core::PlaybackContext playing{true, true, true, true, 10, 1, 0x0031, fixtureTimeMs};
            assert(manager.runtimeTick(0, playing) == kIOReturnSuccess);
        }
        manager.refreshPlaybackState();
        assert(manager.playbackPrepared(0) && chip0.powered() && chip1.switchClosed());
        assert(manager.stopPlayback() == kIOReturnSuccess);
        assert(!chip0.powered() && !chip1.powered() && !chip1.switchClosed());
        assert(!manager.report(0).faulted && !manager.report(1).faulted);
    }

    // 6. Normal suspend / resume + playback again
    assert(manager.suspend() == kIOReturnSuccess);
    assert(manager.stage() == core::AmplifierStage::Suspended);
    assert(manager.resume() == kIOReturnSuccess);
    assert(manager.stage() == core::AmplifierStage::Ready);
    drivePrepare(0x0031, 4);
    assert(manager.startPlayback() == kIOReturnSuccess);
    assert(manager.stopPlayback() == kIOReturnSuccess);

    // 7. SPI machines: the controller is off at suspend, powerLost() runs, and wake brings the amplifier up again (#25)
    if (m.bus == core::BusTransportType::SPI) {
        chip0.offline = chip1.offline = true;
        manager.powerLost();
        assert(manager.unbind() == kIOReturnSuccess);
        // Simulate wake: SPI back online, hardware reset pulse restores silicon
        chip0.offline = chip1.offline = false;
        chip0.resetSilicon();
        chip1.resetSilicon();
        assert(manager.bind(registry, ctx, 2) == kIOReturnSuccess);
        assert(manager.bringUp() == kIOReturnSuccess);
        assert(manager.stage() == core::AmplifierStage::Ready);
        drivePrepare(0x0031, 5);
        assert(manager.startPlayback() == kIOReturnSuccess);
        assert(manager.stopPlayback() == kIOReturnSuccess);
    }

    // 8. Protection fault injection (speaker short circuit on right channel) -> playback blocked, fault latched!
    rightChip.regs[kRegIrq1Status1] = 0x80000000U;
    fixtureTimeMs += 2;
    core::PlaybackContext faultPb{true, true, true, true, 6, 1, 0x0031, fixtureTimeMs};
    (void)manager.runtimeTick(0, faultPb);
    (void)manager.runtimeTick(1, faultPb);
    assert(manager.playbackFaulted(m.ch0 == 1 ? 0 : 1));
    assert(leftChip.regs[kRegAmplifierDigitalVolumeControl] == kValMutedDigitalVolume);
    assert(rightChip.regs[kRegAmplifierDigitalVolumeControl] == kValMutedDigitalVolume);

    assert(manager.unbind() == kIOReturnSuccess);
    fixtureCodecs.clear();
    fixtureOptions = nullptr;
    assert(fixtureLiveAllocations == 0);
    printf("PASS CS35L41 E2E: %s (%04X:%04X %s spkid=%s cal=%s)\n", m.label, m.vendor, m.device,
           m.bus == core::BusTransportType::SPI ? "SPI" : "I2C",
           m.speakerId == UINT32_MAX ? "generic" : (m.speakerId == 0 ? "0" : "1"),
           m.provideEfiCalibration ? "efi" : "none");
    fflush(stdout);
}

struct CS35L56Machine {
    const char* label;
    uint16_t vendor;
    uint16_t device;
    core::BusTransportType bus;
    uint16_t ep0;
    uint16_t ep1;
    uint16_t ignoredAddr;
};

static void runCS35L56Machine(const CS35L56Machine& m, const platform::AmplifierDriverRegistry& registry) {
    using namespace l56::registers;

    // 1. Real CS35L56BoardDiscovery
    core::BusEndpoint endpoints[3]{};
    size_t epCount = 2;
    if (m.bus == core::BusTransportType::SPI) {
        endpoints[0] = {core::BusTransportType::SPI, "\\_SB.PC00.SPI0", 0, false, m.ep0, 4000000, 0};
        endpoints[1] = {core::BusTransportType::SPI, "\\_SB.PC00.SPI0", 0, false, m.ep1, 4000000, 0};
    } else {
        endpoints[0] = {core::BusTransportType::I2C, "\\_SB.PC00.I2C0", m.ep0};
        endpoints[1] = {core::BusTransportType::I2C, "\\_SB.PC00.I2C0", m.ep1};
        if (m.ignoredAddr) {
            endpoints[2] = {core::BusTransportType::I2C, "\\_SB.PC00.I2C0", m.ignoredAddr};
            epCount = 3;
        }
    }
    MockProperties props;
    MockGPIO gpio;
    gpio.speakerId = 0;
    if (m.bus == core::BusTransportType::SPI) {
        props.values["cirrus,dev-index"] = {0U, 1U};
        props.values["cirrus,boost-type"] = {0U, 0U};
        props.values["spk-id-gpios"] = {0U};
    }
    const char* reason = nullptr;
    platform::BoardDiscoveryContext dctx{{m.vendor, m.device, "CSC3556"}, endpoints, epCount, props, &gpio};
    std::unique_ptr<platform::DiscoveredBoard> discovered(l56::resolveBoardConfiguration(dctx, reason));
    assert(discovered && discovered->configuration.count == 2);
    const auto& boardCfg = discovered->configuration;

    const auto* res = l56::selectFirmwareResource(l56::cs35l56Firmware, l56::cs35l56FirmwareCount, m.vendor, m.device, 0);
    assert(res && !res->isDummy);

    // 2. Setup unique OTP/PTE silicon UIDs & EFI calibration
    const uint64_t uid0 = 0x0022334455660001ULL | (uint64_t(m.device) << 8);
    const uint64_t uid1 = 0x0022334455660002ULL | (uint64_t(m.device) << 8);
    const uint16_t r0Left = 0x1520, r0Right = 0x1640;
    std::vector<uint8_t> calBytes = buildEfiCalibration(uid1, r0Right, 25, uid0, r0Left, 23);
    IORegistryEntry optionsEntry;
    OSData calDataObj;
    calDataObj.bytes = calBytes;
    optionsEntry.properties["c0466c49-003b-4c5b-999d-d1f3a60e2a89:CirrusSmartAmpCalibrationData"] = &calDataObj;
    optionsEntry.properties["CirrusSmartAmpCalibrationData"] = &calDataObj;
    fixtureOptions = &optionsEntry;

    VirtualCS35L56 chip0(uid0, *res), chip1(uid1, *res);
    E2EHost host0("left", 0), host1("right", 1);

    firmware::FirmwareBundle bundle0{{kValDeviceId, boardCfg.identity.subsystemVendor, boardCfg.identity.subsystemDevice,
                                      boardCfg.amplifiers[0].speakerId, boardCfg.amplifiers[0].channelIndex,
                                      boardCfg.amplifiers[0].tuningResource},
                                     firmware::FirmwareFormat::Deferred};
    firmware::FirmwareBundle bundle1{{kValDeviceId, boardCfg.identity.subsystemVendor, boardCfg.identity.subsystemDevice,
                                      boardCfg.amplifiers[1].speakerId, boardCfg.amplifiers[1].channelIndex,
                                      boardCfg.amplifiers[1].tuningResource},
                                     firmware::FirmwareFormat::Deferred};

    platform::AmplifierDriverContext ctx[2] = {
        {chip0, boardCfg.amplifiers[0].endpoint, boardCfg, {m.vendor, m.device, "CSC3556"}, 0, bundle0, "CSC3556", nullptr, nullptr, &host0},
        {chip1, boardCfg.amplifiers[1].endpoint, boardCfg, {m.vendor, m.device, "CSC3556"}, 1, bundle1, "CSC3556", nullptr, nullptr, &host1},
    };

    // 2a. Read-only (-cirrusro) check: ZERO writes allowed!
    {
        host0.readOnly = host1.readOnly = true;
        platform::AmplifierManager roMgr(false);
        assert(roMgr.bind(registry, ctx, 2) == kIOReturnSuccess);
        assert(roMgr.bringUp() != kIOReturnSuccess);
        (void)roMgr.unbind();
        assert(!roMgr.bound() && chip0.writes == 0 && chip1.writes == 0 && chip0.uploads == 0 && chip1.uploads == 0);
        host0.readOnly = host1.readOnly = false;
    }

    // 3. Full stereo bringUp() (firmware download + streaming algorithm readback + distinct L/R BIN + EFI cal)
    platform::AmplifierManager manager(false);
    assert(manager.bind(registry, ctx, 2) == kIOReturnSuccess);
    assert(manager.bringUp() == kIOReturnSuccess);
    assert(manager.stage() == core::AmplifierStage::Ready);
    for (size_t i = 0; i < 2; ++i) {
        const auto rep = manager.report(i);
        assert(rep.initialized && !rep.faulted);
        assert(std::string(rep.readyVerdict) == "READY_DSP");
    }
    assert(!chip0.coeffLog.empty() && !chip1.coeffLog.empty() && chip0.coeffLog != chip1.coeffLog);
    assert(chip0.regs[kRegUserMute] == 1 && chip1.regs[kRegUserMute] == 1);

    // 4. Reject invalid HDA format (0x0030 = mono, 0x4011 = 44.1 kHz)
    for (uint16_t badFmt : {uint16_t(0x0030), uint16_t(0x4011)}) {
        host0.format = host1.format = badFmt;
        core::PlaybackContext badPb{true, true, true, true, 1, 1, badFmt, ++fixtureTimeMs};
        assert(manager.runtimeTick(0, badPb) == kIOReturnSuccess);
        assert(!manager.validatePlayback(0, badPb));
    }

    // 5. Valid playback start (48 kHz stereo 0x0031) -> unmuted -> clean stop
    host0.format = host1.format = 0x0031;
    core::PlaybackContext pb1{true, true, true, true, 2, 1, 0x0031, ++fixtureTimeMs};
    assert(manager.runtimeTick(0, pb1) == kIOReturnSuccess && manager.runtimeTick(1, pb1) == kIOReturnSuccess);
    assert(manager.validatePlayback(0, pb1) && manager.validatePlayback(1, pb1));
    assert(manager.startPlayback() == kIOReturnSuccess);
    assert(manager.stage() == core::AmplifierStage::Playing);
    assert(chip0.regs[kRegUserMute] == 0 && chip1.regs[kRegUserMute] == 0);
    assert(manager.stopPlayback() == kIOReturnSuccess);
    assert(chip0.regs[kRegUserMute] == 1 && chip1.regs[kRegUserMute] == 1);

    // 6. Mid-startPlayback() route cancellation: member 0 unmutes, member 1 cancels cleanly ->
    //    AmplifierGroup MUST immediately re-mute member 0 without latching Faulted!
    core::PlaybackContext pb2{true, true, true, true, 3, 1, 0x0031, ++fixtureTimeMs};
    assert(manager.runtimeTick(0, pb2) == kIOReturnSuccess && manager.runtimeTick(1, pb2) == kIOReturnSuccess);
    host1.routeValid = false;
    assert(manager.startPlayback() == kIOReturnNotReady);
    assert(manager.stage() == core::AmplifierStage::Ready);
    assert(!manager.report(0).faulted && !manager.report(1).faulted);
    assert(chip0.regs[kRegUserMute] == 1 && chip1.regs[kRegUserMute] == 1);
    host1.routeValid = true;

    // Replugging speakers must play cleanly on 4-ch HDA format 0x0033
    host0.format = host1.format = 0x0033;
    core::PlaybackContext pb3{true, true, true, true, 4, 1, 0x0033, ++fixtureTimeMs};
    assert(manager.runtimeTick(0, pb3) == kIOReturnSuccess && manager.runtimeTick(1, pb3) == kIOReturnSuccess);
    assert(manager.startPlayback() == kIOReturnSuccess);
    assert(chip0.regs[kRegUserMute] == 0 && chip1.regs[kRegUserMute] == 0);
    assert(manager.stopPlayback() == kIOReturnSuccess);

    // 7. Suspend / Resume + playback
    assert(manager.suspend() == kIOReturnSuccess);
    assert(manager.resume() == kIOReturnSuccess);
    assert(manager.stage() == core::AmplifierStage::Ready);

    // 8. Issue #25 offline SPI recovery on SPI CS35L56 (GU605MV)
    if (m.bus == core::BusTransportType::SPI) {
        chip0.offline = chip1.offline = true;
        manager.powerLost();
        assert(manager.unbind() == kIOReturnSuccess);
        chip0.offline = chip1.offline = false;
        assert(manager.bind(registry, ctx, 2) == kIOReturnSuccess);
        assert(manager.bringUp() == kIOReturnSuccess);
        assert(manager.stage() == core::AmplifierStage::Ready);
    }

    // 9. Protection fault injection on right channel -> playback blocked!
    chip1.regs[kRegIrqFault1] = 0x80000000U;
    core::PlaybackContext pbFault{true, true, true, true, 5, 1, 0x0031, ++fixtureTimeMs};
    assert(manager.runtimeTick(0, pbFault) == kIOReturnSuccess && manager.runtimeTick(1, pbFault) == kIOReturnSuccess);
    assert(manager.startPlayback() != kIOReturnSuccess);
    assert(manager.stage() == core::AmplifierStage::Faulted);
    assert(chip0.regs[kRegUserMute] == 1 && chip1.regs[kRegUserMute] == 1);

    (void)manager.unbind();
    assert(!manager.bound());
    fixtureOptions = nullptr;
    assert(fixtureLiveAllocations == 0);
    printf("PASS CS35L56 E2E: %s (%04X:%04X %s)\n", m.label, m.vendor, m.device,
           m.bus == core::BusTransportType::SPI ? "SPI" : "I2C");
    fflush(stdout);
}

static void checkRejectedBoards() {
    MockProperties props;
    MockGPIO gpio;
    const char* reason = nullptr;

    // 1. ASUS G614JV (1043:1D3F, Issues #2/#4): incomplete tuning rejected
    core::BusEndpoint spi2[2] = {
        {core::BusTransportType::SPI, "\\_SB.PC00.SPI0", 0, false, 0, 4000000, 0},
        {core::BusTransportType::SPI, "\\_SB.PC00.SPI0", 0, false, 1, 4000000, 0},
    };
    platform::BoardDiscoveryContext g614jv{{0x1043, 0x1D3F, "CSC3551"}, spi2, 2, props, &gpio};
    assert(!l41::resolveBoardConfiguration(g614jv, cs35l41ResourceCheck, reason));

    // 2. Dell quad-amp (1028:0C4D): >2 endpoints fail closed
    core::BusEndpoint i2c4[4] = {
        {core::BusTransportType::I2C, "\\_SB.I2C0", 0x40},
        {core::BusTransportType::I2C, "\\_SB.I2C0", 0x41},
        {core::BusTransportType::I2C, "\\_SB.I2C0", 0x42},
        {core::BusTransportType::I2C, "\\_SB.I2C0", 0x43},
    };
    platform::BoardDiscoveryContext dellQuad{{0x1028, 0x0C4D, "CSC3551"}, i2c4, 4, props, &gpio};
    assert(!l41::resolveBoardConfiguration(dellQuad, cs35l41ResourceCheck, reason));

    // 3. A CS35L56 board without speaker ID and dev-index in ACPI must fail closed
    core::BusEndpoint i2c2[2] = {
        {core::BusTransportType::I2C, "\\_SB.I2C0", 0x31},
        {core::BusTransportType::I2C, "\\_SB.I2C0", 0x30},
    };
    platform::BoardDiscoveryContext cat56{{0x1043, 0x1024, "CSC3556"}, i2c2, 2, props, &gpio};
    assert(!l56::resolveBoardConfiguration(cat56, reason));

    // 4. Unknown vendor/device fail closed
    platform::BoardDiscoveryContext unknown41{{0xFFFF, 0xFFFF, "CSC3551"}, spi2, 2, props, &gpio};
    assert(!l41::resolveBoardConfiguration(unknown41, cs35l41ResourceCheck, reason));
    platform::BoardDiscoveryContext unknown56{{0xFFFF, 0xFFFF, "CSC3556"}, i2c2, 2, props, &gpio};
    assert(!l56::resolveBoardConfiguration(unknown56, reason));

    printf("PASS negative/rejected boards: G614JV, Dell quad-amp, undescribed CS35L56, and unknown SSIDs fail closed\n");
}

int main() {
    platform::AmplifierDriverRegistry registry;
    assert(devices::registerDrivers(registry));

    const CS35L41Machine cs35l41Machines[] = {
        // 1. Alienware x17 R2 (Issue #12, spkid 0 & 1)
        {"Alienware x17 R2", 0x1028, 0x0B28, 0x0B28, "CSC3551", core::BusTransportType::SPI, 0, 1, 0, false, false, true,
         l41::BoostTopology::Internal, 4500, 0, 1, true},
        {"Alienware x17 R2", 0x1028, 0x0B28, 0x0B28, "CSC3551", core::BusTransportType::SPI, 0, 1, 1, false, false, true,
         l41::BoostTopology::Internal, 4500, 0, 1, true},
        // 2. ASUS ROG Flow X13 GV302 (Issue #26, empty _DSD fallback)
        {"ASUS ROG Flow X13 GV302", 0x1043, 0x1533, 0x1533, "CSC3551", core::BusTransportType::I2C, 0x40, 0x41, 0, false, true, false,
         l41::BoostTopology::Internal, 4500, 0, 1, true},
        // 3. ASUS ROG Strix G16 G614JI (Issues #5 & #25, spkid 0 & 1)
        {"ASUS ROG Strix G16 G614JI", 0x1043, 0x1C9F, 0x1C9F, "CSC3551", core::BusTransportType::SPI, 0, 1, 0, false, false, true,
         l41::BoostTopology::Internal, 4500, 0, 1, true},
        {"ASUS ROG Strix G16 G614JI", 0x1043, 0x1C9F, 0x1C9F, "CSC3551", core::BusTransportType::SPI, 0, 1, 1, false, false, true,
         l41::BoostTopology::Internal, 4500, 0, 1, true},
        // 4. ASUS ROG Strix G17 G713P (PR #22, empty _DSD fallback, spkid 0 & 1)
        {"ASUS ROG Strix G17 G713P", 0x1043, 0x1D1F, 0x1D1F, "CSC3551", core::BusTransportType::I2C, 0x40, 0x41, 0, false, true, false,
         l41::BoostTopology::Internal, 4500, 0, 1, true},
        {"ASUS ROG Strix G17 G713P", 0x1043, 0x1D1F, 0x1D1F, "CSC3551", core::BusTransportType::I2C, 0x40, 0x41, 1, false, true, false,
         l41::BoostTopology::Internal, 4500, 0, 1, true},
        // 5. ASUS Zenbook 14 UM3402Y (external switched boost, spkid 1)
        {"ASUS Zenbook 14 UM3402Y", 0x1043, 0x1683, 0x1683, "CSC3551", core::BusTransportType::I2C, 0x40, 0x41, 1, false, true, false,
         l41::BoostTopology::ExternalWithSwitch, 0, 0, 1, true},
        // 6. HP ENVY x360 15-ey0xxx (Issue #14, internal boost 4100 mA, spkid 0 & 1)
        {"HP ENVY x360 15-ey0xxx", 0x103C, 0x8A31, 0x8A31, "CSC3551", core::BusTransportType::I2C, 0x40, 0x41, 0, false, true, false,
         l41::BoostTopology::Internal, 4100, 0, 1, true},
        {"HP ENVY x360 15-ey0xxx", 0x103C, 0x8A31, 0x8A31, "CSC3551", core::BusTransportType::I2C, 0x40, 0x41, 1, false, true, false,
         l41::BoostTopology::Internal, 4100, 0, 1, true},
        // 7. HP ZBook Fury 16 G9 (Issue #3, SPI, swapped channels {1, 0})
        {"HP ZBook Fury 16 G9", 0x103C, 0x89C6, 0x89C6, "CSC3551", core::BusTransportType::SPI, 0, 1, UINT32_MAX, false, false, true,
         l41::BoostTopology::Internal, 4500, 1, 0, true},
        // 8. HP Elite x360 830 G10 (Issue #32, SPI, swapped channels, CS1 controls the boost switch of both amplifiers)
        {"HP Elite x360 830 G10", 0x103C, 0x8B43, 0x8B43, "CSC3551", core::BusTransportType::SPI, 0, 1, UINT32_MAX, false, false, true,
         l41::BoostTopology::ExternalWithSwitch, 0, 1, 0, false, true},
        // 9. Lenovo Legion 5 Pro 16ACH6H (legacy CLSA0100, SSID quirk 382B->3847, spkid 1)
        {"Lenovo Legion 5 Pro 16ACH6H", 0x17AA, 0x382B, 0x3847, "CLSA0100", core::BusTransportType::I2C, 0x40, 0x41, 1, true, false, false,
         l41::BoostTopology::ExternalWithoutSwitch, 0, 0, 1, true},
        // 10. Lenovo Legion 7 16ACHg6 (legacy CLSA0100, spkid 1)
        {"Lenovo Legion 7 16ACHg6", 0x17AA, 0x3847, 0x3847, "CLSA0100", core::BusTransportType::I2C, 0x40, 0x41, 1, true, false, false,
         l41::BoostTopology::ExternalWithoutSwitch, 0, 0, 1, true},
        // 11. Lenovo Legion 7 16IAX7 (Issue #28, external with switch)
        {"Lenovo Legion 7 16IAX7", 0x17AA, 0x386F, 0x386F, "CSC3551", core::BusTransportType::I2C, 0x40, 0x41, UINT32_MAX, false, true,
         false, l41::BoostTopology::ExternalWithSwitch, 0, 0, 1, true},
        // 12. Lenovo Legion Slim 7 Gen 7 (Issue #21: direct 3877 + SSID quirk 385C->3877)
        {"Lenovo Legion Slim 7 Gen 7", 0x17AA, 0x3877, 0x3877, "CSC3551", core::BusTransportType::I2C, 0x40, 0x41, UINT32_MAX, false, true,
         false, l41::BoostTopology::ExternalWithSwitch, 0, 0, 1, true},
        {"Lenovo Legion Slim 7 Gen 7 (SSID quirk 385C->3877)", 0x17AA, 0x385C, 0x3877, "CSC3551", core::BusTransportType::I2C, 0x40, 0x41,
         UINT32_MAX, false, true, false, l41::BoostTopology::ExternalWithSwitch, 0, 0, 1, true},
        // Laptops that nobody has tested: wiring from the Linux table, firmware from the catalog
        {"ASUS CSC3551 (external boost over SPI)", 0x1043, 0x1F62, 0x1F62, "CSC3551", core::BusTransportType::SPI, 0, 1, 1, false, false,
         true, l41::BoostTopology::ExternalWithSwitch, 0, 0, 1, false},
        {"HP Envy x360 15-fh0xxx", 0x103C, 0x8BE5, 0x8BE5, "CSC3551", core::BusTransportType::I2C, 0x40, 0x41, 1, false, true, false,
         l41::BoostTopology::Internal, 4100, 0, 1, false},
        {"HP Envy 16", 0x103C, 0x8C66, 0x8C66, "CSC3551", core::BusTransportType::I2C, 0x40, 0x41, 0, false, true, false,
         l41::BoostTopology::Internal, 4100, 0, 1, false},
        // 13. Lenovo ThinkBook 16P G5 IRX (Issue #24, swapped addresses 0x40=Right / 0x41=Left, spkid 1 + SSID quirk 3D3B->38F9)
        {"Lenovo ThinkBook 16P G5 IRX", 0x17AA, 0x38F9, 0x38F9, "CSC3551", core::BusTransportType::I2C, 0x40, 0x41, 1, false, true, false,
         l41::BoostTopology::ExternalWithSwitch, 0, 1, 0, true},
        {"Lenovo ThinkBook 16P G5 IRX (SSID quirk 3D3B->38F9)", 0x17AA, 0x3D3B, 0x38F9, "CSC3551", core::BusTransportType::I2C, 0x40, 0x41,
         1, false, true, false, l41::BoostTopology::ExternalWithSwitch, 0, 1, 0, true},
        // 14. Lenovo ThinkBook 16p G4 IRH (17AA:38A9, I2C 0x40/0x41, spkid 0, external boost with switch, with & without EFI calibration)
        {"Lenovo ThinkBook 16p G4 IRH (EFI calibration)", 0x17AA, 0x38A9, 0x38A9, "CSC3551", core::BusTransportType::I2C, 0x40, 0x41, 0,
         false, true, false, l41::BoostTopology::ExternalWithSwitch, 0, 0, 1, true, false, true},
        {"Lenovo ThinkBook 16p G4 IRH (no EFI calibration)", 0x17AA, 0x38A9, 0x38A9, "CSC3551", core::BusTransportType::I2C, 0x40, 0x41, 0,
         false, true, false, l41::BoostTopology::ExternalWithSwitch, 0, 0, 1, true, false, false},
    };

    for (const auto& machine : cs35l41Machines) {
        runCS35L41Machine(machine, registry);
    }

    const CS35L56Machine cs35l56Machines[] = {
        // 14. ASUS ROG Zephyrus G14 GA403UV (Issue #18)
        {"ASUS ROG Zephyrus G14 GA403UV", 0x1043, 0x1B13, core::BusTransportType::I2C, 0x31, 0x30, 0x3A},
        // 15. ASUS ROG Zephyrus G16 GU605MV (Issue #8)
        {"ASUS ROG Zephyrus G16 GU605MV", 0x1043, 0x1C63, core::BusTransportType::SPI, 0, 1, 0},
        // 16. Lenovo ThinkBook 16p G6 IAX (Issue #16)
        {"Lenovo ThinkBook 16p G6 IAX", 0x17AA, 0x391E, core::BusTransportType::I2C, 0x31, 0x30, 0x3C},
    };

    for (const auto& machine : cs35l56Machines) {
        runCS35L56Machine(machine, registry);
    }

    checkRejectedBoards();
    printf("PASS %zu CS35L41 and %zu CS35L56 variants: stereo DSP replay\n", support::arraySize(cs35l41Machines),
           support::arraySize(cs35l56Machines));
    return 0;
}
"""

capture = json.loads((ROOT / "Tests/Fixtures/gu605mv-asp-readback.json").read_text())
CPP = CPP.replace("CAPTURED_IRQ_MASK20_READBACK", hex(capture["readback"]) + "U")

with tempfile.TemporaryDirectory(prefix="cirrus-all-machines-e2e-") as directory:
    tmp = Path(directory)
    install(tmp)
    (tmp / "test.cpp").write_text(CPP, encoding="utf-8")
    compiler = "g++" if sys.platform == "win32" else "clang++"
    for flags in sanitizer_flags():
        exe = tmp / "test"
        subprocess.run(
            [
                compiler,
                "-std=c++17",
                "-O1",
                "-Wall",
                "-Wextra",
                "-Werror",
                "-Wno-misleading-indentation",
                *flags,
                "-I" + str(tmp),
                "-I" + str(ROOT / "CirrusAudioFixup"),
                str(tmp / "test.cpp"),
                str(ROOT / "CirrusAudioFixup/Devices/Amplifiers/CS35L41/CS35L41DriverFactory.cpp"),
                *map(str, driver_sources()),
                *map(str, cs35l56_sources()),
                "-o",
                str(exe),
            ],
            check=True,
        )
        subprocess.run([str(exe)], check=True)
