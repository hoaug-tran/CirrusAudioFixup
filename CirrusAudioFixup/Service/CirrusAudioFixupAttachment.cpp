// SPDX-License-Identifier: GPL-2.0-only
#include "Service/CirrusAudioFixupSupport.hpp"

bool CirrusAudioFixup::registerAmplifierDrivers() { return cirrus::devices::registerDrivers(mDriverRegistry); }

cirrus::transport::I2CController* CirrusAudioFixup::createI2CController() {
    if (!mProvider) {
        return nullptr;
    }
    if (mPlatformProfile && mPlatformProfile->i2cControllerFactory) {
        auto* controller = mPlatformProfile->i2cControllerFactory(mProvider);
        mAttachment.communication = controller ? "CREATED" : "FAILED";
        if (!controller) {
            recordAttachmentFailure("COMMUNICATION", "I2C_FACTORY_REJECTED", kIOReturnNotReady);
        }
        return controller;
    }
    if (!mProvider->metaCast("VoodooI2CDeviceNub")) {
        mAttachment.communication = "UNSUPPORTED";
        recordAttachmentFailure("COMMUNICATION", "I2C_PROVIDER_ABI_UNAVAILABLE", kIOReturnUnsupported);
        return nullptr;
    }
    auto* controller = new cirrus::transport::VoodooI2CController(mProvider);
    mAttachment.communication = controller ? "CREATED" : "FAILED";
    if (!controller) {
        recordAttachmentFailure("COMMUNICATION", "I2C_CONTROLLER_ALLOCATION_FAILED", kIOReturnNoMemory);
    }
    return controller;
}

bool CirrusAudioFixup::bindAmplifierDrivers() {
    if (mAmplifierManager.bound()) {
        return true;
    }
    if (bootArgEnabled("-cirrusro")) {
        return false;
    }
    if (!mPlatformAuthorized || !mPlatformProfile || !mAmplifierCount || mAmplifierCount > kMaxAmplifiers) {
        return false;
    }
    const auto actual = cirrus::platform::makeBoardIdentity(mPlatformSubsystemId, mPlatformProfile->acpiHid);
    if (!mNativeSPI.bound()) {
        int length = sizeof(mRuntimeControllerPath);
        if (!mProvider->getPath(mRuntimeControllerPath, &length, gIOServicePlane)) {
            return false;
        }
        for (size_t i = 0; i < mAmplifierCount; ++i) {
            mAmplifiers[i].endpoint = {cirrus::core::BusTransportType::I2C, mRuntimeControllerPath, mAmplifiers[i].address};
        }
        if (!mI2CController) {
            mI2CController = createI2CController();
        }
        if (!mI2CController) {
            return false;
        }
    }
    if (mPlatformProfile->boardConfiguration) {
        mRuntimeBoard = *mPlatformProfile->boardConfiguration;
    } else {
        int length = sizeof(mRuntimeControllerPath);
        if (!mProvider->getPath(mRuntimeControllerPath, &length, gIOServicePlane)) {
            releaseAmplifierDrivers();
            return false;
        }
        for (size_t i = 0; i < mAmplifierCount; ++i) {
            auto& amp = mAmplifiers[i];
            amp.endpoint = {cirrus::core::BusTransportType::I2C, mRuntimeControllerPath, amp.address};
            mRuntimeBindings[i] = {amp.endpoint, amp.deviceId, uint32_t(amp.channel), 1, amp.name, mPlatformProfile->acpiHid, 2};
        }
        // Boards without a configuration of their own use the fixed two-amplifier layout of their profile.
        mRuntimeBoard = {actual, mRuntimeBindings, mAmplifierCount, true, true, true};
    }
    const cirrus::platform::AmplifierDriverContext* contexts[kMaxAmplifiers]{};
    IOReturn ret = kIOReturnSuccess;
    for (size_t i = 0; i < mAmplifierCount; ++i) {
        auto& amp = mAmplifiers[i];
        size_t index = 0;
        while (index < mRuntimeBoard.count && !amp.endpoint.sameDevice(mRuntimeBoard.amplifiers[index].endpoint)) {
            ++index;
        }
        if (index == mRuntimeBoard.count || !amp.present) {
            ret = kIOReturnNotPermitted;
            break;
        }
        const auto& binding = mRuntimeBoard.amplifiers[index];
        const auto* definition = mDriverRegistry.find(mPlatformProfile->acpiHid, binding.siliconId, amp.endpoint.transport);
        if (!definition) {
            amp.playbackFaulted = true;
            recordDiagnosticFailure(amp, DIAG_DEVICE_ID);
            ret = kIOReturnUnsupported;
            break;
        }
        if (amp.endpoint.transport == cirrus::core::BusTransportType::I2C) {
            amp.registerIO = nullptr;
            if (!mI2CController) {
                mI2CController = createI2CController();
            }
            if (!mI2CController) {
                ret = kIOReturnNoMemory;
                break;
            }
            if (!openI2CEndpoint(i, amp.endpoint, *definition->format(amp.endpoint.transport), true)) {
                ret = kIOReturnNoMemory;
                break;
            }
            amp.registerIO = mI2CMaps[i];
            amp.endpointIndex = uint8_t(i);
        }
        mHostAdapters[i].bind(this, &amp);
        delete mRuntimePorts[i];
        mRuntimePorts[i] = new ServiceRegisterIO(this, amp);
        if (!mRuntimePorts[i]) {
            ret = kIOReturnNoMemory;
            break;
        }
        if (mPlatformProfile->firmwareBundles) {
            if (index >= mPlatformProfile->firmwareBundleCount) {
                ret = kIOReturnNotPermitted;
                break;
            }
            mRuntimeFirmware[i] = mPlatformProfile->firmwareBundles[index];
        } else {
            mRuntimeFirmware[i] = {{binding.siliconId, actual.subsystemVendor, actual.subsystemDevice, binding.speakerId,
                                    binding.channelIndex, binding.tuningResource},
                                   cirrus::firmware::FirmwareFormat::Deferred};
        }
        contexts[i] = new cirrus::platform::AmplifierDriverContext{*mRuntimePorts[i],
                                                                   amp.endpoint,
                                                                   mRuntimeBoard,
                                                                   actual,
                                                                   index,
                                                                   mRuntimeFirmware[i],
                                                                   mPlatformProfile->acpiHid,
                                                                   nullptr,
                                                                   nullptr,
                                                                   static_cast<cirrus::platform::AmplifierHost*>(&mHostAdapters[i])};
        if (!contexts[i]) {
            ret = kIOReturnNoMemory;
            break;
        }
    }
    if (ret == kIOReturnSuccess) {
        ret = mAmplifierManager.bind(mDriverRegistry, contexts, mAmplifierCount);
        const auto& failure = mAmplifierManager.bindFailure();
        setProperty("Cirrus_Runtime_Bind_Reason", failure.reason);
        cirrus::diagnostics::publishNumber(*this, "Cirrus_Runtime_Bind_Index", failure.index);
        if (ret != kIOReturnSuccess) {
            recordAttachmentFailure("BINDING", failure.reason, ret, uint32_t(failure.index), "AMP_SLOT");
            CIRRUS_ERR("driver binding rejected: index=%lu reason=%s ret=0x%08X", static_cast<unsigned long>(failure.index), failure.reason,
                       ret);
        }
    } else {
        setProperty("Cirrus_Runtime_Bind_Reason", "PORT_OR_PROFILE_PREPARATION_FAILED");
    }
    for (auto* context : contexts) {
        delete context;
    }
    cirrus::diagnostics::publishNumber(*this, "Cirrus_Runtime_Bind_Return", ret);
    if (ret != kIOReturnSuccess) {
        CIRRUS_ERR("amplifier runtime bind rejected: profile=%s endpoints=%lu ret=0x%08X", mPlatformProfile->name,
                   static_cast<unsigned long>(mAmplifierCount), ret);
        releaseAmplifierDrivers();
        return false;
    }
    setProperty("Cirrus_Runtime", "REGISTERED_DRIVERS");
    return true;
}

bool CirrusAudioFixup::openI2CEndpoint(size_t slot, const cirrus::core::BusEndpoint& endpoint,
                                       const cirrus::core::RegisterMapConfig& format, bool allowWrites) {
    closeI2CEndpoint(slot);
    mI2CBuses[slot] = new cirrus::transport::I2CRegisterBus(mI2CController, {endpoint.i2cAddress, endpoint.tenBitAddress});
    if (!mI2CBuses[slot]) {
        return false;
    }
    mI2CMaps[slot] = new cirrus::core::RegisterMap(*mI2CBuses[slot], format, allowWrites);
    if (!mI2CMaps[slot]) {
        closeI2CEndpoint(slot);
        return false;
    }
    return true;
}

void CirrusAudioFixup::closeI2CEndpoint(size_t slot) {
    // The map borrows the bus.
    delete mI2CMaps[slot];
    mI2CMaps[slot] = nullptr;
    delete mI2CBuses[slot];
    mI2CBuses[slot] = nullptr;
}

void CirrusAudioFixup::releaseAmplifierDrivers() {
    const bool wasBound = mAmplifierManager.bound();
    IOReturn ret = mAmplifierManager.unbind();
    publishRuntimeStatus();
    if (wasBound) {
        mAttachment.amplifier = "DRIVERS_UNBOUND";
        publishAttachmentStatus();
    }
    cirrus::diagnostics::publishNumber(*this, "Cirrus_Runtime_Release_Return", ret);
    if (ret != kIOReturnSuccess) {
        CIRRUS_ERR("amplifier runtime teardown incomplete: ret=0x%08X; retained failure evidence", ret);
    }
    for (auto& platform : mHostAdapters) {
        platform.clear();
    }
    for (auto*& port : mRuntimePorts) {
        delete port;
        port = nullptr;
    }
    for (size_t i = 0; i < kMaxAmplifiers; ++i) {
        if (mI2CMaps[i]) {
            mAmplifiers[i].registerIO = nullptr;
        }
        closeI2CEndpoint(i);
    }
    delete mI2CController;
    mI2CController = nullptr;
}

