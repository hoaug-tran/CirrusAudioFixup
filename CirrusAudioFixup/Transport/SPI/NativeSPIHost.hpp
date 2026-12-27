// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Core/BusEndpoint.hpp"
#include "Core/RegisterMap.hpp"
#include "Platform/ACPI/ACPIPowerState.hpp"
#include "Platform/ACPI/ACPIRegistry.hpp"
#include "Platform/ACPI/ACPISPIResources.hpp"
#include "Runtime/AmplifierDriverRegistry.hpp"
#include "Transport/SPI/NativeSPIControllerSelection.hpp"
#include "Transport/SPI/SPIRegisterBus.hpp"
namespace cirrus::transport {
    /* Owns the SPI controllers of an amplifier device and one register port per amplifier
     *
     * *bind* creates read-only ports. *configureAuthorized* replaces them once the
     * board is known. The service serializes all calls and destroys the drivers
     * before *shutdown*.
     */
    class NativeSPIHost {
        // Longest reset assertion or settle time a driver may ask for.
        static constexpr uint32_t kMaxResetDelayMs = 100;
        static constexpr uint64_t kPCIPublicationTimeoutNs = 30000000000ULL;

      public:
        /* Last failure
         * @reason Failure code published in the I/O Registry, "NONE" if there was none
         * @result IOReturn code
         * @index Index of the amplifier or controller involved
         * @detail Extra value, depending on *reason*
         * @source ACPI path involved, may be empty
         */
        struct Failure {
            const char* reason{"NONE"};
            IOReturn result{kIOReturnSuccess};
            size_t index{0};
            uint32_t detail{0};
            char source[kACPIPathBytes]{};
        };
        const Failure& failure() const { return mFailure; }
        NativeSPIHost() = default;
        NativeSPIHost(const NativeSPIHost&) = delete;
        NativeSPIHost& operator=(const NativeSPIHost&) = delete;
        ~NativeSPIHost() { shutdown(); }
        bool bound() const { return mCount != 0; }
        size_t count() const { return mCount; }
        /* @return *true* while a controller waits for power or ACPI data. Poll *continueBind* or *resume* then. */
        bool powerPending() const {
            for (size_t i = 0; i < mControllers; ++i) {
                if (mOwners[i] && mOwners[i]->powerPending()) {
                    return true;
                }
            }
            return false;
        }
        /* Continues a *bind* that is waiting for its controllers
         *
         * @return *kIOReturnSuccess* once all are ready, *kIOReturnNotReady* while *powerPending* is set.
         *         On any other error everything has been shut down.
         */
        IOReturn continueBind() {
            for (size_t i = 0; i < mControllers; ++i) {
                NativeSPIControllerFailure failure{};
                const auto result = mOwners[i]->continueBind(failure);
                if (result != kIOReturnSuccess) {
                    if (mOwners[i]->powerPending()) {
                        return result;
                    }
                    fail(failure.reason, result, i, controllerSource(i), failure.detail);
                    shutdown();
                    return result;
                }
            }
            return kIOReturnSuccess;
        }
        /* @return Register port of amplifier *i*, *nullptr* if the index is out of range or a controller is pending */
        core::RegisterIO* registers(size_t i) const { return !powerPending() && i < mCount ? mRegisters[i] : nullptr; }
        /* Reads an input pin of the amplifier. See *IntelSPIChipSelects::readGPIO*. */
        IOReturn readGPIO(IOACPIPlatformDevice* source, const char* property, size_t index, uint32_t& value) {
            value = 0;
            if (powerPending()) {
                return kIOReturnNotReady;
            }
            for (size_t i = 0; i < mControllers; ++i) {
                const auto result = mOwners[i]->readGPIO(source, property, index, value);
                if (result != kIOReturnUnsupported) {
                    return result;
                }
            }
            return kIOReturnUnsupported;
        }
        /* Reads one register with a different clock or framing than the port of the amplifier
         * @index Index of the amplifier
         * @clockHz SPI clock, at most the clock from the ACPI resource
         * @format Register framing to use
         * @value Receives the register value, *0* on failure
         *
         * @return *kIOReturnSuccess* on success, an error code otherwise
         */
        IOReturn readDiagnostic(size_t index, uint32_t clockHz, const core::RegisterMapConfig& format, uint32_t reg, uint32_t& value) {
            value = 0;
            if (powerPending()) {
                return kIOReturnNotReady;
            }
            if (index >= mCount || !clockHz || clockHz > endpoint(index).spiClockHz || !core::RegisterMap::isValidConfig(format)) {
                return kIOReturnBadArgument;
            }
            auto* controller = mBus[mSlots[index]];
            if (!controller) {
                return kIOReturnNotReady;
            }
            auto target = mResources.endpoints[index].endpoint;
            target.clockHz = clockHz;
            SPIRegisterBus bus(controller, target);
            core::RegisterMap map(bus, format, false);
            (void)map.read(reg, &value);
            return map.lastReturn();
        }
        const ACPISPIResource* resource(size_t i) const { return i < mCount ? &mResources.endpoints[i] : nullptr; }
        core::BusEndpoint endpoint(size_t i) const {
            if (i >= mCount) {
                return {};
            }
            const auto& r = mResources.endpoints[i];
            return {core::BusTransportType::SPI, mPaths[i], 0, false, r.endpoint.chipSelect, r.endpoint.clockHz, r.endpoint.mode};
        }
        /* Opens the controllers named in the _CRS of an amplifier device
         * @amplifier ACPI device with one SPI resource per amplifier
         * @owner Service that owns the controllers
         * @format Register framing of the read-only ports
         * @factory Creates the owner of a controller
         *
         * Check *powerPending* after success. *failure* explains an error.
         *
         * @return *kIOReturnSuccess* on success, an error code otherwise
         */
        IOReturn bind(IOACPIPlatformDevice* amplifier, IOService* owner, const core::RegisterMapConfig& format,
                      NativeSPIControllerFactory factory = createNativeSPIController) {
            return bindImpl(amplifier, owner, &format, factory);
        }
        /* Same as *bind*, but creates no register ports. Used for a device without a registered driver. */
        IOReturn bindControllers(IOACPIPlatformDevice* amplifier, IOService* owner,
                                 NativeSPIControllerFactory factory = createNativeSPIController) {
            return bindImpl(amplifier, owner, nullptr, factory);
        }

