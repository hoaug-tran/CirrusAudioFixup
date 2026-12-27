// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Transport/SPI/AMD/AMDSPIController.hpp"
#include "Transport/SPI/NativeSPIControllerOwner.hpp"
namespace cirrus::transport::amd {
    /* Binds an AMD controller. It requires a _PSC method that reports D0. */
    class AMDSPIControllerOwner final : public NativeSPIControllerOwner {
        AMDSPIController mController;
        IOACPIPlatformDevice* mTarget{nullptr};

        static bool isD0(IOACPIPlatformDevice* target, uint32_t& power) {
            return target && target->evaluateInteger("_PSC", &power) == kIOReturnSuccess && power == 0;
        }

      public:
        IOReturn bind(IOACPIPlatformDevice* target, IOService* owner, NativeSPIControllerFailure& failure) {
            if (!target || !owner) {
                failure = {"AMD_CONTROLLER_BIND_FAILED", kIOReturnBadArgument, 0};
                return failure.result;
            }
            if (!AMDSPIController::supportsProvider(target)) {
                failure = {"AMD_CONTROLLER_ID_UNSUPPORTED", kIOReturnUnsupported, 0};
                return failure.result;
            }
            uint32_t power = 0;
            if (!isD0(target, power)) {
                failure = {"AMD_CONTROLLER_D0_UNVERIFIED", kIOReturnNotReady, power};
                return failure.result;
            }
            mTarget = target;
            const auto result = mController.bind(target, owner);
            failure = {result == kIOReturnUnsupported ? "AMD_CONTROLLER_HID_UNSUPPORTED" : "AMD_CONTROLLER_BIND_FAILED", result, 0};
            return result;
        }
        SPIController& controller() override { return mController; }
        bool accessible() override {
            uint32_t power = 0;
            return isD0(mTarget, power);
        }
        void suspend() override { mController.suspend(); }
        IOReturn resume(NativeSPIControllerFailure& failure) override {
            uint32_t power = 0;
            if (!isD0(mTarget, power)) {
                failure = {"AMD_RESUME_D0_UNVERIFIED", kIOReturnNotReady, power};
                return failure.result;
            }
            const auto result = mController.resume();
            failure = {"CONTROLLER_RESUME_FAILED", result, 0};
            return result;
        }
    };
    /* *NativeSPIControllerFactory* for AMD controllers */
    inline NativeSPIControllerOwner* createNativeSPIController(IOACPIPlatformDevice* target, IOPCIDevice*, IOService* owner,
                                                               NativeSPIControllerFailure& failure) {
        auto* driver = new AMDSPIControllerOwner;
        if (!driver) {
            failure = {"AMD_CONTROLLER_BIND_FAILED", kIOReturnNoMemory, 0};
            return nullptr;
        }
        if (driver->bind(target, owner, failure) != kIOReturnSuccess) {
            delete driver;
            return nullptr;
        }
        return driver;
    }
}
