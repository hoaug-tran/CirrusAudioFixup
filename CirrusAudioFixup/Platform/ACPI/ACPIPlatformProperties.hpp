// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Platform/ACPI/ACPIDeviceProperties.hpp"
#include "Platform/Board/BoardDiscovery.hpp"
namespace cirrus::transport {
    /* Gives board discovery access to the properties of an ACPI device */
    class ACPIPlatformProperties final : public platform::PlatformProperties {
        const ACPIDeviceProperties& mProperties;

      public:
        explicit ACPIPlatformProperties(const ACPIDeviceProperties& properties) : mProperties(properties) {}
        ~ACPIPlatformProperties() override = default;
        bool contains(const char* name) const override { return mProperties.get(name) != nullptr; }
        bool array(const char* name, uint32_t* output, size_t count) const override {
            auto* values = OSDynamicCast(OSArray, mProperties.get(name));
            if (!output || !values || values->getCount() != count || count > 16) {
                return false;
            }
            for (size_t i = 0; i < count; ++i) {
                auto* value = OSDynamicCast(OSNumber, values->getObject(unsigned(i)));
                if (!value || value->unsigned64BitValue() > UINT32_MAX) {
                    return false;
                }
                output[i] = value->unsigned32BitValue();
            }
            return true;
        }
    };
}