bool CirrusAudioFixup::ensureACPIDeviceReady(IOACPIPlatformDevice* acpi, const char* failureStage, const char* context) {
    cirrus::transport::ACPIPowerTransition powerState;
    const bool powered = cirrus::transport::ensureACPIDeviceD0(acpi, powerState);
    setProperty("Cirrus_ACPI_D0_Status", powerState.statusText());
    publishACPIPowerDebugEvidence(powerState);
    if (!powered) {
        CIRRUS_ERR("ACPI power-on to D0 failed during %s: status=%s ret=0x%08X", context, powerState.statusText(),
                   uint32_t(powerState.result));
        mAttachment.communication = "FAILED";
        recordAttachmentFailure(failureStage, powerState.reason ? powerState.reason : "ACPI_POWER_ON_FAILED", powerState.result);
        publishAttachmentStatus();
        return false;
    }
    return true;
}

bool CirrusAudioFixup::prepareDiscoveredI2CReset() {
    cirrus::transport::I2CPlatformResources resources;
    resources.setDiagnosticOwner(this);
    const char* reason = nullptr;
    if (!resources.load(mProvider, reason)) {
        setProperty("Cirrus_Reset_Policy", "I2C_ACPI_RESOURCES_UNAVAILABLE");
        recordAttachmentFailure("RESET", reason ? reason : "I2C_ACPI_RESOURCES_UNAVAILABLE", kIOReturnNotReady);
        return false;
    }
    const bool ready = mDiscoveredBoard->prepareHardware(resources);
    setProperty("Cirrus_Reset_Policy",
                ready ? (resources.resetExecuted() ? "ACPI_GPIO_PREPARED" : "NO_GPIO_RESET_REQUIRED") : "ACPI_GPIO_RESET_FAILED");
    if (!ready) {
        recordAttachmentFailure("RESET", "I2C_HARDWARE_PREPARATION_FAILED", kIOReturnNotReady);
    }
    return ready;
}

void CirrusAudioFixup::suspendCommunication() {
    mNativeSPI.suspend();
    if (mNativeSPI.bound()) {
        mAttachment.communication = "SUSPENDED";
    } else if (mI2CController) {
        mAttachment.communication = "PROVIDER_PM_OWNED";
    }
    publishAttachmentStatus();
    if (mNativeSPI.bound()) {
        setProperty("Cirrus_SPI_Status", "SUSPENDED");
    }
}

bool CirrusAudioFixup::resumeCommunication() {
    IOReturn ret = mNativeSPI.resume(playbackTimeMilliseconds());
    mResumePending = ret != kIOReturnSuccess && mNativeSPI.powerPending();
    if (mResumePending) {
        setProperty("Cirrus_SPI_Status", "WAKE_WAITING_POWER");
        mAttachment.communication = "WAITING_POWER";
        publishAttachmentStatus();
        return false;
    }
    if (mNativeSPI.bound()) {
        cirrus::diagnostics::publishNumber(*this, "Cirrus_SPI_Wake_Return", ret);
        setProperty("Cirrus_SPI_Status",
                    ret == kIOReturnSuccess ? (mPlatformAuthorized ? "BOUND_AUTHORIZED" : "BOUND_READ_ONLY") : "WAKE_FAILED");
        const auto& failure = mNativeSPI.failure();
        publishSPIFailure();
        mAttachment.communication = ret == kIOReturnSuccess ? (mPlatformAuthorized ? "READY" : "READ_ONLY") : "FAILED";
        publishAttachmentStatus();
        if (ret != kIOReturnSuccess) {
            recordAttachmentFailure("CONTROLLER_PM", failure.reason, ret, uint32_t(failure.index), "CONTROLLER_SLOT");
            CIRRUS_ERR("SPI wake blocked: reason=%s controller=%lu detail=0x%08X ret=0x%08X; amplifiers remain suspended", failure.reason,
                       static_cast<unsigned long>(failure.index), failure.detail, ret);
        } else if (mPlatformAuthorized && !bootArgEnabled("-cirrusro") && !bootArgStrEquals("-cirrusphase", "probe")) {
            if (!performPlatformHardwareReset()) {
                // The next sleep is skipped after a failed wake, so power the controllers down here.
                mNativeSPI.suspend();
                mAttachment.communication = "FAILED";
                publishAttachmentStatus();
                CIRRUS_ERR("SPI wake hardware reset failed; amplifiers remain suspended");
                return false;
            }
        }
    }
    if (!mNativeSPI.bound()) {
        return resumeI2CCommunication();
    }
    return ret == kIOReturnSuccess;
}

bool CirrusAudioFixup::resumeI2CCommunication() {
    if (!mProvider) {
        return false;
    }
    if (cirrus::support::acpiDeviceCast(mProvider) && !mI2CController) {
        return true;
    }
    auto* acpi = cirrus::support::acpiDeviceCast(mProvider);
    if (!acpi) {
        acpi = cirrus::support::acpiDeviceCast(mProvider->getProperty("acpi-device"));
    }
    if (acpi && !ensureACPIDeviceReady(acpi, "CONTROLLER_PM", "wake")) {
        return false;
    }
    if (mDiscoveredBoard && mPlatformAuthorized && !bootArgEnabled("-cirrusro") && !bootArgStrEquals("-cirrusphase", "probe")) {
        prepareDiscoveredI2CReset();
    }
    mAttachment.communication = mPlatformAuthorized ? "READY" : "READ_ONLY";
    publishAttachmentStatus();
    return true;
}

bool CirrusAudioFixup::pulseResetOutput(volatile uint32_t& pin, const cirrus::platform::ResetControllerQuirk& quirk) {
    // An unmapped register reads as all ones.
    constexpr uint32_t kUnavailable = 0xFFFFFFFFU;
    // The interrupt and wake status bits of the AMD GPIO register are cleared by writing 1. Write 0 to keep them.
    constexpr uint32_t kGpioStatusMask = (1U << 28) | (1U << 29);
    const uint32_t outputEnable = 1U << quirk.outputEnableBit;
    const uint32_t outputHigh = 1U << quirk.assertClearBit;

    uint32_t value = pin;
    setProperty("Cirrus_Platform_Reset_Old", value, 32);
    if (value == kUnavailable) {
        return false;
    }
    pin = (value & ~(kGpioStatusMask | outputHigh)) | outputEnable;
    OSSynchronizeIO();
    const uint32_t verifyLow = pin;
    setProperty("Cirrus_Platform_Reset_VerifyLow", verifyLow, 32);
    IOSleep(quirk.settleMs);

    value = pin;
    if (value == kUnavailable) {
        return false;
    }
    pin = (value & ~kGpioStatusMask) | outputHigh | outputEnable;
    OSSynchronizeIO();
    const uint32_t verifyHigh = pin;
    setProperty("Cirrus_Platform_Reset_VerifyHigh", verifyHigh, 32);
    return !(verifyLow & outputHigh) && (verifyHigh & outputHigh);
}

bool CirrusAudioFixup::pulseResetController(const cirrus::platform::ResetControllerQuirk& quirk) {
    OSDictionary* matching = IOService::nameMatching(quirk.controllerName);
    if (!matching) {
        return false;
    }
    OSIterator* iterator = IOService::getMatchingServices(matching);
    matching->release();
    if (!iterator) {
        return false;
    }
    bool verified = false;
    // The iterator owns the controller until it is released.
    auto* controller = OSDynamicCast(IOService, iterator->getNextObject());
    if (controller && controller->open(this)) {
        IOMemoryDescriptor* memory = controller->getDeviceMemoryWithIndex(0);
        const uint64_t requiredBytes = (uint64_t(quirk.registerIndex) + 1) * sizeof(uint32_t);
        if (memory && memory->getLength() >= quirk.minMemoryLength && memory->getLength() >= requiredBytes &&
            memory->prepare() == kIOReturnSuccess) {
            if (IOMemoryMap* map = memory->map()) {
                const auto address = static_cast<uintptr_t>(map->getVirtualAddress());
                if (address && address % sizeof(uint32_t) == 0) {
                    verified = pulseResetOutput(reinterpret_cast<volatile uint32_t*>(address)[quirk.registerIndex], quirk);
                    CIRRUS_LOG("platform hardware reset quirk %s %s", quirk.controllerName, verified ? "verified" : "not verified");
                }
                map->release();
            }
            memory->complete();
        }
        controller->close(this);
    }
    iterator->release();
    return verified;
}

bool CirrusAudioFixup::performPlatformHardwareReset() {
    if (bootArgEnabled("-cirrusro") || bootArgStrEquals("-cirrusphase", "probe")) {
        setProperty("Cirrus_Reset_Policy", bootArgEnabled("-cirrusro") ? "SKIPPED_READ_ONLY" : "SKIPPED_PROBE_PHASE");
        return true;
    }
    if (!mPlatformAuthorized) {
        setProperty("Cirrus_Reset_Policy", "BLOCKED_NOT_AUTHORIZED");
        return false;
    }
    setProperty("Cirrus_Reset_Policy", "AUTHORIZED");
    if (mNativeSPI.bound()) {
        setProperty("Cirrus_SPI_Reset_Sequence", "BEGIN");
        const auto result = mNativeSPI.prepareHardware(cirrus::support::acpiDeviceCast(mProvider));
        cirrus::diagnostics::publishNumber(*this, "Cirrus_SPI_Reset_Sequence_Return", result);
        setProperty("Cirrus_SPI_Reset_Sequence", result == kIOReturnSuccess ? "COMPLETE" : "FAILED");
        if (result != kIOReturnSuccess) {
            recordAttachmentFailure("RESET", mNativeSPI.failure().reason, result);
        }
        return result == kIOReturnSuccess;
    }
    if (mDiscoveredBoard) {
        return prepareDiscoveredI2CReset();
    }
    const cirrus::platform::ResetControllerQuirk* quirk = mPlatformProfile ? mPlatformProfile->resetQuirk : nullptr;
    if (quirk) {
        return pulseResetController(*quirk);
    }

    CIRRUS_LOG(
        "No platform hardware reset quirk configured for profile %s; continuing with firmware reset state and silicon software reset",
        mPlatformProfile ? mPlatformProfile->name : "unknown");
    return true;
}

