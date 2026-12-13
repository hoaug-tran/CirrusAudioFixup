// Firmware availability is separate from production board discovery.
#pragma once
#include "Devices/Amplifiers/CS35L41/Resources/FirmwareData.hpp"
#include "Devices/Amplifiers/CS35L41/Resources/FirmwareSelection.hpp"
#include "Firmware/FirmwareCatalog.hpp"

namespace cirrus::devices::amplifiers::cs35l41 {
    // CS35L41Hardware.cpp::applyErrataPatch supports revision B2 only.
    inline constexpr uint32_t kFirmwareRevisionMask = 0xFF;
    inline constexpr uint32_t kFirmwareRevisionB2 = 0xB2;
    struct FirmwareCatalogEntry {
        const char* systemName;
        FirmwareResource resource;
        bool runtimeEligible;
    };
}

extern const cirrus::firmware::FirmwareFile cs35l41FirmwareFiles[];
extern const size_t cs35l41FirmwareFileCount;
extern const cirrus::devices::amplifiers::cs35l41::FirmwareCatalogEntry cs35l41FirmwareCatalog[];
extern const size_t cs35l41FirmwareCatalogCount;

namespace cirrus::devices::amplifiers::cs35l41 {
    // B2 is the driver's supported hardware contract. Existing OEM entries
    // remain authoritative, including a missing speaker or ambiguous entry.
    inline const FirmwareResource* resolveFirmwareResource(uint16_t vendor, uint16_t device, uint32_t speaker, uint32_t revision) {
        if ((revision & kFirmwareRevisionMask) != kFirmwareRevisionB2 || !vendor || !device) {
            return nullptr;
        }
        for (size_t i = 0; i < cs35l41FirmwareCount; ++i) {
            if (cs35l41Firmware[i].subsystemVendor == vendor && cs35l41Firmware[i].subsystemDevice == device) {
                return selectFirmwareResource(cs35l41Firmware, cs35l41FirmwareCount, vendor, device, speaker);
            }
        }
        const FirmwareResource* selected = nullptr;
        for (size_t i = 0; i < cs35l41FirmwareCatalogCount; ++i) {
            const auto& resource = cs35l41FirmwareCatalog[i].resource;
            if (cs35l41FirmwareCatalog[i].runtimeEligible && resource.subsystemVendor == vendor && resource.subsystemDevice == device &&
                (resource.genericSpeaker ? speaker == UINT32_MAX : speaker != UINT32_MAX && resource.spkid == speaker)) {
                if (selected) {
                    return nullptr;
                }
                selected = &resource;
            }
        }
        return selected;
    }
}