        /* Replaces the read-only ports with those of the registered drivers
         * @registry Registry with the supported silicon drivers
         * @board Board that permits this machine
         * @actual Identity of this machine
         * @deviceHid ACPI _HID of the amplifier device
         * @allowWrites *false* to keep the ports read-only
         *
         * Call it once, before any port is handed out. Nothing changes unless every
         * amplifier matches the board and has a driver.
         *
         * @return *kIOReturnSuccess* on success, an error code otherwise
         */
        IOReturn configureAuthorized(const platform::AmplifierDriverRegistry& registry, const platform::BoardConfiguration& board,
                                     const platform::BoardIdentity& actual, const char* deviceHid, bool allowWrites = true) {
            if (powerPending()) {
                return kIOReturnNotReady;
            }
            if (!bound() || mAuthorized || !deviceHid || !board.permits(actual) || board.count != mCount) {
                return fail("BOARD_AUTHORIZATION_REJECTED", kIOReturnNotPermitted);
            }
            mFailure = {};
            core::RegisterMap* prepared[ACPISPIResources::kMaxEndpoints]{};
            const platform::FirmwareResetSequence* reset = nullptr;
            IOReturn result = kIOReturnSuccess;
            for (size_t i = 0; i < mCount; ++i) {
                const auto e = endpoint(i);
                const platform::AmplifierBinding* binding = nullptr;
                for (size_t j = 0; j < board.count; ++j) {
                    if (e.sameDevice(board.amplifiers[j].endpoint)) {
                        binding = &board.amplifiers[j];
                    }
                }
                const char* expected = binding ? (binding->acpiHid ? binding->acpiHid : actual.acpiHid) : nullptr;
                if (!binding || !expected || strcmp(expected, deviceHid) || e.spiMode != binding->endpoint.spiMode ||
                    e.spiClockHz > binding->endpoint.spiClockHz) {
                    result = fail("BOARD_ENDPOINT_OR_HID_MISMATCH", kIOReturnNotPermitted, i, e.controllerPath);
                    break;
                }
                const auto* definition = registry.find(deviceHid, binding->siliconId, core::BusTransportType::SPI);
                if (!definition) {
                    result = fail("NO_REGISTERED_SPI_DRIVER", kIOReturnUnsupported, i, e.controllerPath, binding->siliconId);
                    break;
                }
                if (definition->diagnosticOnly && allowWrites) {
                    result = fail("DIAGNOSTIC_DRIVER_WRITE_AUTHORIZATION_REJECTED", kIOReturnNotPermitted, i, e.controllerPath);
                    break;
                }
                // The amplifiers share the reset pins, so their drivers must agree on the pulse.
                if (i && reset != definition->firmwareReset) {
                    result = fail("INCONSISTENT_GPIO_RESET_CONTRACT", kIOReturnUnsupported, i);
                    break;
                }
                reset = definition->firmwareReset;
                if (!mPorts[i]) {
                    result = fail("REGISTER_FORMAT_UNAVAILABLE", kIOReturnUnsupported, i, e.controllerPath);
                    break;
                }
                prepared[i] = new core::RegisterMap(*mPorts[i], *definition->format(core::BusTransportType::SPI), allowWrites);
                if (!prepared[i]) {
                    result = fail("AUTHORIZED_MAP_ALLOCATION_FAILED", kIOReturnNoMemory, i, e.controllerPath);
                    break;
                }
            }
            if (result != kIOReturnSuccess) {
                for (auto* map : prepared) {
                    delete map;
                }
                return result;
            }
            for (size_t i = 0; i < mCount; ++i) {
                delete mRegisters[i];
                mRegisters[i] = prepared[i];
            }
            mAuthorized = true;
            mWritable = allowWrites;
            mResetSequence = reset;
            return kIOReturnSuccess;
        }
        /* Pulses the reset pins if the driver asks for it
         * @source ACPI device of the amplifier
         *
         * @return *kIOReturnSuccess* if the reset was sent or none is needed, an error code otherwise
         */
        IOReturn prepareHardware(IOACPIPlatformDevice* source) {
            if (powerPending()) {
                return kIOReturnNotReady;
            }
            if (!mAuthorized || !mWritable) {
                return fail("GPIO_RESET_NOT_AUTHORIZED", kIOReturnNotPermitted);
            }
            if (!mResetSequence) {
                return kIOReturnSuccess;
            }
            const auto& reset = *mResetSequence;
            if (!source || !reset.property || !*reset.property || !reset.assertionMs || !reset.settleMs ||
                reset.assertionMs > kMaxResetDelayMs || reset.settleMs > kMaxResetDelayMs) {
                return fail("INVALID_GPIO_RESET_CONTRACT", kIOReturnBadArgument);
            }
            NativeSPIControllerOwner* gpioOwner = nullptr;
            for (size_t i = 0; i < mControllers; ++i) {
                const auto result = mOwners[i]->prepareGPIOGroup(source, reset.property);
                if (result == kIOReturnSuccess) {
                    gpioOwner = mOwners[i];
                    break;
                }
                if (result != kIOReturnUnsupported) {
                    return fail("GPIO_RESET_PREPARE_FAILED", result, i);
                }
            }
            if (!gpioOwner) {
                return fail("GPIO_RESET_PROVIDER_UNSUPPORTED", kIOReturnUnsupported);
            }
            auto result = gpioOwner->writeGPIOGroup(reset.assertedLevel);
            if (result == kIOReturnSuccess) {
                IOSleep(reset.assertionMs);
            }
            // Release the pins even if only some of them were asserted.
            const auto released = gpioOwner->writeGPIOGroup(!reset.assertedLevel);
            if (result == kIOReturnSuccess) {
                result = released;
            }
            if (result != kIOReturnSuccess) {
                return fail("GPIO_RESET_SEQUENCE_FAILED", result);
            }
            IOSleep(reset.settleMs);
            return kIOReturnSuccess;
        }
        /* @return *true* if every controller answers register reads */
        bool accessible() {
            if (!bound() || powerPending()) {
                return false;
            }
            for (size_t i = 0; i < mControllers; ++i) {
                if (!mOwners[i] || !mOwners[i]->accessible()) {
                    return false;
                }
            }
            return true;
        }
        void suspend() {
            mResumeSlot = 0;
            for (size_t i = 0; i < mControllers; ++i) {
                if (mOwners[i]) {
                    mOwners[i]->suspend();
                }
            }
        }
        /* Powers the controllers up again after *suspend*
         * @nowMs Current time, which starts the shared time limit on the first call
         *
         * @return *kIOReturnSuccess* once all are ready. Call it again while *powerPending* is set.
         */
        IOReturn resume(uint64_t nowMs) {
            mFailure = {};
            // Share the Intel 30 s power budget across slots, leaving 5 s of the IOKit acknowledgement window.
            constexpr uint64_t kWakeTimeoutMs = 30000;
            if (!powerPending()) {
                mResumeStartedMs = nowMs;
            }
            const bool expired = nowMs - mResumeStartedMs >= kWakeTimeoutMs;
            for (size_t i = mResumeSlot; i < mControllers; ++i) {
                // Give the pending owner its final readiness check and preserve its timeout diagnostics.
                NativeSPIControllerFailure failure{};
                if (!expired || i == mResumeSlot) {
                    const auto result = mOwners[i]->resume(failure);
                    if (result == kIOReturnSuccess) {
                        continue;
                    }
                    if (!mOwners[i]->powerPending()) {
                        fail(failure.reason, result, i, controllerSource(i), failure.detail);
                        suspend();
                        return result;
                    }
                    if (!expired) {
                        mResumeSlot = i;
                        return result;
                    }
                }
                fail("SPI_WAKE_TIMEOUT", kIOReturnTimeout, i, controllerSource(i));
                suspend();
                return kIOReturnTimeout;
            }
            mResumeSlot = 0;
            return kIOReturnSuccess;
        }
        void shutdown() {
            for (size_t i = 0; i < ACPISPIResources::kMaxEndpoints; ++i) {
                delete mRegisters[i];
                mRegisters[i] = nullptr;
                delete mPorts[i];
                mPorts[i] = nullptr;
            }
            for (size_t i = 0; i < ACPISPIResources::kMaxEndpoints; ++i) {
                delete mOwners[i];
                mOwners[i] = nullptr;
                mBus[i] = nullptr;
                OSSafeReleaseNULL(mTargets[i]);
            }
            mCount = mControllers = 0;
            mResumeSlot = 0;
            mResources = {};
            mAuthorized = false;
            mWritable = false;
            mResetSequence = nullptr;
            memset(mPaths, 0, sizeof(mPaths));
            memset(mSlots, 0, sizeof(mSlots));
        }

