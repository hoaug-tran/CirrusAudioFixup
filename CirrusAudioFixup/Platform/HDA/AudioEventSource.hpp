// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include "Platform/HDA/AudioRoutePolicy.hpp"
#include <IOKit/IOEventSource.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>

/* Delivers output route and engine changes of the HDA driver to the service workloop
 *
 * IOAudioFamily hooks call *observe* on arbitrary threads. They take only the
 * mailbox lock and never the workloop gate. The workloop receives the latest state,
 * so a burst of jack changes does not queue outdated states.
 *
 * The class is in the global namespace because the IOKit metaclass macros need it there.
 */
class CirrusAudioEventSource : public IOEventSource {
    OSDeclareDefaultStructors(CirrusAudioEventSource)

  public:
    using AudioEventState = cirrus::platform::hda::AudioEventState;
    using Handler = void (*)(OSObject*, const AudioEventState&);
    /* Creates the event source
     * @owner Object passed to *handler*
     * @controller PCI device of the HDA controller, retained
     * @handler Called on the workloop with the latest state
     * @allowAlternateHost *true* to accept drivers other than AppleHDA
     *
     * @return The event source, *nullptr* on failure
     */
    static CirrusAudioEventSource* create(OSObject* owner, IOService* controller, Handler handler, bool allowAlternateHost = false);
    /* @return *true* if both IOAudioFamily functions are hooked */
    static bool hooksReady();

    /* Starts receiving events and reads the initial route
     *
     * @return *true* on success, *false* if the hooks are missing and only AppleHDA
     *         is allowed, or if all listener slots are taken
     */
    bool attach();

    /* Looks for the output route in the registry
     *
     * Does nothing once the hooks report the route, except releasing an engine that
     * went away. For a driver that does not trigger the hooks this is the poll.
     */
    void refreshRoute();
    void detach();
    bool checkForWork() override;
    void free() override;
    /* Handles an event from a hook
     * @sender IOAudioControl for a route event, IOAudioEngine otherwise
     * @route *true* for an output selector change, *false* for an engine state change
     * @value New selector value or engine state
     * @seed *true* for a value read from the registry, which never replaces a known route
     */
    void observe(IOService* sender, bool route, uint32_t value, bool seed = false);
    AudioEventState snapshot();
    /* @return *true* if no change happened since the state with this generation number */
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
    // Bound engine and its output selector, both retained. Events of other engines are ignored.
    IORegistryEntry* mEngine{nullptr};
    IORegistryEntry* mSelector{nullptr};
    // Alternate drivers are searched for a new speaker engine on every tenth poll.
    static constexpr uint8_t kSpeakerScanInterval = 10;

    /* Forgets the bound engine. The caller holds the mailbox lock and releases both entries after dropping it. */
    void resetBindingLocked(bool ambiguous, IORegistryEntry*& staleEngine, IORegistryEntry*& staleSelector);
    void syncBoundEngineFromRegistry();
    /* Switches to the speaker engine if an alternate driver has published one since the last scan */
    void rescanSpeakerEngine();
};

namespace cirrus::platform::hda {
    using AudioEventSource = ::CirrusAudioEventSource;
}
