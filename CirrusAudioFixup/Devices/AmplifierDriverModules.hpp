// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include "Devices/Amplifiers/CS35L41/CS35L41DriverRegistration.hpp"
#include "Devices/Amplifiers/CS35L56/CS35L56DriverRegistration.hpp"

namespace cirrus::devices {
    /* Registers all amplifier drivers of this build. @return *true* on success, *false* if a registration was rejected */
    inline bool registerDrivers(platform::AmplifierDriverRegistry& registry) {
        return amplifiers::cs35l41::registerDrivers(registry) && amplifiers::cs35l56::registerDrivers(registry);
    }
}
