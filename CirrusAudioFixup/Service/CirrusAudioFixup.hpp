// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Transport/I2C/I2CRegisterBus.hpp"

#include "Core/AmplifierGroup.hpp"
#include "Core/AmplifierLifecycle.hpp"
#include "Core/RegisterIO.hpp"
#include "Devices/AmplifierDriverModules.hpp"
#include "Diagnostics/AttachmentState.hpp"
#include "Diagnostics/DiagnosticTypes.hpp"
#include "Firmware/FirmwareBundle.hpp"
#include "Platform/ACPI/ACPISPIResources.hpp"
#include "Platform/Board/BoardConfiguration.hpp"
#include "Platform/Board/PlatformProfile.hpp"
#include "Platform/HDA/AudioEventSource.hpp"
#include "Platform/HDA/HDAStreamState.hpp"
#include "Platform/HDA/HDAStreamWatcher.hpp"
#include "Runtime/AmplifierDriverRegistry.hpp"
#include "Runtime/AmplifierHost.hpp"
#include "Runtime/AmplifierManager.hpp"
#include "Support/BitUtils.hpp"
#include "Support/Logging.hpp"
#include "Transport/I2C/VoodooI2CController.hpp"
#include "Transport/I2C/VoodooI2CProvider.hpp"
#include "Transport/SPI/NativeSPIHost.hpp"

namespace cirrus::transport {
    struct ACPIPowerTransition;
    class I2CPlatformResources;
}

#include <IOKit/IOCommandGate.h>
#include <IOKit/IOInterruptEventSource.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <IOKit/pwr_mgt/IOPM.h>
#include <IOKit/pwr_mgt/IOPMpowerState.h>
#include <libkern/c++/OSCollectionIterator.h>

#include <os/log.h>
#include <pexpert/pexpert.h>

/* Endpoint and diagnostics of one detected amplifier. Its register state belongs to the driver.
 * @endpointLabel Storage for a generated *name*, such as spi0
 * @name Name used in logs and property names
 * @address I2C address, 0xff for an SPI device
 * @endpointIndex Position in the ACPI resource list
 */
struct AmplifierState {
    char endpointLabel[16]{};
    const char* name{nullptr};
    uint8_t address{0};
    cirrus::core::RegisterIO* registerIO{nullptr};
    cirrus::core::BusEndpoint endpoint{};
    uint8_t endpointIndex{0};
    cirrus::core::AmplifierModel model{cirrus::core::AmplifierModel::Unknown};
    cirrus::core::AudioChannel channel{cirrus::core::AudioChannel::Left};
    bool present{false}, initialized{false}, playbackFaulted{false};
    uint32_t deviceId{0}, revisionId{0};
    cirrus::diagnostics::DiagnosticState diagnostic{};
};

/* IOKit service that finds the amplifiers of a codec and runs their drivers
 *
 * All playback, sleep, wake and stop work runs on one workloop. Drivers are
 * destroyed before the register ports and host adapters they borrow.
 */
class CirrusAudioFixup : public IOService {
    friend class ServiceRegisterIO;

    OSDeclareDefaultStructors(CirrusAudioFixup)

  public:
    bool init(OSDictionary* properties = nullptr) override;
    IOService* probe(IOService* provider, SInt32* score) override;
    bool start(IOService* provider) override;
    void stop(IOService* provider) override;
    void free() override;
    IOReturn setPowerState(unsigned long state, IOService* device) override;

