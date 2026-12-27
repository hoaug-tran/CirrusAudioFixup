// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <IOKit/acpi/IOACPIPlatformDevice.h>
#include <stdint.h>

// Fallback for headers that do not define it.
#ifndef kIOReturnLockedWrite
#define kIOReturnLockedWrite static_cast<IOReturn>(0xe00002c4U)
#endif

namespace cirrus::transport {
    /* @return *true* if a _STA value has the present and enabled bits set */
    constexpr bool isACPIDeviceEnabled(uint32_t status) { return (status & 3U) == 3U; }

    /* Checks a device without changing its power state
     *
     * @return *true* if the device is enabled and _PSC, if there is one, reports D0
     */
    inline bool isACPIDevicePowered(IOACPIPlatformDevice* device) {
        uint32_t power = 0;
        return isACPIDeviceEnabled(uint32_t(device->getDeviceStatus())) &&
               (device->validateObject("_PSC") != kIOReturnSuccess ||
                (device->evaluateInteger("_PSC", &power) == kIOReturnSuccess && !power));
    }

    /* Result of the last attempt to put a device into D0
     * @checked *true* once an attempt was made
     * @hasPS0 *true* if the device has a _PS0 method
     * @hasPR0 *true* if the device has a _PR0 object, recorded for diagnostics only
     * @hasPSC *true* if the device has a _PSC method
     * @deviceStatus Value of _STA
     * @pscValue Power state returned by _PSC, *0* is D0
     * @result *kIOReturnSuccess* if the device is ready
     * @reason Failure code published in the I/O Registry
     */
    struct ACPIPowerTransition {
        bool checked{false};
        bool hasPS0{false};
        bool hasPR0{false};
        bool hasPSC{false};
        uint32_t deviceStatus{0};
        uint32_t pscValue{0};
        IOReturn ps0ValidationReturn{kIOReturnNotFound};
        IOReturn ps0Return{kIOReturnSuccess};
        IOReturn pscValidationReturn{kIOReturnNotFound};
        IOReturn pscReturn{kIOReturnSuccess};
        IOReturn result{kIOReturnNotReady};
        const char* reason{"ACPI_DEVICE_UNAVAILABLE"};

        const char* statusText() const {
            if (!checked) {
                return "NOT_CHECKED";
            }
            if (result != kIOReturnSuccess) {
                return reason;
            }
            if (hasPS0 && hasPSC) {
                return "PS0_PSC_D0";
            }
            if (hasPS0) {
                return "PS0_D0";
            }
            if (hasPSC) {
                return "PSC_D0";
            }
            return "NO_PM_METHODS";
        }
        /* @return *true* if *status* from *validateObject* or *evaluateObject* is treated as a missing object */
        static constexpr bool isAbsentReturn(IOReturn status) {
            return status == kIOReturnNotFound || status == kIOReturnUnsupported || status == kIOReturnError ||
                   status == kIOReturnLockedWrite;
        }
    };
    /* Runs _PS0 if the device has it and checks the power state with _PSC
     * @state Receives the details of the attempt
     *
     * A device without power methods is accepted as it is.
     *
     * @return *true* if the device is enabled and not known to be in another state than D0
     */
    inline bool ensureACPIDeviceD0(IOACPIPlatformDevice* device, ACPIPowerTransition& state) {
        state = {};
        if (!device) {
            return false;
        }
        state.checked = true;
        state.deviceStatus = uint32_t(device->getDeviceStatus());
        if (!isACPIDeviceEnabled(state.deviceStatus)) {
            state.reason = "ACPI_DEVICE_DISABLED";
            state.result = kIOReturnNotReady;
            return false;
        }
        state.hasPR0 = device->validateObject("_PR0") == kIOReturnSuccess;
        state.ps0ValidationReturn = device->validateObject("_PS0");
        if (state.ps0ValidationReturn == kIOReturnSuccess) {
            state.hasPS0 = true;
            OSObject* ps0Result = nullptr;
            state.ps0Return = device->evaluateObject("_PS0", &ps0Result);
            OSSafeReleaseNULL(ps0Result);
            if (state.ps0Return != kIOReturnSuccess) {
                state.reason = "ACPI_PS0_FAILED";
                state.result = state.ps0Return;
                return false;
            }
        } else if (!ACPIPowerTransition::isAbsentReturn(state.ps0ValidationReturn)) {
            state.reason = "ACPI_PS0_VALIDATION_FAILED";
            state.result = state.ps0ValidationReturn;
            return false;
        }
        state.pscValidationReturn = device->validateObject("_PSC");
        if (state.pscValidationReturn == kIOReturnSuccess) {
            state.hasPSC = true;
            state.pscReturn = device->evaluateInteger("_PSC", &state.pscValue);
            if (state.pscReturn != kIOReturnSuccess) {
                state.reason = "ACPI_PSC_READ_FAILED";
                state.result = state.pscReturn;
                return false;
            }
            if (state.pscValue != 0) {
                state.reason = "ACPI_DEVICE_NOT_D0";
                state.result = kIOReturnNotReady;
                return false;
            }
        } else if (!ACPIPowerTransition::isAbsentReturn(state.pscValidationReturn)) {
            state.reason = "ACPI_PSC_VALIDATION_FAILED";
            state.result = state.pscValidationReturn;
            return false;
        }
        state.reason = "ACPI_D0_READY";
        state.result = kIOReturnSuccess;
        return true;
    }
}
