// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Core/AudioTypes.hpp"
#include "Devices/Amplifiers/CS35L41/Board/BoardProperties.hpp"
#include "Devices/Amplifiers/CS35L41/DeviceConfiguration.hpp"
#include "Devices/Amplifiers/CS35L41/Hardware/Registers.hpp"
#include "Platform/Board/BoardDiscovery.hpp"
#include "Support/BitUtils.hpp"
namespace cirrus::devices::amplifiers::cs35l41 {
    /* Tells whether a tuning exists for a subsystem vendor, subsystem device and speaker ID */
    using ResourceAvailable = bool (*)(uint16_t, uint16_t, uint32_t);

    /* Board with two CS35L41 amplifiers, built from its ACPI properties
     * @resetDeclared *true* if the board has a reset-gpios property
     * @resetResource Index of the reset GPIO in the _CRS, *-1* if there is none
     */
    class CS35L41BoardDiscovery final : public platform::DiscoveredBoard {
      public:
        static constexpr size_t kCapacity = 2;
        // CS35L41_SPI_MAX_FREQ in Linux.
        static constexpr uint32_t kMaxSPIClockHz = 4000000;
        static constexpr size_t kControllerPathBytes = 256;
        platform::AmplifierBinding bindings[kCapacity]{};
        DeviceConfiguration devices[kCapacity]{};
        char controllerPaths[kCapacity][kControllerPathBytes]{};
        char hid[32]{};
        bool resetDeclared{false};
        int32_t resetResource{-1};
        ~CS35L41BoardDiscovery() override = default;
        bool prepareHardware(platform::BoardDiscoveryContext::GPIOAccess& gpio) const override {
            return (!resetDeclared && resetResource < 0) || gpio.reset(resetDeclared ? "reset-gpios" : nullptr, resetResource);
        }
    };
    /* Builds the configuration of a CS35L41 board
     * @available Checks for a matching tuning
     * @reason Receives the result code published in the I/O Registry
     *
     * On I2C boards missing properties are taken from *kBoardProperties*.
     *
     * @return The board, deleted by the caller, *nullptr* if something is missing or not supported
     */
    inline platform::DiscoveredBoard* resolveBoardConfiguration(const platform::BoardDiscoveryContext& context, ResourceAvailable available,
                                                                const char*& reason) {
        reason = "CS35L41_PROPERTIES_INCOMPLETE";
        if (!context.identity.acpiHid || !context.identity.subsystemVendor || !context.identity.subsystemDevice ||
            strlen(context.identity.acpiHid) >= sizeof(CS35L41BoardDiscovery::hid) || !context.endpoints || !context.count ||
            context.count > CS35L41BoardDiscovery::kCapacity || !available) {
            return nullptr;
        }
        constexpr size_t capacity = CS35L41BoardDiscovery::kCapacity;
        uint32_t indices[capacity]{}, channels[capacity]{}, boost[capacity]{}, gpio1[capacity]{}, gpio2[capacity]{};
        uint32_t inductor[capacity]{}, peak[capacity]{}, capacitor[capacity]{};
        const auto& properties = context.properties;
        struct RequiredArray {
            const char* name;
            uint32_t* values;
            const char* failure;
        };
        // Position of cirrus,boost-ind-nanohenry, the first of the boost values.
        constexpr size_t kFirstBoostField = 5;
        const RequiredArray required[] = {
            {"cirrus,dev-index", indices, "CS35L41_PROPERTIES_INCOMPLETE:cirrus,dev-index"},
            {"cirrus,speaker-position", channels, "CS35L41_PROPERTIES_INCOMPLETE:cirrus,speaker-position"},
            {"cirrus,boost-type", boost, "CS35L41_PROPERTIES_INCOMPLETE:cirrus,boost-type"},
            {"cirrus,gpio1-func", gpio1, "CS35L41_PROPERTIES_INCOMPLETE:cirrus,gpio1-func"},
            {"cirrus,gpio2-func", gpio2, "CS35L41_PROPERTIES_INCOMPLETE:cirrus,gpio2-func"},
            {"cirrus,boost-ind-nanohenry", inductor, "CS35L41_PROPERTIES_INCOMPLETE:cirrus,boost-ind-nanohenry"},
            {"cirrus,boost-peak-milliamp", peak, "CS35L41_PROPERTIES_INCOMPLETE:cirrus,boost-peak-milliamp"},
            {"cirrus,boost-cap-microfarad", capacitor, "CS35L41_PROPERTIES_INCOMPLETE:cirrus,boost-cap-microfarad"},
        };
        // The lower I2C address belongs to the first amplifier, whatever the order in the _CRS.
        const bool reversed = context.count == 2 && context.endpoints[1].i2cAddress < context.endpoints[0].i2cAddress;
        const auto* facts = boardProperties(context.identity.subsystemVendor, context.identity.subsystemDevice);
        if (facts && facts->count != context.count) {
            reason = "CS35L41_AMPLIFIER_COUNT_MISMATCH";
            return nullptr;
        }
        for (size_t fieldIndex = 0; fieldIndex < support::arraySize(required); ++fieldIndex) {
            const auto& field = required[fieldIndex];
            if (properties.array(field.name, field.values, context.count)) {
                continue;
            }
            bool external = true;
            for (size_t i = 0; i < context.count; ++i) {
                external = external && boost[i] != kBoostInternal;
            }
            // The boost values are not needed with an external boost converter.
            if (fieldIndex >= kFirstBoostField && external && !properties.contains(field.name)) {
                continue;
            }
            if (properties.contains(field.name) || !facts || context.endpoints[0].transport != core::BusTransportType::I2C) {
                reason = field.failure;
                return nullptr;
            }
            for (size_t i = 0; i < context.count; ++i) {
                if (context.endpoints[i].transport != core::BusTransportType::I2C) {
                    reason = field.failure;
                    return nullptr;
                }
                const uint32_t defaults[]{context.endpoints[reversed ? context.count - 1 - i : i].i2cAddress,
                                          facts->channels[i],
                                          facts->boostType(),
                                          facts->gpio1Function(),
                                          kGPIO2Interrupt,
                                          facts->inductor,
                                          facts->peak,
                                          facts->capacitor};
                field.values[i] = defaults[fieldIndex];
            }
        }
        uint32_t speakers[capacity]{};
        const bool hasSpeaker = properties.contains("cirrus,speaker-id");
        const char* speakerGPIOProperties[]{"spk-id-gpios", "speaker-id-gpios"};
        if (hasSpeaker && !properties.array("cirrus,speaker-id", speakers, context.count)) {
            reason = "CS35L41_SPEAKER_PROPERTIES_INVALID";
            return nullptr;
        }
        for (size_t i = 0; i < context.count; ++i) {
            bool speakerKnown = hasSpeaker;
            for (const auto* property : speakerGPIOProperties) {
                if (!properties.contains(property)) {
                    continue;
                }
                uint32_t observed = 0;
                if (!context.gpio || !context.gpio->read(property, i, observed)) {
                    reason = "CS35L41_SPEAKER_ID_UNREADABLE";
                    return nullptr;
                }
                if (speakerKnown && speakers[i] != observed) {
                    reason = "CS35L41_SPEAKER_ID_MISMATCH";
                    return nullptr;
                }
                speakers[i] = observed;
                speakerKnown = true;
            }
            if (!speakerKnown && facts && facts->speakerResource >= 0) {
                const int8_t resource = i && facts->secondSpeakerResource >= 0 ? facts->secondSpeakerResource : facts->speakerResource;
                if (!context.gpio || !context.gpio->readResource(uint32_t(resource), 0, false, speakers[i])) {
                    reason = context.gpio ? "CS35L41_SPEAKER_ID_UNREADABLE" : "CS35L41_SPEAKER_ID_REQUIRED";
                    return nullptr;
                }
                speakerKnown = true;
            }
            if (!speakerKnown) {
                speakers[i] = UINT32_MAX;
            }
            if (speakerKnown && speakers[i] > UINT8_MAX) {
                reason = "CS35L41_SPEAKER_PROPERTIES_INVALID";
                return nullptr;
            }
            if (!available(context.identity.subsystemVendor, context.identity.subsystemDevice, speakers[i])) {
                reason = speakerKnown ? "CS35L41_SPEAKER_TUNING_UNAVAILABLE" : "CS35L41_GENERIC_TUNING_UNAVAILABLE";
                return nullptr;
            }
        }
        auto* result = new CS35L41BoardDiscovery;
        if (!result) {
            reason = "CS35L41_CONFIGURATION_ALLOCATION_FAILED";
            return nullptr;
        }
        if (context.endpoints[0].transport == core::BusTransportType::I2C) {
            result->resetDeclared = properties.contains("reset-gpios");
            result->resetResource = facts ? facts->resetResource : -1;
        }
        memcpy(result->hid, context.identity.acpiHid, strlen(context.identity.acpiHid) + 1);
        result->configuration = {{context.identity.subsystemVendor, context.identity.subsystemDevice, result->hid},
                                 result->bindings,
                                 context.count,
                                 true,
                                 true,
                                 true,
                                 true};
        bool consumed[capacity]{};
        bool usedChannel[2]{};
        bool switchControlled = false, usesPeerSupply = false;
        for (size_t i = 0; i < context.count; ++i) {
            const auto& endpoint = context.endpoints[i];
            const uint32_t selection = endpoint.transport == core::BusTransportType::SPI ? endpoint.spiChipSelect : endpoint.i2cAddress;
            size_t index = 0;
            while (index < context.count && indices[index] != selection &&
                   (endpoint.transport != core::BusTransportType::I2C || indices[index] != i)) {
                ++index;
            }
            if (!endpoint.valid() ||
                (endpoint.transport == core::BusTransportType::SPI && endpoint.spiClockHz > CS35L41BoardDiscovery::kMaxSPIClockHz) ||
                strlen(endpoint.controllerPath) >= sizeof(result->controllerPaths[i]) || index == context.count || consumed[index] ||
                channels[index] > 1 || usedChannel[channels[index]] || gpio1[index] > UINT8_MAX || gpio2[index] > UINT8_MAX) {
                reason = "CS35L41_ENDPOINT_PROPERTIES_MISMATCH";
                delete result;
                return nullptr;
            }
            consumed[index] = true;
            usedChannel[channels[index]] = true;
            auto& device = result->devices[i];
            if (facts) {
                const uint32_t targetBoost = (!facts->internalBoost && boost[index] == kBoostExternalWithoutSwitch)
                                                 ? kBoostExternalWithoutSwitch
                                                 : facts->boostType();
                if (boost[index] != targetBoost) {
                    boost[index] = targetBoost;
                    gpio1[index] = facts->gpio1Function();
                }
                inductor[index] = facts->inductor;
                peak[index] = facts->peak;
                capacitor[index] = facts->capacitor;
            }
            if (boost[index] > kBoostExternalWithoutSwitch) {
                reason = "CS35L41_BOOST_TOPOLOGY_UNIMPLEMENTED";
                delete result;
                return nullptr;
            }
            const BoostTopology topology = boost[index] == kBoostInternal             ? BoostTopology::Internal
                                           : boost[index] == kBoostExternalWithSwitch ? BoostTopology::ExternalWithSwitch
                                                                                      : BoostTopology::ExternalWithoutSwitch;
            device.power = {topology, inductor[index], peak[index], capacitor[index]};
            device.gpio1Function = uint8_t(gpio1[index]);
            device.gpio2Function = uint8_t(gpio2[index]);
            if (!device.valid()) {
                reason = "CS35L41_ELECTRICAL_PROPERTIES_UNSUPPORTED";
                delete result;
                return nullptr;
            }
            switchControlled = switchControlled || (device.power.switched() && !device.usesPeerSupply());
            usesPeerSupply = usesPeerSupply || device.usesPeerSupply();
            memcpy(result->controllerPaths[i], endpoint.controllerPath, strlen(endpoint.controllerPath) + 1);
            auto resolved = endpoint;
            resolved.controllerPath = result->controllerPaths[i];
            result->bindings[i] = {resolved,
                                   registers::kValDeviceId,
                                   channels[index],
                                   speakers[index],
                                   "speaker-protection",
                                   result->hid,
                                   uint8_t(gpio2[index] == kGPIO2Interrupt ? 2 : 0),
                                   &device,
                                   sizeof(device),
                                   kDeviceConfigurationKind,
                                   device.usesPeerSupply()};
        }
        if (usesPeerSupply && !switchControlled) {
            reason = "CS35L41_BOOST_SWITCH_UNASSIGNED";
            delete result;
            return nullptr;
        }
        if (!result->configuration.permits(context.identity)) {
            reason = "CS35L41_CONFIGURATION_REJECTED";
            delete result;
            return nullptr;
        }
        reason = "CS35L41_ACPI_PROPERTIES_RESOLVED";
        return result;
    }
}
