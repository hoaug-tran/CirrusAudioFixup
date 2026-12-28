// SPDX-License-Identifier: GPL-2.0-only
// IOAudioFamily hooks. They stay installed until shutdown, so the kext cannot be unloaded.
#define PRODUCT_NAME CirrusAudioFixup
#include "AudioEventSource.hpp"
#include "Support/Logging.hpp"
#include <Headers/kern_api.hpp>
#include <IOKit/IORegistryEntry.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSString.h>
#if defined(KERNEL)
#include "Platform/ACPI/ACPIEvaluation.hpp"
#endif

bool ADDPR(debugEnabled) = false;
uint32_t ADDPR(debugPrintDelay) = 0;

using cirrus::platform::hda::AudioEventSource;
using cirrus::platform::hda::AudioEventState;
using cirrus::platform::hda::AudioHostDriver;

// Matches IOResources, so that the kext is loaded before Lilu stops accepting
// plugins. The I2C provider appears too late for that.
class CirrusAudioBootstrap : public IOService {
    OSDeclareDefaultStructors(CirrusAudioBootstrap)

  public:
    bool start(IOService* provider) override {
        if (checkKernelArgument("-cirrusoff") || !IOService::start(provider)) {
            return false;
        }
#if defined(KERNEL)
        if (cirrus::support::kDefaultVerboseLogging || checkKernelArgument("-cirrusdbg")) {
            setProperty("Cirrus_Bootstrap_Status", "STARTED");
            setProperty("Cirrus_Build_Configuration", cirrus::support::kBuildConfiguration);
            setProperty("Cirrus_Diagnostic_Schema", cirrus::support::kDiagnosticSchema);
        }
#endif
        return true;
    }
};

OSDefineMetaClassAndStructors(CirrusAudioBootstrap, IOService)

namespace {
    constexpr size_t kMaxListeners = 4;
    // Parents searched for the HDA controller above an engine or control.
    constexpr size_t kMaxAncestryDepth = 64;
    constexpr size_t kBundleNameBytes = 96;
    constexpr size_t kEngineTextBytes = 128;

    IOLock* listenersLock = nullptr;
    AudioEventSource* listeners[kMaxListeners]{};
    bool controlHook = false;
    bool engineHook = false;
    bool registered = false;
    mach_vm_address_t originalUpdateValue = 0;
    mach_vm_address_t originalSetState = 0;
    const char* audioPaths[] = {"/System/Library/Extensions/IOAudioFamily.kext/Contents/MacOS/IOAudioFamily"};
    KernelPatcher::KextInfo audioInfo[] = {{"com.apple.iokit.IOAudioFamily", audioPaths, 1, {true}, {}, 0}};

#if defined(KERNEL)
    const char* acpiPaths[] = {"/System/Library/Extensions/AppleACPIPlatform.kext/Contents/MacOS/AppleACPIPlatform"};
    KernelPatcher::KextInfo acpiInfo[] = {{"com.apple.driver.AppleACPIPlatform", acpiPaths, 1, {true}, {}, 0}};
    void acpiLoaded(void*, KernelPatcher& patcher, size_t index, mach_vm_address_t address, size_t size) {
        CIRRUS_LOG("BOOT_FLOW ACPI_CALLBACK index=%lu expected=%lu", static_cast<unsigned long>(index),
                   static_cast<unsigned long>(acpiInfo[0].loadIndex));
        if (index == acpiInfo[0].loadIndex) {
            cirrus::transport::configureACPIEvaluation(patcher, index, address, size);
            CIRRUS_LOG("BOOT_FLOW ACPI_SETUP state=%s", __atomic_load_n(&cirrus::transport::nativePropertySetupState, __ATOMIC_ACQUIRE));
        }
    }
#endif

    bool readNumber(IORegistryEntry* entry, const char* key, uint32_t& value) {
        // Another thread can replace the value, so it has to be retained while it is read.
        auto* property = entry->copyProperty(key);
        auto* number = OSDynamicCast(OSNumber, property);
        if (number) {
            value = number->unsigned32BitValue();
        }
        if (property) {
            property->release();
        }
        return number != nullptr;
    }

    bool readString(IORegistryEntry* entry, const char* key, char* output, size_t capacity) {
        if (!entry || !output || !capacity) {
            return false;
        }
        output[0] = '\0';
        auto* property = entry->copyProperty(key);
        auto* text = OSDynamicCast(OSString, property);
        bool ok = false;
        if (text && text->getCStringNoCopy()) {
            const char* raw = text->getCStringNoCopy();
            const size_t length = strlen(raw);
            const size_t copied = length < capacity - 1 ? length : capacity - 1;
            memcpy(output, raw, copied);
            output[copied] = '\0';
            ok = copied > 0;
        }
        if (property) {
            property->release();
        }
        return ok;
    }

