// SPDX-License-Identifier: GPL-2.0-only
#include "Transport/SPI/Intel/IntelLPSSSPIController.hpp"
#include "Core/RegisterBus.hpp"
#include "Support/Delay.hpp"
#include <kern/clock.h>
#include <mach/mach_time.h>
#if defined(KERNEL)
#include "Diagnostics/PropertyPublishing.hpp"
#include "Support/Logging.hpp"
#include "Transport/SPI/SPIPowerClient.hpp"
#include "Transport/SPI/SPIRegisterIO.hpp"
#endif

namespace cirrus::transport::intel {
    namespace {
        // PCI configuration space.
        constexpr uint8_t kPCIVendor = 0;
        constexpr uint8_t kPCIDevice = 2;
        constexpr uint16_t kMemorySpaceEnable = 1U << 1;
        constexpr uint16_t kUnavailable16 = 0xffff;

        // PMCSR register of the PCI power management capability.
        constexpr uint8_t kPMCSROffset = 4;
        constexpr uint16_t kPowerStateMask = 3;
        constexpr uint16_t kPowerStateD3Hot = 3;
        constexpr uint16_t kNoSoftReset = 1U << 3;
        // Writing 1 clears this bit.
        constexpr uint16_t kPMEStatus = 1U << 15;
        constexpr uint32_t kD3HotRecoveryMs = 10;

        constexpr uint64_t kPowerTimeoutMs = 30000;
        constexpr unsigned kPendingReportInterval = 100;

        enum PowerOrdinal : unsigned { kPowerOff, kPowerOn, kPowerStateCount };

        uint64_t uptimeNs() {
            uint64_t ns = 0;
            absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
            return ns;
        }

        // The power management capability has eight bytes and ends within the 256 bytes of configuration space.
        constexpr uint8_t kLastPowerCapability = 0xf8;
        bool hasPMCSR(uint8_t capability) { return capability && capability <= kLastPowerCapability; }

#if defined(KERNEL)
        constexpr unsigned kMaxBootEvents = 128;
        constexpr size_t kDumpBytes = 32;

        /* Writes up to *kDumpBytes* bytes as hexadecimal digits */
        void formatBytes(char (&text)[kDumpBytes * 2 + 1], const uint8_t* bytes, size_t count) {
            text[0] = '\0';
            for (size_t i = 0; bytes && i < count && i < kDumpBytes; ++i) {
                snprintf(text + i * 2, 3, "%02x", bytes[i]);
            }
        }

        // Read of register 0 (device ID) or 4 (revision) with the 10-byte frame of the Cirrus Logic amplifiers.
        constexpr size_t kIdentityFrameBytes = 2 * sizeof(uint32_t) + kCirrusSPIPaddingBytes;
        bool isIdentityRead(const uint8_t* tx, size_t length) {
            return tx && length == kIdentityFrameBytes && tx[0] == kCirrusSPIReadFlag && !tx[1] && !tx[2] && (tx[3] == 0 || tx[3] == 4) &&
                   !tx[4] && !tx[5];
        }
#endif
    }

    void IntelLPSSSPIController::traceStage(IOService* owner, const char* stage, IOReturn result) {
#if defined(KERNEL)
        if (gCirrusDebug) {
            if (owner) {
                owner->setProperty("Cirrus_Intel_SPI_Stage", stage);
                diagnostics::publishNumber(*owner, "Cirrus_Intel_SPI_Stage_Return", result);
                auto* count = OSDynamicCast(OSNumber, owner->getProperty("Cirrus_SPI_Boot_Event_Count"));
                const unsigned index = count ? count->unsigned32BitValue() : 0;
                if (index < kMaxBootEvents) {
                    char key[80]{}, value[192]{};
                    snprintf(key, sizeof(key), "Cirrus_SPI_Boot_Event_%03u", index);
                    snprintf(value, sizeof(value), "uptime_us=%llu stage=%s ret=0x%08x",
                             static_cast<unsigned long long>(uptimeNs() / support::kNanosecondsPerMicrosecond), stage, uint32_t(result));
                    owner->setProperty(key, value);
                    diagnostics::publishNumber(*owner, "Cirrus_SPI_Boot_Event_Count", index + 1);
                } else {
                    owner->setProperty("Cirrus_SPI_Boot_Event_Status", "PARTIAL_LIMIT");
                }
                if (result != kIOReturnSuccess && !owner->getProperty("Cirrus_SPI_First_Controller_Error")) {
                    owner->setProperty("Cirrus_SPI_First_Controller_Error", stage);
                    diagnostics::publishNumber(*owner, "Cirrus_SPI_First_Controller_Return", result);
                }
            }
            CIRRUS_LOG("BOOT_FLOW Intel_SPI owner=%llu %s ret=0x%08X",
                       static_cast<unsigned long long>(owner ? owner->getRegistryEntryID() : 0), stage, uint32_t(result));
        }
#else
        (void)owner;
        (void)stage;
        (void)result;
#endif
    }

    uint32_t IntelLPSSSPIController::MMIOWindow::read32(uint32_t offset) {
#if defined(KERNEL)
        if (initializing && capture) {
            CIRRUS_LOG("BOOT_FLOW SPI_MMIO_READ_BEGIN offset=0x%03x", offset);
        }
#endif
        uint32_t value = *reinterpret_cast<volatile uint32_t*>(base + offset);
        OSSynchronizeIO();
        record(offset, value, false);
#if defined(KERNEL)
        if (initializing && capture) {
            CIRRUS_LOG("BOOT_FLOW SPI_MMIO_READ_END offset=0x%03x value=0x%08x", offset, value);
        }
#endif
        return value;
    }

    void IntelLPSSSPIController::MMIOWindow::write32(uint32_t offset, uint32_t value) {
#if defined(KERNEL)
        if (initializing && capture) {
            CIRRUS_LOG("BOOT_FLOW SPI_MMIO_WRITE_BEGIN offset=0x%03x value=0x%08x", offset, value);
        }
#endif
        *reinterpret_cast<volatile uint32_t*>(base + offset) = value;
        OSSynchronizeIO();
        record(offset, value, true);
#if defined(KERNEL)
        if (initializing && capture) {
            CIRRUS_LOG("BOOT_FLOW SPI_MMIO_WRITE_END offset=0x%03x", offset);
        }
#endif
    }