  private:
    void bringUpAmplifiers();
    // Host services of one amplifier driver. Cleared after the driver is destroyed.
    struct AmplifierHostAdapter final : cirrus::platform::AmplifierHost {
        CirrusAudioFixup* owner{nullptr};
        AmplifierState* amp{nullptr};
        void bind(CirrusAudioFixup* service, AmplifierState* endpoint) {
            owner = service;
            amp = endpoint;
        }
        void clear() {
            owner = nullptr;
            amp = nullptr;
        }
        bool authorized() const override { return owner && owner->mPlatformAuthorized; }
        const char* name() const override { return amp->name; }
        bool supportsResources() const override { return owner && amp; }
        uint8_t endpointIndex() const override { return amp->endpointIndex; }
        const cirrus::diagnostics::DiagnosticState& diagnostics() const override { return amp->diagnostic; }
        void setDiagnosticStage(cirrus::diagnostics::DriverStage stage) override { owner->setDiagnosticStage(*amp, stage); }
        void markDiagnosticSuccess(cirrus::diagnostics::DriverStage stage) override { owner->markDiagnosticSuccess(*amp, stage); }
        void recordDiagnosticFailure(cirrus::diagnostics::DiagnosticFailure failure, uint32_t reg, uint32_t expected, uint32_t actual,
                                     IOReturn result, bool capture = true) override {
            owner->recordDiagnosticFailure(*amp, failure, reg, expected, actual, result, capture);
        }
        bool bootArgEnabled(const char* name) const override { return owner->bootArgEnabled(name); }
        bool bootArgStrEquals(const char* name, const char* value) const override { return owner->bootArgStrEquals(name, value); }
        bool parseBootArgument(const char* name, void* value, size_t size) const override {
            return owner->parseBootArgument(name, value, size);
        }
        bool stopAfterDebugStage(const char* phase) override { return owner->stopAfterDebugStage(phase); }
        bool debugHalted() const override { return owner->mDebugPhaseHalted; }
        void publish(const char* key, const char* value) override { owner->setProperty(key, value); }
        void publish(const char* key, uint64_t value, unsigned bits) override { owner->setProperty(key, value, bits); }
        void publish(const char* key, OSObject* value) override { owner->setProperty(key, value); }
        void remove(const char* key) override { owner->removeProperty(key); }
        void publishVerdict() override { owner->publishDriverVerdict(); }
        IOService* audioController() override { return owner->audioController(); }
        cirrus::platform::hda::HDAStreamState streamObservation() const override { return owner->mHdaState; }
        bool hasRouteEvents() const override { return owner->mAudioEvents != nullptr; }
        bool routeUnchanged(uint32_t generation) const override {
            return owner->mAudioEvents && owner->mAudioEvents->unchanged(generation);
        }
        bool synchronizeRoute() override { return owner->synchronizeHdaStream(); }
        void beginDiagnosticCapture() override { owner->mCapturingFailureSnapshot = true; }
        void endDiagnosticCapture() override { owner->mCapturingFailureSnapshot = false; }
    };
    char mRuntimeControllerPath[256]{};
    bool bindAmplifierDrivers();
    void releaseAmplifierDrivers();
    bool registerAmplifierDrivers();
    cirrus::transport::I2CController* createI2CController();

    void runBackgroundMonitor();

    /* Retries a bring-up that waits for resources such as a firmware file
     *
     * @return *true* if the group is still waiting
     */
    bool retryBringUpResources();
    bool setupAudioEvents();
    void teardownAudioEvents();
    void publishAudioEventMode();

    /* Publishes a text that is evaluated on every monitor pass
     * @published Text of the last call. Only literals may be passed, because the pointer is kept.
     *
     * Setting a property allocates and takes the registry lock, so an unchanged text is skipped.
     */
    void publishIfChanged(const char*& published, const char* key, const char* text);
    const char* mPublishedAudioDriver{nullptr};
    const char* mPublishedAudioEventMode{nullptr};
    const char* mPublishedRoutePolicy{nullptr};
    // Boot arguments used on every monitor pass. Read by *start*.
    bool mReadOnly{false};
    bool mAlternateHostAllowed{false};
    bool mTimerFired{false};
    static void audioEventReceived(OSObject* owner, const cirrus::platform::hda::AudioEventState& state);
    cirrus::platform::hda::AudioEventSource* mAudioEvents{nullptr};
    cirrus::platform::hda::AudioEventState mAudioState{};
    // Remaining attempts to prepare playback. Refilled by each route or engine event.
    uint32_t mAudioPrepareRetries{0};

    // Valid from *start* to *stop*, not retained.
    IOService* mProvider{nullptr};
    cirrus::transport::NativeSPIHost mNativeSPI;
    bool setupCommunication(IOService* provider);

