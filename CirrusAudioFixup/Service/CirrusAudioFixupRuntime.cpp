#include "Service/CirrusAudioFixupSupport.hpp"

bool CirrusAudioFixup::setupAmplifierInterrupt() {
    setProperty("Cirrus_Amp_IRQ_Mode", "POLLING");
    const auto* wiring = mPlatformProfile ? mPlatformProfile->interruptWiring : nullptr;
    if (!bootArgEnabled("-cirrusirq")) {
        setProperty("Cirrus_Amp_IRQ_Fallback", "IRQ_NOT_REQUESTED");
        return false;
    }
    if (bootArgEnabled("-cirrusro") || mDebugPhaseHalted || !mPlatformAuthorized || !mProvider || !mWorkLoop ||
        !mAmplifierManager.bound()) {
        setProperty("Cirrus_Amp_IRQ_Fallback", "DRIVER_NOT_READY_OR_READ_ONLY");
        return false;
    }
    if (!wiring) {
        setProperty("Cirrus_Amp_IRQ_Fallback", "NO_VERIFIED_IRQ_WIRING");
        CIRRUS_LOG("IRQ unavailable: no verified board wiring; using polling");
        return false;
    }
    if (wiring->acpiNative) {
        auto* specifiers = OSDynamicCast(OSArray, mProvider->getProperty("IOInterruptSpecifiers"));
        auto* controllers = OSDynamicCast(OSArray, mProvider->getProperty("IOInterruptControllers"));
        if (!specifiers || !controllers || wiring->providerIndex >= specifiers->getCount() ||
            wiring->providerIndex >= controllers->getCount()) {
            setProperty("Cirrus_Amp_IRQ_Fallback", "ACPI_INTERRUPT_RESOURCE_MISSING");
            CIRRUS_ERR("IRQ index=%u missing ACPI interrupt resources; using polling", wiring->providerIndex);
            return false;
        }
    } else {
        auto* mode = OSDynamicCast(OSString, mProvider->getProperty("Interrupt Mode"));
        auto* pin = OSDynamicCast(OSNumber, mProvider->getProperty("gpioPin"));
        auto* irq = OSDynamicCast(OSNumber, mProvider->getProperty("gpioIRQ"));
        if (!mode || strcmp(mode->getCStringNoCopy(), "GPIO") || !pin || !irq || pin->unsigned32BitValue() != wiring->gpioPin ||
            irq->unsigned32BitValue() != wiring->gpioIRQ) {
            setProperty("Cirrus_Amp_IRQ_Fallback", "GPIO_INTERRUPT_WIRING_MISMATCH");
            CIRRUS_ERR("IRQ wiring mismatch: expected pin=%u IRQ=%u; using polling", wiring->gpioPin, wiring->gpioIRQ);
            return false;
        }
    }
    mAmpInterrupt = IOInterruptEventSource::interruptEventSource(this, amplifierInterruptReceived, mProvider, wiring->providerIndex);
    if (!mAmpInterrupt) {
        setProperty("Cirrus_Amp_IRQ_Fallback", "INTERRUPT_SOURCE_ALLOCATION_FAILED");
        CIRRUS_ERR("IRQ allocation failed; using polling");
        return false;
    }
    IOReturn irqReturn = mWorkLoop->addEventSource(mAmpInterrupt);
    if (irqReturn != kIOReturnSuccess) {
        setProperty("Cirrus_Amp_IRQ_Fallback", "INTERRUPT_SOURCE_ATTACH_FAILED");
        CIRRUS_ERR("IRQ attach failed: ret=0x%08X; using polling", irqReturn);
        OSSafeReleaseNULL(mAmpInterrupt);
        return false;
    }
    if (!configureAmplifierInterrupt()) {
        teardownAmplifierInterrupt();
        return false;
    }
    mAmpInterrupt->enable();
    setProperty("Cirrus_Amp_IRQ_Mode", wiring->name);
    setProperty("Cirrus_Amp_IRQ_Fallback", "NONE");
    return true;
}

bool CirrusAudioFixup::configureAmplifierInterrupt() {
    bool ok = mAmplifierManager.bound();
    for (size_t i = 0; i < mAmplifierManager.count(); ++i) {
        IOReturn ret = mAmplifierManager.configureInterrupt(i, true);
        if (ret != kIOReturnSuccess) {
            CIRRUS_ERR("AMP IRQ configuration unavailable/failed: index=%lu ret=0x%08X; using polling", static_cast<unsigned long>(i), ret);
        }
        ok = (ret == kIOReturnSuccess) && ok;
    }
    if (!ok) {
        for (size_t i = 0; i < mAmplifierManager.count(); ++i) {
            mAmplifierManager.configureInterrupt(i, false);
        }
        setProperty("Cirrus_Amp_IRQ_Mode", "POLLING_IRQ_SETUP_FAILED");
        setProperty("Cirrus_Amp_IRQ_Fallback", "DRIVER_INTERRUPT_CONFIGURATION_FAILED");
    }
    return ok;
}