    void IntelLPSSSPIController::MMIOWindow::publish() const {
#if defined(KERNEL)
        if (!capture || !owner) {
            return;
        }
        const uint32_t count = accessCount < kMaxAccesses ? uint32_t(accessCount) : kMaxAccesses;
        owner->setProperty("Cirrus_SPI_MMIO_Total", accessCount, 64);
        diagnostics::publishNumber(*owner, "Cirrus_SPI_MMIO_Retained", count);
        owner->setProperty("Cirrus_SPI_MMIO_Status", accessCount > kMaxAccesses ? "LAST_64" : "COMPLETE");
        owner->setProperty("Cirrus_SPI_Engine_Last_Phase", lastPhase);
        if (firstFailedPhase) {
            owner->setProperty("Cirrus_SPI_Engine_First_Error", firstFailedPhase);
            diagnostics::publishNumber(*owner, "Cirrus_SPI_Engine_First_Return", firstPhaseReturn);
        }
        for (uint32_t i = 0; i < count; ++i) {
            const uint64_t sequence = accessCount - count + i;
            const auto& entry = accesses[sequence % kMaxAccesses];
            char key[80]{}, value[128]{};
            snprintf(key, sizeof(key), "Cirrus_SPI_MMIO_%02u", i);
            snprintf(value, sizeof(value), "seq=%llu %s offset=0x%03x value=0x%08x", static_cast<unsigned long long>(sequence),
                     entry.write ? "WRITE" : "READ", entry.offset, entry.value);
            owner->setProperty(key, value);
        }
#endif
    }

    uint64_t IntelLPSSSPIController::MMIOWindow::nowUs() { return uptimeNs() / support::kNanosecondsPerMicrosecond; }
    void IntelLPSSSPIController::MMIOWindow::stage(const char* phase, IOReturn result) {
        lastPhase = phase;
        if (result != kIOReturnSuccess && !firstFailedPhase) {
            firstFailedPhase = phase;
            firstPhaseReturn = result;
        }
#if defined(KERNEL)
        // Can run with the transaction lock held, so only log here.
        CIRRUS_LOG("BOOT_FLOW Intel_SPI owner=%llu %s ret=0x%08X", static_cast<unsigned long long>(owner ? owner->getRegistryEntryID() : 0),
                   phase, uint32_t(result));
#else
        (void)phase;
        (void)result;
#endif
    }

    IntelLPSSSPIController::~IntelLPSSSPIController() { shutdown(); }

    bool IntelLPSSSPIController::identityMatches() const {
        return mPCI && mPCI->configRead16(kPCIVendor) == kIntelVendorId && mPCI->configRead16(kPCIDevice) == mDeviceId;
    }
    uint8_t IntelLPSSSPIController::powerCapability() const {
        uint8_t offset = 0;
        (void)mPCI->findPCICapability(kIOPCIPowerManagementCapability, &offset);
        return offset;
    }
    bool IntelLPSSSPIController::pciIsD0() const {
        if (!identityMatches()) {
            return false;
        }
        const uint8_t offset = powerCapability();
        return !offset || (hasPMCSR(offset) && (mPCI->configRead16(uint8_t(offset + kPMCSROffset)) & kPowerStateMask) == 0);
    }
    bool IntelLPSSSPIController::memoryEnabled() const { return mPCI->configRead16(kIOPCIConfigCommand) & kMemorySpaceEnable; }
    bool IntelLPSSSPIController::registersReady() const { return mWindow.base && pciIsD0() && memoryEnabled(); }

    void IntelLPSSSPIController::publishPowerSnapshot(const char* phase, unsigned attempt, IOReturn result, uint64_t startedNs) {
#if defined(KERNEL)
        if (!gCirrusDebug || !mOwner || !mPCI) {
            return;
        }
        const uint64_t nowNs = uptimeNs();
        char key[112]{};
        const auto number = [&](const char* field, uint64_t value) {
            snprintf(key, sizeof(key), "Cirrus_SPI_Power_%s_%s", phase, field);
            mOwner->setProperty(key, value, 64);
        };
        const auto string = [&](const char* field, const char* value) {
            snprintf(key, sizeof(key), "Cirrus_SPI_Power_%s_%s", phase, field);
            mOwner->setProperty(key, value);
        };
        mOwner->setProperty("Cirrus_SPI_Power_Status", phase);
        number("Deadline_MS", kPowerTimeoutMs);
        number("Attempt", attempt);
        number("Elapsed_US", nowNs >= startedNs ? (nowNs - startedNs) / support::kNanosecondsPerMicrosecond : 0);
        number("Return", uint32_t(result));
        number("PCI_Identity", (uint32_t(mPCI->configRead16(kPCIVendor)) << 16) | mPCI->configRead16(kPCIDevice));
        number("PCI_Command", mPCI->configRead16(kIOPCIConfigCommand));
        number("BAR0", mPCI->configRead32(kIOPCIConfigBaseAddress0));
        number("BAR1", mPCI->configRead32(kIOPCIConfigBaseAddress0 + 4));
        const uint8_t pmOffset = powerCapability();
        number("PM_Offset", pmOffset);
        if (hasPMCSR(pmOffset)) {
            number("PMCSR", mPCI->configRead16(uint8_t(pmOffset + kPMCSROffset)));
        }
        number("Parent_Capability", mPCI->currentCapability());
        number("Client_Capability", mPowerClient ? mPowerClient->currentCapability() : 0);
        number("Parent_Power_State", mPCI->getPowerState());
        number("Client_Power_State", mPowerClient ? mPowerClient->getPowerState() : 0);
        // The PCI device grants power through the power plane, not through the service plane.
        auto* connection = mPowerClient ? mPowerClient->getParentEntry(gIOPowerPlane) : nullptr;
        auto* powerParent = connection ? connection->getParentEntry(gIOPowerPlane) : nullptr;
        number("Client_In_Power_Plane", connection != nullptr);
        number("Power_Parent_Is_PCI", powerParent == mPCI);
        if (powerParent) {
            string("Power_Parent_Name", powerParent->getName());
        }
        char path[256]{};
        int length = sizeof(path);
        if (mPCI->getPath(path, &length, gIOServicePlane)) {
            string("PCI_Path", path);
        }
        string("State_Evidence", "SAMPLED_API_VALUES_NOT_LIVE_PM_OBJECT");
        if (mPowerClient) {
            const auto callbacks = static_cast<CirrusSPIPowerClient*>(mPowerClient)->snapshot();
            number("Callback_Parent_ID", callbacks.parentId);
            number("Callback_Cancelled", callbacks.cancelled);
            string("PM_Gate_Context", "UNAVAILABLE_PUBLIC_LP64_API");
            using Milestone = CirrusSPIPowerClient::Milestone;
            const struct {
                const char* name;
                const CirrusSPIPowerClient::Event& event;
            } events[]{
                {"Initialized", callbacks.milestone(Milestone::Initialized)},
                {"Registered", callbacks.milestone(Milestone::Registered)},
                {"Joined", callbacks.milestone(Milestone::Joined)},
                {"Vote", callbacks.milestone(Milestone::Vote)},
                {"SetState", callbacks.setState},
                {"Completed", callbacks.completed},
            };
            for (const auto& [name, e] : events) {
                char field[64]{}, value[256]{};
                snprintf(field, sizeof(field), "Callback_%s", name);
                snprintf(value, sizeof(value), "count=%u uptime_us=%llu thread=%llu ordinal=%llu device=%llu ret=0x%08x", e.count,
                         static_cast<unsigned long long>(e.uptimeUs), static_cast<unsigned long long>(e.threadId),
                         static_cast<unsigned long long>(e.ordinal), static_cast<unsigned long long>(e.deviceId), uint32_t(e.result));
                string(field, value);
            }
        }
#else
        (void)phase;
        (void)attempt;
        (void)result;
        (void)startedNs;
#endif
    }

