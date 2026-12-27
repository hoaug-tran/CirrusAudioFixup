// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Devices/Amplifiers/CS35L41/InstanceState.hpp"
#include "Devices/Amplifiers/CS35L41/PowerConfiguration.hpp"
#include "Devices/Amplifiers/CS35L41/Resources/ResourceSchema.hpp"
#include "Platform/HDA/HDAStreamState.hpp"
#include "Runtime/AmplifierDriverRegistry.hpp"
#include "Runtime/AmplifierHost.hpp"
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
struct FirmwareImage;
namespace cirrus::devices::amplifiers::cs35l41 {
    /* Lifecycle of one CS35L41
     *
     * The context and everything it refers to must outlive the driver, and the
     * owner serialises all calls. The hooks are described in AmplifierLifecycleHooks.
     */
    class CS35L41Driver final : public core::AmplifierLifecycleHooks {
      public:
        explicit CS35L41Driver(const platform::AmplifierDriverContext&);
        ~CS35L41Driver() override = default;
        core::BringUpDisposition disposition() const override { return mAmplifier.bringUpDisposition; }
        IOReturn identify() override;
        IOReturn authorizeBoard() override;
        IOReturn initialize() override;
        IOReturn loadFirmware() override;
        IOReturn verifyReady() override;
        IOReturn startPlayback() override;
        IOReturn stopPlayback() override;
        IOReturn safeShutdown() override;
        void powerLost() override;
        void captureDiagnostics() override;
        IOReturn configureInterrupt(bool) override;
        IOReturn handleInterrupt() override;
        bool managesPlaybackTransitions() const override { return true; }
        IOReturn runtimeTick(const core::PlaybackContext&) override;
        bool playbackNeedsPreparation() const override;
        bool playbackStartCancelled() const override { return mAmplifier.playbackStartCancelled && !mAmplifier.playbackFaulted; }
        bool playbackPrepared() const override;
        bool playbackPending() const override { return mAmplifier.playbackTransition.pending() || mAmplifier.shutdownTransition.pending(); }
        bool playbackFaulted() const override;
        bool validatePlayback(const core::PlaybackContext&) override;
        IOReturn cancelPlayback() override;
        core::ObservedPlayback observedPlayback() const override {
            return mAmplifier.playbackActive ? core::ObservedPlayback::Active : core::ObservedPlayback::Idle;
        }
        core::AmplifierReport report() const override;
        IOReturn prepareBringUpRetry(uint64_t) override;
        /* Publishes registers of a device that may not be driven. Nothing is written. */
        void inspect();

      private:
        friend class DriverRegisterIO;
        using AmplifierState = InstanceState;
        const platform::AmplifierDriverContext& mContext;
        platform::AmplifierHost& mHost;
        InstanceState mAmplifier{};
        platform::hda::HDAStreamState mHdaState{};
        struct RouteGuard {
            platform::AmplifierHost& host;
            bool unchanged(uint32_t generation) { return host.routeUnchanged(generation); }
        } mRouteGuard;
        RouteGuard* mAudioEvents{nullptr};
        IOReturn mLastTransferReturn{kIOReturnSuccess};
        bool mCapturingFailureSnapshot{false};
        struct PropertyName {
            char text[96];
            PropertyName(const AmplifierState& amp, const char* key) { snprintf(text, sizeof(text), "%s_%s", key, amp.name); }
        };
        /* Copies the stream state of the service and enables the route check if route events are available */
        void refreshRoute();
        bool synchronizeHdaStream();
        bool stopAt(const char*);
        IOReturn initializeHardware();
        IOReturn loadFirmwareFlow();
        IOReturn verifyReadyFlow();
        IOReturn shutdownFlow();
        bool bootArgEnabled(const char* name) { return mHost.bootArgEnabled(name); }
        bool bootArgStrEquals(const char* name, const char* value) { return mHost.bootArgStrEquals(name, value); }
        bool stopAfterDebugStage(const char* phase) { return mHost.stopAfterDebugStage(phase); }
        bool parseBootArgument(const char* name, void* value, size_t size) { return mHost.parseBootArgument(name, value, size); }
        IOService* getAudioController() { return mHost.audioController(); }
        static OSDictionary* serviceMatching(const char* name) { return IOService::serviceMatching(name); }
        static OSIterator* getMatchingServices(OSDictionary* match) { return IOService::getMatchingServices(match); }
        void setProperty(const char* name, const char* value) { mHost.publish(name, value); }
        void setProperty(const char* name, uint64_t value, unsigned bits) { mHost.publish(name, value, bits); }
        void setProperty(const char* name, OSObject* value) { mHost.publish(name, value); }
        void removeProperty(const char* name) { mHost.remove(name); }
        /* Publishes a property named after one amplifier
         * @amp   Amplifier whose name becomes the suffix
         * @key   Property name without the "_<amplifier>" suffix
         * @value Text, or an integer that is published with 32 bits
         */
        void publish(const AmplifierState& amp, const char* key, const char* value) { setProperty(PropertyName(amp, key).text, value); }
        void publish(const AmplifierState& amp, const char* key, uint64_t value) { setProperty(PropertyName(amp, key).text, value, 32); }
        /* Removes a property written by *publish* */
        void unpublish(const AmplifierState& amp, const char* key) { removeProperty(PropertyName(amp, key).text); }
        void publishDriverVerdict() { mHost.publishVerdict(); }
        void setDiagnosticStage(AmplifierState&, diagnostics::DriverStage);
        void markDiagnosticSuccess(AmplifierState&, diagnostics::DriverStage);
        void recordDiagnosticFailure(AmplifierState&, diagnostics::DiagnosticFailure, uint32_t reg = 0, uint32_t expected = 0,
                                     uint32_t actual = 0, IOReturn result = kIOReturnSuccess, bool captureSnapshot = true);
        bool readRegister(AmplifierState&, uint32_t, uint32_t*, diagnostics::TraceSource = diagnostics::TRACE_OTHER);
        bool writeRegister(AmplifierState&, uint32_t, uint32_t, diagnostics::TraceSource = diagnostics::TRACE_OTHER);
        bool bulkRead(AmplifierState&, uint32_t, uint8_t*, size_t, diagnostics::TraceSource = diagnostics::TRACE_OTHER);
        bool bulkWrite(AmplifierState&, uint32_t, const uint8_t*, size_t, diagnostics::TraceSource = diagnostics::TRACE_OTHER);
        bool updateRegisterBits(AmplifierState&, uint32_t, uint32_t, uint32_t, diagnostics::TraceSource = diagnostics::TRACE_OTHER);
        bool pollRegisterBit(AmplifierState&, uint32_t, uint32_t, uint32_t, uint32_t, diagnostics::TraceSource = diagnostics::TRACE_OTHER);
        /* Unless noted otherwise, the functions below return *true* on success and *false* if a transfer or a check failed */

