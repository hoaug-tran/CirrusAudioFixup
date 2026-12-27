// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <IOKit/IOService.h>

namespace cirrus::firmware {
    /* Looks for the speaker calibration that the vendor firmware left in an EFI variable
     *
     * The variable must have been copied to the /options or /chosen node of the
     * device tree. Its type and contents are not checked.
     *
     * @return The property, retained for the caller, or *null* if there is none
     */
    inline OSObject* copyEFICalibrationProperty() {
        IORegistryEntry* entries[]{IORegistryEntry::fromPath("IODeviceTree:/options"), IORegistryEntry::fromPath("IODeviceTree:/chosen")};
        // Same vendor order as cs-amp-lib in Linux. The keys may lack the GUID.
        const char* names[]{"53559579-8753-4f5c-9130-e82acfb8d893:SmartAmpCalibrationData", "SmartAmpCalibrationData",
                            "02f9af02-7734-4233-b43d-93fe5aa35db3:CirrusSmartAmpCalibrationData", "CirrusSmartAmpCalibrationData"};
        OSObject* property = nullptr;
        for (const auto* name : names) {
            for (auto* entry : entries) {
                if (entry && (property = entry->copyProperty(name))) {
                    break;
                }
            }
            if (property) {
                break;
            }
        }
        for (auto* entry : entries) {
            if (entry) {
                entry->release();
            }
        }
        return property;
    }
}