void CirrusAudioFixup::resolvePlatformProfile() {
    const auto* previousProfile = mPlatformProfile;
    const uint32_t previousSubsystemId = mPlatformSubsystemId;
    const char* acpiHid = nullptr;
    OSObject* ownedHid = nullptr;
    IOACPIPlatformDevice* acpi = cirrus::support::acpiDeviceCast(mProvider);
    if (!acpi && mProvider) {
        acpi = cirrus::support::acpiDeviceCast(mProvider->getProperty("acpi-device"));
    }
    if (acpi) {
        if (acpi->evaluateObject("_HID", &ownedHid) == kIOReturnSuccess) {
            if (auto* hid = OSDynamicCast(OSString, ownedHid)) {
                acpiHid = hid->getCStringNoCopy();
            }
        }
    }
    if (mProvider && !acpiHid) {
        OSString* ioName = OSDynamicCast(OSString, mProvider->getProperty("IOName"));
        if (ioName) {
            acpiHid = ioName->getCStringNoCopy();
        }
        if (!acpiHid) {
            acpiHid = mProvider->getName();
        }
    }

    mPlatformProfile = cirrus::platform::findPlatformProfile(acpiHid);
    if (!mPlatformProfile) {
        mPlatformProfile = &cirrus::platform::defaultPlatformProfile();
        CIRRUS_LOG("No exact platform profile for ACPI HID %s; using conservative profile %s", acpiHid ? acpiHid : "unknown",
                   mPlatformProfile->name);
    }

    uint32_t pciSubsystemId = 0;
#if defined(KERNEL)
    parseBootArgument("-cirrusssid", &pciSubsystemId, sizeof(pciSubsystemId));
#endif
    if (!pciSubsystemId) {
        IOService* controller = audioController();
        if (auto* pci = cirrus::support::pciDeviceCast(controller)) {
            pciSubsystemId =
                (uint32_t(pci->configRead16(kIOPCIConfigSubSystemVendorID)) << 16) | pci->configRead16(kIOPCIConfigSubSystemID);
        }
        if (controller) {
            controller->release();
        }
    }
    if (const auto* exact = cirrus::platform::findPlatformProfile(acpiHid, pciSubsystemId)) {
        if (exact->identitySource == cirrus::platform::BoardIdentitySource::AudioPCI) {
            mPlatformProfile = exact;
        }
    }
    uint32_t acpiSubsystemId = 0;
    if (acpi) {
        OSObject* object = nullptr;
        if (acpi->evaluateObject("_SUB", &object) == kIOReturnSuccess) {
            if (auto* sub = OSDynamicCast(OSString, object)) {
                cirrus::platform::parseACPISubsystemId(sub->getCStringNoCopy(), acpiSubsystemId);
            }
        }
        OSSafeReleaseNULL(object);
    }
    if (acpiSubsystemId) {
        if (const auto* exact = cirrus::platform::findPlatformProfile(acpiHid, acpiSubsystemId)) {
            if (exact->identitySource == cirrus::platform::BoardIdentitySource::ACPI) {
                mPlatformProfile = exact;
            }
        }
    }
    if (mDiscoveredBoard && acpiHid) {
        const uint32_t subsystemId = acpi ? acpiSubsystemId : pciSubsystemId;
        const auto identity = cirrus::platform::makeBoardIdentity(subsystemId, acpiHid);
        if (mDiscoveredBoard->configuration.permits(identity)) {
            mPlatformProfile = &mDiscoveredProfile;
        }
    }
    mPlatformSubsystemId =
        (mPlatformProfile->identitySource == cirrus::platform::BoardIdentitySource::ACPI && acpi) ? acpiSubsystemId : pciSubsystemId;
    mPlatformAuthorized = cirrus::platform::permitsHardwareInitialization(*mPlatformProfile, mPlatformSubsystemId);
    cirrus::diagnostics::publishNumber(*this, "Cirrus_Platform_ACPI_SSID", acpiSubsystemId);
    setProperty("Cirrus_Platform_Identity_Source",
                (mPlatformProfile->identitySource == cirrus::platform::BoardIdentitySource::ACPI && acpi) ? "ACPI_SUB" : "AUDIO_PCI");
    {
        const uint32_t primaryCandidateId = mPlatformSubsystemId;
        const uint32_t fallbackCandidateId = acpiSubsystemId ? acpiSubsystemId : pciSubsystemId;
        const char* matchSource = "NONE";
        const auto* candidate = cirrus::platform::catalog::lookupCandidate(primaryCandidateId);
        if (candidate) {
            matchSource = "PRIMARY";
        } else if (fallbackCandidateId && fallbackCandidateId != primaryCandidateId) {
            candidate = cirrus::platform::catalog::lookupCandidate(fallbackCandidateId);
            if (candidate) {
                matchSource = (fallbackCandidateId == pciSubsystemId && !acpiSubsystemId) ? "PCI_FALLBACK" : "ACPI_FALLBACK";
            }
        }
        if (!candidate && pciSubsystemId && pciSubsystemId != primaryCandidateId && pciSubsystemId != fallbackCandidateId) {
            candidate = cirrus::platform::catalog::lookupCandidate(pciSubsystemId);
            if (candidate) {
                matchSource = "PCI_FALLBACK";
            }
        }
        const uint32_t reportedSubsystem =
            candidate ? candidate->subsystem : (primaryCandidateId ? primaryCandidateId : fallbackCandidateId);
        const auto candidateLevel = candidate ? candidate->level : cirrus::platform::catalog::SupportLevel::Unknown;
        const auto candidateFamily = candidate ? candidate->family : cirrus::platform::catalog::AmplifierFamily::Unknown;
        const auto missingReason = candidate ? candidate->missingReason
                                             : (reportedSubsystem ? cirrus::platform::catalog::MissingReason::UnrecognizedSubsystemId
                                                                  : cirrus::platform::catalog::MissingReason::NoSubsystemId);
        cirrus::diagnostics::publishNumber(*this, "Cirrus_Candidate_Subsystem", reportedSubsystem);
        setProperty("Cirrus_Candidate_Status", cirrus::platform::catalog::supportLevelName(candidateLevel));
        setProperty("Cirrus_Candidate_Family", cirrus::platform::catalog::familyName(candidateFamily));
        setProperty("Cirrus_Candidate_Amp_Count", uint64_t(candidate ? candidate->ampCount : 0), 32);
        setProperty("Cirrus_Candidate_Missing", cirrus::platform::catalog::missingReasonName(missingReason));
        setProperty("Cirrus_Candidate_Match_Source", matchSource);
    }
    if (!previousProfile || previousProfile != mPlatformProfile || previousSubsystemId != mPlatformSubsystemId) {
        cirrus::diagnostics::publishNumber(*this, "Cirrus_Platform_PCI_SSID", pciSubsystemId);
        setProperty("Cirrus_Platform_Authorized", mPlatformAuthorized ? kOSBooleanTrue : kOSBooleanFalse);
        setProperty("Cirrus_Board_Authorized", mPlatformAuthorized ? kOSBooleanTrue : kOSBooleanFalse);
        setProperty("Cirrus_Platform_Profile", mPlatformProfile->name);
        setProperty("Cirrus_Platform_ACPI_HID", acpiHid ? acpiHid : "unknown");
        CIRRUS_LOG("platform profile selected: %s (hid=%s, endpoints=%lu)", mPlatformProfile->name, acpiHid ? acpiHid : "unknown",
                   static_cast<unsigned long>(mPlatformProfile->endpointCount));
    }
    OSSafeReleaseNULL(ownedHid);
}

bool CirrusAudioFixup::adoptDiscoveredBoard(const cirrus::platform::BoardIdentity& identity, const char* profileName) {
    if (!mDiscoveredBoard || !mDiscoveredBoard->configuration.permits(identity)) {
        delete mDiscoveredBoard;
        mDiscoveredBoard = nullptr;
        return false;
    }
    mDiscoveredProfile = *mPlatformProfile;
    mDiscoveredProfile.name = profileName;
    mDiscoveredProfile.boardConfiguration = &mDiscoveredBoard->configuration;
    mDiscoveredProfile.endpointCount = mDiscoveredBoard->configuration.count;
    mDiscoveredProfile.allowAutomaticInitialization = true;
    mPlatformProfile = &mDiscoveredProfile;
    mPlatformAuthorized = true;
    setProperty("Cirrus_Platform_Profile", mPlatformProfile->name);
    return true;
}

const cirrus::platform::AmplifierDriverRegistration* CirrusAudioFixup::findI2CDriver() const {
    const auto* board = mPlatformProfile->boardConfiguration;
    return board && board->amplifiers && board->count
               ? mDriverRegistry.find(mPlatformProfile->acpiHid, board->amplifiers[0].siliconId, cirrus::core::BusTransportType::I2C)
               : mDriverRegistry.findModel(mPlatformProfile->acpiHid, mPlatformProfile->amplifierModel,
                                           cirrus::core::BusTransportType::I2C);
}

