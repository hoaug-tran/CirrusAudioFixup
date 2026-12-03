// IOAudioFamily observations delivered to the amplifier workloop.
// See LICENSE for distribution terms.
#pragma once

#include "Platform/HDA/AudioRoutePolicy.hpp"
#include <IOKit/IOEventSource.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>

// Hooks never acquire the amplifier workloop gate. This event source owns a
// short mailbox lock; the workloop consumes the latest state, so a rapid series
// of jack changes cannot leave a queue of obsolete power-up requests.
// IOKit metaclass linking requires this concrete class in the global namespace.

class CirrusAudioEventSource : public IOEventSource {
    OSDeclareDefaultStructors(CirrusAudioEventSource)

  public:
    using AudioEventState = cirrus::platform::hda::AudioEventState;
    using Handler = void (*)(OSObject*, const AudioEventState&);
    static CirrusAudioEventSource* create(OSObject* owner, IOService* controller, Handler handler, bool allowAlternateHost = false);
    static bool hooksReady();
    bool attach();
    void refreshRoute();
    void detach();
    bool checkForWork() override;
    void free() override;
    void observe(IOService* sender, bool route, uint32_t value, bool seed = false);
    AudioEventState snapshot();
    bool unchanged(uint32_t generation);

  private:
    IOService* mController{nullptr};
    IOLock* mMailboxLock{nullptr};
    Handler mHandler{nullptr};
    AudioEventState mState{};
    bool mPending{false};
    bool mAttached{false};
    bool mAllowAlternateHost{false};
    bool mLiveHookObserved{false};
    bool mDedicatedEngine{false};
    uint8_t mSpeakerPromoteTick{0};
    // The selected engine and optional selector are retained for this source's
    // lifetime so HDMI, input and unrelated output engines cannot control it.
    IORegistryEntry* mEngine{nullptr};
    IORegistryEntry* mSelector{nullptr};
    void resetBindingLocked(bool ambiguous, IORegistryEntry*& staleEngine, IORegistryEntry*& staleSelector);
    void syncBoundEngineFromRegistry();
};

namespace cirrus::platform::hda {
    using AudioEventSource = ::CirrusAudioEventSource;
}