    // Volume and microphone controls use the same class, so all three properties must match.
    bool isOutputSelector(IORegistryEntry* entry) {
        uint32_t type = 0, subtype = 0, usage = 0;
        return entry && readNumber(entry, "IOAudioControlType", type) && type == cirrus::platform::hda::kSelectorType &&
               readNumber(entry, "IOAudioControlSubType", subtype) && subtype == cirrus::platform::hda::kOutputControl &&
               readNumber(entry, "IOAudioControlUsage", usage) && usage == cirrus::platform::hda::kOutputControl;
    }

    bool isEntryInactive(IORegistryEntry* entry) {
        auto* service = OSDynamicCast(IOService, entry);
        return service && service->isInactive();
    }

    bool isAudioEngineEntry(IORegistryEntry* entry) {
        if (!entry) {
            return false;
        }
        if (entry->metaCast("IOAudioEngine") || entry->metaCast("HDAUniversalEngine") || entry->metaCast("VoodooHDAEngine") ||
            entry->metaCast("NMXAudioEngine")) {
            return true;
        }
        uint32_t engineState = 0;
        return readNumber(entry, "IOAudioEngineState", engineState);
    }

    AudioHostDriver classifyRegistryEntry(IORegistryEntry* entry) {
        if (!entry) {
            return AudioHostDriver::Unknown;
        }
        if (entry->metaCast("AppleHDAController") || entry->metaCast("AppleHDADriver") || entry->metaCast("AppleHDAEngineOutput")) {
            return AudioHostDriver::AppleHDA;
        }
        if (entry->metaCast("HDAUniversal") || entry->metaCast("HDAUniversalController") || entry->metaCast("HDAUniversalDevice") ||
            entry->metaCast("HDAUniversalEngine")) {
            return AudioHostDriver::HDAUniversal;
        }
        if (entry->metaCast("VoodooHDADevice") || entry->metaCast("VoodooHDAEngine")) {
            return AudioHostDriver::VoodooHDA;
        }
        if (entry->metaCast("NMXAudio") || entry->metaCast("NMXAudioDevice") || entry->metaCast("NMXAudioEngine")) {
            return AudioHostDriver::NMXAudio;
        }
        char bundle[kBundleNameBytes]{};
        if (readString(entry, "CFBundleIdentifier", bundle, sizeof(bundle))) {
            if (!strcmp(bundle, "com.apple.driver.AppleHDAController") || !strcmp(bundle, "com.apple.driver.AppleHDA")) {
                return AudioHostDriver::AppleHDA;
            }
            if (!strcmp(bundle, "org.olarila.driver.HDAUniversal") || !strcmp(bundle, "net.olarila.driver.HDAUniversal") ||
                !strcmp(bundle, "com.olarila.driver.HDAUniversal")) {
                return AudioHostDriver::HDAUniversal;
            }
            if (!strcmp(bundle, "org.voodoo.driver.VoodooHDA")) {
                return AudioHostDriver::VoodooHDA;
            }
            if (!strcmp(bundle, "com.nullmoth.NMXAudio")) {
                return AudioHostDriver::NMXAudio;
            }
            if (strncmp(bundle, "com.apple.", 10) != 0 &&
                (entry->metaCast("IOAudioDevice") || isAudioEngineEntry(entry) || entry->metaCast("IOAudioControl"))) {
                return AudioHostDriver::GenericIOAudio;
            }
        }
        return AudioHostDriver::Unknown;
    }

    bool inspectControllerAncestry(IORegistryEntry* entry, IORegistryEntry* controller, AudioHostDriver& detected) {
        detected = AudioHostDriver::Unknown;
        if (!entry || !controller) {
            return false;
        }
        entry->retain();
        bool found = false;
        for (size_t depth = 0; entry && depth < kMaxAncestryDepth; ++depth) {
            detected = cirrus::platform::hda::mergeHostDriver(detected, classifyRegistryEntry(entry));
            if (entry == controller) {
                found = true;
                break;
            }
            auto* parent = entry->copyParentEntry(gIOServicePlane);
            entry->release();
            entry = parent;
        }
        if (entry) {
            entry->release();
        }
        return found;
    }

    struct SelectorScanResult {
        IORegistryEntry* speakerEngine{nullptr};
        IORegistryEntry* speakerSelector{nullptr};
        unsigned speakerCount{0};
        IORegistryEntry* headphoneEngine{nullptr};
        IORegistryEntry* headphoneSelector{nullptr};
        unsigned headphoneCount{0};

