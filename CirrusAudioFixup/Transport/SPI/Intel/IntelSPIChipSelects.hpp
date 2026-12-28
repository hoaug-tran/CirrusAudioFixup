// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Diagnostics/ACPIObjectEvidence.hpp"
#include "Diagnostics/PropertyPublishing.hpp"
#include "Platform/ACPI/ACPIDeviceProperties.hpp"
#include "Platform/ACPI/ACPIGPIOReference.hpp"
#include "Transport/GPIO/MappedGPIOWindow.hpp"
#include "Transport/SPI/Intel/IntelGPIOInput.hpp"

namespace cirrus::transport::intel {
    /* GPIO chip selects of an Intel SPI controller, listed in its cs-gpios property
     *
     * The GPIO controllers stay open for exclusive access between *bind* and
     * *shutdown*. The same lease serves the reset and speaker ID pins of the
     * amplifier. The SPI controller serializes all calls.
     */
    class IntelSPIChipSelects {
      public:
        static constexpr size_t kCapacity = ACPIGPIOReference::kMaxReferences;
        /* Called at each step of *bind* with the owner, the step and its result */
        using Trace = void (*)(IOService*, const char*, IOReturn);
        IntelSPIChipSelects() = default;
        IntelSPIChipSelects(const IntelSPIChipSelects&) = delete;
        IntelSPIChipSelects& operator=(const IntelSPIChipSelects&) = delete;
        ~IntelSPIChipSelects() { shutdown(); }
        /* Reads cs-gpios and sets every chip select inactive
         * @controller ACPI device of the SPI controller
         * @owner Service that opens the GPIO controllers and receives the diagnostics
         * @trace Optional progress callback
         * @captureReset *true* to also publish the state of the reset pins
         *
         * No output changes before all chip selects are resolved. A controller without
         * cs-gpios uses its native chip selects. Call *shutdown* after a failure.
         *
         * @return *kIOReturnSuccess* on success, an error code otherwise
         */
        IOReturn bind(IOACPIPlatformDevice* controller, IOService* owner, Trace trace = nullptr, bool captureReset = false) {
            if (!controller || !owner || mOwner) {
                return kIOReturnBadArgument;
            }
            mOwner = owner;
            mTrace = trace;
            ACPIDeviceProperties properties;
            report("CS_DSD_BEGIN");
            auto result = properties.load(controller, owner);
            diagnostics::ACPIObjectEvidence::publish(owner, "Cirrus_SPI_DSD", properties.object());
            owner->setProperty("Cirrus_Intel_SPI_CS_DSD_Reason", properties.reason());
            owner->setProperty("Cirrus_ACPI_Interpreter_Setup", __atomic_load_n(&nativePropertySetupState, __ATOMIC_ACQUIRE));
            owner->setProperty("Cirrus_ACPI_Interpreter_State",
                               __atomic_load_n(&nativePropertyEvaluator, __ATOMIC_ACQUIRE) ? "READY" : "UNAVAILABLE");
            owner->setProperty("Cirrus_Intel_SPI_CS_DSD_Source", properties.source());
            owner->setProperty("Cirrus_Intel_SPI_CS_DSD_Native_Object_Type", properties.nativeObjectType());
            diagnostics::publishNumber(*owner, "Cirrus_Intel_SPI_CS_DSD_Reference_Return", properties.referenceReturn());
            diagnostics::publishNumber(*owner, "Cirrus_Intel_SPI_CS_DSD_Validate_Return", properties.validationReturn());
            diagnostics::publishNumber(*owner, "Cirrus_Intel_SPI_CS_DSD_Evaluate_Return", properties.evaluationReturn());
            owner->setProperty("Cirrus_Intel_SPI_CS_DSD_Object_Type", ACPIDeviceProperties::objectType(properties.object()));
            diagnostics::publishNumber(*owner, "Cirrus_Intel_SPI_CS_DSD_Failure_Index", properties.failureIndex());
            auto* root = OSDynamicCast(OSArray, properties.object());
            if (root) {
                diagnostics::publishNumber(*owner, "Cirrus_Intel_SPI_CS_DSD_Root_Count", root->getCount());
                if (root->getCount()) {
                    auto* uuid = root->getObject(0);
                    owner->setProperty("Cirrus_Intel_SPI_CS_DSD_UUID_Type", ACPIDeviceProperties::objectType(uuid));
                    auto* bytes = OSDynamicCast(OSData, uuid);
                    if (bytes && bytes->getLength() <= 16) {
                        owner->setProperty("Cirrus_Intel_SPI_CS_DSD_UUID", bytes);
                    }
                }
            }
            report("CS_DSD_END", result);
            if (result != kIOReturnSuccess) {
                return result;
            }
            auto* object = properties.get("cs-gpios");
            owner->setProperty("Cirrus_Intel_SPI_CS_Value_Type", ACPIDeviceProperties::objectType(object));
            if (!object) {
                return kIOReturnSuccess;
            }
            auto* values = OSDynamicCast(OSArray, object);
            if (values) {
                diagnostics::publishNumber(*owner, "Cirrus_Intel_SPI_CS_Value_Count", values->getCount());
            }
            if (!values || !values->getCount() || values->getCount() > kCapacity * ACPIGPIOReference::kFields) {
                return kIOReturnUnsupported;
            }
            for (unsigned i = 0; i < values->getCount();) {
                diagnostics::publishNumber(*owner, "Cirrus_Intel_SPI_CS_Value_Index", i);
                owner->setProperty("Cirrus_Intel_SPI_CS_Entry_Type", ACPIDeviceProperties::objectType(values->getObject(i)));
                if (mCount == kCapacity) {
                    return kIOReturnUnsupported;
                }
                auto& line = mLines[mCount++];
                auto* native = OSDynamicCast(OSNumber, values->getObject(i));
                if (native) {
                    if (native->unsigned64BitValue()) {
                        return kIOReturnUnsupported;
                    }
                    ++i;
                    continue;
                }
                if (values->getCount() - i < ACPIGPIOReference::kFields) {
                    return kIOReturnUnsupported;
                }
                ACPIGPIOReference reference;
                if (!readGPIOReference(values, i, reference)) {
                    return kIOReturnUnsupported;
                }
                owner->setProperty("Cirrus_SPI_CS_Resource_Index", uint64_t(reference.resource), 64);
                owner->setProperty("Cirrus_SPI_CS_Pin_Index", uint64_t(reference.pin), 64);
                owner->setProperty("Cirrus_SPI_CS_Active_Low", uint64_t(reference.activeLow), 64);
                // The polarity comes from the SPI resource, which is always active low here.
                // Linux ignores the GPIO flag for chip selects as well.
                auto* source = resolveACPIReference(controller, values->getObject(i));
                if (!source) {
                    return kIOReturnNotFound;
                }
                OSObject* crs = nullptr;
                report("CS_CRS_BEGIN");
                result = source->evaluateObject("_CRS", &crs);
                diagnostics::ACPIObjectEvidence::publish(owner, "Cirrus_SPI_CS_CRS", crs);
                report("CS_CRS_END", result);
                auto* bytes = OSDynamicCast(OSData, crs);
                ACPIGPIOResource gpio{};
                const bool decoded = result == kIOReturnSuccess && bytes &&
                                     parseACPIGPIOResource(static_cast<const uint8_t*>(bytes->getBytesNoCopy()), bytes->getLength(),
                                                           reference.resource, reference.pin, gpio);
                OSSafeReleaseNULL(crs);
                auto* provider = decoded ? resolveACPIDevice(source, gpio.source) : nullptr;
                diagnostics::publishNumber(*owner, "Cirrus_SPI_CS_CRS_Decoded", decoded);
                if (decoded) {
                    owner->setProperty("Cirrus_SPI_CS_GPIO_Source", gpio.source);
                    diagnostics::publishNumber(*owner, "Cirrus_SPI_CS_GPIO_Pin", gpio.pin);
                }
                if (!provider) {
                    source->release();
                    return decoded ? kIOReturnNotFound : kIOReturnUnsupported;
                }
                result = bindLine(line, provider, gpio.pin);
                provider->release();
                if (result == kIOReturnSuccess && captureReset) {
                    observeReset(source);
                }
                source->release();
                if (result != kIOReturnSuccess) {
                    publishEvidence();
                    return result;
                }
                i += ACPIGPIOReference::kFields;
            }
            report("CS_INACTIVE_BEGIN");
            result = deselectAll();
            report("CS_INACTIVE_END", result);
            publishEvidence();
            return result;
        }
        void publishEvidence() const {
            if (!mOwner) {
                return;
            }
            for (size_t i = 0; i < mCount; ++i) {
                const auto& e = mLines[i].output.evidence();
                char key[96]{};
                snprintf(key, sizeof(key), "Cirrus_SPI_GPIO_%u_Reason", unsigned(i));
                mOwner->setProperty(key, e.reason);
                const char* names[] = {"Revision",         "Padbar",           "Ownership", "LockTx",           "Config",
                                       "Offset",           "Written",          "Readback",  "Logical0_Written", "Logical0_Readback",
                                       "Logical1_Written", "Logical1_Readback"};
                const uint32_t values[] = {e.revision,        e.padbar,           e.ownership,       e.lockTx,
                                           e.config,          e.offset,           e.written,         e.readback,
                                           e.logical0Written, e.logical0Readback, e.logical1Written, e.logical1Readback};
                for (unsigned j = 0; j < sizeof(values) / sizeof(values[0]); ++j) {
                    snprintf(key, sizeof(key), "Cirrus_SPI_GPIO_%u_%s", unsigned(i), names[j]);
                    diagnostics::publishNumber(*mOwner, key, values[j]);
                }
            }
        }
        size_t count() const { return mCount; }
        bool usesGPIO(size_t index) const { return index < mCount && mLines[index].gpio; }
        uint16_t pin(size_t index) const { return index < mCount ? mLines[index].pin : 0; }
        SPIChipSelect* select(uint32_t index) { return index < mCount && mLines[index].gpio ? &mLines[index].output : nullptr; }
        /* Checks that the GPIO controllers are powered
         *
         * Evaluates ACPI methods, which may sleep. Must not be called with the SPI
         * transaction lock held.
         *
         * @return *kIOReturnSuccess* or *kIOReturnNotReady*
         */
        IOReturn validatePower() const {
            // Runs before every frame. Chip selects usually share one controller, which is asked once.
            const IOACPIPlatformDevice* checked = nullptr;
            for (size_t i = 0; i < mCount; ++i) {
                if (!mLines[i].gpio || mLines[i].provider == checked) {
                    continue;
                }
                if (!isACPIDevicePowered(mLines[i].provider)) {
                    return kIOReturnNotReady;
                }
                checked = mLines[i].provider;
            }
            return kIOReturnSuccess;
        }
        /* Checks the pad configuration of every chip select. Only reads registers, so the SPI transaction lock may be held. */
        IOReturn validateOutputs() const {
            for (size_t i = 0; i < mCount; ++i) {
                if (!mLines[i].gpio) {
                    continue;
                }
                const auto result = mLines[i].output.validate();
                if (result != kIOReturnSuccess) {
                    return result;
                }
            }
            return kIOReturnSuccess;
        }
        /* Drives every GPIO chip select to its inactive level
         *
         * Only accesses registers, so the SPI transaction lock may be held.
         *
         * @return *kIOReturnSuccess* on success, or the first error
         */
        IOReturn deselectAll() {
            for (size_t i = 0; i < mCount; ++i) {
                if (!mLines[i].gpio) {
                    continue;
                }
                const auto result = mLines[i].output.setActive(false);
                if (result != kIOReturnSuccess) {
                    return result;
                }
            }
            return kIOReturnSuccess;
        }
        IOReturn validate() const {
            const auto result = validatePower();
            return result == kIOReturnSuccess ? validateOutputs() : result;
        }
        /* Reads an input pin of the amplifier, such as a speaker ID strap
         * @source ACPI device of the amplifier
         * @property Name of the GPIO property
         * @index Index of the reference in the property
         * @value Receives the logical level, *0* or *1*
         *
         * The pin must belong to a GPIO controller that already drives a chip select.
         *
         * @return *kIOReturnSuccess* on success, an error code otherwise
         */
        IOReturn readGPIO(IOACPIPlatformDevice* source, const char* property, size_t index, uint32_t& value) {
            value = 0;
            auto result = validatePower();
            if (result != kIOReturnSuccess || !source || !property || index >= kCapacity) {
                return result != kIOReturnSuccess ? result : kIOReturnBadArgument;
            }
            ACPIDeviceProperties properties;
            result = properties.load(source, mOwner);
            if (result != kIOReturnSuccess) {
                return result;
            }
            auto* values = OSDynamicCast(OSArray, properties.get(property));
            ACPIGPIOReference reference;
            if (index >= countGPIOReferences(values) ||
                !readGPIOReference(values, unsigned(index) * ACPIGPIOReference::kFields, reference)) {
                return kIOReturnUnsupported;
            }
            ACPIGPIOResource gpio{};
            auto* device = resolveACPIReference(source, values->getObject(unsigned(index) * ACPIGPIOReference::kFields));
            auto* provider = resolveACPIGPIOProvider(device, reference.resource, reference.pin, gpio, GPIOUse::Input);
            OSSafeReleaseNULL(device);
            if (!provider) {
                return kIOReturnUnsupported;
            }
            Line* mapped = nullptr;
            IntelGPIOPad pad{};
            result = ownedCommunity(provider, gpio.pin, mapped, pad);
            IntelGPIOInputEvidence evidence;
            evidence.reason = "COMMUNITY_UNAVAILABLE";
            if (result == kIOReturnSuccess) {
                result = readIntelGPIOInput(*mapped, mapped->map->getLength(), pad, reference.activeLow, value, evidence);
            }
            provider->release();
            if (mOwner) {
                mOwner->setProperty("Cirrus_GPIO_Input_Property", property);
                diagnostics::publishNumber(*mOwner, "Cirrus_GPIO_Input_Index", index);
                diagnostics::publishNumber(*mOwner, "Cirrus_GPIO_Input_Pin", gpio.pin);
                mOwner->setProperty("Cirrus_GPIO_Input_Reason", evidence.reason);
                diagnostics::publishNumber(*mOwner, "Cirrus_GPIO_Input_Config", evidence.config);
                diagnostics::publishNumber(*mOwner, "Cirrus_GPIO_Input_Ownership", evidence.ownership);
                diagnostics::publishNumber(*mOwner, "Cirrus_GPIO_Input_Memory_Index", pad.memoryIndex);
                diagnostics::publishNumber(*mOwner, "Cirrus_GPIO_Input_Return", result);
                if (result == kIOReturnSuccess) {
                    diagnostics::publishNumber(*mOwner, "Cirrus_GPIO_Input_Value", value);
                }
            }
            return result;
        }
        /* Attaches to the output pins listed in a GPIO property, such as reset-gpios
         * @source ACPI device of the amplifier
         * @property Name of the GPIO property
         *
         * A pin that is listed more than once is used once. Chip select pins are
         * rejected. No level changes here.
         *
         * @return *kIOReturnSuccess* on success, an error code otherwise. The group is empty after a failure.
         */
        IOReturn prepareGPIOGroup(IOACPIPlatformDevice* source, const char* property) {
            clearGPIOGroup();
            if (!source || !property || !mOwner) {
                return kIOReturnBadArgument;
            }
            const auto reject = [&](IOReturn result) {
                clearGPIOGroup();
                return result;
            };
            auto result = validatePower();
            if (result != kIOReturnSuccess) {
                return result;
            }
            ACPIDeviceProperties properties;
            result = properties.load(source, mOwner);
            if (result != kIOReturnSuccess) {
                return result;
            }
            auto* values = OSDynamicCast(OSArray, properties.get(property));
            const unsigned references = countGPIOReferences(values);
            if (!references) {
                return kIOReturnUnsupported;
            }
            for (unsigned i = 0; i < references; ++i) {
                ACPIGPIOReference reference;
                if (!readGPIOReference(values, i * ACPIGPIOReference::kFields, reference)) {
                    return reject(kIOReturnUnsupported);
                }
                ACPIGPIOResource gpio{};
                auto* device = resolveACPIReference(source, values->getObject(i * ACPIGPIOReference::kFields));
                auto* provider = resolveACPIGPIOProvider(device, reference.resource, reference.pin, gpio, GPIOUse::Output);
                OSSafeReleaseNULL(device);
                if (!provider) {
                    return reject(kIOReturnUnsupported);
                }
                bool collision = false;
                for (size_t j = 0; j < mCount; ++j) {
                    auto& line = mLines[j];
                    if (line.provider != provider || !line.gpio) {
                        continue;
                    }
                    collision |= line.pin == gpio.pin;
                }
                Line* mapped = nullptr;
                IntelGPIOPad pad{};
                result = collision ? kIOReturnNotPermitted : ownedCommunity(provider, gpio.pin, mapped, pad);
                provider->release();
                if (result != kIOReturnSuccess) {
                    return reject(result);
                }
                bool duplicate = false;
                for (size_t j = 0; j < mGPIOCount; ++j) {
                    if (mGPIO[j].line->provider == mapped->provider && mGPIO[j].pin == gpio.pin) {
                        if (mGPIO[j].activeLow != reference.activeLow) {
                            return reject(kIOReturnBadArgument);
                        }
                        duplicate = true;
                    }
                }
                if (duplicate) {
                    continue;
                }
                auto& output = mGPIO[mGPIOCount++];
                output.line = mapped;
                output.pin = gpio.pin;
                output.activeLow = reference.activeLow;
                if (!lookupIntelGPIOPad(mapped->identity, gpio.pin, pad)) {
                    return reject(kIOReturnUnsupported);
                }
                result = output.output.bind(*mapped, mapped->map->getLength(), pad, output.activeLow);
                diagnostics::publishNumber(*mOwner, "Cirrus_SPI_GPIO_Group_Prepare_Pin", gpio.pin);
                diagnostics::publishNumber(*mOwner, "Cirrus_SPI_GPIO_Group_Prepare_Return", result);
                mOwner->setProperty("Cirrus_SPI_GPIO_Group_Prepare_Reason", output.output.evidence().reason);
                if (result != kIOReturnSuccess) {
                    return reject(result);
                }
            }
            diagnostics::publishNumber(*mOwner, "Cirrus_SPI_GPIO_Group_Unique_Pins", mGPIOCount);
            mOwner->setProperty("Cirrus_SPI_GPIO_Group_Property", property);
            return kIOReturnSuccess;
        }
        void publishGPIOGroupEvidence() const {
            if (!mOwner) {
                return;
            }
            mOwner->setProperty("Cirrus_SPI_GPIO_Group_Observation", "PAD_TX_LATCH_READBACK_NOT_EXTERNAL_WAVEFORM");
            for (size_t i = 0; i < mGPIOCount; ++i) {
                const auto& e = mGPIO[i].output.evidence();
                char key[80]{};
                const char* fields[]{"Pin",
                                     "Offset",
                                     "Config",
                                     "Written",
                                     "Readback",
                                     "Logical0_Written",
                                     "Logical0_Readback",
                                     "Logical1_Written",
                                     "Logical1_Readback",
                                     "Revision",
                                     "Padbar",
                                     "Ownership",
                                     "LockTx"};
                const uint32_t values[]{mGPIO[i].pin,      e.offset,           e.config,          e.written,          e.readback,
                                        e.logical0Written, e.logical0Readback, e.logical1Written, e.logical1Readback, e.revision,
                                        e.padbar,          e.ownership,        e.lockTx};
                for (unsigned j = 0; j < sizeof(values) / sizeof(values[0]); ++j) {
                    snprintf(key, sizeof(key), "Cirrus_SPI_GPIO_Group_%u_%s", unsigned(i), fields[j]);
                    diagnostics::publishNumber(*mOwner, key, values[j]);
                }
                snprintf(key, sizeof(key), "Cirrus_SPI_GPIO_Group_%u_Reason", unsigned(i));
                mOwner->setProperty(key, e.reason);
            }
        }
        /* Sets every pin of the prepared group to a logical level
         *
         * A pin that fails does not keep the others from being driven, so that a reset is
         * always released on the pins that still can be.
         *
         * @return *kIOReturnSuccess* on success, *kIOReturnNotReady* without a group, or the first error
         */
        IOReturn writeGPIOGroup(bool logicalLevel) {
            if (!mGPIOCount) {
                return kIOReturnNotReady;
            }
            IOReturn result = kIOReturnSuccess;
            for (size_t i = 0; i < mGPIOCount; ++i) {
                const auto written = mGPIO[i].output.setActive(logicalLevel);
                if (result == kIOReturnSuccess) {
                    result = written;
                }
            }
            return result;
        }
        void shutdown() {
            clearGPIOGroup();
            // Release additional community maps before closing their provider.
            for (size_t i = mCommunityCount; i > 0; --i) {
                auto& line = mCommunities[i - 1];
                OSSafeReleaseNULL(line.map);
                OSSafeReleaseNULL(line.provider);
            }
            mCommunityCount = 0;
            for (size_t i = mCount; i > 0; --i) {
                auto& line = mLines[i - 1];
                line.output.unbind();
                OSSafeReleaseNULL(line.map);
                if (line.opened) {
                    line.provider->close(mOwner);
                }
                OSSafeReleaseNULL(line.provider);
                line.gpio = line.opened = false;
            }
            mCount = 0;
            mOwner = nullptr;
            mTrace = nullptr;
        }