    /* Resets and detects the amplifiers, starts their drivers and registers the service
     *
     * If the board identity is not known yet, detection is left to *retryPlatformIdentity*.
     *
     * @return *true* on success, *false* if the service cannot run
     */
    bool finishStartup();

    /* Finishes a start that had to wait for an SPI controller to power up */
    void continueStartup();
    bool mStartupPending{false};
    bool mStartupFailed{false};
    void discoverPlatformConfiguration(IOACPIPlatformDevice* provider, const cirrus::platform::AmplifierDriverRegistration& definition);
    bool adoptDiscoveredBoard(const cirrus::platform::BoardIdentity& identity, const char* profileName);
    const cirrus::platform::AmplifierDriverRegistration* findI2CDriver() const;
    bool prepareI2CController(const cirrus::platform::AmplifierDriverRegistration* definition);

    /* Looks for the PCI identity of the HDA controller while the board is still unknown
     *
     * @return *true* if the timer was handled here and the monitor must not run
     */
    bool retryPlatformIdentity();
    bool mPlatformIdentityPending{false};
    uint64_t mPlatformIdentityDeadlineMs{0};
    bool preflightI2CIdentity(const cirrus::platform::AmplifierDriverRegistration*);
    void publishSPIFailure();
    size_t detectNativeSPIAmplifiers();
    size_t detectConfiguredI2CAmplifiers();

    /* Publishes the result of a detection run. *detected* is the status to report if any amplifier was found. */
    void publishDiscoveryResult(const char* detected);

    /* Reads and publishes the device ID of an I2C endpoint
     * @index         Endpoint index, used for the property names
     * @siliconId     Expected ID after applying *identityMask*
     * @rawId         Receives the unmasked ID
     *
     * A failed transfer or a mismatch is recorded as an attachment failure.
     *
     * @return *true* if the ID matches, *false* otherwise
     */
    bool matchI2CIdentity(size_t index, cirrus::core::RegisterMap& map, uint32_t identityRegister, uint32_t identityMask,
                          uint32_t siliconId, uint32_t& rawId);

    /* Creates the bus and register map of a slot. An open slot is closed first.
     *
     * @return *true* on success, *false* if there is not enough memory; the slot is closed then
     */
    bool openI2CEndpoint(size_t slot, const cirrus::core::BusEndpoint& endpoint, const cirrus::core::RegisterMapConfig& format,
                         bool allowWrites);
    void closeI2CEndpoint(size_t slot);
    void teardownCommunication();
    void suspendCommunication();
    bool resumeCommunication();
    bool communicationReady() const { return mProvider && mPowerAvailable && !mStopping; }
    IOWorkLoop* mWorkLoop{nullptr};
    IOTimerEventSource* mProbeTimer{nullptr};
    IOCommandGate* mCommandGate{nullptr};
    bool mPMInitialized{false};
    IOPMPowerState mPowerStates[2]{};
    bool mPowerAvailable{true};
    bool mResumePending{false};
    bool mWakeFailed{false};
    bool mStopping{false};
    bool mNeedsReinitialization{false};
    bool mDebugPhaseHalted{false};
    bool stopAfterDebugStage(const char* stage);

    IOInterruptEventSource* mAmpInterrupt{nullptr};
    bool setupAmplifierInterrupt();
    bool configureAmplifierInterrupt();
    void teardownAmplifierInterrupt();
    static void amplifierInterruptReceived(OSObject*, IOInterruptEventSource*, int);

    enum class PowerAction : uintptr_t { Sleep = 0, Wake = 1, Stop = 2 };
    static constexpr IOReturn kPowerAckTimeoutUs = 35000000;
    void teardownRuntimeResources();
    bool setupPowerManagement(IOService* provider);
    void handlePowerChange(bool powered);
    static IOReturn lifecycleAction(OSObject* owner, void* operation, void*, void*, void*);

    cirrus::platform::hda::HDAStreamState mHdaState;
    // Retained PCI device and BAR mapping of the HDA controller. *clearHdaCache* releases both.
    IOPCIDevice* mHdaPci{nullptr};
    IOMemoryMap* mHdaMap{nullptr};
    const char* mHdaStatus{nullptr};
    void clearHdaCache();

