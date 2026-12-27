// SPDX-License-Identifier: GPL-2.0-only
#pragma once
// Bring-up, playback and power sequence of one amplifier.
// The owner calls everything from one workloop that may sleep.

#include <IOKit/IOLib.h>
#include <stdint.h>
namespace cirrus::core {

    /* Position in the lifecycle
     *
     * Identify to Shutdown name the step that is running. Suspended is a completed shutdown for
     * system sleep. Waiting and DebugHalted are bring-ups that paused without a failure. Faulted
     * is final until the amplifier has lost power or the driver is reloaded.
     */
    enum class AmplifierStage {
        Detached,
        Identify,
        Authorize,
        Initialize,
        Firmware,
        Verify,
        Ready,
        Start,
        Playing,
        Stop,
        Shutdown,
        Suspended,
        Faulted,
        Waiting,
        DebugHalted
    };
    // Answer of a successful bring-up step: go on, retry later, or stop for debugging.
    enum class BringUpDisposition { Continue, Wait, DebugHalt };
    /* Audio route and HDA stream at one point in time
     *
     * *generation* changes whenever the route changes, so a driver can detect that its checks are
     * out of date. *nowMs* is the uptime in milliseconds.
     */
    struct PlaybackContext {
        bool hasAudio{false}, eventRoute{false}, routePermitsPlayback{false}, streamActive{false};
        uint32_t generation{0};
        uint8_t streamTag{0};
        uint16_t streamFormat{0};
        uint64_t nowMs{0};
    };
    // Unmanaged: the driver does not track the playback state itself.
    enum class ObservedPlayback { Unmanaged, Idle, Active };
    /* Summary for the published driver status
     *
     * *managed* is false for a driver that reports nothing. The verdicts are static strings or null.
     */
    struct AmplifierReport {
        bool managed{false}, initialized{false}, faulted{false}, waiting{false}, present{true};
        const char* readyVerdict{nullptr};
        const char* waitingVerdict{nullptr};
    };

    /* Operations that every amplifier driver implements
     *
     * Hooks return *kIOReturnSuccess* or an error. Bring-up calls identify, authorizeBoard,
     * initialize, loadFirmware and verifyReady in this order and stops at the first error.
     */
    class AmplifierLifecycleHooks {
      public:
        virtual ~AmplifierLifecycleHooks() = default;
        virtual AmplifierReport report() const { return {}; }

        /* Checks whether a bring-up that returned Wait can be repeated. Must not reset the hardware.
         * @nowMs Uptime in milliseconds
         *
         * @return *kIOReturnSuccess* to run the bring-up again, *kIOReturnNotReady* to keep waiting,
         * another error to give up
         */
        virtual IOReturn prepareBringUpRetry(uint64_t) { return kIOReturnNotReady; }

        /* @return *true* if runtimeTick prepares and ends playback itself, *false* if the runtime starts and stops it */
        virtual bool managesPlaybackTransitions() const { return false; }

        /* Periodic work: health checks and, for a driver that manages transitions, playback preparation
         *
         * An error stops all amplifiers of the board.
         */
        virtual IOReturn runtimeTick(const PlaybackContext&) { return kIOReturnSuccess; }
        virtual bool playbackNeedsPreparation() const { return observedPlayback() == ObservedPlayback::Idle; }

        /* @return *true* if startPlayback returned *kIOReturnNotReady* only because the route changed */
        virtual bool playbackStartCancelled() const { return false; }
        /* Playback starts once every amplifier reports prepared, none is pending and validatePlayback accepts the route */
        virtual bool playbackPrepared() const { return true; }
        virtual bool playbackPending() const { return false; }
        virtual bool playbackFaulted() const { return false; }
        virtual bool validatePlayback(const PlaybackContext&) { return true; }
        virtual IOReturn cancelPlayback() { return stopPlayback(); }
        virtual ObservedPlayback observedPlayback() const { return ObservedPlayback::Unmanaged; }
        virtual void captureDiagnostics() {}
        virtual IOReturn configureInterrupt(bool) { return kIOReturnUnsupported; }
        virtual IOReturn handleInterrupt() { return kIOReturnUnsupported; }

        /* Read after a successful initialize, loadFirmware or verifyReady */
        virtual BringUpDisposition disposition() const { return BringUpDisposition::Continue; }