    IOReturn IntelLPSSSPIController::createPowerClient() {
        traceStage(mOwner, "POWER_CLIENT_ALLOC_BEGIN");
#if defined(KERNEL)
        mPowerClient = new CirrusSPIPowerClient;
#else
        mPowerClient = new IOService;
#endif
        traceStage(mOwner, "POWER_CLIENT_ALLOC_END", mPowerClient ? kIOReturnSuccess : kIOReturnNoMemory);
        if (!mPowerClient) {
            return kIOReturnNoMemory;
        }
        if (!mPowerClient->init()) {
            mPowerClient->release();
            mPowerClient = nullptr;
            return kIOReturnNoMemory;
        }
        traceStage(mOwner, "POWER_CLIENT_ATTACH_BEGIN");
        const bool attached = mPowerClient->attach(mPCI);
        traceStage(mOwner, "POWER_CLIENT_ATTACH_END", attached ? kIOReturnSuccess : kIOReturnNotReady);
        if (!attached) {
            mPowerClient->release();
            mPowerClient = nullptr;
            return kIOReturnNotReady;
        }
        traceStage(mOwner, "POWER_CLIENT_INIT_BEGIN");
        mPowerClient->PMinit();
#if defined(KERNEL)
        static_cast<CirrusSPIPowerClient*>(mPowerClient)->identifyParent(mPCI);
        static_cast<CirrusSPIPowerClient*>(mPowerClient)->recordMilestone(CirrusSPIPowerClient::Milestone::Initialized);
#endif
        traceStage(mOwner, "POWER_CLIENT_INIT_END");
        mPowerStates[kPowerOff].version = kIOPMPowerStateVersion1;
        mPowerStates[kPowerOn].version = kIOPMPowerStateVersion1;
        mPowerStates[kPowerOn].capabilityFlags = kIOPMPowerOn | kIOPMDeviceUsable;
        mPowerStates[kPowerOn].inputPowerRequirement = kIOPMPowerOn;
        traceStage(mOwner, "POWER_CLIENT_REGISTER_BEGIN");
        auto result = mPowerClient->registerPowerDriver(mPowerClient, mPowerStates, kPowerStateCount);
#if defined(KERNEL)
        static_cast<CirrusSPIPowerClient*>(mPowerClient)->recordMilestone(CirrusSPIPowerClient::Milestone::Registered, result);
#endif
        traceStage(mOwner, "POWER_CLIENT_REGISTER_END", result);
        if (result != kIOReturnSuccess) {
            return result;
        }
        traceStage(mOwner, "POWER_CLIENT_JOIN_BEGIN");
        mPCI->joinPMtree(mPowerClient);
#if defined(KERNEL)
        static_cast<CirrusSPIPowerClient*>(mPowerClient)->recordMilestone(CirrusSPIPowerClient::Milestone::Joined);
#endif
        traceStage(mOwner, "POWER_CLIENT_JOIN_END");
        return kIOReturnSuccess;
    }

    IOReturn IntelLPSSSPIController::enterD0(uint8_t pmcsrOffset, uint16_t before, unsigned attempt) {
        // Without No_Soft_Reset the function loses its configuration, including BAR0.
        if ((before & kPowerStateMask) == kPowerStateD3Hot && !(before & kNoSoftReset)) {
            publishPowerSnapshot("Rejected", attempt, kIOReturnNotReady, mPowerStartedNs);
            traceStage(mOwner, "PCI_D0_CONFIG_RESTORE_REQUIRED", kIOReturnNotReady);
            return kIOReturnNotReady;
        }
#if defined(KERNEL)
        if (gCirrusDebug && mOwner) {
            diagnostics::publishNumber(*mOwner, "Cirrus_Intel_SPI_PMCSR_Before_D0", before);
        }
#endif
        traceStage(mOwner, "PCI_D0_TRANSITION_BEGIN");
        publishPowerSnapshot("Transition_Before", attempt, kIOReturnSuccess, mPowerStartedNs);
        mPCI->configWrite16(pmcsrOffset, before & uint16_t(~(kPMEStatus | kPowerStateMask)));
        IOSleep(kD3HotRecoveryMs);
#if defined(KERNEL)
        if (gCirrusDebug && mOwner) {
            diagnostics::publishNumber(*mOwner, "Cirrus_Intel_SPI_PMCSR_After_D0", mPCI->configRead16(pmcsrOffset));
        }
#endif
        traceStage(mOwner, "PCI_D0_TRANSITION_END", pciIsD0() ? kIOReturnSuccess : kIOReturnNotReady);
        publishPowerSnapshot("Transition_After", attempt, pciIsD0() ? kIOReturnSuccess : kIOReturnNotReady, mPowerStartedNs);
        if (!pciIsD0()) {
            return kIOReturnNotReady;
        }
        publishPowerSnapshot("Ready", attempt, kIOReturnSuccess, mPowerStartedNs);
        traceStage(mOwner, "POWER_D0_READY");
        return kIOReturnSuccess;
    }

