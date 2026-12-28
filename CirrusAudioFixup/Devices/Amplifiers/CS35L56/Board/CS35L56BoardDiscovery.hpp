// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Devices/Amplifiers/CS35L56/Hardware/Registers.hpp"
#include "Devices/Amplifiers/CS35L56/Resources/FirmwareData.hpp"
#include "Devices/Amplifiers/CS35L56/Resources/FirmwareResolver.hpp"
#include "Platform/Board/BoardDiscovery.hpp"

namespace cirrus::devices::amplifiers::cs35l56 {
    constexpr size_t kAmplifiersPerBoard = 2;

    // Wiring of boards whose ACPI tables lack the Cirrus device properties.
    struct BoardProperties {
        // PCI subsystem vendor ID in the upper 16 bits, device ID in the lower 16 bits.
        uint32_t subsystem;
        core::BusTransportType transport;
        uint8_t count;
        uint16_t addresses[kAmplifiersPerBoard];
        // 0 is the left and 1 the right channel, in the order of *addresses*.
        uint8_t channels[kAmplifiersPerBoard];
        // UINT32_MAX if the board has no speaker ID.
        uint32_t speakerId;
        // Index of the reset GPIO in the ACPI resources, or -1 if there is none.
        int8_t resetResource;
    };

    inline constexpr BoardProperties kBoardProperties[] = {
        {0x17aa391e, core::BusTransportType::I2C, 2, {0x31, 0x30}, {0, 1}, 0, -1},
        {0x17aa390b, core::BusTransportType::I2C, 2, {0x31, 0x30}, {0, 1}, UINT32_MAX, -1},
        {0x10431b13, core::BusTransportType::I2C, 2, {0x31, 0x30}, {0, 1}, 0, -1},
    };

    /* @return The wiring of the board, or *nullptr* if it is not in the table */
    inline const BoardProperties* boardProperties(uint16_t vendor, uint16_t device) {
        const uint32_t subsystem = (uint32_t(vendor) << 16) | device;
        for (const auto& facts : kBoardProperties) {
            if (facts.subsystem == subsystem) {
                return &facts;
            }
        }
        return nullptr;
    }

    // Owns the strings and bindings that its configuration refers to.
    class CS35L56BoardDiscovery final : public platform::DiscoveredBoard {
      public:
        platform::AmplifierBinding bindings[kAmplifiersPerBoard]{};
        char controllerPaths[kAmplifiersPerBoard][256]{};
        char hid[32]{};
        bool resetDeclared{false};
        int32_t resetResource{-1};
        ~CS35L56BoardDiscovery() override = default;

        CS35L56BoardDiscovery(const platform::BoardDiscoveryContext& context, int32_t reset)
            : resetDeclared(context.properties.contains("reset-gpios")), resetResource(reset) {
            copyString(hid, sizeof(hid), context.identity.acpiHid);
            configuration = {{context.identity.subsystemVendor, context.identity.subsystemDevice, hid},
                             bindings,
                             kAmplifiersPerBoard,
                             true,
                             true,
                             true,
                             true};
        }
        /* Binds one amplifier
         * @index    Position in *bindings*
         * @endpoint Bus endpoint; its controller path is copied
         * @channel  0 for left, 1 for right
         * @speaker  Speaker ID
         *
         * @return *true* on success, *false* if the controller path is too long
         */
        bool bind(size_t index, const core::BusEndpoint& endpoint, uint8_t channel, uint32_t speaker) {
            if (!copyString(controllerPaths[index], sizeof(controllerPaths[index]), endpoint.controllerPath)) {
                return false;
            }
            auto owned = endpoint;
            owned.controllerPath = controllerPaths[index];
            bindings[index] = {owned, registers::kValDeviceId, channel, speaker, "speaker-protection", hid};
            return true;
        }
        /* Resets both amplifiers if the board has a reset line. @return *true* on success or without a line */
        bool prepareHardware(platform::BoardDiscoveryContext::GPIOAccess& gpio) const override {
            return (!resetDeclared && resetResource < 0) || gpio.reset(resetDeclared ? "reset-gpios" : nullptr, resetResource);
        }

      private:
        static bool copyString(char* output, size_t capacity, const char* text) {
            const size_t bytes = strlen(text) + 1;
            if (bytes > capacity) {
                return false;
            }
            memcpy(output, text, bytes);
            return true;
        }
    };

    /* Binds the I2C amplifiers of a board from *kBoardProperties*. @return *true* if both addresses exist on one controller */
    inline bool bindKnownBoard(const platform::BoardDiscoveryContext& context, const BoardProperties& facts, CS35L56BoardDiscovery& board) {
        for (size_t channel = 0; channel < kAmplifiersPerBoard; ++channel) {
            const core::BusEndpoint* match = nullptr;
            for (size_t i = 0; i < context.count && !match; ++i) {
                const auto& endpoint = context.endpoints[i];
                if (endpoint.valid() && endpoint.transport == facts.transport && endpoint.i2cAddress == facts.addresses[channel] &&
                    !endpoint.tenBitAddress) {
                    match = &endpoint;
                }
            }
            if (!match || !board.bind(channel, *match, facts.channels[channel], facts.speakerId) ||
                strcmp(board.controllerPaths[0], board.controllerPaths[channel])) {
                return false;
            }
        }
        return true;
    }