        void releaseAll() {
            OSSafeReleaseNULL(speakerEngine);
            OSSafeReleaseNULL(speakerSelector);
            OSSafeReleaseNULL(headphoneEngine);
            OSSafeReleaseNULL(headphoneSelector);
        }
    };

    SelectorScanResult scanOutputSelectors(IORegistryEntry* controller, AudioHostDriver driver) {
        SelectorScanResult result{};
        auto* iterator = IORegistryIterator::iterateOver(controller, gIOServicePlane, kIORegistryIterateRecursively);
        if (!iterator) {
            return result;
        }
        while (auto* entry = iterator->getNextObject()) {
            auto* service = OSDynamicCast(IOService, entry);
            uint32_t value = 0;
            if (!service || service->isInactive() || !isOutputSelector(service) || !readNumber(service, "IOAudioControlValue", value)) {
                continue;
            }
            bool isSpeaker = false;
            if (!cirrus::platform::hda::selectorMatchesOutputRoute(driver, value, isSpeaker)) {
                continue;
            }
            auto* engine = service->copyParentEntry(gIOServicePlane);
            if (!engine || isEntryInactive(engine) || !isAudioEngineEntry(engine)) {
                OSSafeReleaseNULL(engine);
                continue;
            }
            if (isSpeaker) {
                if (engine != result.speakerEngine) {
                    ++result.speakerCount;
                    if (result.speakerCount == 1) {
                        result.speakerEngine = engine;
                        engine = nullptr;
                        result.speakerSelector = service;
                        result.speakerSelector->retain();
                    }
                }
            } else if (engine != result.headphoneEngine) {
                ++result.headphoneCount;
                if (result.headphoneCount == 1) {
                    result.headphoneEngine = engine;
                    engine = nullptr;
                    result.headphoneSelector = service;
                    result.headphoneSelector->retain();
                }
            }
            OSSafeReleaseNULL(engine);
        }
        iterator->release();
        return result;
    }

    void inspectEngineStreams(IORegistryEntry* engine, bool& hasOutput, bool& hasInput) {
        hasOutput = false;
        hasInput = false;
        auto* iterator = IORegistryIterator::iterateOver(engine, gIOServicePlane, kIORegistryIterateRecursively);
        if (!iterator) {
            return;
        }
        while (auto* entry = iterator->getNextObject()) {
            auto* stream = OSDynamicCast(IORegistryEntry, entry);
            uint32_t direction = UINT32_MAX;
            if (stream && readNumber(stream, "IOAudioStreamDirection", direction)) {
                if (direction == cirrus::platform::hda::kStreamDirectionOutput) {
                    hasOutput = true;
                } else if (direction == cirrus::platform::hda::kStreamDirectionInput) {
                    hasInput = true;
                }
            }
        }
        iterator->release();
    }

    /* @return *false* if the registry could not be read. *detected* is unchanged then. */
    bool detectHostDriver(IORegistryEntry* controller, AudioHostDriver& detected) {
        auto* iterator = IORegistryIterator::iterateOver(controller, gIOServicePlane, kIORegistryIterateRecursively);
        if (!iterator) {
            return false;
        }
        while (auto* entry = iterator->getNextObject()) {
            if (auto* registryEntry = OSDynamicCast(IORegistryEntry, entry)) {
                detected = cirrus::platform::hda::mergeHostDriver(detected, classifyRegistryEntry(registryEntry));
            }
        }
        iterator->release();
        return true;
    }

    /* Finds the speaker engine of NMXAudio
     * @count Receives the number of engines that match
     *
     * @return The engine, retained for the caller, or *nullptr* unless exactly one matches
     */
    IORegistryEntry* copyNMXSpeakerEngine(IORegistryEntry* controller, unsigned& count) {
        count = 0;
        IORegistryEntry* matched = nullptr;
        auto* iterator = IORegistryIterator::iterateOver(controller, gIOServicePlane, kIORegistryIterateRecursively);
        if (!iterator) {
            return nullptr;
        }
        while (auto* entry = iterator->getNextObject()) {
            auto* engine = OSDynamicCast(IORegistryEntry, entry);
            if (!engine || isEntryInactive(engine) || !isAudioEngineEntry(engine)) {
                continue;
            }
            char description[kEngineTextBytes]{};
            char uniqueId[kEngineTextBytes]{};
            if (!readString(engine, "IOAudioEngineDescription", description, sizeof(description))) {
                continue;
            }
            readString(engine, "IOAudioEngineGlobalUniqueID", uniqueId, sizeof(uniqueId));
            bool hasOutput = false, hasInput = false;
            inspectEngineStreams(engine, hasOutput, hasInput);
            if (engine != matched && cirrus::platform::hda::isNMXInternalSpeakerOutput(description, uniqueId, hasOutput, hasInput) &&
                ++count == 1) {
                matched = engine;
                matched->retain();
            }
        }
        iterator->release();
        if (count != 1) {
            OSSafeReleaseNULL(matched);
        }
        return matched;
    }

