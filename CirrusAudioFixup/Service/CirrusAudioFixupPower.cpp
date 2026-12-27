// SPDX-License-Identifier: GPL-2.0-only
#include "Service/CirrusAudioFixupSupport.hpp"

bool CirrusAudioFixup::setupPowerManagement(IOService* provider) {
    PMinit();
    mPMInitialized = true;
    provider->joinPMtree(this);
    mPowerStates[0].version = 1;
    mPowerStates[1].version = 1;
    mPowerStates[1].capabilityFlags = kIOPMPowerOn | kIOPMDeviceUsable;
    mPowerStates[1].outputPowerCharacter = kIOPMPowerOn;
    mPowerStates[1].inputPowerRequirement = kIOPMPowerOn;
    const IOReturn result = registerPowerDriver(this, mPowerStates, 2);
    cirrus::diagnostics::publishNumber(*this, "Cirrus_PM_Registration_Return", result);
    if (result != kIOReturnSuccess) {
        CIRRUS_ERR("PM_REGISTRATION_FAILED operation=registerPowerDriver return=0x%08X; service will stop", result);
    }
    return result == kIOReturnSuccess;
}

IOReturn CirrusAudioFixup::lifecycleAction(OSObject* owner, void* operation, void*, void*, void*) {
    auto* self = OSDynamicCast(CirrusAudioFixup, owner);
    if (!self) {
        return kIOReturnBadArgument;
    }
    const auto action = static_cast<PowerAction>(reinterpret_cast<uintptr_t>(operation));
    if (action == PowerAction::Stop) {
        const bool pending = self->mResumePending;
        self->mStartupPending = false;
        self->handlePowerChange(false);
        self->mResumePending = false;
        self->mStopping = true;
        if (pending) {
            self->acknowledgeSetPowerState();
        }
    } else if (!self->mStopping) {
        self->handlePowerChange(action != PowerAction::Sleep);
        if (self->mResumePending) {
            return kIOReturnNotReady;
        }
    }
    return kIOReturnSuccess;
}

IOReturn CirrusAudioFixup::setPowerState(unsigned long state, IOService* device) {
    if (device != this || state > 1) {
        return IOPMAckImplied;
    }
    CIRRUS_LOG("BOOT_FLOW PM_CHANGE_BEGIN state=%lu", static_cast<unsigned long>(state));
    if (mCommandGate) {
        const auto action = state != 0 ? PowerAction::Wake : PowerAction::Sleep;
        IOReturn result = mCommandGate->runAction(lifecycleAction, reinterpret_cast<void*>(static_cast<uintptr_t>(action)));
        if (result == kIOReturnNotReady) {
            // IOKit expects an acknowledgement timeout in microseconds.
            return kPowerAckTimeoutUs;
        }
        if (result != kIOReturnSuccess) {
            CIRRUS_ERR("PM gate failed: 0x%08X", result);
        }
    }
    CIRRUS_LOG("BOOT_FLOW PM_CHANGE_END state=%lu", static_cast<unsigned long>(state));
    return IOPMAckImplied;
}