    /* Binds the I2C amplifiers whose addresses are listed in cirrus,dev-index, the left one first
     *
     * The _CRS can also hold a broadcast address, which is not an amplifier.
     *
     * @return *true* if both addresses exist on one controller
     */
    inline bool bindDescribedI2CBoard(const platform::BoardDiscoveryContext& context, const uint32_t (&addresses)[kAmplifiersPerBoard],
                                      uint32_t speaker, CS35L56BoardDiscovery& board) {
        if (addresses[0] == addresses[1] || !core::isI2CAddress(addresses[0], false) || !core::isI2CAddress(addresses[1], false)) {
            return false;
        }
        const BoardProperties described{
            0, core::BusTransportType::I2C, kAmplifiersPerBoard, {uint16_t(addresses[0]), uint16_t(addresses[1])}, {0, 1}, speaker, -1};
        return bindKnownBoard(context, described, board);
    }

    /* Binds the SPI amplifiers described by the ACPI device properties. @return *true* if the properties match the endpoints */
    inline bool bindDescribedBoard(const platform::BoardDiscoveryContext& context, const uint32_t (&indices)[kAmplifiersPerBoard],
                                   const uint32_t (&boost)[kAmplifiersPerBoard], uint32_t speaker, CS35L56BoardDiscovery& board) {
        bool used[kAmplifiersPerBoard]{};
        for (size_t i = 0; i < kAmplifiersPerBoard; ++i) {
            const auto& endpoint = context.endpoints[i];
            const auto cs = endpoint.spiChipSelect;
            const size_t property = indices[0] == cs ? 0 : indices[1] == cs ? 1 : kAmplifiersPerBoard;
            if (!endpoint.valid() || endpoint.transport != core::BusTransportType::SPI || cs >= kAmplifiersPerBoard || used[cs] ||
                property == kAmplifiersPerBoard || boost[property] || indices[0] == indices[1] ||
                strcmp(endpoint.controllerPath, context.endpoints[0].controllerPath)) {
                return false;
            }
            used[cs] = true;
            // The position in cirrus,dev-index selects the channel, the left one first.
            if (!board.bind(i, endpoint, uint8_t(property), speaker)) {
                return false;
            }
        }
        return true;
    }

    /* Finds the wiring and speaker identity of a CS35L56 board
     * @context Board identity, bus endpoints, ACPI properties and GPIO access
     * @reason  Receives a status string for the registry, on success as well
     *
     * Boards in *kBoardProperties* use that table. All others must describe two amplifiers in ACPI.
     * SPI boards also need their speaker ID GPIOs there. An I2C board without them has no speaker ID.
     *
     * @return The board, or *nullptr* if it is incomplete, inconsistent or has no firmware. The caller owns it.
     */
    inline platform::DiscoveredBoard* resolveBoardConfiguration(const platform::BoardDiscoveryContext& context, const char*& reason) {
        reason = "CS35L56_PROPERTIES_INCOMPLETE";
        if (!context.identity.acpiHid || strcmp(context.identity.acpiHid, "CSC3556") || !context.endpoints ||
            context.count < kAmplifiersPerBoard) {
            return nullptr;
        }

        const auto* facts = boardProperties(context.identity.subsystemVendor, context.identity.subsystemDevice);
        uint32_t indices[kAmplifiersPerBoard]{}, boost[kAmplifiersPerBoard]{};
        uint32_t speaker = 0;
        const bool i2c = context.endpoints[0].transport == core::BusTransportType::I2C;
        const bool hasSpeaker = context.properties.contains("spk-id-gpios");
        if (facts) {
            if (facts->transport != core::BusTransportType::I2C || facts->count != kAmplifiersPerBoard) {
                reason = "CS35L56_BOARD_TOPOLOGY_UNIMPLEMENTED";
                return nullptr;
            }
            speaker = facts->speakerId;
        } else {
            if ((!i2c && (context.count != kAmplifiersPerBoard || !hasSpeaker ||
                          !context.properties.array("cirrus,boost-type", boost, kAmplifiersPerBoard))) ||
                !context.gpio || !context.properties.array("cirrus,dev-index", indices, kAmplifiersPerBoard)) {
                return nullptr;
            }
            if (!hasSpeaker) {
                speaker = UINT32_MAX;
            }
            for (size_t i = 0; hasSpeaker && i < kAmplifiersPerBoard; ++i) {
                uint32_t level = 0;
                if (!context.gpio->read("spk-id-gpios", i, level) || level > 1 || (i && level != speaker)) {
                    reason = "CS35L56_SPEAKER_ID_UNAVAILABLE_OR_INCONSISTENT";
                    return nullptr;
                }
                speaker = level;
            }
        }

        // The revision is not known yet. It is checked when the firmware is loaded.
        const auto* resource =
            resolveFirmwareResource(context.identity.subsystemVendor, context.identity.subsystemDevice, speaker, registers::kRevisionB0);
        if (!resource || resource->isDummy) {
            reason = "CS35L56_SPEAKER_TUNING_UNAVAILABLE";
            return nullptr;
        }
        auto* result = new CS35L56BoardDiscovery(context, facts ? facts->resetResource : -1);
        if (!result) {
            reason = "CS35L56_CONFIGURATION_ALLOCATION_FAILED";
            return nullptr;
        }
        const bool bound = facts ? bindKnownBoard(context, *facts, *result)
                           : i2c ? bindDescribedI2CBoard(context, indices, speaker, *result)
                                 : bindDescribedBoard(context, indices, boost, speaker, *result);
        if (!bound) {
            delete result;
            reason = "CS35L56_ENDPOINT_PROPERTIES_MISMATCH";
            return nullptr;
        }
        if (!result->configuration.permits(context.identity)) {
            delete result;
            reason = "CS35L56_CONFIGURATION_REJECTED";
            return nullptr;
        }
        reason = "CS35L56_ACPI_PROPERTIES_RESOLVED";
        return result;
    }
}