    // Retain the listeners and call them without the lock. A listener can be removed at the same time.
    void publish(IOService* sender, bool route, uint32_t value) {
        AudioEventSource* targets[kMaxListeners]{};
        if (!listenersLock) {
            return;
        }
        IOLockLock(listenersLock);
        for (size_t i = 0; i < kMaxListeners; ++i) {
            targets[i] = listeners[i];
            if (targets[i]) {
                targets[i]->retain();
            }
        }
        IOLockUnlock(listenersLock);
        for (auto* target : targets) {
            if (target) {
                target->observe(sender, route, value);
                target->release();
            }
        }
    }

    IOReturn updateValue(IOService* control, OSObject* value) {
        auto result = reinterpret_cast<IOReturn (*)(IOService*, OSObject*)>(originalUpdateValue)(control, value);
        if (result != kIOReturnSuccess) {
            return result;
        }
        auto* number = OSDynamicCast(OSNumber, value);
        if (number && isOutputSelector(control)) {
            publish(control, true, number->unsigned32BitValue());
        }
        return result;
    }

    uint32_t setState(IOService* engine, uint32_t state) {
        auto previous = reinterpret_cast<uint32_t (*)(IOService*, uint32_t)>(originalSetState)(engine, state);
        publish(engine, false, state);
        return previous;
    }

    void loaded(void*, KernelPatcher& patcher, size_t index, mach_vm_address_t address, size_t size) {
        if (index != audioInfo[0].loadIndex) {
            return;
        }
        CIRRUS_LOG("BOOT_FLOW HDA_HOOKS_BEGIN");
        // IOAudioControl::updateValue(OSObject*) and IOAudioEngine::setState(IOAudioEngineState), both open source.
        KernelPatcher::RouteRequest controlRequest("__ZN14IOAudioControl11updateValueEP8OSObject", updateValue, originalUpdateValue);
        if (!__atomic_load_n(&controlHook, __ATOMIC_ACQUIRE)) {
            __atomic_store_n(&controlHook, patcher.routeMultiple(index, &controlRequest, 1, address, size), __ATOMIC_RELEASE);
        }
        patcher.clearError();
        KernelPatcher::RouteRequest engineRequest("__ZN13IOAudioEngine8setStateE19_IOAudioEngineState", setState, originalSetState);
        if (!__atomic_load_n(&engineHook, __ATOMIC_ACQUIRE)) {
            __atomic_store_n(&engineHook, patcher.routeMultiple(index, &engineRequest, 1, address, size), __ATOMIC_RELEASE);
        }
        patcher.clearError();
        CIRRUS_LOG("IOAudioFamily event hooks: output=%d engine=%d", controlHook, engineHook);
        CIRRUS_LOG("BOOT_FLOW HDA_HOOKS_END");
    }
}

extern "C" __attribute__((visibility("default"))) kern_return_t CirrusAudioFixup_start(kmod_info_t*, void*) {
    if (checkKernelArgument("-cirrusoff")) {
        return KERN_SUCCESS;
    }
    // Runs before the service reads its boot arguments.
    gCirrusDebug = cirrus::support::kDefaultVerboseLogging || checkKernelArgument("-cirrusdbg");
    CIRRUS_LOG("BOOT_FLOW MODULE_START_BEGIN");
    listenersLock = IOLockAlloc();
    if (!listenersLock) {
        CIRRUS_ERR("BOOT_FLOW MODULE_START_END lock-allocation-failed");
        return KERN_FAILURE;
    }
    CIRRUS_LOG("BOOT_FLOW LILU_ACCESS_BEGIN");
    auto error = lilu.requestAccess();
    CIRRUS_LOG("BOOT_FLOW LILU_ACCESS_END ret=%u", unsigned(error));
    if (error == LiluAPI::Error::NoError) {
        registered = lilu.onKextLoad(audioInfo, 1, loaded) == LiluAPI::Error::NoError;
#if defined(KERNEL)
        const auto acpiError = lilu.onKextLoad(acpiInfo, 1, acpiLoaded);
        const bool acpiRegistered = acpiError == LiluAPI::Error::NoError;
        CIRRUS_LOG("BOOT_FLOW ACPI_REGISTER ret=%u hda_registered=%u", unsigned(acpiError), unsigned(registered));
        if (!acpiRegistered) {
            __atomic_store_n(&cirrus::transport::nativePropertySetupState, static_cast<const char*>("CALLBACK_REGISTRATION_FAILED"),
                             __ATOMIC_RELEASE);
        }
        registered = registered || acpiRegistered;
#endif
        lilu.releaseAccess();
    }
    if (!registered) {
        CIRRUS_ERR("event registration unavailable; HDA observation fallback remains active");
    }
    CIRRUS_LOG("BOOT_FLOW MODULE_START_END registered=%u", unsigned(registered));
    return KERN_SUCCESS;
}