bool CirrusAudioFixup::prepareI2CController(const cirrus::platform::AmplifierDriverRegistration* definition) {
    mAttachment.amplifier = definition ? "REGISTERED_NOT_PROBED" : "UNSUPPORTED";
    if (!mI2CController) {
        mI2CController = createI2CController();
    }
    if (!mI2CController) {
        return false;
    }
    if (!definition) {
        mPlatformAuthorized = false;
        setProperty("Cirrus_Platform_Authorized", kOSBooleanFalse);
        recordAttachmentFailure("AMPLIFIER", "NO_REGISTERED_DRIVER", kIOReturnUnsupported);
    }
    return true;
}

void CirrusAudioFixup::discoverPlatformConfiguration(IOACPIPlatformDevice* acpi,
                                                     const cirrus::platform::AmplifierDriverRegistration& definition) {
    cirrus::transport::ACPIDeviceProperties properties;
    const IOReturn propertyReturn = properties.load(acpi, this);
    cirrus::diagnostics::publishNumber(*this, "Cirrus_Platform_Properties_Return", propertyReturn);
    setProperty("Cirrus_Platform_Properties_Reason", properties.reason());
    setProperty("Cirrus_Platform_Properties_Source", properties.source());
    cirrus::diagnostics::publishNumber(*this, "Cirrus_Platform_DSD_Validate_Return", properties.validationReturn());
    cirrus::diagnostics::publishNumber(*this, "Cirrus_Platform_DSD_Evaluate_Return", properties.evaluationReturn());
    cirrus::diagnostics::publishNumber(*this, "Cirrus_Platform_DSD_Reference_Return", properties.referenceReturn());
    if (gCirrusDebug) {
        cirrus::diagnostics::ACPIObjectEvidence::publish(this, "Cirrus_Platform_DSD", properties.object());
    }
    const char* reason = "ACPI_PROPERTIES_UNAVAILABLE";
    if (propertyReturn == kIOReturnSuccess && mPlatformProfile->identitySource == cirrus::platform::BoardIdentitySource::ACPI) {
        cirrus::transport::ACPIPlatformProperties source(properties);
        cirrus::core::BusEndpoint endpoints[kMaxAmplifiers]{};
        for (size_t i = 0; i < mNativeSPI.count(); ++i) {
            endpoints[i] = mNativeSPI.endpoint(i);
        }
        struct GPIOAccess final : cirrus::platform::BoardDiscoveryContext::GPIOAccess {
            cirrus::transport::NativeSPIHost& host;
            IOACPIPlatformDevice* device;
            GPIOAccess(cirrus::transport::NativeSPIHost& h, IOACPIPlatformDevice* d) : host(h), device(d) {}
            bool read(const char* property, size_t index, uint32_t& value) override {
                return host.readGPIO(device, property, index, value) == kIOReturnSuccess;
            }
        } gpio(mNativeSPI, acpi);
        const cirrus::platform::BoardDiscoveryContext context{
            cirrus::platform::makeBoardIdentity(mPlatformSubsystemId, mPlatformProfile->acpiHid), endpoints, mNativeSPI.count(), source,
            &gpio};
        mDiscoveredBoard = definition.discoverBoard(context, reason);
        adoptDiscoveredBoard(context.identity, "acpi-device-properties");
    }
    setProperty("Cirrus_Platform_Discovery", reason);
}

bool CirrusAudioFixup::setupCommunication(IOService* provider) {
    auto* acpi = cirrus::support::acpiDeviceCast(provider);
#if defined(KERNEL)
    if (gCirrusDebug) {
        setProperty("Cirrus_ACPI_Provider_Cast", acpi ? "REGISTERED_CLASS_MATCH" : "NOT_ACPI");
    }
    if (!acpi && provider && strcmp(provider->getMetaClass()->getClassName(), "IOACPIPlatformDevice") == 0) {
        mAttachment.communication = "TYPE_REJECTED";
        recordAttachmentFailure("PROVIDER", "ACPI_METACLASS_CAST_FAILED", kIOReturnUnsupported);
        return false;
    }
#endif
    if (!acpi) {
        setProperty("Cirrus_Bus", "I2C");
        const auto* expected = findI2CDriver();
        if (!prepareI2CController(expected)) {
            return false;
        }
        if (auto* nubAcpi = cirrus::support::acpiDeviceCast(provider->getProperty("acpi-device"))) {
            if (!ensureACPIDeviceReady(nubAcpi, "COMMUNICATION", "setup")) {
                return false;
            }
        }
        if (expected && expected->discoverBoard && !mPlatformProfile->boardConfiguration && !mDiscoveredBoard) {
            cirrus::transport::I2CPlatformResources resources;
            const char* resourceReason = nullptr;
            const bool loaded = resources.load(provider, resourceReason);
            publishI2CResourceDebugEvidence(resources);
            if (!loaded) {
                setProperty("Cirrus_Platform_Discovery", resourceReason);
                recordAttachmentFailure("PLATFORM", resourceReason, kIOReturnUnsupported);
                publishAttachmentStatus();
                return true;
            }
            cirrus::transport::ACPIPlatformProperties nativeProperties(resources.properties);
            resources.setDiagnosticOwner(this);
            setProperty("Cirrus_Platform_Speaker_ID_Source", "ACPI_PROPERTIES_OR_GPIO");
            const cirrus::platform::BoardDiscoveryContext context{
                cirrus::platform::makeBoardIdentity(mPlatformSubsystemId, mPlatformProfile->acpiHid), resources.endpoints, resources.count,
                nativeProperties, &resources};
            const char* reason = nullptr;
            mDiscoveredBoard = expected->discoverBoard(context, reason);
            setProperty("Cirrus_Platform_Discovery", reason ? reason : "DISCOVERY_NO_REASON");
            CIRRUS_LOG("I2C board discovery: ssid=0x%08X hid=%s reason=%s", mPlatformSubsystemId, mPlatformProfile->acpiHid,
                       reason ? reason : "DISCOVERY_NO_REASON");
            if (adoptDiscoveredBoard(context.identity, "discovered-i2c-board")) {
                setProperty("Cirrus_Platform_Authorized", kOSBooleanTrue);
                setProperty("Cirrus_Board_Authorized", kOSBooleanTrue);
            } else {
                recordAttachmentFailure("PLATFORM", reason ? reason : "DISCOVERY_NO_REASON", kIOReturnUnsupported);
            }
        }
        if (expected && !mDiscoveredBoard && !preflightI2CIdentity(expected)) {
            return false;
        }
        publishAttachmentStatus();
        return true;
    }
    OSObject* resources = nullptr;
    CIRRUS_LOG("BOOT_FLOW ACPI_CRS_BEGIN");
    const IOReturn resourceReturn = acpi->evaluateObject("_CRS", &resources);
    CIRRUS_LOG("BOOT_FLOW ACPI_CRS_END ret=0x%08X", uint32_t(resourceReturn));
    auto* resourceData = OSDynamicCast(OSData, resources);
    cirrus::transport::ACPISPIResources parsed{};
    bool hasI2C = false;
    const auto resourceKind = resourceReturn == kIOReturnSuccess && resourceData
                                  ? cirrus::transport::parseACPISPIResources(static_cast<const uint8_t*>(resourceData->getBytesNoCopy()),
                                                                             resourceData->getLength(), parsed, &hasI2C)
                                  : cirrus::transport::ACPISPIResult::Malformed;
    if (resourceKind == cirrus::transport::ACPISPIResult::Success &&
        !mDriverRegistry.prepareBoardMetadata(cirrus::platform::makeBoardIdentity(mPlatformSubsystemId, mPlatformProfile->acpiHid), acpi,
                                              this, cirrus::core::BusTransportType::SPI)) {
        OSSafeReleaseNULL(resources);
        recordAttachmentFailure("PLATFORM", "BOARD_METADATA_REJECTED", kIOReturnUnsupported);
        return false;
    }
#if defined(KERNEL)
    if (gCirrusDebug) {
        cirrus::diagnostics::publishNumber(*this, "Cirrus_ACPI_CRS_Return", resourceReturn);
        setProperty("Cirrus_ACPI_CRS_Object_Type", resources ? resources->getMetaClass()->getClassName() : "NONE");
        cirrus::diagnostics::publishNumber(*this, "Cirrus_ACPI_CRS_Parse_Result", resourceKind);
        setProperty("Cirrus_ACPI_CRS_Has_I2C", hasI2C ? kOSBooleanTrue : kOSBooleanFalse);
        if (resourceData && resourceData->getLength() <= cirrus::diagnostics::kMaximumPublishedResourceBytes) {
            setProperty("Cirrus_ACPI_CRS_Data", resourceData);
        }
    }
#endif
    OSSafeReleaseNULL(resources);
    if (resourceKind == cirrus::transport::ACPISPIResult::NoSPI && hasI2C) {
        setProperty("Cirrus_Bus", "I2C");
        const auto* expected = findI2CDriver();
        mAttachment.amplifier = expected ? "REGISTERED_NOT_PROBED" : "UNSUPPORTED";
        if (mPlatformProfile->i2cControllerFactory) {
            if (!prepareI2CController(expected)) {
                return false;
            }
            if (expected && !mDiscoveredBoard && !preflightI2CIdentity(expected)) {
                return false;
            }
            publishAttachmentStatus();
            return true;
        }
        mAttachment.communication = "UNSUPPORTED";
        recordAttachmentFailure("COMMUNICATION", "NATIVE_I2C_PROVIDER_CONTRACT_UNAVAILABLE", kIOReturnUnsupported);
        return false;
    }
    if (resourceKind != cirrus::transport::ACPISPIResult::Success || hasI2C) {
        setProperty("Cirrus_Bus", "ACPI_UNRESOLVED");
        mAttachment.communication = "RESOURCE_REJECTED";
        recordAttachmentFailure("RESOURCE", hasI2C ? "MIXED_I2C_SPI_RESOURCES" : "ACPI_SERIAL_RESOURCE_REJECTED",
                                resourceReturn != kIOReturnSuccess ? resourceReturn : kIOReturnUnsupported);
        return false;
    }
    setProperty("Cirrus_Bus", "SPI");
    const cirrus::platform::AmplifierDriverRegistration* selected = nullptr;
    if (mPlatformProfile->boardConfiguration && mPlatformProfile->boardConfiguration->amplifiers &&
        mPlatformProfile->boardConfiguration->count) {
        const auto& first = mPlatformProfile->boardConfiguration->amplifiers[0];
        selected = mDriverRegistry.find(mPlatformProfile->acpiHid, first.siliconId, cirrus::core::BusTransportType::SPI);
    } else {
        selected =
            mDriverRegistry.findModel(mPlatformProfile->acpiHid, mPlatformProfile->amplifierModel, cirrus::core::BusTransportType::SPI);
    }
    if (!selected) {
        mAttachment.amplifier = "UNSUPPORTED";
        const auto factory =
            mPlatformProfile->spiControllerFactory ? mPlatformProfile->spiControllerFactory : cirrus::transport::createNativeSPIController;
        const IOReturn ret = mNativeSPI.bound() ? mNativeSPI.continueBind() : mNativeSPI.bindControllers(acpi, this, factory);
        mAttachment.communication = ret == kIOReturnSuccess ? "READY" : "FAILED";
        if (ret != kIOReturnSuccess) {
            const auto& failure = mNativeSPI.failure();
            recordAttachmentFailure("COMMUNICATION", failure.reason, ret, uint32_t(failure.index));
            return false;
        }
        mPlatformAuthorized = false;
        setProperty("Cirrus_SPI_Status", "CONTROLLERS_ONLY_AMP_UNSUPPORTED");
        setProperty("Cirrus_Platform_Authorized", kOSBooleanFalse);
        recordAttachmentFailure("AMPLIFIER", "NO_REGISTERED_DRIVER", kIOReturnUnsupported);
        return true;
    }
    if (selected->diagnosticOnly && !bootArgEnabled("-cirrusro")) {
        setProperty("Cirrus_Amplifier_Access", "EXPLICIT_READ_ONLY_REQUIRED");
        recordAttachmentFailure("POLICY", "DIAGNOSTIC_DRIVER_REQUIRES_CIRRUSRO", kIOReturnNotPermitted);
        return false;
    }
    mAttachment.amplifier = "REGISTERED_NOT_PROBED";
    const auto format = *selected->format(cirrus::core::BusTransportType::SPI);
    CIRRUS_LOG("BOOT_FLOW SPI_BIND_BEGIN");
    IOReturn ret = mNativeSPI.bound()
                       ? mNativeSPI.continueBind()
                       : mNativeSPI.bind(acpi, this, format,
                                         mPlatformProfile->spiControllerFactory ? mPlatformProfile->spiControllerFactory
                                                                                : cirrus::transport::createNativeSPIController);
    CIRRUS_LOG("BOOT_FLOW SPI_BIND_END ret=0x%08X", uint32_t(ret));
    if (mNativeSPI.powerPending()) {
        setProperty("Cirrus_SPI_Status", "WAITING_CONTROLLER_RESOURCES");
        mAttachment.communication = "WAITING_CONTROLLER_RESOURCES";
        publishAttachmentStatus();
        return true;
    }
    const IOReturn controllerReturn = ret;
    bool writable = false;
    if (ret == kIOReturnSuccess && selected->discoverBoard && !mPlatformProfile->boardConfiguration && !mDiscoveredBoard) {
        discoverPlatformConfiguration(acpi, *selected);
    }
    if (ret == kIOReturnSuccess && !selected->diagnosticOnly && mPlatformAuthorized && mPlatformProfile->boardConfiguration) {
        const auto actual = cirrus::platform::makeBoardIdentity(mPlatformSubsystemId, mPlatformProfile->acpiHid);
        ret = mNativeSPI.configureAuthorized(mDriverRegistry, *mPlatformProfile->boardConfiguration, actual, mPlatformProfile->acpiHid,
                                             !bootArgEnabled("-cirrusro"));
        writable = ret == kIOReturnSuccess && !bootArgEnabled("-cirrusro");
    }
    // Read-only mode forbids writes, but the board is still reported as recognized.
    setProperty("Cirrus_Board_Authorized",
                ret == kIOReturnSuccess && mPlatformAuthorized && mPlatformProfile->boardConfiguration ? kOSBooleanTrue : kOSBooleanFalse);
    mPlatformAuthorized = writable;
    setProperty("Cirrus_Platform_Authorized", writable ? kOSBooleanTrue : kOSBooleanFalse);
    cirrus::diagnostics::publishNumber(*this, "Cirrus_SPI_Bind_Return", ret);
    setProperty("Cirrus_SPI_Status", ret == kIOReturnSuccess ? (writable ? "BOUND_AUTHORIZED" : "BOUND_READ_ONLY") : "BIND_FAILED");
    const auto& failure = mNativeSPI.failure();
    publishSPIFailure();
    mAttachment.communication = controllerReturn == kIOReturnSuccess ? (writable ? "READY" : "READ_ONLY") : "FAILED";
    publishAttachmentStatus();
    if (ret != kIOReturnSuccess) {
        recordAttachmentFailure(controllerReturn == kIOReturnSuccess ? "POLICY" : "COMMUNICATION", failure.reason, ret,
                                uint32_t(failure.index));
        CIRRUS_ERR("SPI bind rejected: reason=%s index=%lu source=%s detail=0x%08X ret=0x%08X", failure.reason,
                   static_cast<unsigned long>(failure.index), failure.source, failure.detail, ret);
    } else {
        CIRRUS_LOG("SPI bound: endpoints=%lu board=%s access=%s", static_cast<unsigned long>(mNativeSPI.count()), mPlatformProfile->name,
                   writable ? "AUTHORIZED_WRITES" : "READ_ONLY");
    }
    return ret == kIOReturnSuccess;
}

