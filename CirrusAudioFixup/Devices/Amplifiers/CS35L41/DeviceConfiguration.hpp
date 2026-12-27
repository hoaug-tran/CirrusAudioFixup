// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Devices/Amplifiers/CS35L41/PowerConfiguration.hpp"
namespace cirrus::devices::amplifiers::cs35l41 {
    /* Wiring of one amplifier on its board
     * @power         Boost converter used by the amplifier
     * @gpio1Function GPIO1 pad function: high impedance, or GPIO to drive the VSPK switch
     * @gpio2Function GPIO2 pad function: high impedance, or the open-drain interrupt output
     */
    struct DeviceConfiguration {
        PowerConfiguration power{};
        uint8_t gpio1Function{registers::kGpioFunctionHighImpedance};
        uint8_t gpio2Function{registers::kGpio2FunctionInterruptOpenDrain};
        /* Checks the wiring as a whole
         *
         * The internal boost converter must leave GPIO1 unused. With an external one, GPIO1
         * is unused if the board has no switch or if the other amplifier controls it.
         *
         * @return *true* if the combination is supported, *false* otherwise
         */
        bool valid() const {
            using namespace registers;
            const bool switchControl = gpio1Function == kGpio1FunctionGpio;
            const bool unused = gpio1Function == kGpioFunctionHighImpedance;
            const bool gpio1Valid = unused || (switchControl && !power.internal());
            const bool gpio2Valid = gpio2Function == kGpioFunctionHighImpedance || gpio2Function == kGpio2FunctionInterruptOpenDrain;
            return power.valid() && gpio1Valid && gpio2Valid;
        }
        /* @return *true* if the switch of the external converter is controlled by another amplifier */
        bool usesPeerSupply() const { return power.switched() && gpio1Function == registers::kGpioFunctionHighImpedance; }
    };
    inline constexpr const char* kDeviceConfigurationKind = "cs35l41-device-v1";

    /* Reads the driver data of a board binding
     * @data   DeviceConfiguration, PowerConfiguration, or *null* for the default power configuration
     * @size   Size of *data* in bytes
     * @kind   kDeviceConfigurationKind, kPowerConfigurationKind, or *null* without data
     * @output Receives the configuration. It is unchanged on failure.
     *
     * @return *true* on success, *false* if kind, size or contents are not valid
     */
    inline bool decodeDeviceConfiguration(const void* data, size_t size, const char* kind, DeviceConfiguration& output) {
        if (kind && !strcmp(kind, kDeviceConfigurationKind)) {
            if (!data || size != sizeof(DeviceConfiguration)) {
                return false;
            }
            const auto& value = *static_cast<const DeviceConfiguration*>(data);
            if (!value.valid()) {
                return false;
            }
            output = value;
            return true;
        }
        const auto* power = powerConfiguration(data, size, kind);
        if (!power) {
            return false;
        }
        output = {};
        output.power = *power;
        return true;
    }
}