        /* Reads the device ID and rejects unknown silicon. Must not write registers. */
        virtual IOReturn identify() = 0;
        /* Checks that board, wiring and firmware match. Must not write registers. */
        virtual IOReturn authorizeBoard() = 0;
        virtual IOReturn initialize() = 0;
        /* Loads the DSP firmware. A driver without a DSP returns *kIOReturnSuccess*. */
        virtual IOReturn loadFirmware() = 0;
        virtual IOReturn verifyReady() = 0;
        /* Checks the route again and enables the output */
        virtual IOReturn startPlayback() = 0;
        virtual IOReturn stopPlayback() = 0;
        /* Silences and powers down the amplifier. Called after a failed or partial bring-up as well. */
        virtual IOReturn safeShutdown() = 0;
        /* Clears the driver state after the amplifier has lost power. Must not access the bus. */
        virtual void powerLost() {}
    };

    /* Speaker supply of two amplifiers that only one of them can switch
     *
     * The switch may open or close only while the other amplifier is powered down.
     *
     * @enabled *true* while the other amplifier may draw from the supply. Cleared before the switch opens.
     * @user    The other amplifier while it draws from the supply, *nullptr* otherwise
     */
    struct SharedSupply {
        bool enabled{false};
        AmplifierLifecycleHooks* user{nullptr};
    };

    // cleanupResult is the result of the shutdown that followed the latest failure.
    struct AmplifierLifecycleStatus {
        AmplifierStage stage{AmplifierStage::Detached};
        AmplifierStage firstFailureStage{AmplifierStage::Detached};
        IOReturn firstFailure{kIOReturnSuccess};
        IOReturn latestFailure{kIOReturnSuccess};
        IOReturn cleanupResult{kIOReturnSuccess};
        uint32_t failures{0};
    };

    /* Runs the hooks of one amplifier in the permitted order
     *
     * A call that does not fit the current stage returns *kIOReturnNotReady* and changes nothing,
     * except where noted. After a failed step the hardware is shut down and the stage is Faulted.
     */
    class AmplifierLifecycle {
      public:
        explicit AmplifierLifecycle(AmplifierLifecycleHooks& hooks) : mHooks(hooks) {}
        const AmplifierLifecycleStatus& status() const { return mStatus; }

        /* Runs all bring-up steps
         *
         * @return *kIOReturnSuccess* in stage Ready, *kIOReturnNotReady* in stage Waiting or
         * DebugHalted, or the error of the failed step
         */
        IOReturn bringUp() {
            if (mStatus.stage != AmplifierStage::Detached) {
                return kIOReturnNotReady;
            }
            IOReturn ret = step(AmplifierStage::Identify, &AmplifierLifecycleHooks::identify);
            if (ret != kIOReturnSuccess) {
                return ret;
            }
            ret = step(AmplifierStage::Authorize, &AmplifierLifecycleHooks::authorizeBoard);
            if (ret != kIOReturnSuccess) {
                return ret;
            }
            mHardwareTouched = true;
            ret = step(AmplifierStage::Initialize, &AmplifierLifecycleHooks::initialize);
            if (ret != kIOReturnSuccess) {
                return ret;
            }
            ret = step(AmplifierStage::Firmware, &AmplifierLifecycleHooks::loadFirmware);
            if (ret != kIOReturnSuccess) {
                return ret;
            }
            ret = step(AmplifierStage::Verify, &AmplifierLifecycleHooks::verifyReady);
            if (ret == kIOReturnSuccess) {
                mStatus.stage = AmplifierStage::Ready;
            }
            return ret;
        }
        IOReturn startPlayback() {
            if (mStatus.stage != AmplifierStage::Ready) {
                return kIOReturnNotReady;
            }
            IOReturn ret = step(AmplifierStage::Start, &AmplifierLifecycleHooks::startPlayback);
            if (ret == kIOReturnSuccess) {
                mStatus.stage = AmplifierStage::Playing;
            }
            return ret;
        }
        IOReturn stopPlayback() {
            if (mStatus.stage == AmplifierStage::Ready) {
                return kIOReturnSuccess;
            }
            if (mStatus.stage != AmplifierStage::Playing) {
                return kIOReturnNotReady;
            }
            IOReturn ret = step(AmplifierStage::Stop, &AmplifierLifecycleHooks::stopPlayback);
            if (ret == kIOReturnSuccess) {
                mStatus.stage = AmplifierStage::Ready;
            }
            return ret;
        }

        /* Stops playback and shuts the hardware down for sleep. *resume* restores playback if it was active. */
        IOReturn suspend() {
            if (mStatus.stage != AmplifierStage::Ready && mStatus.stage != AmplifierStage::Playing) {
                return kIOReturnNotReady;
            }
            mResumePlayback = mStatus.stage == AmplifierStage::Playing;
            IOReturn ret = stopPlayback();
            if (ret != kIOReturnSuccess) {
                return ret;
            }
            ret = step(AmplifierStage::Shutdown, &AmplifierLifecycleHooks::safeShutdown);
            if (ret == kIOReturnSuccess) {
                mHardwareTouched = false;
                mStatus.stage = AmplifierStage::Suspended;
            }
            return ret;
        }