void CirrusAudioFixup::publishSPIFailure() {
    const auto& failure = mNativeSPI.failure();
    setProperty("Cirrus_SPI_Failure_Reason", failure.reason);
    cirrus::diagnostics::publishNumber(*this, "Cirrus_SPI_Failure_Index", failure.index);
    setProperty("Cirrus_SPI_Failure_Source", failure.source);
    cirrus::diagnostics::publishNumber(*this, "Cirrus_SPI_Failure_Detail", failure.detail);
}

size_t CirrusAudioFixup::detectNativeSPIAmplifiers() {
    mAmplifierCount = 0;
    size_t identitySamples = 0;
    mProbingAmplifiers = true;
    cirrus::diagnostics::publishNumber(*this, "Cirrus_SPI_Resource_Count", mNativeSPI.count());
    for (size_t i = 0; i < mNativeSPI.count() && i < kMaxAmplifiers; ++i) {
        const auto endpoint = mNativeSPI.endpoint(i);
        cirrus::diagnostics::publishIndexedNumber(*this, "SPI", i, "ChipSelect", endpoint.spiChipSelect);
        cirrus::diagnostics::publishIndexedText(*this, "SPI", i, "Controller", endpoint.controllerPath);
        cirrus::diagnostics::publishIndexedNumber(*this, "SPI", i, "ClockHz", endpoint.spiClockHz);
        cirrus::diagnostics::publishIndexedNumber(*this, "SPI", i, "Mode", endpoint.spiMode);
        auto* io = mNativeSPI.registers(i);
        uint32_t identityRegister = 0, identityMask = 0xffffffffU;
        const cirrus::platform::AmplifierDriverRegistration* definition = nullptr;
        const cirrus::platform::AmplifierBinding* configuredBinding = nullptr;
        if (mPlatformProfile->boardConfiguration) {
            const auto& board = *mPlatformProfile->boardConfiguration;
            for (size_t j = 0; j < board.count; ++j) {
                if (endpoint.sameDevice(board.amplifiers[j].endpoint)) {
                    configuredBinding = &board.amplifiers[j];
                    const char* hid = configuredBinding->acpiHid ? configuredBinding->acpiHid : mPlatformProfile->acpiHid;
                    if (hid && mPlatformProfile->acpiHid && !strcmp(hid, mPlatformProfile->acpiHid)) {
                        definition = mDriverRegistry.find(hid, configuredBinding->siliconId, cirrus::core::BusTransportType::SPI);
                    }
                    break;
                }
            }
            if (!definition) {
                mAttachment.amplifier = "UNSUPPORTED";
                recordAttachmentFailure("AMPLIFIER", "NO_REGISTERED_DRIVER", kIOReturnUnsupported, uint32_t(i));
                CIRRUS_ERR("SPI endpoint has no matching registered driver: endpoint=%lu controller=%s CS=%u; no probe",
                           static_cast<unsigned long>(i), endpoint.controllerPath, endpoint.spiChipSelect);
                continue;
            }
        } else {
            definition =
                mDriverRegistry.findModel(mPlatformProfile->acpiHid, mPlatformProfile->amplifierModel, cirrus::core::BusTransportType::SPI);
        }
        if (!definition) {
            continue;
        }
        identityRegister = definition->identityRegister;
        identityMask = definition->identityMask;
        if (io && definition->prepareIdentity && !bootArgEnabled("-cirrusro") && !bootArgStrEquals("-cirrusphase", "probe")) {
            const auto ready = definition->prepareIdentity(*io);
            cirrus::diagnostics::publishIndexedNumber(*this, "SPI", i, "Identity_Prepare_Return", ready);
            if (ready != kIOReturnSuccess) {
                mAttachment.communication = "FAILED";
                recordAttachmentFailure("COMMUNICATION", "SPI_IDENTITY_PREPARATION_FAILED", ready, uint32_t(i));
                continue;
            }
        }
        uint32_t id = 0;
        const bool readable = io && io->read(identityRegister, &id);
        const uint32_t rawId = id;
        recordTrace(TRACE_PROBE, uint8_t(i), false, false, identityRegister, readable ? rawId : 0,
                    io ? io->lastError() : kIOReturnNotReady);
        cirrus::diagnostics::publishIndexedNumber(*this, "SPI", i, "RawDeviceID", rawId);
        id &= identityMask;
        cirrus::diagnostics::publishIndexedNumber(*this, "SPI", i, "Probe_Return", io ? io->lastError() : kIOReturnNotReady);
        cirrus::diagnostics::publishIndexedNumber(*this, "SPI", i, "DeviceID", id);
        if (!readable) {
            mAttachment.communication = "FAILED";
            recordAttachmentFailure("COMMUNICATION", "SPI_IDENTITY_TRANSFER_FAILED", io ? io->lastError() : kIOReturnNotReady, uint32_t(i));
            CIRRUS_ERR("SPI identity read failed: endpoint=%lu controller=%s CS=%u reg=0x%08X ret=0x%08X", static_cast<unsigned long>(i),
                       endpoint.controllerPath, endpoint.spiChipSelect, identityRegister, io ? io->lastError() : kIOReturnNotReady);
            continue;
        }
        if (id != (configuredBinding ? configuredBinding->siliconId : definition->siliconId)) {
            mAttachment.communication = "READY";
            mAttachment.amplifier = "IDENTITY_MISMATCH";
            recordAttachmentFailure("AMPLIFIER", "AMP_IDENTITY_MISMATCH", kIOReturnNotFound, uint32_t(i));
            CIRRUS_ERR("SPI silicon unsupported/mismatched: endpoint=%lu controller=%s CS=%u DEVID=0x%08X; no initialization",
                       static_cast<unsigned long>(i), endpoint.controllerPath, endpoint.spiChipSelect, id);
            if (bootArgEnabled("-cirrusdbg")) {
                // Repeat the read at lower clocks to tell a wrong device from a signal problem.
                constexpr uint32_t kClockDivisors[] = {1, 4, 16};
                constexpr unsigned kReadsPerClock = 3, kMaximumErrors = 3;
                constexpr unsigned kCompleteSampleCount = kReadsPerClock * unsigned(sizeof(kClockDivisors) / sizeof(kClockDivisors[0]));
                // Limit for all endpoints together.
                constexpr size_t kMaximumIdentitySamples = 32;
                unsigned sample = 0, errors = 0;
                for (auto divisor : kClockDivisors) {
                    const uint32_t hz = endpoint.spiClockHz / divisor;
                    for (unsigned repeat = 0;
                         hz && repeat < kReadsPerClock && identitySamples < kMaximumIdentitySamples && errors < kMaximumErrors; ++repeat) {
                        ++identitySamples;
                        uint32_t observed = 0;
                        const auto result = mNativeSPI.readDiagnostic(i, hz, *definition->format(cirrus::core::BusTransportType::SPI),
                                                                      identityRegister, observed);
                        char key[cirrus::diagnostics::kPropertyNameBytes]{}, detail[128]{};
                        snprintf(detail, sizeof(detail), "hz=%u reg=0x%08x value=0x%08x ret=0x%08x", hz, identityRegister, observed,
                                 uint32_t(result));
                        snprintf(key, sizeof(key), "Cirrus_SPI_%lu_Identity_Sample_%u", static_cast<unsigned long>(i), sample++);
                        setProperty(key, detail);
                        if (result != kIOReturnSuccess) {
                            ++errors;
                        }
                        if (result == kIOReturnSuccess &&
                            (observed & identityMask) == (configuredBinding ? configuredBinding->siliconId : definition->siliconId)) {
                            cirrus::diagnostics::publishIndexedNumber(*this, "SPI", i, "Diagnostic_Match_Hz", hz);
                        }
                    }
                }
                cirrus::diagnostics::publishIndexedText(*this, "SPI", i, "Identity_Samples_Status",
                                                        errors >= kMaximumErrors         ? "STOPPED_AFTER_ERRORS"
                                                        : sample == kCompleteSampleCount ? "COMPLETE"
                                                                                         : "PARTIAL_LIMIT");
            }
            continue;
        }
        auto& amp = mAmplifiers[mAmplifierCount++];
        amp = {};
        snprintf(amp.endpointLabel, sizeof(amp.endpointLabel), "spi%u", unsigned(i));
        amp.name = amp.endpointLabel;
        // Not an I2C device.
        amp.address = 0xff;
        amp.channel = cirrus::core::AudioChannel::MaxChannels;
        amp.registerIO = io;
        amp.endpoint = endpoint;
        amp.endpointIndex = uint8_t(i);
        amp.model = definition->model;
        amp.present = true;
        amp.deviceId = id;
        if (mPlatformProfile->boardConfiguration) {
            const auto& board = *mPlatformProfile->boardConfiguration;
            for (size_t j = 0; j < board.count; ++j) {
                const auto& binding = board.amplifiers[j];
                if (endpoint.sameDevice(binding.endpoint) && id == binding.siliconId) {
                    amp.channel = static_cast<cirrus::core::AudioChannel>(binding.channelIndex);
                }
            }
        }
        CIRRUS_LOG("SPI endpoint=%lu controller=%s CS=%u clock=%u mode=%u DEVID=0x%08X", static_cast<unsigned long>(i),
                   endpoint.controllerPath, endpoint.spiChipSelect, endpoint.spiClockHz, endpoint.spiMode, id);
    }
    mProbingAmplifiers = false;
    publishDiscoveryResult(mPlatformAuthorized ? "DETECTED_AUTHORIZED" : "DETECTED_READ_ONLY");
    return mAmplifierCount;
}

