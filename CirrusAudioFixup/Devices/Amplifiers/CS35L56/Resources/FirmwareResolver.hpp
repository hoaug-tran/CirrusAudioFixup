// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Devices/Amplifiers/CS35L56/Hardware/Registers.hpp"
#include "Devices/Amplifiers/CS35L56/Resources/FirmwareData.hpp"
#include "Devices/Amplifiers/CS35L56/Resources/FirmwareSelection.hpp"
#include "Firmware/FirmwareCatalog.hpp"

namespace cirrus::devices::amplifiers::cs35l56 {
    // One linux-firmware system name. Entries without a numeric subsystem ID are not runtimeEligible.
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

    /* Reads the DSP firmware version that a resource was built for
     *
     * @return The version, or 0 for a production resource, which accepts any supported version
     */
    inline uint32_t requiredFirmwareVersion(const FirmwareResource* resource) {
        for (size_t i = 0; i < cs35l56FirmwareCatalogCount; ++i) {
            if (&cs35l56FirmwareCatalog[i].resource == resource) {
                return cs35l56FirmwareCatalog[i].firmwareVersion;
            }
        }
        return 0;
    }

    /* Selects firmware for a CS35L56 board
     * @vendor   PCI subsystem vendor ID
     * @device   PCI subsystem device ID
     * @speaker  Speaker ID, or UINT32_MAX if the board has none
     * @revision Value of the revision register; only B0 is supported
     *
     * The caller must also reject restricted devices and check the firmware version.
     *
     * @return The resource, or *nullptr* if the silicon or board has none, or the match is ambiguous
     */
    inline const FirmwareResource* resolveFirmwareResource(uint16_t vendor, uint16_t device, uint32_t speaker, uint32_t revision) {
        if ((revision & registers::kRevisionIdMask) != registers::kRevisionB0) {
            return nullptr;
        }
        return cirrus::firmware::resolveCatalogFirmwareResource(cs35l56Firmware, cs35l56FirmwareCount, cs35l56FirmwareCatalog,
                                                                cs35l56FirmwareCatalogCount, vendor, device, speaker);
    }
}
