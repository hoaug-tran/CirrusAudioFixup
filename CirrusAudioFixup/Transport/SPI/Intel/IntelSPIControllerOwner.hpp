// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#if defined(KERNEL)
#include "Diagnostics/PropertyPublishing.hpp"
#include "Support/Logging.hpp"
#include <kern/clock.h>
#include <mach/mach_time.h>
#endif
#include "Transport/SPI/Intel/IntelLPSSSPIController.hpp"
#include "Transport/SPI/NativeSPIControllerOwner.hpp"
namespace cirrus::transport::intel {
    /* Binds an Intel controller and then its chip selects
     *
     * The chip selects need the _DSD of the controller. If only ACPICA can read it,
     * binding waits until Lilu has resolved the ACPICA symbols.
     */
    class IntelSPIControllerOwner final : public NativeSPIControllerOwner {
#if defined(KERNEL)
        static constexpr uint64_t kInterpreterTimeoutNs = 60000000000ULL;
#endif
        IntelLPSSSPIController mController;
        IOACPIPlatformDevice* mTarget{nullptr};
        IOService* mOwner{nullptr};
#if defined(KERNEL)
        bool mChipSelectsReady{false};
        bool mACPIPending{false};
        uint64_t mACPIDeadlineNs{0};
#endif
        uint32_t mPCIIdentity{0};