void CirrusAudioFixup::amplifierInterruptReceived(OSObject* owner, IOInterruptEventSource* source, int) {
    auto* self = OSDynamicCast(CirrusAudioFixup, owner);
    if (!self || self->mStopping || !self->mPowerAvailable) {
        return;
    }
    // All amplifiers share one level-triggered line, so each of them is checked. The interrupt
    // stays disabled afterwards and the protection status is not acknowledged. The monitor keeps polling.
    source->disable();
    bool healthy = true;
    for (size_t i = 0; i < self->mAmplifierManager.count(); ++i) {
        const IOReturn result = self->mAmplifierManager.handleInterrupt(i);
        if (result != kIOReturnSuccess) {
            cirrus::diagnostics::publishIndexedNumber(*self, "Runtime", i, "IRQ_Return", result);
            CIRRUS_ERR("AMP IRQ handling failed: index=%lu return=0x%08X; delivery disabled", static_cast<unsigned long>(i), result);
        }
        healthy = (result == kIOReturnSuccess) && healthy;
    }
    if (!healthy) {
        self->setProperty("Cirrus_Amp_IRQ_Mode", "FAULT_LATCHED_IRQ_DISABLED");
        for (size_t i = 0; i < self->mAmplifierManager.count(); ++i) {
            self->mAmplifierManager.cancelPlayback(i);
        }
    }
    // No amplifier reported a fault. With the interrupt enabled, the asserted line would fire again at once.
    if (healthy) {
        self->setProperty("Cirrus_Amp_IRQ_Mode", "POLLING_UNEXPLAINED_IRQ_DISABLED");
    }
    self->mAmplifierManager.refreshPlaybackState();
    bool pending = false;
    for (size_t i = 0; i < self->mAmplifierManager.count(); ++i) {
        pending |= self->mAmplifierManager.playbackPending(i);
    }
    if (pending && self->mProbeTimer) {
        self->mProbeTimer->setTimeoutMS(cirrus::service::kTransitionPollMs);
    }
    if (!healthy || self->publishRuntimeStatus()) {
        self->publishDriverVerdict();
    }
    CIRRUS_LOG("AMP IRQ disabled: reason=%s; polling remains active", healthy ? "UNEXPLAINED_LEVEL" : "FAULT_OR_TRANSFER_ERROR");
}

void CirrusAudioFixup::teardownAmplifierInterrupt() {
    if (!mAmpInterrupt) {
        return;
    }
    mAmpInterrupt->disable();
    if (mWorkLoop) {
        mWorkLoop->removeEventSource(mAmpInterrupt);
    }
    OSSafeReleaseNULL(mAmpInterrupt);
}

bool CirrusAudioFixup::setupProbeTimer() {
    // An own workloop does not block the provider while it sleeps.
    mWorkLoop = IOWorkLoop::workLoop();

    if (!mWorkLoop) {
        CIRRUS_ERR("EVENT_SETUP_FAILED operation=workLoop reason=NO_MEMORY");
        return false;
    }

    mProbeTimer = IOTimerEventSource::timerEventSource(this, probeTimerFired);
    if (!mProbeTimer) {
        CIRRUS_ERR("EVENT_SETUP_FAILED operation=timerEventSource reason=NO_MEMORY");
        OSSafeReleaseNULL(mWorkLoop);
        return false;
    }

    IOReturn eventReturn = mWorkLoop->addEventSource(mProbeTimer);
    if (eventReturn != kIOReturnSuccess) {
        CIRRUS_ERR("EVENT_SETUP_FAILED operation=addTimer return=0x%08X", eventReturn);
        OSSafeReleaseNULL(mProbeTimer);
        OSSafeReleaseNULL(mWorkLoop);
        return false;
    }

    mCommandGate = IOCommandGate::commandGate(this);
    eventReturn = mCommandGate ? mWorkLoop->addEventSource(mCommandGate) : kIOReturnNoMemory;
    if (eventReturn != kIOReturnSuccess) {
        CIRRUS_ERR("EVENT_SETUP_FAILED operation=%s return=0x%08X", mCommandGate ? "addCommandGate" : "commandGate", eventReturn);
        OSSafeReleaseNULL(mCommandGate);
        mWorkLoop->removeEventSource(mProbeTimer);
        OSSafeReleaseNULL(mProbeTimer);
        OSSafeReleaseNULL(mWorkLoop);
        return false;
    }
    setProperty("CirrusTimerCreated", kOSBooleanTrue);
    return true;
}

void CirrusAudioFixup::scheduleReadOnlyProbe(UInt32 delayMs) {
    CIRRUS_LOG("read-only probe scheduled in %u ms", delayMs);
    mProbeTimer->setTimeoutMS(delayMs);
}