extern "C" __attribute__((visibility("default"))) kern_return_t CirrusAudioFixup_stop(kmod_info_t*, void*) {
    // Routed functions and Lilu callbacks still point into this kext.
    if (registered) {
        return KERN_FAILURE;
    }
    if (listenersLock) {
        IOLockFree(listenersLock);
        listenersLock = nullptr;
    }
    return KERN_SUCCESS;
}

OSDefineMetaClassAndStructors(CirrusAudioEventSource, IOEventSource)

bool CirrusAudioEventSource::hooksReady() {
    return __atomic_load_n(&controlHook, __ATOMIC_ACQUIRE) && __atomic_load_n(&engineHook, __ATOMIC_ACQUIRE);
}

CirrusAudioEventSource* CirrusAudioEventSource::create(OSObject* target, IOService* controller, Handler handler, bool allowAlternateHost) {
    if (!target || !controller || !handler) {
        return nullptr;
    }
    auto* source = new CirrusAudioEventSource;
    if (!source) {
        return nullptr;
    }
    if (!source->init(target) || !(source->mMailboxLock = IOLockAlloc())) {
        source->release();
        return nullptr;
    }
    source->mController = controller;
    controller->retain();
    source->mHandler = handler;
    source->mAllowAlternateHost = allowAlternateHost;
    return source;
}

void CirrusAudioEventSource::resetBindingLocked(bool ambiguous, IORegistryEntry*& staleEngine, IORegistryEntry*& staleSelector) {
    staleEngine = mEngine;
    mEngine = nullptr;
    staleSelector = mSelector;
    mSelector = nullptr;
    mDedicatedEngine = false;
    mSpeakerPromoteTick = 0;
    mState.routeKnown = false;
    mState.speakers = false;
    mState.engineKnown = false;
    mState.engineRunning = false;
    mState.requiresRegistryPoll = false;
    mState.ambiguous = ambiguous;
    mState.generation = mState.generation + 1;
    mPending = true;
    signalWorkAvailable();
}

bool CirrusAudioEventSource::attach() {
    if (!listenersLock || (!hooksReady() && !mAllowAlternateHost)) {
        return false;
    }
    IOLockLock(listenersLock);
    IOLockLock(mMailboxLock);
    if (mAttached) {
        IOLockUnlock(mMailboxLock);
        IOLockUnlock(listenersLock);
        return true;
    }
    // Take a slot even without hooks. IOAudioFamily may load after this point.
    bool registeredSlot = false;
    for (auto& listener : listeners) {
        if (!listener) {
            listener = this;
            registeredSlot = true;
            break;
        }
    }
    if (!registeredSlot) {
        IOLockUnlock(mMailboxLock);
        IOLockUnlock(listenersLock);
        return false;
    }
    mAttached = true;
    IOLockUnlock(mMailboxLock);
    IOLockUnlock(listenersLock);
    refreshRoute();
    return true;
}

void CirrusAudioEventSource::syncBoundEngineFromRegistry() {
    IOLockLock(mMailboxLock);
    if (!mAttached || !mEngine || !mState.requiresRegistryPoll) {
        IOLockUnlock(mMailboxLock);
        return;
    }
    auto* engine = mEngine;
    engine->retain();
    auto* selector = mSelector;
    if (selector) {
        selector->retain();
    }
    const auto driver = mState.driver;
    const bool dedicated = mDedicatedEngine;
    IOLockUnlock(mMailboxLock);

    uint32_t engineState = 0;
    const bool hasEngineState = readNumber(engine, "IOAudioEngineState", engineState);
    uint32_t selectorValue = 0;
    const bool hasSelectorValue = !dedicated && selector && readNumber(selector, "IOAudioControlValue", selectorValue);

    IOLockLock(mMailboxLock);
    if (mAttached && mEngine == engine && mState.requiresRegistryPoll) {
        auto next = mState;
        // A property that disappeared makes the state unknown, which mutes the speakers.
        if (!dedicated && selector) {
            bool isSpeaker = false;
            next.routeKnown = hasSelectorValue;
            next.speakers =
                hasSelectorValue && cirrus::platform::hda::selectorMatchesOutputRoute(driver, selectorValue, isSpeaker) && isSpeaker;
        }
        next.engineKnown = hasEngineState;
        next.engineRunning = hasEngineState && engineState == cirrus::platform::hda::kEngineRunning;
        if (!cirrus::platform::hda::sameObservation(next, mState)) {
            next.generation = mState.generation + 1;
            mState = next;
            mPending = true;
            signalWorkAvailable();
        }
    }
    IOLockUnlock(mMailboxLock);

    OSSafeReleaseNULL(selector);
    engine->release();
}