      public:
        /* @return Vendor ID in the upper and device ID in the lower half, *0* without a device */
        static uint32_t pciIdentity(IOPCIDevice* pci) { return pci ? (uint32_t(pci->configRead16(0)) << 16) | pci->configRead16(2) : 0; }
        IOReturn bind(IOPCIDevice* pci, IOService* owner) {
            mPCIIdentity = pciIdentity(pci);
            return mController.bind(pci, owner);
        }
#if defined(KERNEL)
        void publishEvidence(const char* reason) {
            if (mOwner && gCirrusDebug) {
                mOwner->setProperty("Cirrus_Intel_SPI_Bind_Reason", mController.powerPending() ? "WAITING_POWER" : reason);
                diagnostics::publishNumber(*mOwner, "Cirrus_Intel_SPI_PCI_Identity", mPCIIdentity);
                if (!mController.powerPending()) {
                    diagnostics::publishNumber(*mOwner, "Cirrus_Intel_SPI_Initial_Capabilities", mController.initialCapabilities());
                    diagnostics::publishNumber(*mOwner, "Cirrus_Intel_SPI_Initial_Status", mController.initialStatus());
                    diagnostics::publishNumber(*mOwner, "Cirrus_Intel_SPI_Initial_Clock", mController.initialClock());
                    diagnostics::publishNumber(*mOwner, "Cirrus_Intel_SPI_Prepared_Clock", mController.preparedClock());
                    diagnostics::publishNumber(*mOwner, "Cirrus_Intel_SPI_Initial_Clock_Gate", mController.initialClockGate());
                }
            }
        }
#endif
        /* Sets the ACPI device and the service. Both must outlive this object. Call it before *bind*. */
        void setContext(IOACPIPlatformDevice* target, IOService* owner) {
            mTarget = target;
            mOwner = owner;
        }
        bool powerPending() const override {
#if defined(KERNEL)
            if (mACPIPending) {
                return true;
            }
#endif
            return mController.powerPending();
        }
        IOReturn continueBind(NativeSPIControllerFailure& failure) override {
            auto result = mController.continueBind();
            failure.result = result;
            failure.reason = mController.bindFailureReason();
#if defined(KERNEL)
            if (result == kIOReturnSuccess && !mChipSelectsReady) {
                ACPIDeviceProperties properties;
                if (!__atomic_load_n(&nativePropertyEvaluator, __ATOMIC_ACQUIRE) &&
                    (mACPIPending || (properties.load(mTarget, mOwner) == kIOReturnNotReady &&
                                      !strcmp(properties.reason(), "DSD_INTERPRETER_UNAVAILABLE")))) {
                    uint64_t nowNs = 0;
                    absolutetime_to_nanoseconds(mach_absolute_time(), &nowNs);
                    if (!mACPIDeadlineNs) {
                        mACPIDeadlineNs = nowNs + kInterpreterTimeoutNs;
                    }
                    const auto* state = __atomic_load_n(&nativePropertySetupState, __ATOMIC_ACQUIRE);
                    // The state becomes READY just before the evaluator is stored.
                    const bool awaiting = !strcmp(state, "CALLBACK_NOT_REACHED") || !strcmp(state, "READY");
                    mACPIPending = awaiting && nowNs < mACPIDeadlineNs;
                    failure.result = mACPIPending ? kIOReturnNotReady : awaiting ? kIOReturnTimeout : kIOReturnUnsupported;
                    failure.reason = mACPIPending                         ? "WAITING_ACPI_INTERPRETER"
                                     : failure.result == kIOReturnTimeout ? "ACPI_INTERPRETER_TIMEOUT"
                                                                          : "ACPI_INTERPRETER_SETUP_FAILED";
                    if (mOwner) {
                        mOwner->setProperty("Cirrus_ACPI_Interpreter_Setup", state);
                        mOwner->setProperty("Cirrus_Intel_SPI_Bind_Reason", failure.reason);
                    }
                    return failure.result;
                }
                mACPIPending = false;
                result = configureChipSelects(mTarget, mOwner);
                mChipSelectsReady = result == kIOReturnSuccess;
                failure.result = result;
                if (result != kIOReturnSuccess) {
                    failure.reason = "INTEL_SPI_CHIP_SELECT_CONFIGURATION_FAILED";
                }
                publishEvidence(failure.reason);
            }
#endif
            return result;
        }
#if defined(KERNEL)
        IOReturn configureChipSelects(IOACPIPlatformDevice* target, IOService* owner) {
            return mController.configureChipSelects(target, owner);
        }
        IOReturn prepareGPIOGroup(IOACPIPlatformDevice* source, const char* property) override {
            return mController.prepareGPIOGroup(source, property);
        }
        IOReturn writeGPIOGroup(bool level) override { return mController.writeGPIOGroup(level); }
        IOReturn readGPIO(IOACPIPlatformDevice* source, const char* property, size_t index, uint32_t& value) override {
            return mController.readGPIO(source, property, index, value);
        }
#endif
        const char* bindFailureReason() const { return mController.bindFailureReason(); }
        SPIController& controller() override { return mController; }
        bool accessible() override { return mController.accessible(); }
        void suspend() override { mController.suspend(); }
        IOReturn resume(NativeSPIControllerFailure& failure) override {
            const auto result = mController.resume();
            failure = {"CONTROLLER_RESUME_FAILED", result, 0};
            return result;
        }
    };
    /* *NativeSPIControllerFactory* for Intel controllers. The result may still be waiting for power. */
    inline NativeSPIControllerOwner* createNativeSPIController(IOACPIPlatformDevice* target, IOPCIDevice* pci, IOService* owner,
                                                               NativeSPIControllerFailure& failure) {
        failure.detail = IntelSPIControllerOwner::pciIdentity(pci);
        auto* driver = new IntelSPIControllerOwner;
        if (driver) {
            driver->setContext(target, owner);
        }
        auto result = driver ? driver->bind(pci, owner) : kIOReturnNoMemory;
        failure.result = result;
        failure.reason = driver ? driver->bindFailureReason() : "INTEL_CONTROLLER_ALLOCATION_FAILED";
#if defined(KERNEL)
        if (result == kIOReturnSuccess) {
            result = driver->continueBind(failure);
        }
        if (driver) {
            driver->publishEvidence(failure.reason);
        }
#else
        (void)target;
#endif
        if (result != kIOReturnSuccess && !(driver && driver->powerPending())) {
            delete driver;
            return nullptr;
        }
        return driver;
    }
}
