// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include "Core/AudioTypes.hpp"
#include "Core/BusEndpoint.hpp"
#include "Core/RegisterIO.hpp"

#include <stddef.h>
#include <stdint.h>

namespace cirrus::core {

    /* Register sequences of one amplifier model
     *
     * Firmware, playback checks and the order of the bring-up steps belong to AmplifierLifecycleHooks.
     */
    class AmplifierDevice {
      public:
        virtual ~AmplifierDevice() = default;

        virtual const char* name() const = 0;
        /* @return The I2C address, or 0xff for a device on another bus */
        virtual uint8_t address() const { return 0xff; }
        virtual BusEndpoint endpoint() const { return {}; }

        /* Reads and checks the identity registers. @return *true* for a supported device, *false* otherwise */
        virtual bool probe(RegisterIO& io) = 0;

        enum class InitResult { Success, DeviceNotFound, ResetFailed, BootTimeout, BootError };

        /* Resets the device and applies the setup that does not depend on firmware */
        virtual InitResult initialize(RegisterIO& io) = 0;

        /* These functions return *true* on success and *false* if a transfer or check failed */
        virtual bool startPlayback(RegisterIO& io) = 0;
        virtual bool stopPlayback(RegisterIO& io) = 0;
        virtual bool powerDown(RegisterIO& io) = 0;

        /* @return *true* if the device still answers with its own ID, *false* otherwise */
        virtual bool isAlive(RegisterIO& io) = 0;
    };

}
