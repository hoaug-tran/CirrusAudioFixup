// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#if defined(KERNEL)
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>

/* Power management child of the PCI device of an SPI controller
 *
 * Its power request keeps the PCI device in D0. It also records the callbacks, to show
 * where a request got stuck. Call *cancelAndStop* before detaching and releasing it.
 */
class CirrusSPIPowerClient : public IOService {
    OSDeclareDefaultStructors(CirrusSPIPowerClient)

  public:
    enum class Milestone : unsigned { Initialized, Registered, Joined, Vote, Count };
    /* Last occurrence of an event
     * @uptimeUs Time since boot in microseconds
     * @ordinal Power state ordinal
     * @deviceId Registry entry ID of the device in the callback
     * @count Number of occurrences
     */
    struct Event {
        uint64_t uptimeUs{0};
        uint64_t threadId{0};
        uint64_t ordinal{0};
        uint64_t deviceId{0};
        uint32_t count{0};
        IOReturn result{kIOReturnSuccess};
    };
    struct Snapshot {
        // Registry entry ID of the PCI device.
        uint64_t parentId{0};
        uint64_t cancelledUs{0};
        Event milestones[static_cast<unsigned>(Milestone::Count)]{};
        Event setState{};
        Event completed{};
        bool cancelled{false};

        const Event& milestone(Milestone phase) const { return milestones[static_cast<unsigned>(phase)]; }
    };

    bool init(OSDictionary* properties = nullptr) override;
    void free() override;

    /* Records the PCI device. Call it before registering for power management. */
    void identifyParent(IOService* parent);
    /* Records a step of the owner
     * @result Result of the call, not of the power change it requested
     */
    void recordMilestone(Milestone phase, IOReturn result = kIOReturnSuccess, unsigned long ordinal = 0);
    Snapshot snapshot();
    /* Ignores later callbacks and leaves power management
     * @pmInitialized *true* if *PMinit* was called
     *
     * Waits for running callbacks, so no lock may be held.
     */
    void cancelAndStop(bool pmInitialized);

    IOReturn setPowerState(unsigned long ordinal, IOService* device) override;

  protected:
    void powerChangeDone(unsigned long previousState) override;

  private:
    IOLock* mEvidenceLock{nullptr};
    Snapshot mSnapshot{};
    static Event event(unsigned long ordinal, uint64_t deviceId, IOReturn result);
    static void update(Event& destination, const Event& value);
};
#endif