void CirrusAudioFixup::publishDiscoveryResult(const char* detected) {
    if (mAmplifierCount) {
        const bool complete = mAmplifierCount == expectedAmplifierCount();
        mAttachment.amplifier = complete ? "DETECTED" : "PARTIAL";
        mAttachment.communication = !complete && !strcmp(mAttachment.latest.stage, "COMMUNICATION") ? "PARTIAL" : "READY";
    }
    publishAttachmentStatus();
    publishStatistics();
    cirrus::diagnostics::publishNumber(*this, "Cirrus_Detected_Amplifiers", mAmplifierCount);
    setProperty("Cirrus_Amp_Discovery", mAmplifierCount ? detected : "NONE");
}

void CirrusAudioFixup::teardownCommunication() {
    releaseAmplifierDrivers();
    for (auto& amp : mAmplifiers) {
        amp.registerIO = nullptr;
    }
    mNativeSPI.shutdown();
    removeProperty("Cirrus_Board_Metadata");
    if (mPlatformProfile == &mDiscoveredProfile) {
        mPlatformProfile = &cirrus::platform::defaultPlatformProfile();
    }
    delete mDiscoveredBoard;
    mDiscoveredBoard = nullptr;
    mDiscoveredProfile = {};
}

void CirrusAudioFixup::bringUpAmplifiers() {
    CIRRUS_LOG("starting hardware initialization flow");
    if (bootArgEnabled("-cirrusro")) {
        return;
    }
    if (!mPlatformAuthorized || !mPlatformProfile || mAmplifierCount != expectedAmplifierCount()) {
#if defined(KERNEL)
        publishBootCheckpoint(this, "BRINGUP_POLICY_BLOCKED", kIOReturnNotPermitted);
#endif
        setProperty("Cirrus_Runtime_Block_Reason", !mPlatformAuthorized ? "BOARD_NOT_AUTHORIZED" : "INCOMPLETE_TOPOLOGY");
        CIRRUS_ERR("initialization blocked: authorized=%u detected=%lu expected=%lu; no amplifier initialization",
                   unsigned(mPlatformAuthorized), static_cast<unsigned long>(mAmplifierCount),
                   static_cast<unsigned long>(expectedAmplifierCount()));
        publishDriverVerdict();
        return;
    }
    for (size_t i = 0; i < mAmplifierCount; ++i) {
        if (!mAmplifiers[i].present) {
            publishDriverVerdict();
            return;
        }
    }

    if (stopAfterDebugStage("probe")) {
        publishDriverVerdict();
        return;
    }
    if (!bindAmplifierDrivers()) {
#if defined(KERNEL)
        publishBootCheckpoint(this, "DRIVER_BIND_FAILED", kIOReturnNotReady);
#endif
        publishDriverVerdict();
        return;
    }
    if (mAmplifierManager.stage() == cirrus::core::AmplifierStage::Detached) {
#if defined(KERNEL)
        publishBootCheckpoint(this, "AMPLIFIER_LIFECYCLE_BEGIN");
#endif
        IOReturn result = mAmplifierManager.bringUp();
        cirrus::diagnostics::publishNumber(*this, "Cirrus_Runtime_BringUp_Return", result);
#if defined(KERNEL)
        const auto stage = mAmplifierManager.stage();
        const bool pending = stage == cirrus::core::AmplifierStage::Waiting || stage == cirrus::core::AmplifierStage::DebugHalted;
        publishBootCheckpoint(this, pending ? "AMPLIFIER_LIFECYCLE_DEFERRED" : "AMPLIFIER_LIFECYCLE_END",
                              pending ? kIOReturnSuccess : result);
#endif
        if (result != kIOReturnSuccess) {
            CIRRUS_LOG("amplifier bring-up paused/failed: stage=%u ret=0x%08X", unsigned(mAmplifierManager.stage()), result);
        }
    }
    for (size_t i = 0; i < mAmplifierManager.count(); ++i) {
        const auto* status = mAmplifierManager.status(i);
        if (status) {
            mAmplifiers[i].initialized =
                status->stage == cirrus::core::AmplifierStage::Ready || status->stage == cirrus::core::AmplifierStage::Playing;
            if (mAmplifiers[i].initialized) {
                mAmplifiers[i].playbackFaulted = false;
            } else if (status->stage == cirrus::core::AmplifierStage::Faulted) {
                mAmplifiers[i].playbackFaulted = true;
            }
            if (status->firstFailure != kIOReturnSuccess && !mAmplifiers[i].initialized) {
                CIRRUS_ERR("AMP driver failure: index=%lu stage=%u first=0x%08X cleanup=0x%08X", static_cast<unsigned long>(i),
                           unsigned(status->firstFailureStage), status->firstFailure, status->cleanupResult);
            }
        }
    }

    publishDriverVerdict();
    CIRRUS_LOG("hardware initialization flow complete");
}