    IOReturn IntelLPSSSPIController::acquirePower() {
        const uint64_t nowNs = uptimeNs();
        const bool newRequest = !mPowerPending;
        if (newRequest) {
            mPowerStartedNs = nowNs;
            mPowerSamples = 0;
            publishPowerSnapshot("Before", 0, kIOReturnSuccess, mPowerStartedNs);
            traceStage(mOwner, "POWER_REQUEST_BEGIN");
        }
        const uint64_t startedNs = mPowerStartedNs;
        if (!identityMatches()) {
            mPowerPending = false;
            traceStage(mOwner, "PCI_IDENTITY_UNAVAILABLE_OR_CHANGED", kIOReturnNoDevice);
            publishPowerSnapshot("Rejected", mPowerSamples, kIOReturnNoDevice, startedNs);
            return kIOReturnNoDevice;
        }
        if (!mPowerClient) {
            const auto created = createPowerClient();
            if (created != kIOReturnSuccess) {
                return created;
            }
        }
        if (newRequest) {
            const auto result = mPowerClient->changePowerStateTo(kPowerOn);
#if defined(KERNEL)
            static_cast<CirrusSPIPowerClient*>(mPowerClient)->recordMilestone(CirrusSPIPowerClient::Milestone::Vote, result, kPowerOn);
#endif
            traceStage(mOwner, "POWER_REQUEST_END", result);
            publishPowerSnapshot("Requested", 0, result, startedNs);
            if (result != kIOReturnSuccess) {
                return result;
            }
            mPowerPending = true;
        }
        const unsigned attempt = mPowerSamples++;
        const auto capability = mPowerClient->currentCapability();
        const bool domainReady = (capability & kIOPMDeviceUsable) != 0;
#if defined(KERNEL)
        if (gCirrusDebug && mOwner && (attempt == 0 || domainReady)) {
            diagnostics::publishNumber(*mOwner, "Cirrus_SPI_Power_Wait_Attempts", attempt + 1);
            diagnostics::publishNumber(*mOwner, "Cirrus_SPI_Power_Client_Capability", capability);
            diagnostics::publishNumber(*mOwner, "Cirrus_SPI_Power_Parent_Capability", mPCI->currentCapability());
            const uint8_t pmOffset = powerCapability();
            if (hasPMCSR(pmOffset)) {
                diagnostics::publishNumber(*mOwner, "Cirrus_SPI_Power_Wait_PMCSR", mPCI->configRead16(uint8_t(pmOffset + kPMCSROffset)));
            }
            mOwner->setProperty("Cirrus_SPI_Power_Wait_Reason", domainReady ? "WAITING_PCI_D0" : "WAITING_DOMAIN_GRANT");
        }
#endif
        if (domainReady && pciIsD0()) {
#if defined(KERNEL)
            if (gCirrusDebug && mOwner) {
                mOwner->setProperty("Cirrus_SPI_Power_Wait_Reason", "READY");
            }
#endif
            traceStage(mOwner, "POWER_D0_READY");
            publishPowerSnapshot("Ready", attempt + 1, kIOReturnSuccess, startedNs);
            mPowerPending = false;
            return kIOReturnSuccess;
        }
        // The firmware can leave the function in D3hot although IOPCIFamily already
        // reports it as on. The power request alone does not change that.
        if (domainReady && identityMatches()) {
            const uint8_t offset = powerCapability();
            if (hasPMCSR(offset)) {
                const auto pmcsrOffset = uint8_t(offset + kPMCSROffset);
                const uint16_t pmcsr = mPCI->configRead16(pmcsrOffset);
                if (pmcsr != kUnavailable16 && (pmcsr & kPowerStateMask)) {
                    mPowerPending = false;
                    return enterD0(pmcsrOffset, pmcsr, attempt + 1);
                }
            }
        }
        if (nowNs - startedNs < kPowerTimeoutMs * support::kNanosecondsPerMillisecond) {
            if (attempt == 0) {
                traceStage(mOwner, "POWER_DOMAIN_PENDING");
            }
            if (attempt % kPendingReportInterval == 0) {
                publishPowerSnapshot("Pending", attempt + 1, kIOReturnNotReady, startedNs);
            }
            return kIOReturnNotReady;
        }
        const bool grantMissing = (mPowerClient->currentCapability() & kIOPMDeviceUsable) == 0;
#if defined(KERNEL)
        if (gCirrusDebug && mOwner) {
            const auto callbacks = static_cast<CirrusSPIPowerClient*>(mPowerClient)->snapshot();
            const char* blocker = "PCI_DSTATE_NOT_D0";
            if (!identityMatches()) {
                blocker = "PCI_IDENTITY_UNAVAILABLE_OR_CHANGED";
            } else if (grantMissing) {
                if (!mPowerClient->getParentEntry(gIOPowerPlane)) {
                    blocker = "PM_CLIENT_NOT_JOINED_BEFORE_DEADLINE";
                } else if (!callbacks.setState.count) {
                    blocker = "PM_CLIENT_CALLBACK_NOT_DELIVERED";
                } else if (!callbacks.completed.count) {
                    blocker = "PM_CLIENT_TRANSITION_NOT_COMPLETED";
                } else {
                    blocker = "PM_CLIENT_STATE_NOT_USABLE";
                }
            }
            mOwner->setProperty("Cirrus_SPI_Power_Blocker", blocker);
        }
#endif
        traceStage(mOwner, grantMissing ? "POWER_DOMAIN_GRANT_TIMEOUT" : "POWER_PCI_D0_TIMEOUT", kIOReturnTimeout);
        publishPowerSnapshot("Timeout", attempt + 1, kIOReturnTimeout, startedNs);
        mPowerPending = false;
        return kIOReturnTimeout;
    }