void CirrusAudioEventSource::rescanSpeakerEngine() {
    IOLockLock(mMailboxLock);
    bool runSelectorScan = false;
    const auto currentDriver = mState.driver;
    auto* currentEngine = mEngine;
    if (mAttached && mEngine != nullptr && mState.requiresRegistryPoll && !mDedicatedEngine && mAllowAlternateHost &&
        cirrus::platform::hda::isAlternateAudioHost(mState.driver)) {
        runSelectorScan = (mSpeakerPromoteTick == 0);
        mSpeakerPromoteTick = uint8_t((mSpeakerPromoteTick + 1) % kSpeakerScanInterval);
    } else {
        mSpeakerPromoteTick = 0;
    }
    IOLockUnlock(mMailboxLock);
    if (!runSelectorScan) {
        return;
    }
    auto scan = scanOutputSelectors(mController, currentDriver);
    uint32_t promotedState = 0;
    const bool hasPromotedState = scan.speakerCount == 1 && scan.speakerEngine && scan.speakerEngine != currentEngine &&
                                  readNumber(scan.speakerEngine, "IOAudioEngineState", promotedState);
    IORegistryEntry* staleEngine = nullptr;
    IORegistryEntry* staleSelector = nullptr;
    IOLockLock(mMailboxLock);
    if (mAttached && mEngine == currentEngine && mState.requiresRegistryPoll && !mDedicatedEngine) {
        if (scan.speakerCount > 1) {
            resetBindingLocked(true, staleEngine, staleSelector);
        } else if (!mState.speakers && scan.speakerCount == 1 && scan.speakerEngine && scan.speakerEngine != currentEngine) {
            staleEngine = mEngine;
            staleSelector = mSelector;
            mEngine = scan.speakerEngine;
            scan.speakerEngine = nullptr;
            mSelector = scan.speakerSelector;
            scan.speakerSelector = nullptr;
            mSpeakerPromoteTick = 0;
            mState.routeKnown = true;
            mState.speakers = true;
            mState.engineKnown = hasPromotedState;
            mState.engineRunning = hasPromotedState && promotedState == cirrus::platform::hda::kEngineRunning;
            mState.generation = mState.generation + 1;
            mPending = true;
            signalWorkAvailable();
        }
    }
    IOLockUnlock(mMailboxLock);
    OSSafeReleaseNULL(staleSelector);
    OSSafeReleaseNULL(staleEngine);
    scan.releaseAll();
}