void CirrusAudioFixup::probeTimerFired(OSObject* owner, IOTimerEventSource* sender) {
    (void)sender;
    CirrusAudioFixup* self = OSDynamicCast(CirrusAudioFixup, owner);
    if (self) {
        if (self->mStopping || self->mStartupFailed) {
            return;
        }
        if (!self->mPowerAvailable && !self->mResumePending) {
            return;
        }
        if (self->mStartupPending) {
            self->continueStartup();
            return;
        }
        if (self->mResumePending) {
            self->handlePowerChange(true);
            if (self->mResumePending) {
                self->mProbeTimer->setTimeoutMS(cirrus::service::kPowerPollMs);
            } else {
                self->acknowledgeSetPowerState();
            }
            return;
        }
        if (!self->mPowerAvailable) {
            return;
        }
        if (!self->mTimerFired) {
            self->mTimerFired = true;
            self->setProperty("CirrusTimerFired", kOSBooleanTrue);
        }
        if (self->mReadOnly) {
            self->runReadOnlyProbe();
        } else {
            self->runBackgroundMonitor();
        }
    }
}

void CirrusAudioFixup::runReadOnlyProbe() {
    CIRRUS_LOG("BOOT_FLOW READ_ONLY_PROBE_BEGIN count=%lu", static_cast<unsigned long>(mAmplifierCount));

    for (size_t i = 0; i < mAmplifierCount; ++i) {
        CIRRUS_LOG("BOOT_FLOW AMP_INSPECT_BEGIN index=%lu", static_cast<unsigned long>(i));
        probeAmplifier(mAmplifiers[i]);
        CIRRUS_LOG("BOOT_FLOW AMP_INSPECT_END index=%lu", static_cast<unsigned long>(i));
    }

    publishStatistics();

    if (bootArgEnabled("-cirrusdumptrace")) {
        dumpTraceBuffer();
    }

    CIRRUS_LOG("BOOT_FLOW READ_ONLY_PROBE_END");
}

bool CirrusAudioFixup::supportedHdaFormat(uint16_t format) { return cirrus::platform::hda::HDAStreamWatcher::isFormatSupported(format); }

void CirrusAudioFixup::clearHdaCache() {
    teardownAudioEvents();
    OSSafeReleaseNULL(mHdaMap);
    OSSafeReleaseNULL(mHdaPci);
    mHdaStatus = nullptr;
    mHdaState.topologyLogged = false;
}