    void IntelLPSSSPIController::releasePower() {
        if (!mPowerClient) {
            return;
        }
        traceStage(mOwner, "POWER_RELEASE_BEGIN");
#if defined(KERNEL)
        static_cast<CirrusSPIPowerClient*>(mPowerClient)->cancelAndStop(true);
#else
        mPowerClient->PMstop();
#endif
        mPowerClient->detach(mPCI);
        mPowerClient->release();
        mPowerClient = nullptr;
        traceStage(mOwner, "POWER_RELEASE_END");
    }

    IOReturn IntelLPSSSPIController::bind(IOPCIDevice* pci, IOService* owner) {
        mBindFailureReason = "NONE";
        auto reject = [this](const char* reason, IOReturn result) {
            mBindFailureReason = reason;
            traceStage(mOwner, reason, result);
            return result;
        };
        if (mPCI || mLock) {
            return reject("INTEL_CONTROLLER_ALREADY_BOUND", kIOReturnBusy);
        }
        if (!pci || !owner) {
            return reject("INTEL_CONTROLLER_ARGUMENT_REJECTED", kIOReturnBadArgument);
        }
        traceStage(owner, "PCI_IDENTITY_BEGIN");
        LPSSSPIProfile profile{};
        if (!lookupLPSSSPIProfile(pci->configRead16(kPCIVendor), pci->configRead16(kPCIDevice), profile)) {
            return reject("INTEL_CONTROLLER_ID_UNSUPPORTED", kIOReturnUnsupported);
        }
        mDeviceId = pci->configRead16(kPCIDevice);
        mProfile = profile;
        traceStage(owner, "PCI_IDENTITY_END");
        mLock = IOLockAlloc();
        if (!mLock) {
            return reject("INTEL_CONTROLLER_LOCK_ALLOCATION_FAILED", kIOReturnNoMemory);
        }
        mPCI = pci;
        mPCI->retain();
        mOwner = owner;
        // Another client would corrupt the transfers, so the controller must not be open already.
        traceStage(owner, "PCI_OPEN_BEGIN");
        if (mPCI->isOpen() || !mPCI->open(mOwner)) {
            mPCI->release();
            mPCI = nullptr;
            mOwner = nullptr;
            IOLockFree(mLock);
            mLock = nullptr;
            return reject("INTEL_CONTROLLER_EXCLUSIVE_OPEN_FAILED", kIOReturnExclusiveAccess);
        }
        traceStage(owner, "PCI_OPEN_END");
#if defined(KERNEL)
        if (gCirrusDebug) {
            const uint8_t pmOffset = powerCapability();
            diagnostics::publishNumber(*owner, "Cirrus_Intel_SPI_PM_Capability_Offset", pmOffset);
            if (hasPMCSR(pmOffset)) {
                diagnostics::publishNumber(*owner, "Cirrus_Intel_SPI_PMCSR", mPCI->configRead16(uint8_t(pmOffset + kPMCSROffset)));
            }
            diagnostics::publishNumber(*owner, "Cirrus_Intel_SPI_PCI_Command", mPCI->configRead16(kIOPCIConfigCommand));
            diagnostics::publishNumber(*owner, "Cirrus_SPI_PCI_BAR0_Before", mPCI->configRead32(kIOPCIConfigBaseAddress0));
            diagnostics::publishNumber(*owner, "Cirrus_SPI_PCI_BAR1_Before", mPCI->configRead32(kIOPCIConfigBaseAddress0 + 4));
        }
#endif
        return continueBind();
    }

    IOReturn IntelLPSSSPIController::restoreEngine() {
        if (mWindow.base && pciIsD0()) {
            mPCI->setMemoryEnable(true);
            if (memoryEnabled()) {
                return mEngine.resume();
            }
        }
        mEngine.markOffline();
        return kIOReturnNotReady;
    }