void CirrusAudioEventSource::refreshRoute() {
    IOLockLock(mMailboxLock);
    const bool attached = mAttached;
    auto* boundEngine = mEngine;
    if (boundEngine) {
        boundEngine->retain();
    }
    auto* boundSelector = mSelector;
    if (boundSelector) {
        boundSelector->retain();
    }
    const bool routeKnown = mState.routeKnown;
    const bool needsPoll = mState.requiresRegistryPoll;
    IOLockUnlock(mMailboxLock);
    if (!attached) {
        OSSafeReleaseNULL(boundSelector);
        OSSafeReleaseNULL(boundEngine);
        return;
    }
    if (boundEngine) {
        // A terminated engine must not keep the speakers enabled.
        const bool inactive = isEntryInactive(boundEngine) || isEntryInactive(boundSelector);
        if (inactive) {
            IORegistryEntry* staleEngine = nullptr;
            IORegistryEntry* staleSelector = nullptr;
            IOLockLock(mMailboxLock);
            if (mAttached && mEngine == boundEngine) {
                resetBindingLocked(false, staleEngine, staleSelector);
            }
            IOLockUnlock(mMailboxLock);
            OSSafeReleaseNULL(staleSelector);
            OSSafeReleaseNULL(staleEngine);
            OSSafeReleaseNULL(boundSelector);
            boundEngine->release();
            return;
        }
        OSSafeReleaseNULL(boundSelector);
        boundEngine->release();
        if (needsPoll) {
            syncBoundEngineFromRegistry();
            rescanSpeakerEngine();
        }
        return;
    }
    if (routeKnown) {
        return;
    }

    auto detected = AudioHostDriver::Unknown;
    if (!detectHostDriver(mController, detected)) {
        return;
    }
    const bool alternateHost = cirrus::platform::hda::isAlternateAudioHost(detected);
    if (alternateHost && !mAllowAlternateHost) {
        IOLockLock(mMailboxLock);
        if (mAttached && !mEngine && mState.driver != detected) {
            mState.driver = detected;
            mState.generation = mState.generation + 1;
        }
        IOLockUnlock(mMailboxLock);
        return;
    }

    auto scan = scanOutputSelectors(mController, detected);
    IORegistryEntry* chosenEngine = nullptr;
    IORegistryEntry* chosenSelector = nullptr;
    bool chosenSpeakers = false;
    bool chosenDedicated = false;
    bool ambiguous = false;

    if (scan.speakerCount > 1) {
        ambiguous = true;
    } else if (scan.speakerCount == 1) {
        chosenEngine = scan.speakerEngine;
        scan.speakerEngine = nullptr;
        chosenSelector = scan.speakerSelector;
        scan.speakerSelector = nullptr;
        chosenSpeakers = true;
    } else if (scan.headphoneCount == 1) {
        chosenEngine = scan.headphoneEngine;
        scan.headphoneEngine = nullptr;
        chosenSelector = scan.headphoneSelector;
        scan.headphoneSelector = nullptr;
        chosenSpeakers = false;
    } else if (detected == AudioHostDriver::NMXAudio && scan.headphoneCount == 0) {
        unsigned engineCount = 0;
        chosenEngine = copyNMXSpeakerEngine(mController, engineCount);
        chosenSpeakers = chosenDedicated = chosenEngine != nullptr;
        ambiguous = engineCount > 1;
    }

    scan.releaseAll();

    uint32_t engineState = 0;
    const bool hasEngineState = chosenEngine && readNumber(chosenEngine, "IOAudioEngineState", engineState);

    IOLockLock(mMailboxLock);
    // A hook may have bound an engine during the scan. Its state is newer.
    if (mAttached && !mEngine && !mState.routeKnown) {
        auto next = mState;
        next.driver = detected;
        next.ambiguous = ambiguous;
        if (chosenEngine && !ambiguous) {
            mEngine = chosenEngine;
            chosenEngine = nullptr;
            mSelector = chosenSelector;
            chosenSelector = nullptr;
            mDedicatedEngine = chosenDedicated;
            next.routeKnown = true;
            next.speakers = chosenSpeakers;
            next.requiresRegistryPoll = alternateHost && !mLiveHookObserved;
            if (hasEngineState) {
                next.engineKnown = true;
                next.engineRunning = engineState == cirrus::platform::hda::kEngineRunning;
            }
        }
        if (!cirrus::platform::hda::sameObservation(next, mState)) {
            next.generation = mState.generation + 1;
            mState = next;
            if (next.routeKnown) {
                mPending = true;
                signalWorkAvailable();
            }
        }
    }
    IOLockUnlock(mMailboxLock);

    OSSafeReleaseNULL(chosenEngine);
    OSSafeReleaseNULL(chosenSelector);
}

void CirrusAudioEventSource::detach() {
    if (!listenersLock) {
        return;
    }
    IOLockLock(listenersLock);
    for (auto& listener : listeners) {
        if (listener == this) {
            listener = nullptr;
        }
    }
    IOLockUnlock(listenersLock);
    IOLockLock(mMailboxLock);
    mAttached = false;
    mPending = false;
    IOLockUnlock(mMailboxLock);
}