      private:
        IOReturn bindImpl(IOACPIPlatformDevice* amplifier, IOService* owner, const core::RegisterMapConfig* format,
                          NativeSPIControllerFactory factory) {
            mFailure = {};
            if (bound() || !amplifier || !owner || !factory || (format && !core::RegisterMap::isValidConfig(*format))) {
                return fail("INVALID_BIND_ARGUMENT", kIOReturnBadArgument);
            }
            if (!isACPIDeviceEnabled(uint32_t(amplifier->getDeviceStatus()))) {
                return fail("ACPI_DEVICE_DISABLED", kIOReturnNotReady);
            }
            OSObject* object = nullptr;
            IOReturn ret = amplifier->evaluateObject("_CRS", &object);
            auto* data = OSDynamicCast(OSData, object);
            if (ret != kIOReturnSuccess || !data) {
                OSSafeReleaseNULL(object);
                return fail("ACPI_CRS_UNAVAILABLE", ret == kIOReturnSuccess ? kIOReturnNotFound : ret);
            }
            auto result = parseACPISPIResources(static_cast<const uint8_t*>(data->getBytesNoCopy()), data->getLength(), mResources);
            object->release();
            if (result != ACPISPIResult::Success) {
                return fail("ACPI_SPI_RESOURCE_REJECTED", kIOReturnUnsupported, 0, nullptr, uint32_t(result));
            }
            for (size_t i = 0; i < mResources.count; ++i) {
                auto& r = mResources.endpoints[i];
                if (r.sourceIndex != 0) {
                    fail("UNSUPPORTED_RESOURCE_SOURCE_INDEX", kIOReturnUnsupported, i, r.source, r.sourceIndex);
                    shutdown();
                    return mFailure.result;
                }
                for (size_t j = 0; j < i; ++j) {
                    if (!strcmp(r.source, mResources.endpoints[j].source) &&
                        r.endpoint.chipSelect == mResources.endpoints[j].endpoint.chipSelect) {
                        fail("DUPLICATE_CHIP_SELECT", kIOReturnBadArgument, i, r.source, r.endpoint.chipSelect);
                        shutdown();
                        return mFailure.result;
                    }
                }
                auto* target = resolveACPIDevice(amplifier, r.source);
                if (!target) {
                    fail("CONTROLLER_ACPI_PATH_UNRESOLVED_OR_AMBIGUOUS", kIOReturnNotFound, i, r.source);
                    shutdown();
                    return mFailure.result;
                }
                size_t slot = 0;
                while (slot < mControllers && mTargets[slot] != target) {
                    ++slot;
                }
                for (size_t j = 0; j < i; ++j) {
                    if (mSlots[j] == slot && r.endpoint.chipSelect == mResources.endpoints[j].endpoint.chipSelect) {
                        fail("DUPLICATE_CONTROLLER_CHIP_SELECT", kIOReturnBadArgument, i, r.source, r.endpoint.chipSelect);
                        target->release();
                        shutdown();
                        return mFailure.result;
                    }
                }
                if (!canonicalACPIPath(target, mPaths[i])) {
                    fail("INVALID_CONTROLLER_ACPI_PATH", kIOReturnBadArgument, i, r.source);
                    target->release();
                    shutdown();
                    return mFailure.result;
                }
                mSlots[i] = slot;
                if (slot == mControllers) {
                    mTargets[slot] = target;
                    ++mControllers;
                    auto* pci = findPCI(target, owner, factory == createNativeSPIController);
                    NativeSPIControllerFailure failure{};
                    mOwners[slot] = factory(target, pci, owner, failure);
                    if (pci) {
                        pci->release();
                    }
                    if (!mOwners[slot]) {
                        ret = failure.result == kIOReturnSuccess ? kIOReturnNotReady : failure.result;
                        fail(failure.reason, ret, i, r.source, failure.detail);
                        shutdown();
                        return ret;
                    }
                    mBus[slot] = &mOwners[slot]->controller();
                } else {
                    target->release();
                }
                if (!format) {
                    ++mCount;
                    continue;
                }
                mPorts[i] = new SPIRegisterBus(mBus[slot], r.endpoint);
                if (!mPorts[i]) {
                    fail("REGISTER_BUS_ALLOCATION_FAILED", kIOReturnNoMemory, i, r.source);
                    shutdown();
                    return mFailure.result;
                }
                mRegisters[i] = new core::RegisterMap(*mPorts[i], *format, false);
                if (!mRegisters[i]) {
                    fail("REGISTER_MAP_ALLOCATION_FAILED", kIOReturnNoMemory, i, r.source);
                    shutdown();
                    return mFailure.result;
                }
                ++mCount;
            }
            return kIOReturnSuccess;
        }
        /* @return PCI device behind an ACPI controller, retained for the caller, *nullptr* if there is none or more than one */
        static IOPCIDevice* findPCI(IOACPIPlatformDevice* target, IOService* owner, bool allowWait = true) {
            auto* matching = IOService::serviceMatching("IOPCIDevice");
            auto* it = matching ? IOService::getMatchingServices(matching) : nullptr;
            if (matching) {
                matching->release();
            }
            unsigned visited = 0, castable = 0;
            IOPCIDevice* found = nullptr;
            bool duplicate = false;
            // The acpi-path property holds the registry form of the path, so both forms are needed.
            char targetPath[kACPIPathBytes]{}, targetName[kACPIPathBytes]{};
            int length = sizeof(targetPath);
            auto* plane = IORegistryEntry::getPlane("IOACPIPlane");
            const bool havePath =
                plane && target->getPath(targetPath, &length, plane) && canonicalACPIPath(targetPath, targetName, sizeof(targetName));
            while (auto* entry = it ? it->getNextObject() : nullptr) {
                ++visited;
                auto* pci = cirrus::support::pciDeviceCast(entry);
                if (pci) {
                    ++castable;
                }
                bool matches = pci && pci->getProperty("acpi-device") == target;
                if (pci && !matches && havePath) {
                    auto* path = OSDynamicCast(OSString, pci->getProperty("acpi-path"));
                    char canonical[kACPIPathBytes]{};
                    matches =
                        path && canonicalACPIPath(path->getCStringNoCopy(), canonical, sizeof(canonical)) && !strcmp(canonical, targetName);
                }
                if (matches) {
                    if (found) {
                        duplicate = true;
                        break;
                    }
                    found = pci;
                }
            }
            if (found && !duplicate) {
                found->retain();
            }
            if (it) {
                it->release();
            }
#if defined(KERNEL)
            if (owner) {
                if (allowWait) {
                    owner->setProperty("Cirrus_SPI_PCI_Initial_Visited", uint64_t(visited), 32);
                    owner->setProperty("Cirrus_SPI_PCI_Initial_Castable", uint64_t(castable), 32);
                }
                owner->setProperty("Cirrus_SPI_PCI_Visited", uint64_t(visited), 32);
                owner->setProperty("Cirrus_SPI_PCI_Castable", uint64_t(castable), 32);
                owner->setProperty("Cirrus_SPI_PCI_Target_Path", targetPath);
                owner->setProperty("Cirrus_SPI_PCI_Lookup_Status", duplicate ? "AMBIGUOUS"
                                                                   : found   ? "PRESENT"
                                                                             : "NOT_PUBLISHED_OR_UNMATCHED");
            }
            if (allowWait && !found && !duplicate && havePath && !nativeSPIControllerHasACPIContract(target)) {
                // The ACPI device can appear before its PCI device. Wait for that one path only.
                auto* waitMatching = IOService::serviceMatching("IOPCIDevice");
                auto* properties = OSDictionary::withCapacity(1);
                auto* path = OSString::withCString(targetPath);
                if (waitMatching && properties && path) {
                    properties->setObject("acpi-path", path);
                    waitMatching->setObject("IOPropertyMatch", properties);
                    if (owner) {
                        owner->setProperty("Cirrus_SPI_PCI_Lookup_Status", "WAITING_PUBLICATION");
                    }
                    auto* service = IOService::waitForMatchingService(waitMatching, kPCIPublicationTimeoutNs);
                    auto* waitedPCI = cirrus::support::pciDeviceCast(service);
                    if (waitedPCI) {
                        // Check again that exactly one device matches.
                        auto* validated = findPCI(target, owner, false);
                        if (validated == waitedPCI) {
                            found = validated;
                        } else if (validated) {
                            validated->release();
                        }
                    }
                    if (service) {
                        service->release();
                    }
                    if (owner) {
                        owner->setProperty("Cirrus_SPI_PCI_Lookup_Status",
                                           found ? "PUBLISHED_AFTER_WAIT" : "WAIT_TIMEOUT_OR_ASSOCIATION_REJECTED");
                    }
                } else if (owner) {
                    owner->setProperty("Cirrus_SPI_PCI_Lookup_Status", "WAIT_ALLOCATION_FAILED");
                }
                OSSafeReleaseNULL(path);
                OSSafeReleaseNULL(properties);
                OSSafeReleaseNULL(waitMatching);
            }
#else
            (void)allowWait;
            (void)owner;
            (void)visited;
            (void)castable;
#endif
            return duplicate ? nullptr : found;
        }
        const char* controllerSource(size_t slot) const {
            for (size_t i = 0; i < mCount; ++i) {
                if (mSlots[i] == slot) {
                    return mPaths[i];
                }
            }
            return "";
        }