    IOReturn IntelLPSSSPIController::continueBind() {
        if (!mPCI || !mLock || !mOwner) {
            return kIOReturnNotReady;
        }
        auto* owner = mOwner;
        auto reject = [this](const char* reason, IOReturn result) {
            mBindFailureReason = reason;
            traceStage(mOwner, reason, result);
            return result;
        };
        if (mWindow.base) {
            if (!mSuspended) {
                return kIOReturnSuccess;
            }
            const auto powerResult = acquirePower();
            if (powerResult != kIOReturnSuccess) {
                if (mPowerPending) {
                    return powerResult;
                }
                shutdown();
                return reject("INTEL_CONTROLLER_POWER_REQUEST_FAILED", powerResult);
            }
            IOLockLock(mLock);
            const IOReturn result = restoreEngine();
            if (result == kIOReturnSuccess) {
                mSuspended = false;
            }
            IOLockUnlock(mLock);
            if (result != kIOReturnSuccess) {
                shutdown();
                return reject("INTEL_CONTROLLER_ENGINE_INITIALIZATION_FAILED", result);
            }
            return kIOReturnSuccess;
        }
        const auto powerResult = acquirePower();
        if (powerResult != kIOReturnSuccess) {
            if (mPowerPending) {
                return powerResult;
            }
            shutdown();
            return reject("INTEL_CONTROLLER_POWER_REQUEST_FAILED", powerResult);
        }
        mMemoryWasEnabled = memoryEnabled();
        mPCI->setMemoryEnable(true);
        mMemoryChanged = true;
#if defined(KERNEL)
        if (gCirrusDebug) {
            diagnostics::publishNumber(*owner, "Cirrus_SPI_PCI_BAR0_After", mPCI->configRead32(kIOPCIConfigBaseAddress0));
            diagnostics::publishNumber(*owner, "Cirrus_SPI_PCI_BAR1_After", mPCI->configRead32(kIOPCIConfigBaseAddress0 + 4));
            diagnostics::publishNumber(*owner, "Cirrus_SPI_PCI_Command_After", mPCI->configRead16(kIOPCIConfigCommand));
        }
#endif
        if (!memoryEnabled()) {
            shutdown();
            return reject("INTEL_CONTROLLER_MEMORY_ENABLE_FAILED", kIOReturnNotReady);
        }
        traceStage(owner, "BAR_MAP_BEGIN");
        mMap = mPCI->mapDeviceMemoryWithRegister(kIOPCIConfigBaseAddress0);
        traceStage(owner, "BAR_MAP_END", mMap ? kIOReturnSuccess : kIOReturnNoResources);
#if defined(KERNEL)
        if (gCirrusDebug && mMap) {
            owner->setProperty("Cirrus_Intel_SPI_BAR0_Length", uint64_t(mMap->getLength()), 64);
            owner->setProperty("Cirrus_SPI_BAR_Physical", uint64_t(mMap->getPhysicalAddress()), 64);
        }
#endif
        if (!mMap || mMap->getLength() < LPSSSPIEngine::kMinimumWindowBytes || !mMap->getVirtualAddress() ||
            (mMap->getVirtualAddress() & 3) != 0) {
            const char* reason = !mMap                                                    ? "INTEL_CONTROLLER_BAR_MAPPING_FAILED"
                                 : mMap->getLength() < LPSSSPIEngine::kMinimumWindowBytes ? "INTEL_CONTROLLER_BAR_TOO_SMALL"
                                                                                          : "INTEL_CONTROLLER_BAR_ADDRESS_UNAVAILABLE";
            shutdown();
            return reject(reason, kIOReturnNoResources);
        }
        mWindow.base = reinterpret_cast<volatile uint8_t*>(mMap->getVirtualAddress());
        mWindow.owner = owner;
#if defined(KERNEL)
        mWindow.capture = gCirrusDebug;
#endif
        mWindow.accessCount = 0;
        mWindow.lastPhase = "NONE";
        mWindow.firstFailedPhase = nullptr;
        mWindow.initializing = true;
        traceStage(owner, "MMIO_INITIALIZE_BEGIN");
        IOReturn result = mEngine.initialize(mProfile);
#if defined(KERNEL)
        diagnostics::publishNumber(*owner, "Cirrus_SPI_Clock_Initial", mEngine.initialClock());
        diagnostics::publishNumber(*owner, "Cirrus_SPI_Clock_Prepared", mEngine.preparedClock());
        diagnostics::publishNumber(*owner, "Cirrus_SPI_Clock_Gate_Initial", mEngine.initialClockGate());
        owner->setProperty("Cirrus_SPI_Clock_Rate_Source", "PROGRAMMED_DIVIDER_NOT_MEASURED");
#endif
        mWindow.initializing = false;
        mWindow.publish();
        traceStage(owner, "MMIO_INITIALIZE_END", result);
        if (result != kIOReturnSuccess) {
            shutdown();
            return reject("INTEL_CONTROLLER_ENGINE_INITIALIZATION_FAILED", result);
        }
        return result;
    }

#if defined(KERNEL)
    IOReturn IntelLPSSSPIController::writeGPIOGroup(bool level) {
        if (!mLock) {
            return kIOReturnNotReady;
        }
        const auto power = mChipSelects.validatePower();
        if (power != kIOReturnSuccess) {
            return power;
        }
        traceStage(mOwner, level ? "GPIO_GROUP_HIGH_BEGIN" : "GPIO_GROUP_LOW_BEGIN");
        IOLockLock(mLock);
        const auto result = mWindow.base && pciIsD0() ? mChipSelects.writeGPIOGroup(level) : kIOReturnNotReady;
        IOLockUnlock(mLock);
        mChipSelects.publishGPIOGroupEvidence();
        traceStage(mOwner, level ? "GPIO_GROUP_HIGH_END" : "GPIO_GROUP_LOW_END", result);
        if (mOwner) {
            diagnostics::publishNumber(*mOwner, "Cirrus_SPI_GPIO_Group_Level", level);
            diagnostics::publishNumber(*mOwner, "Cirrus_SPI_GPIO_Group_Return", result);
        }
        return result;
    }
#endif

    void IntelLPSSSPIController::publishTransactionEvidence(const char* prefix, const LPSSSPIEngine::TransactionEvidence& e) {
#if defined(KERNEL)
        if (!gCirrusDebug || !mOwner || !e.valid) {
            return;
        }
        char key[128]{}, value[512]{};
        const auto publish = [&](const char* field, const char* data) {
            snprintf(key, sizeof(key), "%s_%s", prefix, field);
            mOwner->setProperty(key, data);
        };
        publish("Phase", e.phase);
        snprintf(value, sizeof(value),
                 "seq=%llu cs=%u external=%u mode=%u requested_hz=%u calculated_hz=%u bytes=%llu sent=%llu received=%llu configured=%u "
                 "ret=0x%08x cleanup=0x%08x",
                 static_cast<unsigned long long>(e.sequence), e.chipSelect, unsigned(e.externalCS), e.mode, e.requestedHz, e.actualHz,
                 static_cast<unsigned long long>(e.length), static_cast<unsigned long long>(e.sent),
                 static_cast<unsigned long long>(e.received), unsigned(e.configured), uint32_t(e.result), uint32_t(e.cleanupResult));
        publish("Transfer", value);
        snprintf(value, sizeof(value),
                 "attempted=%u primary=0x%08x controller=0x%08x native_cs=0x%08x external_cs=0x%08x drain=0x%08x cleanup=0x%08x",
                 unsigned(e.cleanupAttempted), uint32_t(e.primaryResult), uint32_t(e.cleanupController), uint32_t(e.cleanupNativeCS),
                 uint32_t(e.cleanupExternalCS), uint32_t(e.cleanupDrain), uint32_t(e.cleanupResult));
        publish("Cleanup", value);
        snprintf(
            value, sizeof(value),
            "clock=0x%08x reset=0x%08x gate=0x%08x status=0x%08x cr0=0x%08x cr1=0x%08x timeout=0x%08x protocol=0x%08x cs_inactive=0x%08x "
            "cs_active=0x%08x cs_final=0x%08x",
            e.clock, e.reset, e.gate, e.status, e.control0, e.control1, e.timeout, e.protocol, e.csInactive, e.csActive, e.csFinal);
        publish("Registers", value);
        char bytes[kDumpBytes * 2 + 1];
        formatBytes(bytes, e.tx, e.length);
        publish("TX", bytes);
        formatBytes(bytes, e.rx, e.received);
        publish("RX", bytes);
#else
        (void)prefix;
        (void)e;
#endif
    }

