// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include "AmplifierLifecycle.hpp"
#include <stddef.h>
namespace cirrus::core {
    /* Runs the lifecycles of all amplifiers of a board together
     *
     * Members are started in order and stopped in reverse order. If one fails, the others are shut
     * down and the group stays in stage Faulted. The members are borrowed and must outlive the group.
     */
    class AmplifierGroup {
      public:
        static constexpr size_t kCapacity = 16;
        /* Sets the members. Can be done once.
         * @members                     Lifecycles in stage Detached
         * @count                       Number of members, 1 to *kCapacity*
         * @resumePlaybackAutomatically *true* to continue playback after sleep
         *
         * @return *true* on success, *false* for a second call, duplicate or unusable members
         */
        bool configure(AmplifierLifecycle* const* members, size_t count, bool resumePlaybackAutomatically = true) {
            if (mCount || !members || !count || count > kCapacity) {
                return false;
            }
            for (size_t i = 0; i < count; ++i) {
                if (!members[i] || members[i]->status().stage != AmplifierStage::Detached) {
                    return false;
                }
                for (size_t j = 0; j < i; ++j) {
                    if (members[i] == members[j]) {
                        return false;
                    }
                }
            }
            for (size_t i = 0; i < count; ++i) {
                mMembers[i] = members[i];
            }
            mCount = count;
            mResumeAutomatically = resumePlaybackAutomatically;
            return true;
        }
        AmplifierStage stage() const { return mStage; }
        IOReturn firstFailure() const { return mFirstFailure; }

        /* These functions return *kIOReturnSuccess*, *kIOReturnNotReady* if the stage does not permit
         * the call, or the first error of a member. */
        IOReturn bringUp() {
            if (!mCount || mStage != AmplifierStage::Detached) {
                return kIOReturnNotReady;
            }
            for (size_t i = 0; i < mCount; ++i) {
                IOReturn ret = mMembers[i]->bringUp();
                if (ret != kIOReturnSuccess) {
                    return deferred(i) ? ret : fail(ret, i);
                }
            }
            mStage = AmplifierStage::Ready;
            return kIOReturnSuccess;
        }
        IOReturn startPlayback() {
            if (mStage != AmplifierStage::Ready) {
                return kIOReturnNotReady;
            }
            for (size_t i = 0; i < mCount; ++i) {
                IOReturn ret = mMembers[i]->startPlayback();
                if (ret != kIOReturnSuccess) {
                    if (mMembers[i]->status().stage == AmplifierStage::Ready) {
                        IOReturn rollbackErr = kIOReturnSuccess;
                        for (size_t j = i; j > 0; --j) {
                            IOReturn stopErr = mMembers[j - 1]->stopPlayback();
                            if (rollbackErr == kIOReturnSuccess) {
                                rollbackErr = stopErr;
                            }
                        }
                        if (rollbackErr != kIOReturnSuccess) {
                            return fail(rollbackErr, mCount);
                        }
                        refreshPlaybackState();
                        return ret;
                    }
                    return fail(ret, mCount);
                }
            }
            mStage = AmplifierStage::Playing;
            return kIOReturnSuccess;
        }
        IOReturn stopPlayback() {
            if (mStage != AmplifierStage::Playing && mStage != AmplifierStage::Ready) {
                return kIOReturnNotReady;
            }
            IOReturn result = kIOReturnSuccess;
            for (size_t i = mCount; i > 0; --i) {
                IOReturn ret = mMembers[i - 1]->stopPlayback();
                if (result == kIOReturnSuccess) {
                    result = ret;
                }
            }
            if (result != kIOReturnSuccess) {
                return fail(result, mCount);
            }
            mStage = AmplifierStage::Ready;
            return kIOReturnSuccess;
        }
        IOReturn suspend() {
            if (mStage != AmplifierStage::Ready && mStage != AmplifierStage::Playing) {
                return kIOReturnNotReady;
            }
            mResumePlayback = mResumeAutomatically && mStage == AmplifierStage::Playing;
            IOReturn result = stopPlayback();
            if (result != kIOReturnSuccess) {
                return result;
            }
            for (size_t i = mCount; i > 0; --i) {
                IOReturn ret = mMembers[i - 1]->suspend();
                if (result == kIOReturnSuccess) {
                    result = ret;
                }
            }
            if (result != kIOReturnSuccess) {
                return fail(result, mCount);
            }
            mStage = AmplifierStage::Suspended;
            return kIOReturnSuccess;
        }
        IOReturn resume() {
            if (mStage != AmplifierStage::Suspended) {
                return kIOReturnNotReady;
            }
            const bool shouldResumePlayback = mResumePlayback;
            mResumePlayback = false;
            for (size_t i = 0; i < mCount; ++i) {
                IOReturn ret = mMembers[i]->resume();
                if (ret != kIOReturnSuccess) {
                    return deferred(i) ? ret : fail(ret, i);
                }
            }
            mStage = AmplifierStage::Ready;
            return shouldResumePlayback ? startPlayback() : kIOReturnSuccess;
        }

        /* Stops every member after a runtime error. @return *failure* */
        IOReturn failRuntime(IOReturn failure) { return fail(failure, mCount); }
        /* Sets the stage to Playing if any member plays, to Ready otherwise */
        void refreshPlaybackState() {
            if (mStage != AmplifierStage::Ready && mStage != AmplifierStage::Playing) {
                return;
            }
            bool active = false;
            for (size_t i = 0; i < mCount; ++i) {
                mMembers[i]->refreshPlaybackState();
                active |= mMembers[i]->status().stage == AmplifierStage::Playing;
            }
            mStage = active ? AmplifierStage::Playing : AmplifierStage::Ready;
        }
        IOReturn detach() {
            IOReturn result = kIOReturnSuccess;
            for (size_t i = mCount; i > 0; --i) {
                IOReturn ret = mMembers[i - 1]->detach();
                if (result == kIOReturnSuccess) {
                    result = ret;
                }
            }
            if (result != kIOReturnSuccess) {
                return fail(result, 0);
            }
            mResumePlayback = false;
            mStage = AmplifierStage::Detached;
            return kIOReturnSuccess;
        }
        /* Resets all members without bus access after the amplifiers have lost power */
        void powerLost() {
            for (size_t i = 0; i < mCount; ++i) {
                mMembers[i]->powerLost();
            }
            mResumePlayback = false;
            mStage = AmplifierStage::Detached;
        }

      private:
        /* Takes over the stage of a member that waits or was halted. @return *false* if it failed instead */
        bool deferred(size_t index) {
            const auto stage = mMembers[index]->status().stage;
            if (stage != AmplifierStage::Waiting && stage != AmplifierStage::DebugHalted) {
                return false;
            }
            // Members that are already prepared stay muted. The owner detaches all of them before a retry.
            mStage = stage;
            return true;
        }
        /* Detaches the first *rollbackCount* members and enters Faulted. @return *result* */
        IOReturn fail(IOReturn result, size_t rollbackCount) {
            if (mFirstFailure == kIOReturnSuccess) {
                mFirstFailure = result;
            }
            for (size_t i = rollbackCount; i > 0; --i) {
                auto* member = mMembers[i - 1];
                if (member->status().stage != AmplifierStage::Faulted) {
                    member->detach();
                }
            }
            mResumePlayback = false;
            mStage = AmplifierStage::Faulted;
            return result;
        }
        AmplifierLifecycle* mMembers[kCapacity]{};
        size_t mCount{0};
        AmplifierStage mStage{AmplifierStage::Detached};
        IOReturn mFirstFailure{kIOReturnSuccess};
        bool mResumePlayback{false}, mResumeAutomatically{true};
    };
}
