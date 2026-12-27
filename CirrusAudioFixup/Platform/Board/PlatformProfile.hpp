// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Core/AudioTypes.hpp"
#include "Firmware/FirmwareBundle.hpp"
#include "Platform/Board/BoardConfiguration.hpp"
#include "Support/BitUtils.hpp"
#include "Transport/SPI/NativeSPIControllerFactory.hpp"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

class IOService;
namespace cirrus::transport {
    class I2CController;
}

namespace cirrus::platform {

    /* Amplifier of a board without ACPI properties
     * @name Name used in logs and properties
     * @address 7-bit I2C address
     */
    struct AmplifierEndpoint {
        const char* name;
        uint8_t address;
        core::AudioChannel channel;
    };

    /* Reset line that is driven through the registers of a GPIO controller
     * @controllerName Registry name of the GPIO controller
     * @registerIndex Index of the 32-bit pin register
     * @assertClearBit Bit number of the output level. The reset is active while it is cleared.
     * @outputEnableBit Bit number of the output enable
     * @minMemoryLength Smallest register window in bytes
     * @settleMs Time the reset stays active, in milliseconds
     *
     * The values belong to one board. Another board with the same controller can use
     * this pin for something else.
     */
    struct ResetControllerQuirk {
        const char* controllerName;
        uint32_t registerIndex;
        uint32_t assertClearBit;
        uint32_t outputEnableBit;
        uint32_t minMemoryLength;
        uint32_t settleMs;
    };

    /* Fault interrupt line of the amplifiers
     * @name Name used in logs and properties
     * @providerIndex Index of the interrupt source of the provider
     * @acpiNative *true* if the interrupt comes from an ACPI interrupt resource
     * @gpioPin Expected gpioPin property of the VoodooI2C device
     * @gpioIRQ Expected gpioIRQ property of the VoodooI2C device
     */
    struct InterruptWiring {
        const char* name;
        uint32_t providerIndex;
        bool acpiNative;
        uint32_t gpioPin, gpioIRQ;
    };
    static constexpr InterruptWiring kLegionProtectionIRQ = {"GPIO84_PROTECTION_WITH_POLLING_BACKUP", 0, false, 84, 3};

    // Where the subsystem ID of the board is read from.
    enum class BoardIdentitySource : uint8_t { AudioPCI, ACPI };

    /* Support for the boards with one ACPI hardware ID
     * @acpiHid _HID of the amplifier device
     * @endpoints Fixed amplifiers, *nullptr* if they are found through ACPI
     * @resetQuirk Reset line, *nullptr* if there is none or ACPI describes it
     * @allowAutomaticInitialization *false* for a profile that only identifies the hardware
     * @boardConfiguration Limits the profile to one board, *nullptr* for all boards with this ID
     * @firmwareBundles Firmware of the board, *nullptr* to use the files of the driver
     * @interruptWiring Fault interrupt, *nullptr* to only poll for faults
     * @i2cControllerFactory Creates the I2C controller, *nullptr* for the VoodooI2C adapter
     * @spiControllerFactory Creates the SPI controller, *nullptr* for the built-in drivers
     */
    struct PlatformProfile {
        const char* name;
        const char* acpiHid;
        core::AmplifierModel amplifierModel;
        const AmplifierEndpoint* endpoints;
        size_t endpointCount;
        const ResetControllerQuirk* resetQuirk;
        bool allowAutomaticInitialization;
        const BoardConfiguration* boardConfiguration{nullptr};
        const firmware::FirmwareBundle* firmwareBundles{nullptr};
        size_t firmwareBundleCount{0};
        const InterruptWiring* interruptWiring{nullptr};
        transport::I2CController* (*i2cControllerFactory)(IOService*){nullptr};
        transport::NativeSPIControllerFactory spiControllerFactory{nullptr};
        BoardIdentitySource identitySource{BoardIdentitySource::AudioPCI};
    };

    static constexpr const char* kCLSA0100 = "CLSA0100";
    // Boards with CLSA0100 whose reset, interrupt and speaker wiring is known. Read by sync_hardware_catalog.py.
    static constexpr uint32_t kVerifiedCLSA0100Subsystems[] = {0x17AA382B, 0x17AA3847};

    // I2C addresses of the CS35L41, selected by its address pins.
    static constexpr uint8_t kCs35l41FirstAddress = 0x40;
    static constexpr uint8_t kCs35l41SecondAddress = 0x41;
    static constexpr AmplifierEndpoint kCs35l41StereoEndpoints[] = {
        {"left", kCs35l41FirstAddress, core::AudioChannel::Left},
        {"right", kCs35l41SecondAddress, core::AudioChannel::Right},
    };