    IOReturn IntelLPSSSPIController::writeSequence(const SPIEndpoint& endpoint, const uint8_t* frames, size_t frameBytes, size_t count,
                                                   uint32_t delayUs) {
        if (!frames || !frameBytes || frameBytes > maxTransferBytes() || !count || count > maxTransferBytes() / frameBytes ||
            uint64_t(count) * delayUs > core::kMaxSequenceDelayUs) {
            return kIOReturnBadArgument;
        }
        if (!mLock) {
            return kIOReturnNotReady;
        }
#if defined(KERNEL)
        // Evaluates ACPI methods, so it must run before the transaction lock is taken.
        const auto powerResult = mChipSelects.validatePower();
        if (powerResult != kIOReturnSuccess) {
            return powerResult;
        }
#endif
        IOLockLock(mLock);
        IOReturn result = kIOReturnNotReady;
        if (registersReady()) {
            result = kIOReturnSuccess;
            for (size_t i = 0; i < count; ++i) {
                IOReturn transferResult;
#if defined(KERNEL)
                transferResult = mChipSelects.validateOutputs();
                if (transferResult == kIOReturnSuccess) {
                    transferResult =
                        mEngine.exchange(endpoint, frames + i * frameBytes, nullptr, frameBytes, mChipSelects.select(endpoint.chipSelect));
                }
#else
                transferResult = mEngine.exchange(endpoint, frames + i * frameBytes, nullptr, frameBytes);
#endif
                if (result == kIOReturnSuccess) {
                    result = transferResult;
                }
                // Continue after an error: a CS35L56 reset needs the frame that follows it.
                support::delayUs(delayUs);
            }
        }
        IOLockUnlock(mLock);
        return result;
    }

    IOReturn IntelLPSSSPIController::exchange(const SPIEndpoint& endpoint, const uint8_t* tx, uint8_t* rx, size_t length) {
        if (!mLock) {
            return kIOReturnNotReady;
        }
        const uint32_t selectBit = endpoint.chipSelect < 32 ? 1U << endpoint.chipSelect : 0;
        const bool trace = selectBit && !(mTracedSelects & selectBit);
        if (trace) {
            mTracedSelects |= selectBit;
            traceStage(mOwner, "FIRST_TRANSFER_BEGIN");
#if defined(KERNEL)
            CIRRUS_LOG("BOOT_FLOW Intel_SPI owner=%llu endpoint cs=%u mode=%u hz=%u bytes=%lu",
                       static_cast<unsigned long long>(mOwner ? mOwner->getRegistryEntryID() : 0), endpoint.chipSelect, endpoint.mode,
                       endpoint.clockHz, static_cast<unsigned long>(length));
#endif
        }
#if defined(KERNEL)
        // Evaluates ACPI methods, so it must run before the transaction lock is taken.
        const auto powerResult = mChipSelects.validatePower();
        if (powerResult != kIOReturnSuccess) {
            if (trace) {
                traceStage(mOwner, "FIRST_TRANSFER_POWER_FAILED", powerResult);
            }
            return powerResult;
        }
        if (trace) {
            traceStage(mOwner, "FIRST_TRANSFER_POWER_END");
        }
#endif
        if (trace) {
            traceStage(mOwner, "FIRST_TRANSFER_LOCK_BEGIN");
        }
        IOLockLock(mLock);
#if defined(KERNEL)
        if (trace) {
            CIRRUS_LOG("BOOT_FLOW Intel_SPI owner=%llu FIRST_TRANSFER_LOCK_END",
                       static_cast<unsigned long long>(mOwner ? mOwner->getRegistryEntryID() : 0));
        }
#endif
        IOReturn result = kIOReturnNotReady;
#if defined(KERNEL)
        LPSSSPIEngine::TransactionEvidence transaction{}, firstFailure{}, firstCS{};
        bool engineAttempted = false;
#endif
        if (registersReady()) {
#if defined(KERNEL)
            result = mChipSelects.validateOutputs();
            if (result == kIOReturnSuccess) {
                engineAttempted = true;
                result = mEngine.exchange(endpoint, tx, rx, length, mChipSelects.select(endpoint.chipSelect));
            }
#else
            result = mEngine.exchange(endpoint, tx, rx, length);
#endif
        }
#if defined(KERNEL)
        // Copy the records under the lock and publish them after releasing it.
        if (gCirrusDebug && engineAttempted) {
            transaction = mEngine.lastTransaction();
            firstFailure = mEngine.firstFailure();
            if (const auto* first = mEngine.firstTransaction(endpoint.chipSelect)) {
                firstCS = *first;
            }
        }
#endif
        IOLockUnlock(mLock);
#if defined(KERNEL)
        if (gCirrusDebug && mOwner) {
            if (trace || result != kIOReturnSuccess) {
                mOwner->setProperty("Cirrus_SPI_Transaction_Invoked", engineAttempted ? kOSBooleanTrue : kOSBooleanFalse);
                if (!engineAttempted) {
                    const char* fields[]{"Phase", "Transfer", "Cleanup", "Registers", "TX", "RX"};
                    for (const char* field : fields) {
                        char key[112]{};
                        snprintf(key, sizeof(key), "Cirrus_SPI_Transaction_Last_%s", field);
                        mOwner->removeProperty(key);
                    }
                }
                publishTransactionEvidence("Cirrus_SPI_Transaction_Last", transaction);
                publishTransactionEvidence("Cirrus_SPI_Transaction_FirstFailure", firstFailure);
                char prefix[96]{};
                snprintf(prefix, sizeof(prefix), "Cirrus_SPI_CS_%u_FirstFrame", endpoint.chipSelect);
                publishTransactionEvidence(prefix, firstCS);
            }
            // Keep the first ID read of each device and clock.
            if (transaction.valid && isIdentityRead(tx, length)) {
                char prefix[96]{}, key[112]{};
                snprintf(prefix, sizeof(prefix), "Cirrus_SPI_CS_%u_Hz_%u_ID_%u", endpoint.chipSelect, endpoint.clockHz, unsigned(tx[3]));
                snprintf(key, sizeof(key), "%s_Phase", prefix);
                if (!mOwner->getProperty(key)) {
                    publishTransactionEvidence(prefix, transaction);
                }
            }
        }
#endif
        if (trace || result != kIOReturnSuccess) {
            mWindow.publish();
#if defined(KERNEL)
            mChipSelects.publishEvidence();
            if (gCirrusDebug && mOwner) {
                diagnostics::publishNumber(*mOwner, "Cirrus_SPI_Transfer_CS", endpoint.chipSelect);
                diagnostics::publishNumber(*mOwner, "Cirrus_SPI_Transfer_Hz", endpoint.clockHz);
                diagnostics::publishNumber(*mOwner, "Cirrus_SPI_Transfer_Mode", endpoint.mode);
                mOwner->setProperty("Cirrus_SPI_Transfer_Bytes", uint64_t(length), 64);
                diagnostics::publishNumber(*mOwner, "Cirrus_SPI_Transfer_Return", result);
                char header[kDumpBytes * 2 + 1], incoming[kDumpBytes * 2 + 1], key[80]{};
                formatBytes(header, tx, length);
                // The buffer is undefined after a failed transfer.
                formatBytes(incoming, result == kIOReturnSuccess ? rx : nullptr, length);
                mOwner->setProperty("Cirrus_SPI_Transfer_TX_First32", header);
                mOwner->setProperty("Cirrus_SPI_Transfer_RX_First32", incoming);
                mOwner->setProperty("Cirrus_SPI_Transfer_RX_Status", !rx                          ? "NOT_REQUESTED"
                                                                     : result == kIOReturnSuccess ? "COMPLETE"
                                                                                                  : "TRANSFER_FAILED");
                diagnostics::publishNumber(*mOwner, "Cirrus_SPI_Transfer_Actual_Hz", mEngine.actualClockHz());
                if (trace) {
                    snprintf(key, sizeof(key), "Cirrus_SPI_CS_%u_First_TX", endpoint.chipSelect);
                    mOwner->setProperty(key, header);
                    snprintf(key, sizeof(key), "Cirrus_SPI_CS_%u_First_RX", endpoint.chipSelect);
                    mOwner->setProperty(key, incoming);
                    snprintf(key, sizeof(key), "Cirrus_SPI_CS_%u_First_Return", endpoint.chipSelect);
                    diagnostics::publishNumber(*mOwner, key, result);
                }
            }
#endif
        }
        if (trace) {
            traceStage(mOwner, "FIRST_TRANSFER_END", result);
        }
        return result;
    }

