// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include "Devices/Amplifiers/CS35L41/CS35L41DriverFactory.hpp"
#include "Devices/Amplifiers/CS35L41/CS35L41SPIRegisterIO.hpp"
#include "Devices/Amplifiers/CS35L41/Hardware/Registers.hpp"
#if defined(KERNEL)
#include "Devices/Amplifiers/CS35L41/Board/BoardMetadataFallback.hpp"
#endif

namespace cirrus::devices::amplifiers::cs35l41 {
    constexpr bool cs35l41RegisterAccess(uint32_t reg) { return !(reg & 3) && reg <= registers::kLastRegister; }
    /* Register framing for I2C, or for SPI if *spi* is set */
    constexpr core::RegisterMapConfig cs35l41RegisterFormat(bool spi) {
        auto format = spi ? CS35L41SPIRegisterIO::config() : core::RegisterMapConfig{};
        format.maxRegister = registers::kLastRegister;
        format.readable = cs35l41RegisterAccess;
        format.writable = cs35l41RegisterAccess;
        return format;
    }
    // Reset pulse and settle time of 2 ms, as in cs35l41_hda_probe in Linux v6.12.
    inline constexpr platform::FirmwareResetSequence kFirmwareReset{"reset-gpios", false, 2, 2};
    /* Driver definition for one ACPI hardware ID, without board discovery */
    constexpr platform::AmplifierDriverRegistration driverRegistration(const char* name, const char* acpiHid) {
        platform::AmplifierDriverRegistration definition{name,
                                                         acpiHid,
                                                         registers::kValDeviceId,
                                                         platform::kTransportAll,
                                                         cs35l41RegisterFormat(false),
                                                         cs35l41RegisterFormat(true),
                                                         createDriver,
                                                         destroyDriver};
        definition.supportsDeferredFirmware = true;
        definition.model = core::AmplifierModel::CS35L41;
        definition.inspect = inspectDevice;
        definition.validDebugPhase = validDebugPhase;
        return definition;
    }
    /* Same, for a board that is described by ACPI properties */
    constexpr platform::AmplifierDriverRegistration discoveredDriverRegistration(const char* name, const char* acpiHid) {
        auto definition = driverRegistration(name, acpiHid);
        definition.discoverBoard = discoverBoard;
        definition.firmwareReset = &kFirmwareReset;
#if defined(KERNEL)
        definition.prepareBoardMetadata = prepareBoardMetadata;
#endif
        return definition;
    }
    inline constexpr platform::AmplifierDriverRegistration kDriverRegistrations[] = {
        driverRegistration("cs35l41-clsa0100", "CLSA0100"),
        driverRegistration("cs35l41-clsa0101", "CLSA0101"),
        discoveredDriverRegistration("cs35l41-csc3551", "CSC3551"),
    };
    inline bool registerDrivers(platform::AmplifierDriverRegistry& registry) {
        for (const auto& definition : kDriverRegistrations) {
            if (!registry.add(definition)) {
                return false;
            }
        }
        return true;
    }
}
