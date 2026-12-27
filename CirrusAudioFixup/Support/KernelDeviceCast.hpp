// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <IOKit/IORegistryEntry.h>
#if defined(KERNEL)
#include <IOKit/acpi/IOACPIPlatformDevice.h>
#include <IOKit/pci/IOPCIDevice.h>
#endif

class IOACPIPlatformDevice;
class IOPCIDevice;

namespace cirrus::support {
    /* Casts by registered class name, not by the imported metaclass pointer that OSDynamicCast uses
     *
     * @return The device, *nullptr* if *entry* is of another class
     */
    template <typename Entry> IOACPIPlatformDevice* acpiDeviceCast(Entry* entry) {
#if defined(KERNEL)
        return entry ? static_cast<IOACPIPlatformDevice*>(entry->metaCast("IOACPIPlatformDevice")) : nullptr;
#else
        return OSDynamicCast(IOACPIPlatformDevice, entry);
#endif
    }
    template <typename Entry> IOPCIDevice* pciDeviceCast(Entry* entry) {
#if defined(KERNEL)
        return entry ? static_cast<IOPCIDevice*>(entry->metaCast("IOPCIDevice")) : nullptr;
#else
        return OSDynamicCast(IOPCIDevice, entry);
#endif
    }

}