    IOReturn mLastTransferReturn{kIOReturnSuccess};
    bool mCapturingFailureSnapshot{false};

    // Storage capacity. The number of amplifiers of a board comes from its profile.
    static constexpr size_t kMaxAmplifiers = cirrus::platform::AmplifierManager::kCapacity;
    size_t mAmplifierCount{0};
    AmplifierState mAmplifiers[kMaxAmplifiers]{};
    cirrus::diagnostics::RuntimeDiagnosticSnapshot mRuntimePublished[kMaxAmplifiers]{};
    uint32_t mPublishedRuntimeStage{UINT32_MAX}, mPublishedRuntimeCount{UINT32_MAX};
    const cirrus::platform::PlatformProfile* mPlatformProfile{nullptr};
    cirrus::platform::DiscoveredBoard* mDiscoveredBoard{nullptr};
    cirrus::platform::PlatformProfile mDiscoveredProfile{};
    size_t expectedAmplifierCount() const {
        return mPlatformProfile ? (mPlatformProfile->boardConfiguration ? mPlatformProfile->boardConfiguration->count
                                   : mPlatformProfile->endpointCount    ? mPlatformProfile->endpointCount
                                                                        : mNativeSPI.count())
                                : 0;
    }
    void publishACPIPowerDebugEvidence(const cirrus::transport::ACPIPowerTransition& power);
    void publishI2CResourceDebugEvidence(const cirrus::transport::I2CPlatformResources& resources);
    bool ensureACPIDeviceReady(IOACPIPlatformDevice* acpi, const char* failureStage, const char* context);
    bool prepareDiscoveredI2CReset();
    bool resumeI2CCommunication();
    bool mPlatformAuthorized{false};
    uint32_t mPlatformSubsystemId{0};
    cirrus::platform::AmplifierDriverRegistry mDriverRegistry;
    cirrus::platform::AmplifierManager mAmplifierManager{false};
    cirrus::core::RegisterIO* mRuntimePorts[kMaxAmplifiers]{};
    cirrus::transport::I2CController* mI2CController{nullptr};
    cirrus::transport::I2CRegisterBus* mI2CBuses[kMaxAmplifiers]{};
    cirrus::core::RegisterMap* mI2CMaps[kMaxAmplifiers]{};
    AmplifierHostAdapter mHostAdapters[kMaxAmplifiers]{};
    cirrus::platform::AmplifierBinding mRuntimeBindings[kMaxAmplifiers]{};
    cirrus::firmware::FirmwareBundle mRuntimeFirmware[kMaxAmplifiers]{};
    cirrus::platform::BoardConfiguration mRuntimeBoard{};

    static const size_t kTraceBufferSize = 1024;
    // Allocated together with the lock, only if transfers are traced.
    cirrus::diagnostics::TraceEntry* mTraceBuffer{nullptr};
    uint32_t mTraceHead{0};
    uint32_t mTraceTail{0};
    cirrus::diagnostics::TraceStats mTraceStats{};
    // Protects the trace buffer and the statistics. *null* if transfers are not traced.
    IOLock* mTraceLock{nullptr};

    /* Allocates the trace buffer and its lock. Without memory the driver runs untraced. */
    void initTraceBuffer();
    void freeTraceBuffer();
    void recordTrace(cirrus::diagnostics::TraceSource source, uint8_t ampIndex, bool isWrite, bool isBulk, uint32_t reg, uint32_t valOrLen,
                     IOReturn ret);
    void dumpTraceBuffer(const char* propertyName = "Cirrus_Trace_Dump", const char* mirrorPropertyName = nullptr);
    void publishStatistics();
    void setDiagnosticStage(AmplifierState& amp, cirrus::diagnostics::DriverStage stage);
    void markDiagnosticSuccess(AmplifierState& amp, cirrus::diagnostics::DriverStage stage);
    void recordDiagnosticFailure(AmplifierState& amp, cirrus::diagnostics::DiagnosticFailure failure, uint32_t reg = 0,
                                 uint32_t expected = 0, uint32_t actual = 0, IOReturn ioReturn = kIOReturnSuccess,
                                 bool captureSnapshot = true);
    void captureFailureSnapshot(AmplifierState& amp, cirrus::diagnostics::DiagnosticFailure failure);
    void publishDriverVerdict();
    bool publishRuntimeStatus();
    static const char* stageName(cirrus::diagnostics::DriverStage stage);
    static const char* failureName(cirrus::diagnostics::DiagnosticFailure failure);

