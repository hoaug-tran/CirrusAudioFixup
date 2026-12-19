// CS35L41 power topology, separate from bus and subsystem identity.
// Boost coefficients/register facts follow Cirrus Logic's cs35l41-lib.c and
// cs35l41.h in Linux v6.12 (Copyright 2017-2021 Cirrus Logic, Inc.).
#pragma once
#include "Core/RegisterIO.hpp"
#include "Devices/Amplifiers/CS35L41/Hardware/Registers.hpp"
#include <string.h>

namespace cirrus::devices::amplifiers::cs35l41 {
    enum class BoostTopology : uint8_t { ExternalWithoutSwitch, Internal, ExternalWithSwitch };
    struct PowerConfiguration {
        BoostTopology topology{BoostTopology::ExternalWithoutSwitch};
        uint32_t inductorNanohenry{0}, peakMilliamp{0}, capacitorMicrofarad{0};
        bool internal() const { return topology == BoostTopology::Internal; }
        bool switched() const { return topology == BoostTopology::ExternalWithSwitch; }
        uint32_t dspSupplyMonitorSource() const { return internal() ? 0x28U : 0x29U; }
        uint32_t activePower(bool dsp) const {
            return (dsp ? (registers::kMaskVmonImonEnable | registers::kMaskAmpEnable) : registers::kMaskAmpEnable) |
                   (internal() ? 0x20U : 0U);
        }
        bool valid() const {
            if (topology == BoostTopology::ExternalWithoutSwitch || switched()) {
                return !inductorNanohenry && !peakMilliamp && !capacitorMicrofarad;
            }
            return internal() &&
                   (inductorNanohenry == 1000 || inductorNanohenry == 1200 || inductorNanohenry == 1500 || inductorNanohenry == 2200) &&
                   peakMilliamp >= 1600 && peakMilliamp <= 4500 && capacitorMicrofarad;
        }
        // Linux safe_to_reset: disconnect VSPK before any silicon reset.
        bool safeReset(core::RegisterIO& io, void (*delayMs)(uint32_t)) const {
            using namespace registers;
            if (!switched()) {
                return true;
            }
            if (!delayMs) {
                return false;
            }
            bool ok = io.write(kRegGpio1Control1, 1) && io.write(kRegTestKeyControl, kValTestKeyUnlock1) &&
                      io.write(kRegTestKeyControl, kValTestKeyUnlock2) && io.write(kRegSwitchedBoostReset, 0xC0);
            if (ok) {
                delayMs(6);
                ok = io.write(kRegSwitchedBoostReset, 0) && io.write(kRegTestExternalBoostCtrl1, 0x00C82222) &&
                     io.write(kRegTestExternalBoostCtrl2, 0);
            }
            const bool first = io.write(kRegTestKeyControl, kValTestKeyLock1);
            const bool second = io.write(kRegTestKeyControl, kValTestKeyLock2);
            return ok && first && second;
        }
        bool configure(core::RegisterIO& io) const {
            using namespace registers;
            if (!valid()) {
                return false;
            }
            if (switched()) {
                uint32_t globalPower = 0;
                if (!io.read(kRegPowerControl1, &globalPower) || (globalPower & kMaskGlobalEnable)) {
                    return false;
                }
                bool ok = io.write(kRegGpio1Control1, 1) && io.write(kRegTestKeyControl, kValTestKeyUnlock1) &&
                          io.write(kRegTestKeyControl, kValTestKeyUnlock2) && io.write(kRegTestExternalBoostCtrl3, 0x00585941) &&
                          io.write(kRegTestExternalBoostCtrl1, 0x08C82222) && io.write(kRegTestExternalBoostCtrl2, 9);
                const bool first = io.write(kRegTestKeyControl, kValTestKeyLock1);
                const bool second = io.write(kRegTestKeyControl, kValTestKeyLock2);
                return ok && first && second && io.updateBits(kRegPowerControl2, kMaskBoostEnable, 0);
            }
            if (!internal()) {
                return true;
            }
            uint32_t globalPower = 0;
            if (!io.read(kRegPowerControl1, &globalPower) || (globalPower & kMaskGlobalEnable)) {
                return false;
            }
            const unsigned inductor = inductorNanohenry == 1000 ? 0 : inductorNanohenry == 1200 ? 1 : inductorNanohenry == 1500 ? 2 : 3;
            const unsigned capacitor = capacitorMicrofarad < 20     ? 0
                                       : capacitorMicrofarad <= 50  ? 1
                                       : capacitorMicrofarad <= 100 ? 2
                                       : capacitorMicrofarad <= 200 ? 3
                                                                    : 4;
            static constexpr uint8_t k1[][5] = {{0x24, 0x32, 0x32, 0x4f, 0x57},
                                                {0x24, 0x32, 0x32, 0x4f, 0x57},
                                                {0x40, 0x32, 0x32, 0x4f, 0x57},
                                                {0x40, 0x32, 0x32, 0x4f, 0x57}};
            static constexpr uint8_t k2[][5] = {{0x24, 0x49, 0x66, 0xa3, 0xea},
                                                {0x24, 0x49, 0x66, 0xa3, 0xea},
                                                {0x48, 0x49, 0x66, 0xa3, 0xea},
                                                {0x48, 0x49, 0x66, 0xa3, 0xea}};
            static constexpr uint8_t slope[] = {0x75, 0x6b, 0x3b, 0x28};
            const uint32_t coefficients = uint32_t(k1[inductor][capacitor]) | uint32_t(k2[inductor][capacitor]) << 8;
            const uint32_t slopeValue = uint32_t(slope[inductor]) << 8 | inductor;
            const uint32_t peak = (peakMilliamp - 1600) / 50 + 0x10;
            if (!io.updateBits(kRegBoostCoeff, 0xffff, coefficients) || !io.updateBits(kRegBoostSlopeLbst, 0xff03, slopeValue) ||
                !io.updateBits(kRegBoostPeakCurrent, 0x7f, peak)) {
                return false;
            }
            uint32_t actual = 0;
            return io.read(kRegBoostCoeff, &actual) && (actual & 0xffff) == coefficients && io.read(kRegBoostSlopeLbst, &actual) &&
                   (actual & 0xff03) == slopeValue && io.read(kRegBoostPeakCurrent, &actual) && (actual & 0x7f) == peak;
        }
    };
    inline constexpr PowerConfiguration kLegacyPowerConfiguration{};
    inline constexpr const char* kPowerConfigurationKind = "cs35l41-power-v1";
    inline const PowerConfiguration* powerConfiguration(const void* data, size_t size, const char* kind) {
        if (!data && !size && !kind) {
            return &kLegacyPowerConfiguration;
        }
        if (!data || size != sizeof(PowerConfiguration) || !kind || strcmp(kind, kPowerConfigurationKind)) {
            return nullptr;
        }
        const auto* configuration = static_cast<const PowerConfiguration*>(data);
        return configuration->valid() ? configuration : nullptr;
    }
}
