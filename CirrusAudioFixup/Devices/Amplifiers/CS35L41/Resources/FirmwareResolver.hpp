// Firmware availability is separate from production board discovery.
#pragma once
#include "Devices/Amplifiers/CS35L41/Hardware/Registers.hpp"
#include "Devices/Amplifiers/CS35L41/Resources/FirmwareData.hpp"
#include "Devices/Amplifiers/CS35L41/Resources/FirmwareSelection.hpp"
#include "Firmware/FirmwareCatalog.hpp"

namespace cirrus::devices::amplifiers::cs35l41 {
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
    // B2 is the driver's supported hardware contract (see applyErrataPatch).
    // Existing OEM entries remain authoritative, including a missing speaker or ambiguous entry.
    inline const FirmwareResource* resolveFirmwareResource(uint16_t vendor, uint16_t device, uint32_t speaker, uint32_t revision) {
        if ((revision & registers::kRevisionIdMask) != registers::kRevisionB2) {
            return nullptr;
        }
        return cirrus::firmware::resolveCatalogFirmwareResource(cs35l41Firmware, cs35l41FirmwareCount, cs35l41FirmwareCatalog,
                                                                cs35l41FirmwareCatalogCount, vendor, device, speaker);
    }
}