        bool configureCS35L41Interrupt(AmplifierState& amp, bool enabled);
        /* Loads the firmware and starts the DSP. The result is kept in *dspAlive*, *firmwareValidated* and *dspMode*. */
        void initializeFirmware(AmplifierState& amp);
        bool uploadProgram(AmplifierState& amp, FirmwareImage& image);
        bool resolveFirmwareControls(AmplifierState& amp, FirmwareImage& image);
        bool uploadCoefficients(AmplifierState& amp, FirmwareImage& image);
        bool applyCalibration(AmplifierState& amp, const FirmwareImage* image);
        /* Reads and publishes the protection faults. @return *true* without a fault, *false* with a fault or a failed read */
        bool checkProtectionStatus(AmplifierState& amp);
        /* Mutes the amplifier and powers it down. Blocks until the end and is used where no timer may be pending. */
        bool stopPlayback(AmplifierState& amp);
        /* Starts or continues the same sequence without blocking. @return *true* once the amplifier is verified as idle */
        bool stopRuntimePlayback(AmplifierState& amp);
        /* Updates the state of the supply that this amplifier shares with another one
         * @active *true* once this amplifier has closed the switch or starts to draw from the supply, *false* before it
         * opens the switch or once it is powered down
         */
        void updateSharedSupply(const AmplifierState& amp, bool active);
        bool validateCS35L41Playback(AmplifierState& amp, const core::PlaybackContext& context);
        IOReturn commitCS35L41Playback(AmplifierState& amp);
        void monitorCS35L41(AmplifierState& amp, const core::PlaybackContext& context);
        void probeAmplifier(AmplifierState& amp);
        void captureCS35L41FailureSnapshot(AmplifierState& amp, diagnostics::DiagnosticFailure failure);
        bool sendMailboxCommand(AmplifierState& amp, UInt32 command, UInt32 expectedStatus);
        bool initializeCS35L41Device(AmplifierState& amp);
        uint32_t calculateRegistersCRC32(AmplifierState& amp);
        void publishRegisterChecksum(AmplifierState& amp, const char* step, uint32_t checksum);
        void publishConfigurationEvidence(AmplifierState& amp, const char* block, uint64_t startTime);
        void dumpAllRegisters(AmplifierState& amp);
        bool unlockTestKey(AmplifierState& amp);
        bool lockTestKey(AmplifierState& amp);
        bool initializeHardwareErrata(AmplifierState& amp);
        bool applyErrataPatch(AmplifierState& amp);
        bool unpackOTP(AmplifierState& amp);
        void snapshotRegisters(AmplifierState& amp, UInt32* snapshot);
        void compareRegisterSnapshots(AmplifierState& amp, const UInt32* oldSnapshot, const UInt32* newSnapshot);
        bool applyPLL(AmplifierState& amp);
        bool applyASP(AmplifierState& amp);
        bool applyGPIO(AmplifierState& amp);
        bool stopDSP(AmplifierState& amp);
        void discoverFirmware(AmplifierState& amp);
        /* These functions return a subsystem ID with the vendor in the upper 16 bits, or 0 if it is not known.
         * The first one reads the HDA controller, the second one its codec. *resolveSubsystemId* decides which ID
         * selects the firmware: the boot argument, then the board data, then the codec, then the controller.
         */
        uint32_t readHostSubsystemId(AmplifierState& amp);
        uint32_t readCodecSubsystemId();
        uint32_t resolveSubsystemId(AmplifierState& amp);
        void reportMissingFirmware(AmplifierState& amp, uint32_t ssid, uint32_t speakerId);
        void selectFirmware(AmplifierState& amp, const FirmwareResource& resource, bool isRight);
        bool bringUpDSP(AmplifierState& amp);
        bool verifyDSPAlive(AmplifierState& amp);
        bool parseDSPAlgorithms(AmplifierState& amp, FirmwareImage& outImage);
        bool configureHardware(AmplifierState& amp);
        void logASPSnapshot(AmplifierState& amp);
        void logDSPBootReport(AmplifierState& amp);
        void snapshotDiagnostics(AmplifierState& amp, const char* stage);
        void logPowerSnapshot(AmplifierState& amp);
        bool powerUpAmplifier(AmplifierState& amp);
        bool verifyIdleConfiguration(AmplifierState& amp);
    };
}
