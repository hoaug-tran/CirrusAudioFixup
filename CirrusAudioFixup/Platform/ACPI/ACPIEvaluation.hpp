// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <IOKit/acpi/IOACPIPlatformDevice.h>
#include <stddef.h>
#include <stdint.h>

class KernelPatcher;
namespace cirrus::transport {
    /* Evaluates _DSD through ACPICA. *nativePropertyEvaluator* is null until its symbols are resolved. */
    using ACPIPropertyEvaluator = IOReturn (*)(IOACPIPlatformDevice*, OSObject**);
    extern ACPIPropertyEvaluator nativePropertyEvaluator;
    // Progress of the symbol lookup, "READY" on success.
    extern const char* nativePropertySetupState;
    /* Evaluates _DSD of a device without IOACPIPlatformDevice
     * @result Receives the converted package, retained for the caller. Must point to *nullptr*.
     *
     * Used when *evaluateObject* returns no object for a package that exists.
     *
     * @return *kIOReturnSuccess* on success, *kIOReturnNotReady* if the ACPICA symbols are not resolved, an error code otherwise
     */
    inline IOReturn evaluateNativeProperties(IOACPIPlatformDevice* device, OSObject** result) {
        if (!device || !result || *result) {
            return kIOReturnBadArgument;
        }
        const auto evaluator = __atomic_load_n(&nativePropertyEvaluator, __ATOMIC_ACQUIRE);
        device->setProperty("Cirrus_ACPI_Interpreter_State", evaluator ? "READY" : "UNAVAILABLE");
        device->setProperty("Cirrus_ACPI_Interpreter_Setup", __atomic_load_n(&nativePropertySetupState, __ATOMIC_ACQUIRE));
        const auto status = evaluator ? evaluator(device, result) : kIOReturnNotReady;
        device->setProperty("Cirrus_ACPI_Interpreter_Return", uint64_t(uint32_t(status)), 32);
        return status;
    }
    /* Resolves the ACPICA functions inside AppleACPIPlatform. Called by Lilu when that kext is loaded.
     * @index Index of the kext in the patcher
     * @address Start of the kext image
     * @size Size of the kext image in bytes
     */
    void configureACPIEvaluation(KernelPatcher& patcher, size_t index, uintptr_t address, size_t size);
}
