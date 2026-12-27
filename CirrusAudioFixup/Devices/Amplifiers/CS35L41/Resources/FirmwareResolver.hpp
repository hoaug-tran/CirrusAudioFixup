// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Devices/Amplifiers/CS35L41/Hardware/Registers.hpp"
#include "Devices/Amplifiers/CS35L41/Resources/FirmwareData.hpp"
#include "Devices/Amplifiers/CS35L41/Resources/FirmwareSelection.hpp"
#include "Firmware/FirmwareCatalog.hpp"

namespace cirrus::devices::amplifiers::cs35l41 {
    // One linux-firmware system name. Entries without a numeric subsystem ID are not runtimeEligible.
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
    /* Selects firmware for a CS35L41 board
     * @vendor   PCI subsystem vendor ID
     * @device   PCI subsystem device ID
     * @speaker  Speaker ID, or UINT32_MAX if the board has none
     * @revision Value of the revision register; only B2 is supported
     *
     * @return The resource, or *nullptr* if the silicon or board has none, or the match is ambiguous
     */
    inline const FirmwareResource* resolveFirmwareResource(uint16_t vendor, uint16_t device, uint32_t speaker, uint32_t revision) {
        if ((revision & registers::kRevisionIdMask) != registers::kRevisionB2) {
            return nullptr;
        }
        return cirrus::firmware::resolveCatalogFirmwareResource(cs35l41Firmware, cs35l41FirmwareCount, cs35l41FirmwareCatalog,
                                                                cs35l41FirmwareCatalogCount, vendor, device, speaker);
    }
}
