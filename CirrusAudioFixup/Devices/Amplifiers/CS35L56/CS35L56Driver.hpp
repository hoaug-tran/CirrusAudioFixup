// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Devices/Amplifiers/CS35L56/InstanceState.hpp"
#include "Devices/Amplifiers/CS35L56/Resources/ResourceSchema.hpp"
#include "Runtime/AmplifierDriverRegistry.hpp"
#include "Runtime/AmplifierHost.hpp"
struct FirmwareImage;
struct MappedImage;

namespace cirrus::devices::amplifiers::cs35l56 {

    // Lifecycle of one CS35L56. The context and everything it refers to must outlive the driver,
    // and the owner serialises all calls. The hooks are described in AmplifierLifecycleHooks.
    class CS35L56Driver final : public core::AmplifierLifecycleHooks {
      public:
        explicit CS35L56Driver(const platform::AmplifierDriverContext& context) : mContext(context), mHost(*context.host) {}
        ~CS35L56Driver() override = default;
        /* Publishes the identity registers. Does not write to the amplifier. */
        void inspect();
        IOReturn identify() override;
        IOReturn authorizeBoard() override;
        IOReturn initialize() override;
        IOReturn loadFirmware() override;
        IOReturn verifyReady() override;
        IOReturn startPlayback() override;
        IOReturn stopPlayback() override;
        IOReturn cancelPlayback() override {
            mAmplifier.routePrepared = false;
            return mAmplifier.playbackActive ? stopPlayback() : kIOReturnSuccess;
        }
        IOReturn safeShutdown() override;
        void powerLost() override;
        IOReturn runtimeTick(const core::PlaybackContext&) override;
        bool validatePlayback(const core::PlaybackContext&) override;
        bool managesPlaybackTransitions() const override { return true; }
        bool playbackStartCancelled() const override { return mAmplifier.playbackStartCancelled && !mAmplifier.faulted; }
        bool playbackPrepared() const override { return mAmplifier.routePrepared && !mAmplifier.faulted; }
        bool playbackFaulted() const override { return mAmplifier.faulted; }
        core::ObservedPlayback observedPlayback() const override {
            return mAmplifier.playbackActive ? core::ObservedPlayback::Active : core::ObservedPlayback::Idle;
        }
        core::BringUpDisposition disposition() const override { return mAmplifier.bringUpDisposition; }
        core::AmplifierReport report() const override;

      private:
        const platform::AmplifierDriverContext& mContext;
        platform::AmplifierHost& mHost;
        InstanceState mAmplifier{};
        const FirmwareResource* mResource{nullptr};
        uint32_t mRequiredFirmwareVersion{0};
        void probeAmplifier();
        const platform::AmplifierBinding& binding() const { return mContext.board.amplifiers[mContext.bindingIndex]; }
        bool writable() const;

        /* Halts bring-up when the boot argument selects this phase. @return *true* if halted, *false* otherwise */
        bool stopAt(const char* phase);

        /* Marks the amplifier as faulted and records the failure
         * @result Error code; success and the unspecified error are replaced by *kIOReturnNotReady*
         *
         * @return The recorded error, never *kIOReturnSuccess*
         */
        IOReturn fail(IOReturn result, diagnostics::DiagnosticFailure, uint32_t reg = 0, uint32_t expected = 0, uint32_t actual = 0);
        /* Same as *fail* with the error of the last transfer */
        IOReturn transferFailure(diagnostics::DiagnosticFailure, uint32_t reg = 0);

        /* Publishes the property Cirrus_CS35L56_<endpoint>_<suffix> */
        void publish(const char* suffix, const char* value);
        void publish(const char* suffix, uint32_t value);
        void publishState(const char* value) { publish("State", value); }

        /* Reads the short circuit and temperature faults. @return *kIOReturnSuccess* if neither is set, an error otherwise */
        IOReturn checkProtectionStatus();

        /* Checks the running firmware against the supported versions and the selected resource */
        bool firmwareVersionAccepted() const;

        /* Stops the DSP and downloads the firmware file */
        IOReturn uploadProgram(FirmwareImage& image, MappedImage& mapped);
        /* Downloads the coefficients of this channel */
        IOReturn uploadCoefficients(FirmwareImage& image, MappedImage& mapped);
        /* Writes the audio interface setup with the output muted */
        IOReturn configureInterface();

        /* Writes the EFI calibration record of this amplifier
         *
         * @return *true* if a record was written and read back. *false* without a fault means that
         * no usable record exists; playback stays disabled in that case.
         */
        bool applyCalibration(FirmwareImage& image);
        static void delayUs(uint32_t us);
    };
}
