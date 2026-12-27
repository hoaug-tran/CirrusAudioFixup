// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Core/BusEndpoint.hpp"
namespace cirrus::platform {
    // Digits of an ACPI _SUB string.
    inline constexpr size_t kSubsystemIdDigits = 8;

    /* Reads the subsystem ID from a _SUB string such as 17AA3847
     * @output Receives the ID, vendor in the high and device in the low 16 bits
     *
     * @return *true* on success, *false* if the string is not a valid ID
     */
    inline bool parseACPISubsystemId(const char* text, uint32_t& output) {
        if (!text || strlen(text) != kSubsystemIdDigits) {
            return false;
        }
        uint32_t value = 0;
        for (size_t i = 0; i < kSubsystemIdDigits; ++i) {
            const char c = text[i];
            unsigned digit = c >= '0' && c <= '9'   ? unsigned(c - '0')
                             : c >= 'A' && c <= 'F' ? unsigned(c - 'A' + 10)
                             : c >= 'a' && c <= 'f' ? unsigned(c - 'a' + 10)
                                                    : 16;
            if (digit > 15) {
                return false;
            }
            value = (value << 4) | digit;
        }
        if (!(value >> 16) || !(value & 0xffff) || value == 0xffffffffU) {
            return false;
        }
        output = value;
        return true;
    }
    /* PCI or ACPI subsystem ID of a machine and the _HID of its amplifier device */
    struct BoardIdentity {
        uint16_t subsystemVendor{0};
        uint16_t subsystemDevice{0};
        const char* acpiHid{nullptr};
    };
    /* Splits a subsystem ID, vendor in the high and device in the low 16 bits. *acpiHid* is borrowed. */
    inline BoardIdentity makeBoardIdentity(uint32_t subsystemId, const char* acpiHid) {
        return {uint16_t(subsystemId >> 16), uint16_t(subsystemId), acpiHid};
    }
    /* One amplifier of a board
     * @siliconId Expected value of the device ID register
     * @channelIndex Speaker channel, *0* is left and *1* is right
     * @speakerId Speaker variant that selects the tuning, *UINT32_MAX* if it is not known
     * @tuningResource Name of the tuning
     * @acpiHid _HID of this amplifier, *nullptr* to use the one of the board
     * @interruptGpio Amplifier GPIO that signals faults, *0* if there is none
     * @driverConfiguration Settings that only the driver of the amplifier understands
     * @driverConfigurationSize Size of *driverConfiguration* in bytes
     * @driverConfigurationKind Name of its type, checked by the driver
     * @usesPeerSupply *true* if another amplifier of the board switches the speaker supply of this one
     */
    struct AmplifierBinding {
        core::BusEndpoint endpoint{};
        uint32_t siliconId{0};
        uint32_t channelIndex{0};
        uint32_t speakerId{UINT32_MAX};
        const char* tuningResource{nullptr};
        const char* acpiHid{nullptr};
        uint8_t interruptGpio{0};
        const void* driverConfiguration{nullptr};
        size_t driverConfigurationSize{0};
        const char* driverConfigurationKind{nullptr};
        bool usesPeerSupply{false};
    };

    /* Amplifiers of one board
     * @wiringVerified *true* if the bus, reset and interrupt wiring is known
     * @powerVerified *true* if the boost settings are known
     * @tuningVerified *true* if there is a tuning for the speakers
     * @useBoardFirmwareIdentity *true* to select the firmware by *identity* instead of the codec subsystem ID
     */
    struct BoardConfiguration {
        static constexpr size_t kMaxAmplifiers = 16;

        BoardIdentity identity{};
        const AmplifierBinding* amplifiers{nullptr};
        size_t count{0};
        bool wiringVerified{false};
        bool powerVerified{false};
        bool tuningVerified{false};
        bool useBoardFirmwareIdentity{false};
        /* @return *true* if everything is verified and this configuration is for the machine *actual* */
        bool permits(const BoardIdentity& actual) const {
            if (!wiringVerified || !powerVerified || !tuningVerified || !identity.subsystemVendor || !identity.subsystemDevice ||
                identity.subsystemVendor != actual.subsystemVendor || identity.subsystemDevice != actual.subsystemDevice ||
                (identity.acpiHid && (!*identity.acpiHid || !actual.acpiHid || strcmp(identity.acpiHid, actual.acpiHid))) || !amplifiers ||
                !count || count > kMaxAmplifiers) {
                return false;
            }
            for (size_t i = 0; i < count; ++i) {
                const auto& a = amplifiers[i];
                if (!a.endpoint.valid() || !a.siliconId || !a.tuningResource || !*a.tuningResource || (a.acpiHid && !*a.acpiHid) ||
                    (!identity.acpiHid && !a.acpiHid)) {
                    return false;
                }
                for (size_t j = 0; j < i; ++j) {
                    if (a.endpoint.sameDevice(amplifiers[j].endpoint)) {
                        return false;
                    }
                }
            }
            return true;
        }
    };
}