        IOReturn fail(const char* reason, IOReturn result, size_t index = 0, const char* source = nullptr, uint32_t detail = 0) {
            mFailure = {};
            mFailure.reason = reason;
            mFailure.result = result;
            mFailure.index = index;
            mFailure.detail = detail;
            if (source) {
                size_t n = strlen(source);
                if (n >= sizeof(mFailure.source)) {
                    n = sizeof(mFailure.source) - 1;
                }
                memcpy(mFailure.source, source, n);
            }
            return result;
        }
        Failure mFailure{};
        ACPISPIResources mResources{};
        size_t mCount{0}, mControllers{0};
        // Next controller that *resume* powers up.
        size_t mResumeSlot{0};
        uint64_t mResumeStartedMs{0};
        bool mAuthorized{false};
        bool mWritable{false};
        const platform::FirmwareResetSequence* mResetSequence{nullptr};
        IOACPIPlatformDevice* mTargets[ACPISPIResources::kMaxEndpoints]{};
        NativeSPIControllerOwner* mOwners[ACPISPIResources::kMaxEndpoints]{};
        SPIController* mBus[ACPISPIResources::kMaxEndpoints]{};
        core::RegisterMap* mRegisters[ACPISPIResources::kMaxEndpoints]{};
        SPIRegisterBus* mPorts[ACPISPIResources::kMaxEndpoints]{};
        size_t mSlots[ACPISPIResources::kMaxEndpoints]{};
        char mPaths[ACPISPIResources::kMaxEndpoints][kACPIPathBytes]{};
    };
}