bool CirrusAudioFixup::synchronizeHdaStream() {
    namespace registers = cirrus::platform::hda::registers;
    const auto previous = mHdaState;
    const bool wasPrepared = mHdaState.converterPrepared;
    auto publishStatus = [&](const char* text) {
        if (mHdaStatus && strcmp(mHdaStatus, text) == 0) {
            return;
        }
        OSString* status = OSString::withCString(text);
        if (status) {
            setProperty("Cirrus_HDA_Status", status);
            mHdaStatus = text;
            status->release();
        }
    };
    mHdaState.clearStream();
    if (!mPowerAvailable || mStopping) {
        return false;
    }
    if (mHdaPci && (mHdaPci->isInactive() || mHdaPci->configRead16(kIOPCIConfigVendorID) == cirrus::platform::hda::kUnavailablePCIVendor)) {
        clearHdaCache();
    }
    const bool usingCachedController = mHdaPci != nullptr;
    IOService* audioCtrl = usingCachedController ? mHdaPci : audioController();
    if (!audioCtrl) {
        if (mHdaState.missCount < cirrus::service::kMissingControllerPolls &&
            ++mHdaState.missCount == cirrus::service::kMissingControllerPolls) {
            for (size_t i = 0; i < mAmplifierCount; ++i) {
                setDiagnosticStage(mAmplifiers[i], STAGE_HDA_DETECT);
                recordDiagnosticFailure(mAmplifiers[i], DIAG_HDA_CONTROLLER, 0, 1, 0, kIOReturnNotFound, false);
            }
        }
        publishStatus(mHdaState.missCount >= cirrus::service::kMissingControllerPolls ? "MISSING_AFTER_20_POLLS" : "MISSING");
        return false;
    }
    if (mHdaState.missCount != 0) {
        CIRRUS_LOG("HDA controller discovered after %u missed polls", mHdaState.missCount);
        mHdaState.missCount = 0;
    }

    IOPCIDevice* pciDev = cirrus::support::pciDeviceCast(audioCtrl);
    if (!pciDev) {
        publishStatus("NOT_A_PCI_CONTROLLER");
        if (usingCachedController) {
            clearHdaCache();
        } else {
            audioCtrl->release();
        }
        return false;
    }
    if (pciDev->isInactive() || pciDev->configRead16(kIOPCIConfigVendorID) == cirrus::platform::hda::kUnavailablePCIVendor) {
        publishStatus("CONTROLLER_UNAVAILABLE");
        if (usingCachedController) {
            clearHdaCache();
        } else {
            audioCtrl->release();
        }
        return false;
    }

    IOMemoryMap* map = mHdaMap ? mHdaMap : pciDev->mapDeviceMemoryWithRegister(registers::kBarOffset);
    mHdaPci = pciDev;
    mHdaMap = map;
    if (!map || map->getLength() < registers::kStreamDescriptorBase) {
        publishStatus("INVALID_BAR_MAPPING");
        clearHdaCache();
        return false;
    }

    const uintptr_t address = static_cast<uintptr_t>(map->getVirtualAddress());
    volatile uint8_t* base = (address && (address & 3) == 0) ? reinterpret_cast<volatile uint8_t*>(address) : nullptr;
    mHdaState.observed = base != nullptr;
    if (!base) {
        publishStatus("INVALID_BAR_ADDRESS");
        clearHdaCache();
        return false;
    }

    bool outputRunning = false;
    uint8_t activeStream = 0;
    uint16_t activeFormat = 0;
    uint8_t activeDescriptor = cirrus::platform::hda::kNoStreamDescriptor;
    unsigned runningOutputs = 0;

#if defined(KERNEL)
    OSSynchronizeIO();
#endif
    uint16_t gcap = *(volatile uint16_t*)(base + registers::kGlobalCapabilities);
    uint32_t gctl = *(volatile uint32_t*)(base + registers::kGlobalControl);
    if (gcap == 0xFFFF || gctl == 0xFFFFFFFF || !(gctl & registers::kGlobalControlRunning)) {
        publishStatus("CONTROLLER_NOT_READY");
        mHdaState.observed = false;
        clearHdaCache();
        return false;
    }
    uint8_t inputStreams = (gcap >> registers::kInputStreamsShift) & registers::kStreamCountMask;
    uint8_t outputStreams = (gcap >> registers::kOutputStreamsShift) & registers::kStreamCountMask;
    uint8_t bidirectionalStreams = (gcap >> registers::kBidirectionalStreamsShift) & registers::kBidirectionalStreamsMask;
    uint8_t firstOutput = inputStreams;
    uint8_t descriptorCount = inputStreams + outputStreams + bidirectionalStreams;
    if (map->getLength() < registers::kStreamDescriptorBase + uint32_t(descriptorCount) * registers::kStreamDescriptorStride) {
        publishStatus("TRUNCATED_STREAM_DESCRIPTORS");
        mHdaState.observed = false;
        clearHdaCache();
        return false;
    }

    if (!mHdaState.topologyLogged) {
        CIRRUS_LOG("HDA controller %s %04X:%04X GCAP=0x%04X ISS=%u OSS=%u BSS=%u; speaker converter/pin route is unverified",
                   pciDev->getName() ? pciDev->getName() : "unnamed", pciDev->configRead16(kIOPCIConfigVendorID),
                   pciDev->configRead16(kIOPCIConfigDeviceID), gcap, inputStreams, outputStreams, bidirectionalStreams);
        mHdaState.topologyLogged = true;
    }

    for (uint8_t index = firstOutput; index < descriptorCount; ++index) {
        bool fixedOutput = index < (uint8_t)(firstOutput + outputStreams);
        volatile uint8_t* sd = base + registers::kStreamDescriptorBase + index * registers::kStreamDescriptorStride;
        uint32_t sdCtl = *(volatile uint32_t*)(sd + registers::kStreamControl);
        bool bidirectionalOutput = !fixedOutput && ((sdCtl & registers::kStreamOutputDirection) != 0);
        if ((fixedOutput || bidirectionalOutput) && (sdCtl & (registers::kStreamReset | registers::kStreamRun)) == registers::kStreamRun) {
            uint8_t candidateStream = (sdCtl >> registers::kStreamTagShift) & registers::kStreamTagMask;
            if (candidateStream != 0) {
                activeStream = candidateStream;
                activeFormat = *(volatile uint16_t*)(sd + registers::kStreamFormat);
                activeDescriptor = index;
                outputRunning = true;
                ++runningOutputs;
            }
        }
    }

    if (runningOutputs > 1) {
        publishStatus("AMBIGUOUS_OUTPUT_STREAMS");
        return false;
    }
    bool converterPrepared = outputRunning && activeStream != 0 && supportedHdaFormat(activeFormat);
    bool streamActive = converterPrepared;
    const bool streamChanged = previous.lastDescriptor != activeDescriptor || previous.lastStreamTag != activeStream ||
                               previous.lastFormat != activeFormat || previous.observed != mHdaState.observed;
    if (streamChanged) {
        char text[192]{};
        snprintf(text, sizeof(text), "descriptor=%u tag=%u format=0x%04X rate_hz=%u bits=%u channels=%u compatible=%u", activeDescriptor,
                 activeStream, activeFormat, outputRunning ? cirrus::platform::hda::HDAStreamWatcher::decodeSampleRate(activeFormat) : 0,
                 outputRunning ? cirrus::platform::hda::HDAStreamWatcher::decodeBitsPerSample(activeFormat) : 0,
                 outputRunning ? cirrus::platform::hda::HDAStreamWatcher::decodeChannelCount(activeFormat) : 0,
                 unsigned(converterPrepared));
        if (auto* summary = OSString::withCString(text)) {
            setProperty("Cirrus_HDA_Last_Stream", summary);
            summary->release();
        }
    }

    // Record format rejection once per stream change.
    if (streamChanged && outputRunning && activeStream != 0 && !supportedHdaFormat(activeFormat)) {
        for (size_t i = 0; i < mAmplifierCount; ++i) {
            setDiagnosticStage(mAmplifiers[i], STAGE_HDA_DETECT);
            recordDiagnosticFailure(mAmplifiers[i], DIAG_HDA_STREAM_FORMAT, activeDescriptor, 1, activeFormat, kIOReturnSuccess, false);
        }
    }

    if (converterPrepared && !wasPrepared) {
        CIRRUS_LOG("HDA output stream observed: descriptor=%u stream=%u format=0x%04X; speaker route unverified", activeDescriptor,
                   activeStream, activeFormat);
    }

    if (!converterPrepared && wasPrepared) {
        CIRRUS_LOG("HDA playback cleanup: no unique compatible running output stream");
    }
    publishStatus(converterPrepared ? "RUNNING_ROUTE_UNCONFIRMED" : outputRunning ? "UNSUPPORTED_STREAM_FORMAT" : "IDLE");
    mHdaState.converterPrepared = converterPrepared;
    mHdaState.streamActive = streamActive;
    mHdaState.lastDescriptor = activeDescriptor;
    mHdaState.lastStreamTag = activeStream;
    mHdaState.lastFormat = activeFormat;
    return streamActive;
}

