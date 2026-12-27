// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Core/AmplifierGroup.hpp"
#include "Runtime/AmplifierDriverRegistry.hpp"
namespace cirrus::platform {
    /* Owns the amplifier drivers of one codec and runs them as a group
     *
     * Drivers are picked by the registry from the board and firmware bindings. The
     * register ports, board and firmware passed in must outlive the binding. The
     * owner serializes every call, stops all callers before destruction and powers
     * the bus controller up before *resume*.
     */
    class AmplifierManager {
      public:
        static constexpr size_t kCapacity = core::AmplifierGroup::kCapacity;
        /* Why the last *bind* failed
         * @reason Failure code published in the I/O Registry, "NONE" if there was none
         * @index Index of the rejected amplifier context
         * @result IOReturn code returned by *bind*
         */
        struct BindFailure {
            const char* reason{"NONE"};
            size_t index{0};
            IOReturn result{kIOReturnSuccess};
        };
        const BindFailure& bindFailure() const { return mBindFailure; }
        /* @resumePlaybackAutomatically *true* to restart playback on *resume* if it was running at *suspend* */
        explicit AmplifierManager(bool resumePlaybackAutomatically = true) : mResumeAutomatically(resumePlaybackAutomatically) {}
        ~AmplifierManager() { unbind(); }
        AmplifierManager(const AmplifierManager&) = delete;
        AmplifierManager& operator=(const AmplifierManager&) = delete;
        bool bound() const { return mGroup != nullptr; }
        size_t count() const { return mCount; }
        core::AmplifierStage stage() const { return mGroup ? mGroup->stage() : core::AmplifierStage::Detached; }
        /* @return Lifecycle status of amplifier *i*, *nullptr* if the index is out of range */
        const core::AmplifierLifecycleStatus* status(size_t i) const {
            if (i >= mCount) {
                return nullptr;
            }
            return &mSlots[i].lifecycle->status();
        }
        core::AmplifierReport report(size_t i) const { return i < mCount ? mSlots[i].hooks->report() : core::AmplifierReport{}; }
        /* Restarts a bring-up that is waiting for a resource such as a firmware file
         * @nowMs Current uptime in milliseconds, used by the drivers to space their retries
         *
         * @return *kIOReturnSuccess* once every amplifier is ready, *kIOReturnNotReady* if the group is not
         *         waiting or a driver still waits, an error code if a driver gave up
         */
        IOReturn retryBringUp(uint64_t nowMs) {
            if (!mGroup || stage() != core::AmplifierStage::Waiting) {
                return kIOReturnNotReady;
            }
            bool waiting = false;
            for (size_t i = 0; i < mCount; ++i) {
                if (mSlots[i].lifecycle->status().stage == core::AmplifierStage::Waiting) {
                    IOReturn ret = mSlots[i].hooks->prepareBringUpRetry(nowMs);
                    if (ret == kIOReturnNotReady) {
                        waiting = true;
                    } else if (ret != kIOReturnSuccess) {
                        return mGroup->failRuntime(mSlots[i].lifecycle->reportRuntimeFailure(ret));
                    }
                }
            }
            if (waiting) {
                return kIOReturnNotReady;
            }
            IOReturn ret = mGroup->detach();
            return ret == kIOReturnSuccess ? mGroup->bringUp() : ret;
        }
        /* @return Definition that created amplifier *i*, *nullptr* if the index is out of range */
        const AmplifierDriverRegistration* registration(size_t i) const { return i < mCount ? mSlots[i].definition : nullptr; }
        /* Creates one driver for each amplifier of the board
         * @registry Registry with the supported silicon drivers
         * @contexts One context for each board binding, in any order
         * @count Number of contexts, at most *kCapacity*
         *
         * All contexts must share the same board object and use distinct bindings,
         * endpoints and register ports. No register is accessed here. Call *unbind*
         * before binding again.
         *
         * @return *kIOReturnSuccess* on success, otherwise an error code explained by *bindFailure*
         */
        IOReturn bind(const AmplifierDriverRegistry& registry, const AmplifierDriverContext* contexts, size_t count) {
            if (!contexts) {
                return rejectBind("NULL_CONTEXTS", kIOReturnBadArgument);
            }
            return bindContexts(registry, count, [&](size_t i) -> const AmplifierDriverContext& { return contexts[i]; });
        }
        IOReturn bind(const AmplifierDriverRegistry& registry, const AmplifierDriverContext* const* contexts, size_t count) {
            if (!contexts || count > kCapacity) {
                return rejectBind("INVALID_CONTEXT_ARRAY", kIOReturnBadArgument);
            }
            for (size_t i = 0; i < count; ++i) {
                if (!contexts[i]) {
                    return rejectBind("NULL_MEMBER_CONTEXT", kIOReturnBadArgument, i);
                }
            }
            return bindContexts(registry, count, [&](size_t i) -> const AmplifierDriverContext& { return *contexts[i]; });
        }
        /* Runs the periodic work of amplifier *i*
         * @context Current playback state from the HDA side
         *
         * A failure moves the whole group to the faulted stage.
         *
         * @return *kIOReturnSuccess* on success, *kIOReturnNotReady* if the group is not up, an error code otherwise
         */
        IOReturn runtimeTick(size_t i, const core::PlaybackContext& context) {
            if (i >= mCount) {
                return kIOReturnBadArgument;
            }
            if (stage() != core::AmplifierStage::Ready && stage() != core::AmplifierStage::Playing) {
                return kIOReturnNotReady;
            }
            auto& slot = mSlots[i];
            IOReturn result = slot.hooks->runtimeTick(context);
            if (result == kIOReturnSuccess && !slot.hooks->managesPlaybackTransitions() && !context.hasAudio &&
                slot.lifecycle->status().stage == core::AmplifierStage::Playing) {
                result = slot.lifecycle->stopPlayback();
            }
            return result == kIOReturnSuccess ? result : mGroup->failRuntime(slot.lifecycle->reportRuntimeFailure(result));
        }
        bool playbackNeedsPreparation(size_t i) const { return i < mCount && mSlots[i].hooks->playbackNeedsPreparation(); }
        bool playbackPrepared(size_t i) const { return i < mCount && mSlots[i].hooks->playbackPrepared(); }
        bool playbackPending(size_t i) const { return i < mCount && mSlots[i].hooks->playbackPending(); }
        bool playbackFaulted(size_t i) const { return i < mCount && mSlots[i].hooks->playbackFaulted(); }
        bool validatePlayback(size_t i, const core::PlaybackContext& context) {
            return i < mCount && mSlots[i].hooks->validatePlayback(context);
        }
        /* Stops playback of amplifier *i*, or abandons a start that is still in progress
         *
         * A failure moves the whole group to the faulted stage.
         *
         * @return *kIOReturnSuccess* on success, *kIOReturnNotReady* if the amplifier is not up, an error code otherwise
         */
        IOReturn cancelPlayback(size_t i) {
            if (i >= mCount) {
                return kIOReturnBadArgument;
            }
            auto& slot = mSlots[i];
            auto current = slot.lifecycle->status().stage;
            if (current != core::AmplifierStage::Ready && current != core::AmplifierStage::Playing) {
                return kIOReturnNotReady;
            }
            IOReturn result = slot.hooks->managesPlaybackTransitions() ? slot.hooks->cancelPlayback() : slot.lifecycle->stopPlayback();
            return result == kIOReturnSuccess ? result : mGroup->failRuntime(slot.lifecycle->reportRuntimeFailure(result));
        }
        void captureDiagnostics(size_t i) {
            if (i < mCount) {
                mSlots[i].hooks->captureDiagnostics();
            }
        }
        IOReturn configureInterrupt(size_t i, bool enabled) {
            return i < mCount ? mSlots[i].hooks->configureInterrupt(enabled) : kIOReturnBadArgument;
        }
        IOReturn handleInterrupt(size_t i) { return i < mCount ? mSlots[i].hooks->handleInterrupt() : kIOReturnBadArgument; }
        /* Updates the group stage from drivers that manage their own playback transitions */
        void refreshPlaybackState() {
            if (mGroup) {
                mGroup->refreshPlaybackState();
            }
        }
        IOReturn bringUp() { return mGroup ? mGroup->bringUp() : kIOReturnNotReady; }
        /* @return *true* if an amplifier is prepared while another one plays. They only start together, so playback has to begin again. */
        bool playbackSplit() const {
            bool waiting = false;
            for (size_t i = 0; i < mCount; ++i) {
                waiting |= mSlots[i].lifecycle->status().stage == core::AmplifierStage::Ready && mSlots[i].hooks->playbackPrepared();
            }
            return waiting && stage() == core::AmplifierStage::Playing;
        }
        IOReturn startPlayback() { return mGroup ? mGroup->startPlayback() : kIOReturnNotReady; }
        IOReturn stopPlayback() { return mGroup ? mGroup->stopPlayback() : kIOReturnNotReady; }
        IOReturn suspend() { return mGroup ? mGroup->suspend() : kIOReturnNotReady; }
        IOReturn resume() { return mGroup ? mGroup->resume() : kIOReturnNotReady; }
        /* Resets the software state after the amplifiers lost power or were reset
         *
         * Call it only when the power loss is confirmed. It must not be used to hide a
         * failed shutdown while the hardware may still be powered.
         */
        void powerLost() {
            if (mGroup) {
                mGroup->powerLost();
            }
        }
        /* Shuts the amplifiers down and destroys their drivers
         *
         * The drivers are destroyed even if the shutdown fails. Their final state
         * stays available through *releasedStatus*.
         *
         * @return Result of the shutdown, or the previous result if nothing is bound
         */
        IOReturn unbind() {
            if (!mGroup) {
                return mReleaseResult;
            }
            mReleaseResult = mGroup->detach();
            for (size_t i = 0; i < mCount; ++i) {
                mReleased[i] = mSlots[i].lifecycle->status();
            }
            mReleasedCount = mCount;
            releaseSlots();
            return mReleaseResult;
        }
        /* @return Status of amplifier *i* at the last *unbind*, *nullptr* if the index is out of range */
        const core::AmplifierLifecycleStatus* releasedStatus(size_t i) const { return i < mReleasedCount ? &mReleased[i] : nullptr; }