bool CirrusAudioFixup::stopAfterDebugStage(const char* stage) {
    if (!bootArgStrEquals("-cirrusphase", stage)) {
        return false;
    }
    mDebugPhaseHalted = true;
    setProperty("Cirrus_Debug_Phase", stage);
    return true;
}

bool CirrusAudioFixup::matchI2CIdentity(size_t index, cirrus::core::RegisterMap& map, uint32_t identityRegister, uint32_t identityMask,
                                        uint32_t siliconId, uint32_t& rawId) {
    const bool readable = map.read(identityRegister, &rawId);
    const IOReturn result = map.lastError();
    recordTrace(TRACE_PROBE, uint8_t(index), false, false, identityRegister, readable ? rawId : 0, result);
    cirrus::diagnostics::publishIndexedNumber(*this, "I2C", index, "Probe_Return", result);
    cirrus::diagnostics::publishIndexedNumber(*this, "I2C", index, "RawDeviceID", rawId);
    cirrus::diagnostics::publishIndexedNumber(*this, "I2C", index, "DeviceID", rawId & identityMask);
    if (!readable) {
        const bool unsupported = result == kIOReturnUnsupported;
        mAttachment.communication = unsupported ? "UNSUPPORTED" : "FAILED";
        recordAttachmentFailure("COMMUNICATION", unsupported ? "I2C_ADDRESSED_FUNCTION_UNSUPPORTED" : "I2C_IDENTITY_TRANSFER_FAILED",
                                result, uint32_t(index));
        return false;
    }
    mAttachment.communication = "READY";
    if ((rawId & identityMask) != siliconId) {
        mAttachment.amplifier = "IDENTITY_MISMATCH";
        recordAttachmentFailure("AMPLIFIER", "AMP_IDENTITY_MISMATCH", kIOReturnNotFound, uint32_t(index));
        return false;
    }
    return true;
}

size_t CirrusAudioFixup::detectConfiguredI2CAmplifiers() {
    // Running drivers use the endpoints and ports, so these must not be replaced.
    if (mAmplifierManager.bound()) {
        return mAmplifierCount;
    }
    releaseAmplifierDrivers();
    mAmplifierCount = 0;
    if (!mPlatformAuthorized || !mPlatformProfile || !mPlatformProfile->boardConfiguration) {
        recordAttachmentFailure("POLICY", "BOARD_NOT_AUTHORIZED", kIOReturnNotPermitted);
        return 0;
    }
    const auto& board = *mPlatformProfile->boardConfiguration;
    if (!board.amplifiers) {
        recordAttachmentFailure("RESOURCE", "INVALID_BOARD_BINDINGS", kIOReturnBadArgument);
        return 0;
    }
    const auto* expected =
        board.count ? mDriverRegistry.find(mPlatformProfile->acpiHid, board.amplifiers[0].siliconId, cirrus::core::BusTransportType::I2C)
                    : nullptr;
    mAttachment.amplifier = expected ? "REGISTERED_NOT_PROBED" : "UNSUPPORTED";
    int length = sizeof(mRuntimeControllerPath);
    if (!mProvider->getPath(mRuntimeControllerPath, &length, gIOServicePlane)) {
        return 0;
    }
    const bool readOnly = bootArgEnabled("-cirrusro");
    // The controller stays open for the drivers. The provider must not be opened twice.
    if (!mI2CController) {
        mI2CController = createI2CController();
    }
    if (!mI2CController) {
        return 0;
    }
    for (size_t i = 0; i < board.count && mAmplifierCount < kMaxAmplifiers; ++i) {
        const auto& binding = board.amplifiers[i];
        const auto& endpoint = binding.endpoint;
        if (!endpoint.valid() || endpoint.transport != cirrus::core::BusTransportType::I2C || endpoint.tenBitAddress ||
            strcmp(endpoint.controllerPath, mRuntimeControllerPath)) {
            recordAttachmentFailure("RESOURCE", "I2C_ENDPOINT_UNMATCHED", kIOReturnUnsupported, uint32_t(i));
            CIRRUS_ERR("I2C endpoint unsupported/unmatched: index=%lu controller=%s address=0x%X tenBit=%u bus=%u",
                       static_cast<unsigned long>(i), endpoint.controllerPath, unsigned(endpoint.i2cAddress),
                       unsigned(endpoint.tenBitAddress), unsigned(endpoint.transport));
            continue;
        }
        const char* hid = binding.acpiHid ? binding.acpiHid : mPlatformProfile->acpiHid;
        const auto* driver = mDriverRegistry.find(hid, binding.siliconId, cirrus::core::BusTransportType::I2C);
        if (!hid || !mPlatformProfile->acpiHid || !driver || strcmp(hid, mPlatformProfile->acpiHid)) {
            mAttachment.amplifier = "UNSUPPORTED";
            recordAttachmentFailure("AMPLIFIER", "NO_REGISTERED_DRIVER", kIOReturnUnsupported, uint32_t(i));
            CIRRUS_ERR("I2C driver unsupported: endpoint=%lu hid=%s silicon=0x%08X", static_cast<unsigned long>(i), hid ? hid : "unknown",
                       binding.siliconId);
            continue;
        }
        cirrus::transport::I2CRegisterBus bus(mI2CController, {endpoint.i2cAddress, endpoint.tenBitAddress});
        cirrus::core::RegisterMap map(bus, *driver->format(cirrus::core::BusTransportType::I2C), false);
        // Without a reset line the amplifier can still hibernate. The identity read below reports any failure.
        if (driver->prepareIdentity && !readOnly && !bootArgStrEquals("-cirrusphase", "probe")) {
            cirrus::diagnostics::publishIndexedNumber(*this, "I2C", i, "Identity_Prepare_Return", driver->prepareIdentity(map));
        }
        uint32_t id = 0;
        if (!matchI2CIdentity(i, map, driver->identityRegister, driver->identityMask, binding.siliconId, id)) {
            CIRRUS_ERR(
                "I2C identity rejected: endpoint=%lu controller=%s address=0x%X actual=0x%08X expected=0x%08X mask=0x%08X ret=0x%08X",
                static_cast<unsigned long>(i), endpoint.controllerPath, unsigned(endpoint.i2cAddress), id, binding.siliconId,
                driver->identityMask, map.lastError());
            continue;
        }
        auto& amp = mAmplifiers[mAmplifierCount];
        amp = {};
        snprintf(amp.endpointLabel, sizeof(amp.endpointLabel), "i2c%u", unsigned(i));
        amp.name = amp.endpointLabel;
        amp.endpoint = endpoint;
        amp.address = uint8_t(endpoint.i2cAddress);
        amp.endpointIndex = uint8_t(mAmplifierCount);
        amp.channel = static_cast<cirrus::core::AudioChannel>(binding.channelIndex);
        if (readOnly) {
            if (!openI2CEndpoint(mAmplifierCount, endpoint, *driver->format(cirrus::core::BusTransportType::I2C), false)) {
                break;
            }
            amp.registerIO = mI2CMaps[mAmplifierCount];
        }
        amp.model = driver->model;
        amp.deviceId = binding.siliconId;
        amp.present = true;
        ++mAmplifierCount;
    }
    publishDiscoveryResult("DETECTED_CONFIGURED_I2C");
    return mAmplifierCount;
}

size_t CirrusAudioFixup::detectAmplifiers() {
    if (mAmplifierManager.bound()) {
        return mAmplifierCount;
    }
    if (mPlatformProfile && mPlatformProfile->boardConfiguration) {
        return detectConfiguredI2CAmplifiers();
    }
    for (size_t i = 0; i < kMaxAmplifiers; ++i) {
        closeI2CEndpoint(i);
        mAmplifiers[i] = {};
    }
    mAmplifierCount = 0;
    const auto& profile = mPlatformProfile ? *mPlatformProfile : cirrus::platform::defaultPlatformProfile();
    const auto* definition = mDriverRegistry.findModel(profile.acpiHid, profile.amplifierModel, cirrus::core::BusTransportType::I2C);
    if (!definition) {
        mAttachment.amplifier = "UNSUPPORTED";
        recordAttachmentFailure("AMPLIFIER", "NO_REGISTERED_DRIVER", kIOReturnUnsupported);
        return 0;
    }
    mAttachment.amplifier = "REGISTERED_NOT_PROBED";
    if (!profile.endpoints || !profile.endpointCount) {
        recordAttachmentFailure("RESOURCE", "INVALID_BOARD_BINDINGS", kIOReturnBadArgument);
        return 0;
    }
    if (!mPlatformAuthorized && !bootArgEnabled("-cirruslegacyprobe")) {
        recordAttachmentFailure("POLICY", "BOARD_NOT_AUTHORIZED", kIOReturnNotPermitted);
        return 0;
    }
    int pathLength = sizeof(mRuntimeControllerPath);
    if (!mProvider->getPath(mRuntimeControllerPath, &pathLength, gIOServicePlane)) {
        return 0;
    }
    if (!mI2CController) {
        mI2CController = createI2CController();
    }
    if (!mI2CController) {
        return 0;
    }
    mProbingAmplifiers = true;
    for (size_t i = 0; i < profile.endpointCount && mAmplifierCount < kMaxAmplifiers; ++i) {
        const auto& candidate = profile.endpoints[i];
        const size_t index = mAmplifierCount;
        const cirrus::core::BusEndpoint endpoint{cirrus::core::BusTransportType::I2C, mRuntimeControllerPath, candidate.address};
        if (!openI2CEndpoint(index, endpoint, *definition->format(cirrus::core::BusTransportType::I2C), false)) {
            break;
        }
        uint32_t id = 0;
        if (!matchI2CIdentity(i, *mI2CMaps[index], definition->identityRegister, definition->identityMask, definition->siliconId, id)) {
            closeI2CEndpoint(index);
            continue;
        }
        auto& amp = mAmplifiers[index];
        amp = {};
        amp.name = candidate.name;
        amp.address = candidate.address;
        amp.model = definition->model;
        amp.channel = candidate.channel;
        amp.present = true;
        amp.deviceId = id & definition->identityMask;
        amp.endpoint = endpoint;
        amp.endpointIndex = uint8_t(index);
        amp.registerIO = mI2CMaps[index];
        ++mAmplifierCount;
    }
    mProbingAmplifiers = false;
    setProperty("Cirrus_Discovery_Fallback", kOSBooleanFalse);
    publishDiscoveryResult("DETECTED");
    return mAmplifierCount;
}