void CirrusAudioFixup::publishAudioEventMode() {
    publishIfChanged(mPublishedAudioDriver, "Cirrus_Audio_Driver", cirrus::platform::hda::audioHostDriverName(mAudioState.driver));
    publishIfChanged(mPublishedAudioEventMode, "Cirrus_Audio_Event_Mode",
                     cirrus::platform::hda::audioEventModeName(mAudioState, mAlternateHostAllowed,
                                                               cirrus::platform::hda::AudioEventSource::hooksReady()));
}

void CirrusAudioFixup::publishIfChanged(const char*& published, const char* key, const char* text) {
    if (published != text) {
        setProperty(key, text);
        published = text;
    }
}

bool CirrusAudioFixup::setupAudioEvents() {
    if (mAudioEvents) {
        mAudioEvents->refreshRoute();
        mAudioState = mAudioEvents->snapshot();
        publishAudioEventMode();
        return true;
    }
    if (!mHdaPci || (!cirrus::platform::hda::AudioEventSource::hooksReady() && !mAlternateHostAllowed)) {
        return false;
    }
    auto* source = cirrus::platform::hda::AudioEventSource::create(this, mHdaPci, audioEventReceived, mAlternateHostAllowed);
    if (!source) {
        return false;
    }
    if (mWorkLoop->addEventSource(source) != kIOReturnSuccess) {
        source->release();
        return false;
    }
    if (!source->attach()) {
        mWorkLoop->removeEventSource(source);
        source->release();
        return false;
    }
    mAudioEvents = source;
    mAudioState = source->snapshot();
    publishAudioEventMode();
    return true;
}

void CirrusAudioFixup::teardownAudioEvents() {
    if (mAudioEvents) {
        mAudioEvents->detach();
        if (mWorkLoop) {
            mWorkLoop->removeEventSource(mAudioEvents);
        }
        OSSafeReleaseNULL(mAudioEvents);
    }
    mAudioState = {};
    mAudioPrepareRetries = 0;
}

void CirrusAudioFixup::audioEventReceived(OSObject* owner, const cirrus::platform::hda::AudioEventState& state) {
    auto* self = OSDynamicCast(CirrusAudioFixup, owner);
    if (!self || self->mStopping || !self->mPowerAvailable) {
        return;
    }
    self->mAudioState = state;
    self->publishAudioEventMode();
    self->mAudioPrepareRetries = state.routeKnown && state.speakers ? cirrus::service::kPreparationRetryLimit : 0;
    if (self->mProbeTimer) {
        self->mProbeTimer->cancelTimeout();
    }
    self->runBackgroundMonitor();
}