      private:
        template <class ContextAt> IOReturn bindContexts(const AmplifierDriverRegistry& registry, size_t count, ContextAt contextAt) {
            mBindFailure = {};
            if (bound() || !count || count > kCapacity) {
                return rejectBind("INVALID_RUNTIME_STATE_OR_COUNT", kIOReturnBadArgument);
            }
            const auto& board = contextAt(0).board;
            if (board.count != count || !board.permits(contextAt(0).actualBoard)) {
                return rejectBind("BOARD_IDENTITY_OR_COUNT_REJECTED", kIOReturnNotPermitted);
            }
            // Validate the complete topology before calling any factory. Contexts
            // may arrive in any order but cover each manifest binding exactly once.
            for (size_t i = 0; i < count; ++i) {
                const auto& c = contextAt(i);
                if (&c.board != &board || !board.permits(c.actualBoard) || c.bindingIndex >= count ||
                    !c.endpoint.sameDevice(board.amplifiers[c.bindingIndex].endpoint)) {
                    return rejectBind("MEMBER_BOARD_OR_ENDPOINT_MISMATCH", kIOReturnNotPermitted, i);
                }
                for (size_t j = 0; j < i; ++j) {
                    if (c.bindingIndex == contextAt(j).bindingIndex || &c.io == &contextAt(j).io ||
                        c.endpoint.sameDevice(contextAt(j).endpoint)) {
                        return rejectBind("DUPLICATE_BINDING_ENDPOINT_OR_PORT", kIOReturnBadArgument, i);
                    }
                }
            }
            mGroup = new core::AmplifierGroup;
            if (!mGroup) {
                return rejectBind("GROUP_ALLOCATION_FAILED", kIOReturnNoMemory);
            }
            core::AmplifierLifecycle* members[kCapacity]{};
            for (size_t i = 0; i < count; ++i) {
                auto& slot = mSlots[i];
                // Own partial slot state from this point onward.
                ++mCount;
                slot.context = new AmplifierDriverContext(contextAt(i));
                if (!slot.context) {
                    releaseSlots();
                    return rejectBind("CONTEXT_ALLOCATION_FAILED", kIOReturnNoMemory, i);
                }
                slot.context->supply = &mSupply;
                slot.hooks = registry.create(*slot.context, slot.definition);
                if (!slot.hooks) {
                    releaseSlots();
                    return rejectBind("DRIVER_FIRMWARE_OR_FACTORY_REJECTED", kIOReturnNotPermitted, i);
                }
                slot.lifecycle = new core::AmplifierLifecycle(*slot.hooks);
                if (!slot.lifecycle) {
                    releaseSlots();
                    return rejectBind("LIFECYCLE_ALLOCATION_FAILED", kIOReturnNoMemory, i);
                }
                members[i] = slot.lifecycle;
            }
            if (!mGroup->configure(members, count, mResumeAutomatically)) {
                releaseSlots();
                return rejectBind("GROUP_CONFIGURATION_FAILED", kIOReturnBadArgument);
            }
            return kIOReturnSuccess;
        }
        /* Frees every slot in reverse order without touching the hardware
         *
         * Also used when binding fails halfway, so a slot may be only partly filled.
         */
        void releaseSlots() {
            delete mGroup;
            mGroup = nullptr;
            for (size_t i = mCount; i > 0; --i) {
                auto& slot = mSlots[i - 1];
                delete slot.lifecycle;
                if (slot.hooks) {
                    slot.definition->destroy(slot.hooks);
                }
                delete slot.context;
                slot = {};
            }
            mCount = 0;
            mSupply = {};
        }
        IOReturn rejectBind(const char* reason, IOReturn result, size_t index = 0) {
            mBindFailure = {reason, index, result};
            return result;
        }
        BindFailure mBindFailure{};
        struct Slot {
            AmplifierDriverContext* context{nullptr};
            const AmplifierDriverRegistration* definition{nullptr};
            core::AmplifierLifecycleHooks* hooks{nullptr};
            core::AmplifierLifecycle* lifecycle{nullptr};
        };
        core::AmplifierGroup* mGroup{nullptr};
        Slot mSlots[kCapacity]{};
        core::SharedSupply mSupply{};
        size_t mCount{0}, mReleasedCount{0};
        core::AmplifierLifecycleStatus mReleased[kCapacity]{};
        bool mResumeAutomatically{true};
        IOReturn mReleaseResult{kIOReturnSuccess};
    };
}
