// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Transport/SPI/NativeSPIControllerFactory.hpp"
#include "Transport/SPI/SPIController.hpp"
namespace cirrus::transport {
    /* Reason of a failure
     * @reason Static string published in the I/O Registry
     * @result IOReturn code
     * @detail Extra value, depending on *reason*
     */
    struct NativeSPIControllerFailure {
        const char* reason{"CONTROLLER_FACTORY_FAILED"};
        IOReturn result{kIOReturnNotReady};
        uint32_t detail{0};
    };
    /* Owns the resources of one SPI controller and handles its power state */
    class NativeSPIControllerOwner {
      public:
        NativeSPIControllerOwner() = default;
        NativeSPIControllerOwner(const NativeSPIControllerOwner&) = delete;
        NativeSPIControllerOwner& operator=(const NativeSPIControllerOwner&) = delete;
        virtual ~NativeSPIControllerOwner() = default;
        virtual SPIController& controller() = 0;
        /* @return *false* if the registers of the controller cannot be read */
        virtual bool accessible() { return true; }
        /* @return *true* while the controller waits for power or ACPI data. Call *continueBind* or *resume* again then. */
        virtual bool powerPending() const { return false; }
        /* @return *kIOReturnSuccess* once the controller is ready, *kIOReturnNotReady* while *powerPending* is set */
        virtual IOReturn continueBind(NativeSPIControllerFailure&) { return kIOReturnSuccess; }
        // GPIO access for controllers that own the GPIO provider, see IntelSPIChipSelects.
        virtual IOReturn prepareGPIOGroup(IOACPIPlatformDevice*, const char*) { return kIOReturnUnsupported; }
        virtual IOReturn writeGPIOGroup(bool) { return kIOReturnUnsupported; }
        virtual IOReturn readGPIO(IOACPIPlatformDevice*, const char*, size_t, uint32_t&) { return kIOReturnUnsupported; }
        /* Rejects further transfers and saves the controller state */
        virtual void suspend() = 0;
        /* @return *kIOReturnSuccess* once the controller is ready, *kIOReturnNotReady* while *powerPending* is set */
        virtual IOReturn resume(NativeSPIControllerFailure&) = 0;
    };
}