bool CirrusAudioFixup::retryPlatformIdentity() {
    if (!mPlatformIdentityPending) {
        return false;
    }
    resolvePlatformProfile();
    if (!mPlatformSubsystemId) {
        if (playbackTimeMilliseconds() < mPlatformIdentityDeadlineMs) {
            if (mProbeTimer) {
                mProbeTimer->setTimeoutMS(cirrus::service::kBoardIdentityPollMs);
            }
            return true;
        }
        mPlatformIdentityPending = false;
        mAttachment.amplifier = "BOARD_IDENTITY_TIMEOUT";
        setProperty("Cirrus_Board_Identity_Status", "HDA_PCI_IDENTITY_TIMEOUT");
        recordAttachmentFailure("POLICY", "HDA_PCI_IDENTITY_TIMEOUT", kIOReturnTimeout);
        publishDriverVerdict();
        return true;
    }
    mPlatformIdentityPending = false;
    if (mPlatformAuthorized) {
        teardownCommunication();
    }
    if (!setupCommunication(mProvider)) {
        publishDriverVerdict();
        return true;
    }
    setProperty("Cirrus_Board_Identity_Status", mPlatformAuthorized ? "VERIFIED" : "REJECTED");
    CIRRUS_LOG("BOARD_IDENTITY_RESOLVED board=0x%08X authorized=%u", mPlatformSubsystemId, unsigned(mPlatformAuthorized));
    if (!mPlatformAuthorized) {
        mAttachment.amplifier = "UNSUPPORTED_BOARD";
        recordAttachmentFailure("POLICY", "BOARD_NOT_AUTHORIZED", kIOReturnNotPermitted);
        publishDriverVerdict();
        return true;
    }
    if (mNativeSPI.powerPending()) {
        mStartupPending = true;
        setProperty("Cirrus_Driver_Verdict", "WAITING_CONTROLLER_RESOURCES");
        if (mProbeTimer) {
            mProbeTimer->setTimeoutMS(cirrus::service::kPowerPollMs);
        }
        return true;
    }
    if (!performPlatformHardwareReset() && mNativeSPI.bound()) {
        publishDriverVerdict();
        return true;
    }
    IOSleep(cirrus::service::kResetSettleMs);
    if (mNativeSPI.bound()) {
        detectNativeSPIAmplifiers();
    } else {
        detectAmplifiers();
    }
    bringUpAmplifiers();
    setupAmplifierInterrupt();
    if (mProbeTimer) {
        mProbeTimer->setTimeoutMS(cirrus::service::kFirstMonitorDelayMs);
    }
    return true;
}

bool CirrusAudioFixup::retryBringUpResources() {
    if (mAmplifierManager.stage() != cirrus::core::AmplifierStage::Waiting) {
        return false;
    }
    mAmplifierManager.retryBringUp(playbackTimeMilliseconds());
    publishDriverVerdict();
    const bool waiting = mAmplifierManager.stage() == cirrus::core::AmplifierStage::Waiting;
    if (waiting && mProbeTimer) {
        mProbeTimer->setTimeoutMS(cirrus::service::kBringUpRetryPollMs);
    }
    return waiting;
}

