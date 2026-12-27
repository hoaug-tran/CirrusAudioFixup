// SPDX-License-Identifier: GPL-2.0-only
// Construct and destroy drivers with owned CS35L41 state.
#include "Devices/Amplifiers/CS35L41/CS35L41DriverFactory.hpp"
#include "Devices/Amplifiers/CS35L41/Board/CS35L41BoardDiscovery.hpp"
#include "Devices/Amplifiers/CS35L41/CS35L41Driver.hpp"
#include "Devices/Amplifiers/CS35L41/Hardware/Registers.hpp"
namespace cirrus::devices::amplifiers::cs35l41 {
    core::AmplifierLifecycleHooks* createDriver(const platform::AmplifierDriverContext& c) {
        if (!c.host || !c.host->supportsResources() || !c.board.amplifiers || c.bindingIndex >= c.board.count ||
            !c.board.permits(c.actualBoard)) {
            return nullptr;
        }
        const auto& binding = c.board.amplifiers[c.bindingIndex];
        DeviceConfiguration configuration;
        if (binding.siliconId != registers::kValDeviceId || !c.endpoint.sameDevice(binding.endpoint) ||
            binding.channelIndex > uint32_t(core::AudioChannel::Right) ||
            !decodeDeviceConfiguration(binding.driverConfiguration, binding.driverConfigurationSize, binding.driverConfigurationKind,
                                       configuration)) {
            return nullptr;
        }
        return new CS35L41Driver(c);
    }
    void destroyDriver(core::AmplifierLifecycleHooks* driver) { delete driver; }
    void inspectDevice(const platform::AmplifierDriverContext& c) {
        if (c.host && c.host->supportsResources() && c.board.amplifiers && c.bindingIndex < c.board.count) {
            if (auto* driver = new CS35L41Driver(c)) {
                driver->inspect();
                delete driver;
            }
        }
    }
    bool validDebugPhase(const char* requested) {
        if (!requested) {
            return false;
        }
        const char* phases[] = {"probe", "otp", "errata", "clock", "asp", "gpio", "platform", "firmware", "dsp"};
        for (const char* phase : phases) {
            if (!strcmp(requested, phase)) {
                return true;
            }
        }
        return false;
    }
    platform::DiscoveredBoard* discoverBoard(const platform::BoardDiscoveryContext& context, const char*& reason) {
        return resolveBoardConfiguration(context, protectionResourceAvailable, reason);
    }
}