    bool bootArgEnabled(const char* name);
    bool bootArgStrEquals(const char* name, const char* expectedVal);
    bool readBootArgument(const char* name, char* text, size_t size);
    bool parseBootArgument(const char* name, void* value, size_t size);
    cirrus::diagnostics::AttachmentState mAttachment{};
    void recordAttachmentFailure(const char* stage, const char* reason, IOReturn result, uint32_t index = 0,
                                 const char* indexKind = "ENDPOINT");
    void publishAttachmentStatus();
    void logProviderInfo(IOService* provider);
    void dumpProviderProperties(IOService* provider);
    void resolvePlatformProfile();
    bool setupProbeTimer();
    void scheduleReadOnlyProbe(uint32_t delayMs);
    void runReadOnlyProbe();
    void probeAmplifier(AmplifierState&);
    size_t detectAmplifiers();

    bool mProbingAmplifiers{false};

  public:
    bool bulkWrite(AmplifierState& amp, uint32_t reg, const uint8_t* data, size_t length,
                   cirrus::diagnostics::TraceSource source = cirrus::diagnostics::TRACE_OTHER);
    bool bulkRead(AmplifierState& amp, uint32_t reg, uint8_t* data, size_t length,
                  cirrus::diagnostics::TraceSource source = cirrus::diagnostics::TRACE_OTHER);

  private:
    /* Traces a finished transfer and records its failure
     * @traced   Register value, or the length in bytes of a bulk transfer
     * @expected Value reported as expected in the failure record
     * @result   Becomes the last transfer result
     */
    void finishTransfer(AmplifierState& amp, cirrus::diagnostics::TraceSource source, bool isWrite, bool isBulk, uint32_t reg,
                        uint32_t traced, uint32_t expected, bool succeeded, IOReturn result);
    bool readRegister(AmplifierState& amp, uint32_t reg, uint32_t* value,
                      cirrus::diagnostics::TraceSource source = cirrus::diagnostics::TRACE_OTHER);
    bool writeRegister(AmplifierState& amp, uint32_t reg, uint32_t value,
                       cirrus::diagnostics::TraceSource source = cirrus::diagnostics::TRACE_OTHER);
    bool updateRegisterBits(AmplifierState& amp, uint32_t reg, uint32_t mask, uint32_t value,
                            cirrus::diagnostics::TraceSource source = cirrus::diagnostics::TRACE_OTHER);
    bool pollRegisterBit(AmplifierState& amp, uint32_t reg, uint32_t mask, uint32_t targetVal, uint32_t timeoutMs,
                         cirrus::diagnostics::TraceSource source = cirrus::diagnostics::TRACE_OTHER);

    /* Reads the output stream descriptors of the HDA controller into *mHdaState*
     *
     * The registers do not tell which codec or pin receives the stream.
     *
     * @return *true* if exactly one output stream runs in a supported format
     */
    bool synchronizeHdaStream();

    /* Applies the reset method of the board profile
     *
     * @return *true* if the board was reset or needs no reset, *false* if the reset failed or is not authorized
     */
    bool performPlatformHardwareReset();

    /* Pulses the reset line of a board that is described by a reset quirk
     *
     * @return *true* if the pin was read back low and then high, *false* otherwise
     */
    bool pulseResetController(const cirrus::platform::ResetControllerQuirk& quirk);
    bool pulseResetOutput(volatile uint32_t& pin, const cirrus::platform::ResetControllerQuirk& quirk);
    static bool supportedHdaFormat(uint16_t format);

    /* Finds the PCI device of the onboard HDA controller. GPU controllers are avoided.
     *
     * @return The device, retained for the caller, or *null* if there is none
     */
    IOService* audioController();

    static void probeTimerFired(OSObject* owner, IOTimerEventSource* sender);
};