void CirrusAudioFixup::runBackgroundMonitor() {
    if (mStopping || !mPowerAvailable || mNeedsReinitialization || mDebugPhaseHalted) {
        return;
    }
    if (retryPlatformIdentity()) {
        return;
    }
    // Without running drivers there is nothing to monitor, and the timer is not set again.
    if (!mPlatformAuthorized || !mAmplifierManager.bound() || mAmplifierManager.stage() == cirrus::core::AmplifierStage::Faulted ||
        mAmplifierManager.stage() == cirrus::core::AmplifierStage::Suspended) {
        return;
    }
    if (retryBringUpResources()) {
        return;
    }
    bool hdaStreamActive = synchronizeHdaStream();
    const bool audioEventsActive = setupAudioEvents();
    const uint32_t routeGeneration = mAudioState.generation;
    const bool eventRoute = mAudioState.routeKnown;
    // A running stream may belong to headphones or HDMI. The speakers stay muted while the output is unknown.
    const auto routeDecision = cirrus::platform::hda::evaluateAudioRoutePolicy(mAudioState, mAlternateHostAllowed);
    const bool routePermitsPlayback = routeDecision.permitsPlayback;
    if (!audioEventsActive) {
        publishIfChanged(mPublishedAudioDriver, "Cirrus_Audio_Driver", cirrus::platform::hda::audioHostDriverName(mAudioState.driver));
    }
    publishIfChanged(mPublishedRoutePolicy, "Cirrus_Playback_Route_Policy", routeDecision.policy);
    bool hasAudio = mHdaState.observed && hdaStreamActive && routePermitsPlayback;
    if (!mAmplifierManager.bound() || (mAmplifierManager.stage() != cirrus::core::AmplifierStage::Ready &&
                                       mAmplifierManager.stage() != cirrus::core::AmplifierStage::Playing)) {
        return;
    }
    for (size_t i = 0; i < mAmplifierManager.count(); ++i) {
        if (mAmplifierManager.playbackFaulted(i)) {
            hasAudio = false;
        }
    }
    const cirrus::core::PlaybackContext context{hasAudio,
                                                eventRoute,
                                                routePermitsPlayback,
                                                hdaStreamActive,
                                                routeGeneration,
                                                mHdaState.lastStreamTag,
                                                mHdaState.lastFormat,
                                                playbackTimeMilliseconds()};
    for (size_t i = 0; i < mAmplifierManager.count(); ++i) {
        IOReturn ret = mAmplifierManager.runtimeTick(i, context);
        if (ret != kIOReturnSuccess) {
            cirrus::diagnostics::publishNumber(*this, "Cirrus_Runtime_Tick_Return", ret);
            cirrus::diagnostics::publishNumber(*this, "Cirrus_Runtime_Tick_Index", i);
            CIRRUS_ERR("AMP runtime failure: index=%lu ret=0x%08X stage=%u; group playback blocked", static_cast<unsigned long>(i), ret,
                       unsigned(mAmplifierManager.stage()));
            break;
        }
    }
    mAmplifierManager.refreshPlaybackState();
    bool allPrepared = hasAudio, anyFault = false;
    for (size_t i = 0; i < mAmplifierManager.count(); ++i) {
        allPrepared &= mAmplifierManager.playbackPrepared(i);
        anyFault |= mAmplifierManager.playbackFaulted(i);
    }
    if (allPrepared && mAmplifierManager.stage() == cirrus::core::AmplifierStage::Ready) {
        bool valid = synchronizeHdaStream() && mHdaState.observed;
        for (size_t i = 0; i < mAmplifierManager.count() && valid; ++i) {
            valid = mAmplifierManager.validatePlayback(i, context);
        }
        if (valid) {
            IOReturn ret = mAmplifierManager.startPlayback();
            valid = ret == kIOReturnSuccess;
            cirrus::diagnostics::publishNumber(*this, "Cirrus_Runtime_Start_Return", ret);
            if (!valid && mAmplifierManager.stage() == cirrus::core::AmplifierStage::Faulted) {
                CIRRUS_ERR("AMP group start failed: ret=0x%08X; peers rolled back", ret);
            }
        }
        // The route may have changed during the register transfers.
        if (valid && mAudioEvents) {
            valid = mAudioEvents->unchanged(routeGeneration);
        }
        if (!valid) {
            for (size_t i = 0; i < mAmplifierManager.count(); ++i) {
                mAmplifierManager.cancelPlayback(i);
            }
        }
    } else if (anyFault || mAmplifierManager.playbackSplit()) {
        for (size_t i = 0; i < mAmplifierManager.count(); ++i) {
            mAmplifierManager.cancelPlayback(i);
        }
    }
    mAmplifierManager.refreshPlaybackState();
    if (publishRuntimeStatus()) {
        publishDriverVerdict();
    }
    bool pending = false, needsPreparation = false;
    for (size_t i = 0; i < mAmplifierManager.count(); ++i) {
        pending |= mAmplifierManager.playbackPending(i);
        needsPreparation |= mAmplifierManager.playbackNeedsPreparation(i);
    }
    if (mProbeTimer) {
        if (pending) {
            mProbeTimer->setTimeoutMS(cirrus::service::kTransitionPollMs);
            return;
        }
        if (eventRoute) {
            if (routePermitsPlayback && needsPreparation && mAudioPrepareRetries > 0) {
                --mAudioPrepareRetries;
                mProbeTimer->setTimeoutMS(cirrus::service::kPreparationRetryMs);
            } else if (mAmplifierManager.stage() == cirrus::core::AmplifierStage::Playing && routePermitsPlayback) {
                mProbeTimer->setTimeoutMS(cirrus::service::kPlaybackPollMs);
            } else if (routePermitsPlayback) {
                // A change of the stream format causes no IOAudio event.
                mProbeTimer->setTimeoutMS(cirrus::service::kFormatPollMs);
            } else if (mAudioState.requiresRegistryPoll) {
                // Host drivers with their own copy of IOAudioFamily do not reach the hooks.
                mProbeTimer->setTimeoutMS(cirrus::service::kRegistryRoutePollMs);
            }
            return;
        }
        if (mAudioState.ambiguous || (cirrus::platform::hda::isAlternateAudioHost(mAudioState.driver) && !mAlternateHostAllowed)) {
            mProbeTimer->setTimeoutMS(cirrus::service::kUnusableRoutePollMs);
            return;
        }
        mProbeTimer->setTimeoutMS(mHdaState.streamActive ? cirrus::service::kActiveStreamPollMs : cirrus::service::kIdleStreamPollMs);
    }
}