        /* Runs the complete bring-up again after sleep. The bus must have power before this call. */
        IOReturn resume() {
            if (mStatus.stage != AmplifierStage::Suspended) {
                return kIOReturnNotReady;
            }
            const bool shouldResumePlayback = mResumePlayback;
            mResumePlayback = false;
            mStatus.stage = AmplifierStage::Detached;
            IOReturn ret = bringUp();
            return ret == kIOReturnSuccess && shouldResumePlayback ? startPlayback() : ret;
        }

        /* Shuts the hardware down if it was touched and returns to Detached */
        IOReturn detach() {
            if (mStatus.stage == AmplifierStage::Faulted) {
                return kIOReturnNotReady;
            }
            if (mStatus.stage == AmplifierStage::Playing) {
                IOReturn ret = stopPlayback();
                if (ret != kIOReturnSuccess) {
                    return ret;
                }
            }
            if (mHardwareTouched) {
                IOReturn ret = step(AmplifierStage::Shutdown, &AmplifierLifecycleHooks::safeShutdown);
                if (ret != kIOReturnSuccess) {
                    return ret;
                }
            }
            mHardwareTouched = false;
            mResumePlayback = false;
            mStatus.stage = AmplifierStage::Detached;
            return kIOReturnSuccess;
        }

        /* Handles an error found outside of a step
         * @result Error code; success is ignored
         *
         * The hardware is shut down once. A stage that is already Faulted is not shut down again.
         *
         * @return *result*
         */
        IOReturn reportRuntimeFailure(IOReturn result) {
            if (result == kIOReturnSuccess || mStatus.stage == AmplifierStage::Faulted) {
                return result;
            }
            return fail(result, mStatus.stage);
        }

        /* Takes over the playback state of a driver that manages its own transitions */
        void refreshPlaybackState() {
            if (mStatus.stage != AmplifierStage::Ready && mStatus.stage != AmplifierStage::Playing) {
                return;
            }
            auto observed = mHooks.observedPlayback();
            if (observed == ObservedPlayback::Idle) {
                mStatus.stage = AmplifierStage::Ready;
            }
            if (observed == ObservedPlayback::Active) {
                mStatus.stage = AmplifierStage::Playing;
            }
        }

        /* Returns to Detached without bus access after the amplifier has lost power. The failure history is kept. */
        void powerLost() {
            mHardwareTouched = false;
            mResumePlayback = false;
            mHooks.powerLost();
            mStatus.stage = AmplifierStage::Detached;
        }

      private:
        using Operation = IOReturn (AmplifierLifecycleHooks::*)();
        IOReturn step(AmplifierStage stage, Operation operation) {
            mStatus.stage = stage;
            IOReturn ret = (mHooks.*operation)();
            if (ret == kIOReturnSuccess &&
                (stage == AmplifierStage::Initialize || stage == AmplifierStage::Firmware || stage == AmplifierStage::Verify)) {
                const auto disposition = mHooks.disposition();
                if (disposition != BringUpDisposition::Continue) {
                    mStatus.stage = disposition == BringUpDisposition::Wait ? AmplifierStage::Waiting : AmplifierStage::DebugHalted;
                    return kIOReturnNotReady;
                }
            }
            if (stage == AmplifierStage::Start && ret == kIOReturnNotReady && mHooks.playbackStartCancelled() &&
                !mHooks.playbackFaulted()) {
                mStatus.stage = AmplifierStage::Ready;
                return ret;
            }
            return ret == kIOReturnSuccess ? ret : fail(ret, stage);
        }
        IOReturn fail(IOReturn ret, AmplifierStage stage) {
            if (!mStatus.failures) {
                mStatus.firstFailure = ret;
                mStatus.firstFailureStage = stage;
            }
            mStatus.latestFailure = ret;
            ++mStatus.failures;
            if (mHardwareTouched && stage != AmplifierStage::Shutdown) {
                mStatus.cleanupResult = mHooks.safeShutdown();
                if (mStatus.cleanupResult == kIOReturnSuccess) {
                    mHardwareTouched = false;
                }
            } else if (stage == AmplifierStage::Shutdown) {
                mStatus.cleanupResult = ret;
            }
            mResumePlayback = false;
            mStatus.stage = AmplifierStage::Faulted;
            return ret;
        }
        AmplifierLifecycleHooks& mHooks;
        AmplifierLifecycleStatus mStatus{};
        bool mHardwareTouched{false}, mResumePlayback{false};
    };
}
