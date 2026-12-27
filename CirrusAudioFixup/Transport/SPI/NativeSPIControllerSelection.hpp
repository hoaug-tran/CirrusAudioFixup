// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Transport/SPI/AMD/AMDSPIControllerOwner.hpp"
#include "Transport/SPI/Intel/IntelSPIControllerOwner.hpp"
namespace cirrus::transport {
    /* @return *true* if the controller is described by ACPI only and has no PCI device */
    inline bool nativeSPIControllerHasACPIContract(IOACPIPlatformDevice* target) { return amd::AMDSPIController::supportsProvider(target); }

    /* Default *NativeSPIControllerFactory* for Intel LPSS and AMD controllers */
    inline NativeSPIControllerOwner* createNativeSPIController(IOACPIPlatformDevice* target, IOPCIDevice* pci, IOService* owner,
                                                               NativeSPIControllerFailure& failure) {
        if (pci) {
            return intel::createNativeSPIController(target, pci, owner, failure);
        }
        if (nativeSPIControllerHasACPIContract(target)) {
            return amd::createNativeSPIController(target, pci, owner, failure);
        }
        failure = {"PCI_ASSOCIATION_UNAVAILABLE_OR_ACPI_CONTROLLER_UNSUPPORTED", kIOReturnNotFound, 0};
        return nullptr;
    }
}
