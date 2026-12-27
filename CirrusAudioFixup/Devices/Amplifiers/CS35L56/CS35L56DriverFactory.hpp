// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Runtime/AmplifierDriverRegistry.hpp"
namespace cirrus::devices::amplifiers::cs35l56 {

    /* Creates the driver for one amplifier
     * @context Endpoint, board and host; everything it refers to must outlive the driver
     *
     * @return The driver, or *nullptr* if the binding does not match the board. Release it with *destroyDriver*.
     */
    core::AmplifierLifecycleHooks* createDriver(const platform::AmplifierDriverContext&);
    void destroyDriver(core::AmplifierLifecycleHooks*);

    /* Publishes the identity registers without writing to the amplifier */
    void inspectDevice(const platform::AmplifierDriverContext&);

    /* @return *true* for "probe", "firmware" and "dsp", *false* otherwise */
    bool validDebugPhase(const char*);

    /* Finds the board wiring. See *resolveBoardConfiguration*. */
    platform::DiscoveredBoard* discoverBoard(const platform::BoardDiscoveryContext&, const char*& reason);
}
