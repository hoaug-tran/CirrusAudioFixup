// SPDX-License-Identifier: GPL-2.0-only
#pragma once
class IOACPIPlatformDevice;
class IOPCIDevice;
class IOService;
namespace cirrus::transport {
    class NativeSPIControllerOwner;
    struct NativeSPIControllerFailure;
    /* Creates the owner of an SPI controller
     * @param1 ACPI device of the controller
     * @param2 PCI device of the controller, *nullptr* if it has none
     * @param3 Service that opens the providers
     * @param4 Receives the reason of a failure
     *
     * The devices and the service must outlive the returned object.
     *
     * @return The owner, deleted by the caller, *nullptr* on failure
     */
    using NativeSPIControllerFactory = NativeSPIControllerOwner* (*)(IOACPIPlatformDevice*, IOPCIDevice*, IOService*,
                                                                     NativeSPIControllerFailure&);
}