      private:
        void clearGPIOGroup() {
            for (size_t i = 0; i < mGPIOCount; ++i) {
                mGPIO[i].output.unbind();
            }
            mGPIOCount = 0;
        }
        /* Publishes the state of the reset pins of an amplifier. Nothing is written. */
        void observeReset(IOACPIPlatformDevice* source) {
            mOwner->setProperty("Cirrus_SPI_Reset_Observation", "PAD_TX_LATCH_READBACK_NOT_EXTERNAL_WAVEFORM");
            ACPIDeviceProperties properties;
            const auto result = properties.load(source, mOwner);
            diagnostics::publishNumber(*mOwner, "Cirrus_SPI_Reset_Properties_Return", result);
            mOwner->setProperty("Cirrus_SPI_Reset_Properties_Reason", properties.reason());
            mOwner->setProperty("Cirrus_SPI_Reset_Properties_Source", properties.source());
            mOwner->setProperty("Cirrus_SPI_Reset_Observed_When", "CHIP_SELECT_BIND_BEFORE_RESET");
            auto* values = OSDynamicCast(OSArray, properties.get("reset-gpios"));
            const unsigned references = countGPIOReferences(values);
            mOwner->setProperty("Cirrus_SPI_Reset_Status", "PROPERTIES_UNAVAILABLE");
            if (result != kIOReturnSuccess) {
                return;
            }
            if (!references) {
                mOwner->setProperty("Cirrus_SPI_Reset_Status", "MISSING_OR_INVALID_REFERENCE");
                return;
            }
            for (unsigned i = 0; i < references; ++i) {
                char key[80]{};
                const auto publish = [&](const char* field, uint32_t value) {
                    snprintf(key, sizeof(key), "Cirrus_SPI_Reset_%u_%s", i, field);
                    diagnostics::publishNumber(*mOwner, key, value);
                };
                ACPIGPIOReference reference;
                if (!readGPIOReference(values, i * ACPIGPIOReference::kFields, reference)) {
                    mOwner->setProperty("Cirrus_SPI_Reset_Status", "INVALID_REFERENCE");
                    return;
                }
                ACPIGPIOResource gpio{};
                IOReturn crsResult = kIOReturnNotFound;
                auto* device = resolveACPIReference(source, values->getObject(i * ACPIGPIOReference::kFields));
                auto* provider = resolveACPIGPIOProvider(device, reference.resource, reference.pin, gpio, GPIOUse::Output, &crsResult);
                OSSafeReleaseNULL(device);
                publish("CRS_Return", uint32_t(crsResult));
                const char* state = "NO_OWNED_COMMUNITY";
                if (provider) {
                    publish("Pin", gpio.pin);
                    publish("ActiveLow", reference.activeLow);
                    Line* line = nullptr;
                    IntelGPIOPad pad{};
                    const auto mapping = ownedCommunity(provider, gpio.pin, line, pad);
                    publish("Map_Return", uint32_t(mapping));
                    if (mapping == kIOReturnSuccess) {
                        publish("Memory_Index", pad.memoryIndex);
                        IntelGPIOOutput observer;
                        const auto observed = observer.bind(*line, line->map->getLength(), pad, reference.activeLow);
                        const auto& evidence = observer.evidence();
                        publish("Return", uint32_t(observed));
                        publish("Config", evidence.config);
                        publish("Offset", evidence.offset);
                        publish("Ownership", evidence.ownership);
                        publish("LockTx", evidence.lockTx);
                        state = evidence.reason;
                        if (observed == kIOReturnSuccess) {
                            publish("PhysicalLevel", evidence.config & gpio_registers::kTxState);
                            publish("LogicalLevel", (evidence.config & gpio_registers::kTxState) ^ uint32_t(reference.activeLow));
                            state = "OBSERVED_WITHOUT_WRITES";
                        }
                    } else if (mapping == kIOReturnNoResources) {
                        state = "COMMUNITY_MAP_FAILED";
                    }
                    provider->release();
                }
                snprintf(key, sizeof(key), "Cirrus_SPI_Reset_%u_Status", i);
                mOwner->setProperty(key, state);
            }
            mOwner->setProperty("Cirrus_SPI_Reset_Status", "REFERENCE_SCAN_COMPLETE");
        }
        void report(const char* stage, IOReturn result = kIOReturnSuccess) const {
            if (mOwner) {
                mOwner->setProperty("Cirrus_Intel_SPI_CS_Stage", stage);
                diagnostics::publishNumber(*mOwner, "Cirrus_Intel_SPI_CS_Stage_Return", result);
            }
            if (mTrace) {
                mTrace(mOwner, stage, result);
            }
        }
        /* A chip select pin, or a further register community of the same GPIO controller
         * @identity ACPI ID that selects the register layout
         * @gpio *true* once the pin can be used as chip select
         * @opened *true* if this line opened *provider* and must close it
         */
        struct Line final : MappedGPIOWindow {
            IOACPIPlatformDevice* provider{nullptr};
            IntelGPIOOutput output;
            uint16_t pin{0};
            uint8_t memoryIndex{0};
            char identity[16]{};
            bool gpio{false}, opened{false};
        };
        /* Finds or maps the registers of a pin on a GPIO controller that is already open
         * @output Receives the line that holds the mapping
         * @pad Receives the register position of the pin
         *
         * @return *kIOReturnSuccess* on success, an error code otherwise
         */
        IOReturn ownedCommunity(IOACPIPlatformDevice* provider, uint16_t pin, Line*& output, IntelGPIOPad& pad) {
            output = nullptr;
            const Line* lease = nullptr;
            for (size_t i = 0; i < mCount; ++i) {
                auto& line = mLines[i];
                if (line.provider != provider || !line.gpio || !lookupIntelGPIOPad(line.identity, pin, pad)) {
                    continue;
                }
                lease = &line;
                if (line.memoryIndex == pad.memoryIndex) {
                    output = &line;
                    return kIOReturnSuccess;
                }
            }
            if (!lease) {
                return kIOReturnUnsupported;
            }
            for (size_t i = 0; i < mCommunityCount; ++i) {
                auto& line = mCommunities[i];
                if (line.provider == provider && line.memoryIndex == pad.memoryIndex) {
                    output = &line;
                    return kIOReturnSuccess;
                }
            }
            if (mCommunityCount == kCapacity) {
                return kIOReturnNoResources;
            }
            if (!isACPIDevicePowered(provider)) {
                return kIOReturnNotReady;
            }
            auto* map = provider->mapDeviceMemoryWithIndex(pad.memoryIndex);
            if (!isRegisterMap(map)) {
                OSSafeReleaseNULL(map);
                return kIOReturnNoResources;
            }
            auto& line = mCommunities[mCommunityCount++];
            line.provider = provider;
            provider->retain();
            line.map = map;
            line.memoryIndex = pad.memoryIndex;
            snprintf(line.identity, sizeof(line.identity), "%s", lease->identity);
            output = &line;
            return kIOReturnSuccess;
        }
        /* Opens the GPIO controller of a chip select, maps its registers and attaches to the pin */
        IOReturn bindLine(Line& line, IOACPIPlatformDevice* provider, uint16_t pin) {
            OSObject* object = nullptr;
            auto result = provider->evaluateObject("_HID", &object);
            auto* hid = OSDynamicCast(OSString, object);
            IntelGPIOPad pad{};
            mOwner->setProperty("Cirrus_SPI_GPIO_HID", hid ? hid->getCStringNoCopy() : "UNAVAILABLE");
            diagnostics::publishNumber(*mOwner, "Cirrus_SPI_GPIO_HID_Return", result);
            ACPIDeviceProperties native;
            const auto nativeResult = native.load(provider, mOwner);
            diagnostics::publishNumber(*mOwner, "Cirrus_SPI_GPIO_Properties_Return", nativeResult);
            mOwner->setProperty("Cirrus_SPI_GPIO_Properties_Reason", native.reason());
            mOwner->setProperty("Cirrus_SPI_GPIO_Properties_Source", native.source());
            diagnostics::publishNumber(*mOwner, "Cirrus_SPI_GPIO_DSD_Validate_Return", native.validationReturn());
            diagnostics::publishNumber(*mOwner, "Cirrus_SPI_GPIO_DSD_Evaluate_Return", native.evaluationReturn());
            diagnostics::publishNumber(*mOwner, "Cirrus_SPI_GPIO_DSD_Reference_Return", native.referenceReturn());
            mOwner->setProperty("Cirrus_SPI_GPIO_DSD_Native_Object_Type", native.nativeObjectType());
            diagnostics::ACPIObjectEvidence::publish(mOwner, "Cirrus_SPI_GPIO_DSD", native.object());
            // A GPIO controller with a supported _HID needs no _DSD.
            IntelGPIOPad nativePad{};
            const bool nativeIdentity = result == kIOReturnSuccess && hid && lookupIntelGPIOPad(hid->getCStringNoCopy(), pin, nativePad);
            const bool absentMetadata = native.missingNativeMetadata();
            if (nativeResult != kIOReturnSuccess && !(nativeIdentity && absentMetadata)) {
                OSSafeReleaseNULL(object);
                return nativeResult;
            }
            auto* physical = nativeResult == kIOReturnSuccess ? OSDynamicCast(OSString, native.get("cirrus,gpio-controller-hid")) : nullptr;
            // An SSDT may change _HID for another driver and keep the original ID in this property.
            const char* identity = physical ? physical->getCStringNoCopy() : hid ? hid->getCStringNoCopy() : nullptr;
            mOwner->setProperty("Cirrus_SPI_GPIO_Identity_Source", physical ? "FIRMWARE_METADATA" : "ACPI_HID");
            mOwner->setProperty("Cirrus_SPI_GPIO_Physical_HID", identity ? identity : "UNAVAILABLE");
            const bool supported = result == kIOReturnSuccess && hid && lookupIntelGPIOPad(identity, pin, pad);
            if (supported) {
                snprintf(line.identity, sizeof(line.identity), "%s", identity);
                line.memoryIndex = pad.memoryIndex;
            }
            OSSafeReleaseNULL(object);
            const auto status = provider->getDeviceStatus();
            diagnostics::publishNumber(*mOwner, "Cirrus_SPI_GPIO_Device_Status", status);
            diagnostics::publishNumber(*mOwner, "Cirrus_SPI_GPIO_Profile_Supported", supported);
            if (!supported || !isACPIDeviceEnabled(uint32_t(status))) {
                return kIOReturnUnsupported;
            }
            diagnostics::publishNumber(*mOwner, "Cirrus_SPI_GPIO_Memory_Index", pad.memoryIndex);
            diagnostics::publishNumber(*mOwner, "Cirrus_SPI_GPIO_Pad", pad.pad);
            diagnostics::publishNumber(*mOwner, "Cirrus_SPI_GPIO_Group", pad.group);
            if (!isACPIDevicePowered(provider)) {
                return kIOReturnNotReady;
            }
            bool alreadyOpen = false;
            for (size_t i = 0; i + 1 < mCount; ++i) {
                const auto& previous = mLines[i];
                if (previous.provider == provider) {
                    if (previous.pin == pin) {
                        return kIOReturnBadArgument;
                    }
                    alreadyOpen = true;
                }
            }
            line.provider = provider;
            provider->retain();
            if (!alreadyOpen) {
                diagnostics::publishNumber(*mOwner, "Cirrus_SPI_GPIO_Already_Open", provider->isOpen());
                if (provider->isOpen() || !provider->open(mOwner)) {
                    return kIOReturnExclusiveAccess;
                }
                line.opened = true;
            }
            line.pin = pin;
            report("GPIO_MAP_BEGIN");
            line.map = provider->mapDeviceMemoryWithIndex(pad.memoryIndex);
            report("GPIO_MAP_END", line.map ? kIOReturnSuccess : kIOReturnNoResources);
            if (!isRegisterMap(line.map)) {
                return kIOReturnNoResources;
            }
            report("GPIO_MMIO_VALIDATE_BEGIN");
            result = line.output.bind(line, line.map->getLength(), pad, true);
            report("GPIO_MMIO_VALIDATE_END", result);
            if (result == kIOReturnSuccess) {
                line.gpio = true;
            }
            return result;
        }
        Line mLines[kCapacity];
        Line mCommunities[kCapacity];
        size_t mCommunityCount{0};
        struct GPIOOutput {
            IntelGPIOOutput output;
            Line* line{nullptr};
            uint16_t pin{0};
            bool activeLow{false};
        };
        GPIOOutput mGPIO[kCapacity];
        size_t mGPIOCount{0};
        size_t mCount{0};
        IOService* mOwner{nullptr};
        Trace mTrace{nullptr};
    };
}