void CirrusAudioFixup::finishTransfer(AmplifierState& amp, TraceSource source, bool isWrite, bool isBulk, uint32_t reg, uint32_t traced,
                                      uint32_t expected, bool succeeded, IOReturn result) {
    mLastTransferReturn = result;
    recordTrace(source, amp.endpointIndex, isWrite, isBulk, reg, traced, result);
    if (!succeeded && !mCapturingFailureSnapshot) {
        const auto failure = amp.endpoint.transport == cirrus::core::BusTransportType::SPI ? DIAG_SPI_TRANSFER : DIAG_I2C_TRANSFER;
        recordDiagnosticFailure(amp, failure, reg, expected, 0, result);
        // The snapshot reads registers and replaces the result of this transfer.
        mLastTransferReturn = result;
    }
}

bool CirrusAudioFixup::bulkRead(AmplifierState& amp, UInt32 reg, UInt8* data, size_t length, TraceSource source) {
    if (!data || !length) {
        mLastTransferReturn = kIOReturnBadArgument;
        return false;
    }
    const bool ready = communicationReady() && amp.registerIO;
    const bool ok = ready && (source == TRACE_DUMP ? amp.registerIO->bulkReadForDiagnostic(reg, data, length)
                                                   : amp.registerIO->bulkRead(reg, data, length));
    finishTransfer(amp, source, false, true, reg, uint32_t(length), uint32_t(length), ok,
                   ready ? amp.registerIO->lastError() : kIOReturnNotReady);
    return ok;
}

bool CirrusAudioFixup::bulkWrite(AmplifierState& amp, UInt32 reg, const UInt8* data, size_t length, TraceSource source) {
    if (length && !data) {
        mLastTransferReturn = kIOReturnBadArgument;
        return false;
    }
    const bool ready = communicationReady() && amp.registerIO;
    const bool ok = ready && amp.registerIO->bulkWrite(reg, data, length);
    finishTransfer(amp, source, true, true, reg, uint32_t(length), uint32_t(length), ok,
                   ready ? amp.registerIO->lastError() : kIOReturnNotReady);
    return ok;
}

bool CirrusAudioFixup::readRegister(AmplifierState& amp, UInt32 reg, UInt32* value, TraceSource source) {
    if (!value) {
        mLastTransferReturn = kIOReturnBadArgument;
        return false;
    }
    const bool ready = communicationReady() && amp.registerIO;
    const bool ok = ready && (source == TRACE_DUMP ? amp.registerIO->readForDiagnostic(reg, value) : amp.registerIO->read(reg, value));
    finishTransfer(amp, source, false, false, reg, ok ? *value : 0, sizeof(*value), ok,
                   ready ? amp.registerIO->lastError() : kIOReturnNotReady);
    return ok;
}

bool CirrusAudioFixup::writeRegister(AmplifierState& amp, UInt32 reg, UInt32 value, TraceSource source) {
    const bool ready = communicationReady() && amp.registerIO;
    const bool ok = ready && amp.registerIO->write(reg, value);
    finishTransfer(amp, source, true, false, reg, value, value, ok, ready ? amp.registerIO->lastError() : kIOReturnNotReady);
    return ok;
}

bool CirrusAudioFixup::updateRegisterBits(AmplifierState& amp, UInt32 reg, UInt32 mask, UInt32 value, TraceSource source) {
    UInt32 currentVal = 0;
    if (!readRegister(amp, reg, &currentVal, source)) {
        CIRRUS_LOG("updateRegisterBits failed: read error at 0x%05X", reg);
        return false;
    }

    UInt32 newVal = (currentVal & ~mask) | (value & mask);

    if (newVal == currentVal) {
        return true;
    }

    return writeRegister(amp, reg, newVal, source);
}

bool CirrusAudioFixup::pollRegisterBit(AmplifierState& amp, UInt32 reg, UInt32 mask, UInt32 targetVal, UInt32 timeoutMs,
                                       TraceSource source) {
    if (!timeoutMs) {
        mLastTransferReturn = kIOReturnBadArgument;
        return false;
    }
    UInt32 val = 0;
    for (UInt32 i = 0; i < timeoutMs; i++) {
        if (!readRegister(amp, reg, &val, source)) {
            return false;
        }
        if ((val & mask) == targetVal) {
            CIRRUS_LOG("Amp %s: poll reg=0x%05X mask=0x%X expect=0x%X elapsed=%dms iterations=%d", amp.name, reg, mask, targetVal, i + 1,
                       i + 1);
            return true;
        }
        if (i + 1 < timeoutMs) {
            IOSleep(1);
        }
    }

    CIRRUS_ERR("Amp %s: pollRegisterBit timeout! reg=0x%05X, mask=0x%X, val=0x%08X", amp.name, reg, mask, val);
    mLastTransferReturn = kIOReturnTimeout;

    return false;
}

void CirrusAudioFixup::probeAmplifier(AmplifierState& amp) {
    const auto* definition = mDriverRegistry.find(mPlatformProfile->acpiHid, amp.deviceId, amp.endpoint.transport);
    if (!definition || !definition->inspect) {
        return;
    }
    AmplifierHostAdapter host;
    host.bind(this, &amp);
    ServiceRegisterIO io(this, amp, TRACE_DUMP);
    cirrus::platform::AmplifierBinding binding{
        amp.endpoint, amp.deviceId, uint32_t(amp.channel), 1, amp.name, mPlatformProfile->acpiHid, 2};
    const auto actual = cirrus::platform::makeBoardIdentity(mPlatformSubsystemId, mPlatformProfile->acpiHid);
    cirrus::platform::BoardConfiguration board{actual, &binding, 1, false, false, false};
    cirrus::firmware::FirmwareBundle firmware{};
    cirrus::platform::AmplifierDriverContext context{io,      amp.endpoint, board, actual, 0, firmware, mPlatformProfile->acpiHid,
                                                     nullptr, nullptr,      &host};
    definition->inspect(context);
}

bool CirrusAudioFixup::preflightI2CIdentity(const cirrus::platform::AmplifierDriverRegistration* definition) {
    if (!mPlatformAuthorized || bootArgEnabled("-cirrusro") || !definition || !mI2CController) {
        return true;
    }
    const auto* board = mPlatformProfile->boardConfiguration;
    if ((board && (!board->amplifiers || !board->count)) ||
        (!board && (!mPlatformProfile->endpoints || !mPlatformProfile->endpointCount))) {
        mAttachment.communication = "RESOURCE_REJECTED";
        recordAttachmentFailure("RESOURCE", "INVALID_BOARD_BINDINGS", kIOReturnBadArgument);
        return false;
    }
    const uint16_t address = board && board->amplifiers && board->count ? board->amplifiers[0].endpoint.i2cAddress
                             : mPlatformProfile->endpointCount          ? mPlatformProfile->endpoints[0].address
                                                                        : 0;
    if (!address) {
        return true;
    }
    if (board && board->amplifiers && board->count) {
        char path[256]{};
        int length = sizeof(path);
        const auto& endpoint = board->amplifiers[0].endpoint;
        if (endpoint.transport != cirrus::core::BusTransportType::I2C || endpoint.tenBitAddress || !mProvider ||
            !mProvider->getPath(path, &length, gIOServicePlane) || !endpoint.controllerPath || strcmp(path, endpoint.controllerPath)) {
            mAttachment.communication = "RESOURCE_REJECTED";
            recordAttachmentFailure("RESOURCE", "I2C_ENDPOINT_UNMATCHED", kIOReturnUnsupported);
            return false;
        }
    }
    cirrus::transport::I2CRegisterBus bus(mI2CController, {address, false});
    cirrus::core::RegisterMap map(bus, *definition->format(cirrus::core::BusTransportType::I2C), false);
    uint32_t id = 0;
    const bool readable = map.read(definition->identityRegister, &id);
    const auto result = map.lastError();
    recordTrace(TRACE_PROBE, 0, false, false, definition->identityRegister, readable ? id : 0, result);
    cirrus::diagnostics::publishNumber(*this, "Cirrus_I2C_Preflight_Return", result);
    cirrus::diagnostics::publishNumber(*this, "Cirrus_I2C_Preflight_DeviceID", id);
    if (!readable && result == kIOReturnUnsupported) {
        mAttachment.communication = "UNSUPPORTED";
        recordAttachmentFailure("COMMUNICATION", "I2C_ADDRESSED_FUNCTION_UNSUPPORTED", result);
        return false;
    }
    if (readable && (id & definition->identityMask) != definition->siliconId) {
        mAttachment.communication = "READY";
        mAttachment.amplifier = "IDENTITY_MISMATCH";
        mPlatformAuthorized = false;
        setProperty("Cirrus_Platform_Authorized", kOSBooleanFalse);
        recordAttachmentFailure("AMPLIFIER", "AMP_IDENTITY_MISMATCH", kIOReturnNotFound);
    }
    return true;
}