void CirrusAudioEventSource::observe(IOService* sender, bool route, uint32_t value, bool seed) {
    AudioHostDriver observedDriver = AudioHostDriver::Unknown;
    IORegistryEntry* engine = nullptr;
    if (route) {
        engine = sender ? sender->copyParentEntry(gIOServicePlane) : nullptr;
        // A selector is useful only when it belongs to an audio engine under mController.
        if (!engine || !isAudioEngineEntry(engine) || !inspectControllerAncestry(engine, mController, observedDriver)) {
            OSSafeReleaseNULL(engine);
            return;
        }
    } else if (!inspectControllerAncestry(sender, mController, observedDriver)) {
        return;
    }
    // Must not run under mMailboxLock, because the registry takes its own locks.
    uint32_t observedEngineState = 0;
    const bool hasObservedEngineState = route && readNumber(engine, "IOAudioEngineState", observedEngineState);
    IOLockLock(mMailboxLock);
    // *seed* marks values from the registry scan. They must not replace the newer state of a hook.
    const auto driver = cirrus::platform::hda::mergeHostDriver(mState.driver, observedDriver);
    bool promoteSpeakerEngine = false;
    bool ambiguousSpeakerEngine = false;
    if (!seed && route && mEngine && engine != mEngine && !mDedicatedEngine && cirrus::platform::hda::isAlternateAudioHost(driver) &&
        mAllowAlternateHost) {
        bool isSpeaker = false;
        if (cirrus::platform::hda::selectorMatchesOutputRoute(driver, value, isSpeaker) && isSpeaker) {
            promoteSpeakerEngine = !mState.speakers;
            ambiguousSpeakerEngine = mState.speakers;
        }
    }
    if (mAttached && !mState.ambiguous && ambiguousSpeakerEngine) {
        IORegistryEntry* staleEngine = nullptr;
        IORegistryEntry* staleSelector = nullptr;
        resetBindingLocked(true, staleEngine, staleSelector);
        IOLockUnlock(mMailboxLock);
        OSSafeReleaseNULL(staleSelector);
        OSSafeReleaseNULL(staleEngine);
        OSSafeReleaseNULL(engine);
        return;
    }
    if (!mAttached || mState.ambiguous || (seed && mState.routeKnown) ||
        (mEngine && (route ? engine : sender) != mEngine && !promoteSpeakerEngine)) {
        IOLockUnlock(mMailboxLock);
        OSSafeReleaseNULL(engine);
        return;
    }
    if (cirrus::platform::hda::isAlternateAudioHost(driver) && !mAllowAlternateHost) {
        if (!mEngine && mState.driver != driver) {
            mState.driver = driver;
            mState.generation = mState.generation + 1;
        }
        IOLockUnlock(mMailboxLock);
        OSSafeReleaseNULL(engine);
        return;
    }
    IORegistryEntry* staleEngine = nullptr;
    IORegistryEntry* staleSelector = nullptr;
    if (promoteSpeakerEngine) {
        staleEngine = mEngine;
        staleSelector = mSelector;
        mEngine = engine;
        engine = nullptr;
        mSelector = sender;
        mSelector->retain();
        mSpeakerPromoteTick = 0;
    } else if (route && !mEngine) {
        // Bind only to an engine whose selector switches between known analog outputs.
        bool isSpeaker = false;
        if (!cirrus::platform::hda::selectorMatchesOutputRoute(driver, value, isSpeaker)) {
            IOLockUnlock(mMailboxLock);
            engine->release();
            return;
        }
        mEngine = engine;
        engine = nullptr;
        mSelector = sender;
        mSelector->retain();
        mDedicatedEngine = false;
    }
    if (!mEngine) {
        IOLockUnlock(mMailboxLock);
        return;
    }
    if (route && mDedicatedEngine) {
        IOLockUnlock(mMailboxLock);
        OSSafeReleaseNULL(engine);
        return;
    }
    auto next = mState;
    next.driver = driver;
    if (!seed && (hooksReady() || (mDedicatedEngine && __atomic_load_n(&engineHook, __ATOMIC_ACQUIRE)))) {
        mLiveHookObserved = true;
        next.requiresRegistryPoll = false;
    }
    if (route) {
        bool isSpeaker = false;
        next.routeKnown = true;
        next.speakers = cirrus::platform::hda::selectorMatchesOutputRoute(driver, value, isSpeaker) && isSpeaker;
        if (promoteSpeakerEngine) {
            next.engineKnown = false;
            next.engineRunning = false;
        }
        if (hasObservedEngineState) {
            next.engineKnown = true;
            next.engineRunning = observedEngineState == cirrus::platform::hda::kEngineRunning;
        }
    } else {
        next.engineKnown = true;
        next.engineRunning = value == cirrus::platform::hda::kEngineRunning;
    }
    if (!cirrus::platform::hda::sameObservation(next, mState)) {
        next.generation = mState.generation + 1;
        mState = next;
        mPending = true;
        signalWorkAvailable();
    }
    IOLockUnlock(mMailboxLock);
    OSSafeReleaseNULL(staleSelector);
    OSSafeReleaseNULL(staleEngine);
    OSSafeReleaseNULL(engine);
}

AudioEventState CirrusAudioEventSource::snapshot() {
    IOLockLock(mMailboxLock);
    auto state = mState;
    IOLockUnlock(mMailboxLock);
    return state;
}

bool CirrusAudioEventSource::unchanged(uint32_t generation) { return snapshot().generation == generation; }

bool CirrusAudioEventSource::checkForWork() {
    IOLockLock(mMailboxLock);
    bool pending = mPending && mAttached;
    auto state = mState;
    mPending = false;
    IOLockUnlock(mMailboxLock);
    if (pending && mHandler) {
        mHandler(owner, state);
    }
    return false;
}

void CirrusAudioEventSource::free() {
    if (mAttached) {
        detach();
    }
    OSSafeReleaseNULL(mSelector);
    OSSafeReleaseNULL(mEngine);
    OSSafeReleaseNULL(mController);
    if (mMailboxLock) {
        IOLockFree(mMailboxLock);
        mMailboxLock = nullptr;
    }
    IOEventSource::free();
}