    bool IntelLPSSSPIController::accessible() {
        if (!mLock || !mPCI) {
            return false;
        }
#if defined(KERNEL)
        if (mChipSelects.validatePower() != kIOReturnSuccess) {
            return false;
        }
#endif
        IOLockLock(mLock);
        bool ready = registersReady() && mEngine.accessible();
#if defined(KERNEL)
        if (ready && mChipSelects.validateOutputs() != kIOReturnSuccess) {
            ready = false;
        }
#endif
        IOLockUnlock(mLock);
        return ready;
    }

    void IntelLPSSSPIController::suspend() {
        if (!mLock) {
            return;
        }
        IOLockLock(mLock);
        // The function may already be powered down. Its registers must not be accessed then.
        if (registersReady()) {
            mEngine.suspend();
        } else {
            mEngine.markOffline();
        }
        mSuspended = true;
        IOLockUnlock(mLock);
        mPowerPending = false;
        if (mPowerClient) {
            (void)mPowerClient->changePowerStateTo(kPowerOff);
        }
    }

    IOReturn IntelLPSSSPIController::resume() {
        if (!mLock) {
            return kIOReturnNotReady;
        }
        if (!mPowerPending) {
            traceStage(mOwner, "RESUME_BEGIN");
        }
        const auto pciPowerResult = acquirePower();
        if (pciPowerResult != kIOReturnSuccess) {
            IOLockLock(mLock);
            mEngine.markOffline();
            IOLockUnlock(mLock);
            if (!mPowerPending) {
                traceStage(mOwner, "RESUME_PCI_POWER_FAILED", pciPowerResult);
            }
            return pciPowerResult;
        }
#if defined(KERNEL)
        const auto powerResult = mChipSelects.validatePower();
        if (powerResult != kIOReturnSuccess) {
            IOLockLock(mLock);
            mEngine.markOffline();
            IOLockUnlock(mLock);
            traceStage(mOwner, "RESUME_POWER_FAILED", powerResult);
            return powerResult;
        }
#endif
        IOLockLock(mLock);
        IOReturn result = restoreEngine();
#if defined(KERNEL)
        // The firmware can leave a chip select active, which would address two amplifiers at once.
        if (result == kIOReturnSuccess) {
            result = mChipSelects.deselectAll();
        }
        if (result != kIOReturnSuccess) {
            mEngine.markOffline();
        }
#endif
        if (result == kIOReturnSuccess) {
            mSuspended = false;
        }
        IOLockUnlock(mLock);
        mTracedSelects = 0;
        traceStage(mOwner, "RESUME_END", result);
        return result;
    }

    void IntelLPSSSPIController::shutdown() {
        mPowerPending = false;
        mSuspended = false;
        traceStage(mOwner, "SHUTDOWN_BEGIN");
        if (mLock) {
            IOLockLock(mLock);
        }
        if (registersReady()) {
            mEngine.shutdown();
        } else {
            mEngine.abandon();
        }
        mWindow.base = nullptr;
        mWindow.owner = nullptr;
        // Closing the providers can call into IOKit and ACPI, so do it without the lock.
        if (mLock) {
            IOLockUnlock(mLock);
        }
#if defined(KERNEL)
        mChipSelects.shutdown();
#endif
        if (mMap) {
            mMap->release();
            mMap = nullptr;
        }
        if (mPCI) {
            if (mMemoryChanged && pciIsD0()) {
                mPCI->setMemoryEnable(mMemoryWasEnabled);
            }
            releasePower();
            mPCI->close(mOwner);
            mPCI->release();
            mPCI = nullptr;
        }
        traceStage(mOwner, "SHUTDOWN_END");
        mOwner = nullptr;
        mMemoryChanged = false;
        mTracedSelects = 0;
        if (mLock) {
            IOLockFree(mLock);
            mLock = nullptr;
        }
    }

}
