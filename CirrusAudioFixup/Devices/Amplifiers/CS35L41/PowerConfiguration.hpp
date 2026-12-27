// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2017-2021 Cirrus Logic, Inc.
//
// Boost converter setup. Coefficients and register values come from Cirrus Logic's
// cs35l41-lib.c and cs35l41.h in Linux v6.12.
#pragma once
#include "Core/RegisterIO.hpp"
#include "Devices/Amplifiers/CS35L41/Hardware/Registers.hpp"
#include "Support/BitUtils.hpp"
#include <string.h>

namespace cirrus::devices::amplifiers::cs35l41 {
    constexpr uint32_t kSwitchedBoostResetMs = 6;
    constexpr uint32_t kMinimumBoostPeakMilliamp = 1600;
    constexpr uint32_t kMaximumBoostPeakMilliamp = 4500;
    constexpr uint32_t kBoostPeakStepMilliamp = 50;
    constexpr uint32_t kBoostPeakCodeBase = 0x10;
    // Supported inductors in nH. The position is the value of the inductor field.
    inline constexpr uint32_t kBoostInductors[] = {1000, 1200, 1500, 2200};
    // Largest output capacitance in uF of each coefficient column. The last column has no limit.
    inline constexpr uint32_t kBoostCapacitorLimits[] = {19, 50, 100, 200};

    /* Source of the speaker supply VSPK. With a switch, GPIO1 connects the external converter. */
    enum class BoostTopology : uint8_t { ExternalWithoutSwitch, Internal, ExternalWithSwitch };

    /* Boost converter of one amplifier
     * @topology            Internal or external converter
     * @inductorNanohenry   Boost inductor: 1000, 1200, 1500 or 2200
     * @peakMilliamp        Peak inductor current, 1600 to 4500
     * @capacitorMicrofarad Output capacitance, not 0
     *
     * The three component values are 0 with an external converter.
     */
    struct PowerConfiguration {
        BoostTopology topology{BoostTopology::ExternalWithoutSwitch};
        uint32_t inductorNanohenry{0}, peakMilliamp{0}, capacitorMicrofarad{0};
        bool internal() const { return topology == BoostTopology::Internal; }
        bool switched() const { return topology == BoostTopology::ExternalWithSwitch; }
        uint32_t dspSupplyMonitorSource() const { return internal() ? registers::kSourceSupplyMonitor : registers::kSourceBoostMonitor; }

        /* @return The enable bits that kRegPowerControl2 must show during playback, with or without the DSP */
        uint32_t activePower(bool dsp) const {
            return (dsp ? (registers::kMaskVmonImonEnable | registers::kMaskAmpEnable) : registers::kMaskAmpEnable) |
                   (internal() ? registers::kValBoostEnable : 0U);
        }
        bool valid() const {
            if (topology == BoostTopology::ExternalWithoutSwitch || switched()) {
                return !inductorNanohenry && !peakMilliamp && !capacitorMicrofarad;
            }
            return internal() && inductorIndex() < support::arraySize(kBoostInductors) && peakMilliamp >= kMinimumBoostPeakMilliamp &&
                   peakMilliamp <= kMaximumBoostPeakMilliamp && capacitorMicrofarad;
        }

        /* Disconnects the external VSPK supply before a reset, like cs35l41_safe_reset in Linux
         * @delayMs Function that waits for the given number of milliseconds
         *
         * The test registers are locked again even if a write fails. Boards
         * without a switch need no preparation.
         *
         * @return *true* if the amplifier may be reset, *false* if a write failed
         */
        bool safeReset(core::RegisterIO& io, void (*delayMs)(uint32_t)) const {
            using namespace registers;
            if (!switched()) {
                return true;
            }
            if (!delayMs) {
                return false;
            }
            bool ok = io.write(kRegGpio1Control1, kValGpio1SwitchOff) && io.write(kRegTestKeyControl, kValTestKeyUnlock1) &&
                      io.write(kRegTestKeyControl, kValTestKeyUnlock2) && io.write(kRegSwitchedBoostReset, kValSwitchedBoostResetAssert);
            if (ok) {
                delayMs(kSwitchedBoostResetMs);
                ok = io.write(kRegSwitchedBoostReset, kValSwitchedBoostResetRelease) &&
                     io.write(kRegTestExternalBoostCtrl1, kValExternalBoostCtrl1Reset) &&
                     io.write(kRegTestExternalBoostCtrl2, kValExternalBoostCtrl2Reset);
            }
            const bool first = io.write(kRegTestKeyControl, kValTestKeyLock1);
            const bool second = io.write(kRegTestKeyControl, kValTestKeyLock2);
            return ok && first && second;
        }

        /* Programs the boost converter. The amplifier must be powered down (GLOBAL_EN clear).
         *
         * @return *true* on success, *false* if the values are not valid, the amplifier is powered or a transfer failed
         */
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
                bool ok = io.write(kRegGpio1Control1, kValGpio1SwitchOff) && io.write(kRegTestKeyControl, kValTestKeyUnlock1) &&
                          io.write(kRegTestKeyControl, kValTestKeyUnlock2) &&
                          io.write(kRegTestExternalBoostCtrl3, kValExternalBoostCtrl3Transition) &&
                          io.write(kRegTestExternalBoostCtrl1, kValExternalBoostCtrl1Safe) &&
                          io.write(kRegTestExternalBoostCtrl2, kValExternalBoostCtrl2Safe);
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
            const size_t inductor = inductorIndex();
            size_t capacitor = 0;
            while (capacitor < support::arraySize(kBoostCapacitorLimits) && capacitorMicrofarad > kBoostCapacitorLimits[capacitor]) {
                ++capacitor;
            }
            // Loop coefficients by inductor (row) and capacitor (column), and slope by inductor.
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
            const uint32_t slopeValue = uint32_t(slope[inductor]) << 8 | uint32_t(inductor);
            const uint32_t peak = (peakMilliamp - kMinimumBoostPeakMilliamp) / kBoostPeakStepMilliamp + kBoostPeakCodeBase;
            if (!io.updateBits(kRegBoostCoeff, kMaskBoostCoefficients, coefficients) ||
                !io.updateBits(kRegBoostSlopeLbst, kMaskBoostSlopeAndInductor, slopeValue) ||
                !io.updateBits(kRegBoostPeakCurrent, kMaskBoostPeakCurrent, peak)) {
                return false;
            }
            uint32_t actual = 0;
            return io.read(kRegBoostCoeff, &actual) && (actual & kMaskBoostCoefficients) == coefficients &&
                   io.read(kRegBoostSlopeLbst, &actual) && (actual & kMaskBoostSlopeAndInductor) == slopeValue &&
                   io.read(kRegBoostPeakCurrent, &actual) && (actual & kMaskBoostPeakCurrent) == peak;
        }

      private:
        size_t inductorIndex() const {
            size_t index = 0;
            while (index < support::arraySize(kBoostInductors) && kBoostInductors[index] != inductorNanohenry) {
                ++index;
            }
            return index;
        }
    };
    inline constexpr PowerConfiguration kLegacyPowerConfiguration{};
    inline constexpr const char* kPowerConfigurationKind = "cs35l41-power-v1";

    /* Reads a power configuration from the driver data of a board binding
     *
     * @return The configuration, kLegacyPowerConfiguration if there is no data, or *null* if the data is not valid
     */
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