namespace {
    constexpr uint16_t kVendorNvidia = 0x10DE;
    constexpr uint16_t kVendorAMD = 0x1022;
    constexpr uint16_t kVendorIntel = 0x8086;
    // PCI class 04h, subclass 03h: HD Audio.
    constexpr uint8_t kMultimediaClass = 0x04;
    constexpr uint8_t kHdaSubclass = 0x03;
    // Number of parents searched for the PCI device of an AppleHDAController.
    constexpr unsigned kMaximumControllerDepth = 8;
    // HDEF and HDAS are the ACPI names of the onboard controller, HDAU is the one of a GPU.
    constexpr const char* kOnboardName = "HDEF";
    constexpr const char* kOnboardAlternateName = "HDAS";
    constexpr const char* kGraphicsName = "HDAU";

    bool isNamed(const char* name, const char* expected) { return name && strcmp(name, expected) == 0; }

    /* Rates the PCI device of a running AppleHDAController. A negative score rejects it. */
    int scoreHostedController(const char* name, uint32_t vendor) {
        const int nameScore = isNamed(name, kOnboardName)            ? 100
                              : isNamed(name, kOnboardAlternateName) ? 80
                              : isNamed(name, kGraphicsName)         ? -100
                                                                     : 0;
        return nameScore + (vendor == kVendorNvidia ? -80 : 50);
    }

    /* Rates any PCI device by class, name and vendor. A score below kMinimumDeviceScore rejects it. */
    constexpr int kMinimumDeviceScore = 40;
    int scorePCIDevice(const char* name, uint32_t vendor, bool isHdaClass) {
        const int nameScore = isNamed(name, kOnboardName)            ? 50
                              : isNamed(name, kOnboardAlternateName) ? 40
                              : isNamed(name, kGraphicsName)         ? -100
                                                                     : 0;
        const int vendorScore = vendor == kVendorNvidia ? -50 : vendor == kVendorAMD || vendor == kVendorIntel ? 30 : 0;
        return (isHdaClass ? 50 : 0) + nameScore + vendorScore;
    }
}

IOService* CirrusAudioFixup::audioController() {
    if (OSDictionary* hdaMatching = serviceMatching("AppleHDAController")) {
        OSIterator* iterator = getMatchingServices(hdaMatching);
        hdaMatching->release();
        if (iterator) {
            IOPCIDevice* best = nullptr;
            int bestScore = -1;
            while (auto* entry = OSDynamicCast(IORegistryEntry, iterator->getNextObject())) {
                IOPCIDevice* pci = nullptr;
                for (unsigned depth = 0; entry && !pci && depth < kMaximumControllerDepth; ++depth) {
                    pci = cirrus::support::pciDeviceCast(entry);
                    entry = entry->getParentEntry(gIOServicePlane);
                }
                const int score = pci ? scoreHostedController(pci->getName(), pci->configRead16(kIOPCIConfigVendorID)) : -1;
                if (score > bestScore) {
                    bestScore = score;
                    best = pci;
                }
            }
            // The iterator owns the entries, so retain the result before it is released.
            if (best) {
                best->retain();
            }
            iterator->release();
            if (best) {
                return best;
            }
        }
    }

    OSDictionary* matching = serviceMatching("IOPCIDevice");
    if (!matching) {
        return nullptr;
    }

    OSIterator* iter = getMatchingServices(matching);
    matching->release();
    if (!iter) {
        return nullptr;
    }

    IOService* service;
    IOService* bestController = nullptr;
    int bestScore = kMinimumDeviceScore - 1;

    while ((service = OSDynamicCast(IOService, iter->getNextObject()))) {
        uint32_t pciVendor = 0;
        if (auto* pci = cirrus::support::pciDeviceCast(service)) {
            pciVendor = pci->configRead16(kIOPCIConfigVendorID);
        } else {
            OSData* venData = OSDynamicCast(OSData, service->getProperty("vendor-id"));
            const auto* venBytes = venData ? static_cast<const uint8_t*>(venData->getBytesNoCopy()) : nullptr;
            if (venBytes && venData->getLength() >= 2) {
                pciVendor = uint32_t(venBytes[0]) | (uint32_t(venBytes[1]) << 8);
            }
        }
        if (pciVendor == cirrus::platform::hda::kUnavailablePCIVendor || pciVendor == 0) {
            continue;
        }

        // The property holds the class code in little endian: interface, subclass, class.
        OSData* classCodeData = OSDynamicCast(OSData, service->getProperty("class-code"));
        const auto* classBytes = classCodeData ? static_cast<const uint8_t*>(classCodeData->getBytesNoCopy()) : nullptr;
        const bool isHdaClass =
            classBytes && classCodeData->getLength() >= 3 && classBytes[2] == kMultimediaClass && classBytes[1] == kHdaSubclass;

        const int score = scorePCIDevice(service->getName(), pciVendor, isHdaClass);
        if (score > bestScore) {
            bestScore = score;
            bestController = service;
        }
    }

    if (bestController) {
        bestController->retain();
    }
    iter->release();
    return bestController;
}
