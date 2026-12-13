// B0 non-secure HDA resources; no authorization for related silicon or boards.
#pragma once
#include "Devices/Amplifiers/CS35L56/Hardware/Registers.hpp"
#include "Devices/Amplifiers/CS35L56/Resources/FirmwareData.hpp"
#include "Devices/Amplifiers/CS35L56/Resources/FirmwareSelection.hpp"
#include "Firmware/FirmwareCatalog.hpp"

namespace cirrus::devices::amplifiers::cs35l56 {
    struct FirmwareCatalogEntry {
        const char* systemName;
        FirmwareResource resource;
        bool runtimeEligible;
        uint32_t firmwareVersion;
    };
    extern const firmware::FirmwareFile cs35l56FirmwareFiles[];
    extern const size_t cs35l56FirmwareFileCount;
    extern const FirmwareCatalogEntry cs35l56FirmwareCatalog[];
    extern const size_t cs35l56FirmwareCatalogCount;

    inline uint32_t requiredFirmwareVersion(const FirmwareResource* resource) {
        for (size_t i = 0; i < cs35l56FirmwareCatalogCount; ++i) {
            if (&cs35l56FirmwareCatalog[i].resource == resource) {
                return cs35l56FirmwareCatalog[i].firmwareVersion;
            }
        }
        return 0;
    }

    // Callers retain the existing restricted-device and firmware-version gates.
    // A production board with an unmatched speaker cannot fall through to Linux.
    inline const FirmwareResource* resolveFirmwareResource(uint16_t vendor, uint16_t device, uint32_t speaker, uint32_t revision) {
        if ((revision & registers::kRevisionIdMask) != registers::kRevisionB0 || !vendor || !device) {
            return nullptr;
        }
        for (size_t i = 0; i < cs35l56FirmwareCount; ++i) {
            if (cs35l56Firmware[i].subsystemVendor == vendor && cs35l56Firmware[i].subsystemDevice == device) {
                return selectFirmwareResource(cs35l56Firmware, cs35l56FirmwareCount, vendor, device, speaker);
            }
        }
        const FirmwareResource* selected = nullptr;
        for (size_t i = 0; i < cs35l56FirmwareCatalogCount; ++i) {
            const auto& resource = cs35l56FirmwareCatalog[i].resource;
            if (cs35l56FirmwareCatalog[i].runtimeEligible && resource.subsystemVendor == vendor && resource.subsystemDevice == device &&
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