    // GPIO 6 of the AMD controller, see AMDGPIOInput.hpp for the bits.
    static constexpr ResetControllerQuirk kAmdAmdi0030Reset = {
        .controllerName = "AMDI0030",
        .registerIndex = 6,
        .assertClearBit = 22,
        .outputEnableBit = 23,
        .minMemoryLength = 0x400,
        .settleMs = 5,
    };

    static constexpr PlatformProfile kPlatformProfiles[] = {
        {"lenovo-clsa0100-cs35l41", kCLSA0100, core::AmplifierModel::CS35L41, kCs35l41StereoEndpoints,
         support::arraySize(kCs35l41StereoEndpoints), &kAmdAmdi0030Reset, true, nullptr, nullptr, 0, &kLegionProtectionIRQ},
        {"lenovo-clsa0101-cs35l41", "CLSA0101", core::AmplifierModel::CS35L41, kCs35l41StereoEndpoints,
         support::arraySize(kCs35l41StereoEndpoints), nullptr, false},
        {"acpi-csc3551-cs35l41", "CSC3551", core::AmplifierModel::CS35L41, kCs35l41StereoEndpoints,
         support::arraySize(kCs35l41StereoEndpoints), nullptr, false, nullptr, nullptr, 0, nullptr, nullptr, nullptr,
         BoardIdentitySource::ACPI},
        {"acpi-csc3556-cs35l56", "CSC3556", core::AmplifierModel::CS35L56, nullptr, 0, nullptr, false, nullptr, nullptr, 0, nullptr,
         nullptr, nullptr, BoardIdentitySource::ACPI},
    };

    // Used for unknown hardware. It never allows initialization.
    static constexpr PlatformProfile kSafeUnknownPlatform = {
        "unrecognized-fail-closed", nullptr, core::AmplifierModel::Unknown, nullptr, 0, nullptr, false};

    /* Finds the profile of a machine
     * @acpiHid _HID of the amplifier device
     * @subsystemId Subsystem ID, vendor in the high and device in the low 16 bits
     *
     * A profile for this board has priority over a profile for all boards with the ID.
     *
     * @return The profile, *nullptr* if the hardware ID is not known
     */
    inline const PlatformProfile* findPlatformProfileIn(const PlatformProfile* profiles, size_t count, const char* acpiHid,
                                                        uint32_t subsystemId) {
        if (!profiles || !acpiHid) {
            return nullptr;
        }
        const PlatformProfile* fallback = nullptr;
        for (size_t i = 0; i < count; ++i) {
            const auto& profile = profiles[i];
            if (!profile.acpiHid || strcmp(profile.acpiHid, acpiHid)) {
                continue;
            }
            if (profile.boardConfiguration) {
                const auto actual = makeBoardIdentity(subsystemId, acpiHid);
                if (profile.boardConfiguration->permits(actual)) {
                    return &profile;
                }
            } else if (!fallback) {
                fallback = &profile;
            }
        }
        return fallback;
    }
    inline const PlatformProfile* findPlatformProfile(const char* acpiHid, uint32_t subsystemId = 0) {
        return findPlatformProfileIn(kPlatformProfiles, support::arraySize(kPlatformProfiles), acpiHid, subsystemId);
    }

    /* Checks whether the amplifiers of a machine may be initialized
     *
     * Boards that are described by ACPI are checked after discovery instead.
     *
     * @return *true* if the wiring of this board is known, *false* otherwise
     */
    inline bool permitsHardwareInitialization(const PlatformProfile& profile, uint32_t pciSubsystemId) {
        if (profile.boardConfiguration) {
            const auto actual = makeBoardIdentity(pciSubsystemId, profile.acpiHid);
            return profile.allowAutomaticInitialization && profile.boardConfiguration->permits(actual);
        }
        if (!profile.allowAutomaticInitialization || !profile.acpiHid || strcmp(profile.acpiHid, kCLSA0100)) {
            return false;
        }
        for (const uint32_t subsystem : kVerifiedCLSA0100Subsystems) {
            if (subsystem == pciSubsystemId) {
                return true;
            }
        }
        return false;
    }

    /* @return *true* if the board is described by ACPI and has to be discovered, *false* otherwise */
    inline bool usesBoardDiscovery(const PlatformProfile& profile) { return profile.identitySource == BoardIdentitySource::ACPI; }

    inline const PlatformProfile& defaultPlatformProfile() { return kSafeUnknownPlatform; }

}
