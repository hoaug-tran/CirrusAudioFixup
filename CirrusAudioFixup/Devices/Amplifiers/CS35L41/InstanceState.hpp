// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Core/AudioTypes.hpp"
#include "Core/BusEndpoint.hpp"
#include "Devices/Amplifiers/CS35L41/PowerConfiguration.hpp"
#include "Devices/Amplifiers/CS35L41/RuntimeState.hpp"

namespace cirrus::devices::amplifiers::cs35l41 {
    /* One amplifier as described by its board, together with its runtime state
     * @endpointLabel       Storage for a generated *name*, such as spi0
     * @name                Name used in logs and property names
     * @address             7-bit I2C address, 0xff for an SPI device
     * @registerIO          Register access, owned by the service
     * @endpointIndex       Position in the ACPI resource list
     * @gpio1Function       Pad function of GPIO1, one of the kGpio constants
     * @gpio2Function       Pad function of GPIO2, one of the kGpio constants
     * @explicitGPIOConfiguration *true* if the board data sets the function of GPIO1
     * @usesPeerSupply      *true* if another amplifier switches the speaker supply of this one
     * @firmwareSubsystemId Subsystem ID that names the firmware files, 0 if unknown
     * @firmwareSpeakerId   Speaker ID that names the firmware files, UINT32_MAX if unknown
     */
    struct InstanceState : cirrus::devices::amplifiers::cs35l41::RuntimeState {
        char endpointLabel[16]{};
        const char* name{nullptr};
        uint8_t address{0};
        cirrus::core::RegisterIO* registerIO{nullptr};
        cirrus::core::BusEndpoint endpoint{};
        uint8_t endpointIndex{0};
        cirrus::core::AmplifierModel model{cirrus::core::AmplifierModel::Unknown};
        cirrus::core::AudioChannel channel{cirrus::core::AudioChannel::Left};
        cirrus::devices::amplifiers::cs35l41::PowerConfiguration power{};
        uint8_t gpio1Function{cirrus::devices::amplifiers::cs35l41::registers::kGpioFunctionHighImpedance};
        uint8_t gpio2Function{cirrus::devices::amplifiers::cs35l41::registers::kGpio2FunctionInterruptOpenDrain};
        bool explicitGPIOConfiguration{false};
        bool usesPeerSupply{false};
        uint32_t firmwareSubsystemId{0};
        uint32_t firmwareSpeakerId{UINT32_MAX};
    };
}
