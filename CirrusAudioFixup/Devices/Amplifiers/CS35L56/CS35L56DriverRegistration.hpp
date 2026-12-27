// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Devices/Amplifiers/CS35L56/CS35L56Device.hpp"
#include "Devices/Amplifiers/CS35L56/CS35L56DriverFactory.hpp"
#include "Devices/Amplifiers/CS35L56/CS35L56SPIRegisterIO.hpp"
#include "Devices/Amplifiers/CS35L56/Hardware/Registers.hpp"

namespace cirrus::devices::amplifiers::cs35l56 {
    constexpr core::RegisterMapConfig cs35l56RegisterFormat() { return CS35L56SPIRegisterIO::config(); }
    constexpr core::RegisterMapConfig cs35l56I2CFormat() { return CS35L56SPIRegisterIO::i2cConfig(); }
    // Reset pulse of 2 ms and settle time of 3 ms.
    inline constexpr platform::FirmwareResetSequence kFirmwareReset{"reset-gpios", false, 2, 3};
    inline constexpr platform::AmplifierDriverRegistration kDriverRegistrations[] = {
        {"cs35l56-csc3556",
         "CSC3556",
         registers::kValDeviceId,
         platform::kTransportAll,
         cs35l56I2CFormat(),
         cs35l56RegisterFormat(),
         createDriver,
         destroyDriver,
         true,
         registers::kRegDeviceId,
         registers::kDeviceIdMask,
         core::AmplifierModel::CS35L56,
         nullptr,
         inspectDevice,
         validDebugPhase,
         discoverBoard,
         &kFirmwareReset,
         nullptr,
         false,
         CS35L56Device::prepareIdentity},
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