void CirrusAudioFixup::handlePowerChange(bool powered) {
    if (mStopping) {
        return;
    }

    if (mStartupFailed) {
        if (mAmpInterrupt) {
            mAmpInterrupt->disable();
        }

        if (mProbeTimer) {
            mProbeTimer->cancelTimeout();
        }

        if (!powered) {
            clearHdaCache();
        }

        mResumePending = false;
        mWakeFailed = false;
        mNeedsReinitialization = false;
        mPowerAvailable = powered;

        cirrus::diagnostics::publishNumber(*this, "Cirrus_PM_Powered", powered);
        return;
    }

    if (powered == mPowerAvailable && !(mResumePending && !powered)) {
        return;
    }
    if (!powered) {
        if (mAmpInterrupt) {
            mAmpInterrupt->disable();
        }
        if (mProbeTimer) {
            mProbeTimer->cancelTimeout();
        }

        bool skippedPowerLost = false;
        if (mAmplifierManager.bound()) {
            auto stage = mAmplifierManager.stage();
            if (stage == cirrus::core::AmplifierStage::Ready || stage == cirrus::core::AmplifierStage::Playing) {
                if (mNativeSPI.bound() && !mNativeSPI.accessible()) {
                    skippedPowerLost = true;
                    CIRRUS_LOG("SPI controller already powered down on suspend; deferring amplifier reset and re-init to wake");
                    cirrus::diagnostics::publishNumber(*this, "Cirrus_Runtime_Suspend_Return", kIOReturnSuccess);
                    mAmplifierManager.powerLost();
                    releaseAmplifierDrivers();
                } else {
                    IOReturn ret = mAmplifierManager.suspend();
                    cirrus::diagnostics::publishNumber(*this, "Cirrus_Runtime_Suspend_Return", ret);
                    if (ret != kIOReturnSuccess) {
                        if (mNativeSPI.bound() && !mNativeSPI.accessible()) {
                            CIRRUS_LOG(
                                "SPI controller lost power during suspend (ret=0x%08X); deferring amplifier reset and re-init to wake",
                                ret);
                            mAmplifierManager.powerLost();
                            releaseAmplifierDrivers();
                        } else {
                            CIRRUS_ERR("AMP suspend cleanup failed: ret=0x%08X; runtime fault retained", ret);
                        }
                    }
                }
            } else if (stage != cirrus::core::AmplifierStage::Faulted) {
                releaseAmplifierDrivers();
            }
        }
        cirrus::diagnostics::publishNumber(*this, "Cirrus_Runtime_Suspend_Skipped_Power_Lost", skippedPowerLost);
        suspendCommunication();
        mResumePending = false;
        mWakeFailed = false;
        mPowerAvailable = false;
        clearHdaCache();
        mHdaState.clearStream();
        cirrus::diagnostics::publishNumber(*this, "Cirrus_PM_Powered", 0);
    } else {
        if (mStartupPending) {
            mPowerAvailable = true;
            cirrus::diagnostics::publishNumber(*this, "Cirrus_PM_Powered", 1);
            if (mProbeTimer) {
                mProbeTimer->setTimeoutMS(cirrus::service::kPowerPollMs);
            }
            return;
        }
        if (!resumeCommunication()) {
            if (mResumePending && mProbeTimer) {
                mProbeTimer->setTimeoutMS(cirrus::service::kPowerPollMs);
                return;
            }
            mWakeFailed = true;
            if (mNativeSPI.bound()) {
                setProperty("Cirrus_SPI_Status", "WAKE_CONTROLLER_NOT_READY");
            }
            cirrus::diagnostics::publishNumber(*this, "Cirrus_PM_Powered", 0);
            publishDriverVerdict();
            return;
        }
        mWakeFailed = false;
        mPowerAvailable = true;
        mNeedsReinitialization = !bootArgEnabled("-cirrusro");
        mHdaState.topologyLogged = false;
        cirrus::diagnostics::publishNumber(*this, "Cirrus_PM_Powered", 1);

        if (mNeedsReinitialization) {
            if (mAmplifierManager.bound() && mAmplifierManager.stage() == cirrus::core::AmplifierStage::Suspended) {
                IOReturn ret = mAmplifierManager.resume();
                cirrus::diagnostics::publishNumber(*this, "Cirrus_Runtime_Resume_Return", ret);
                if (ret != kIOReturnSuccess) {
                    CIRRUS_ERR("AMP resume not ready: stage=%u ret=0x%08X; playback blocked", unsigned(mAmplifierManager.stage()), ret);
                }
            } else {
                bringUpAmplifiers();
            }
            mNeedsReinitialization = false;
        }
        if (mAmpInterrupt && configureAmplifierInterrupt()) {
            mAmpInterrupt->enable();
        }
        if (mProbeTimer) {
            mProbeTimer->setTimeoutMS(cirrus::service::kFirstMonitorDelayMs);
        }
    }
    publishDriverVerdict();
}
