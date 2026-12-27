// SPDX-License-Identifier: GPL-2.0-only
// Reads and resets GPIO pins that are described by ACPI resources.
#pragma once
#include "Platform/ACPI/ACPIDeviceProperties.hpp"
#include "Platform/ACPI/ACPIGPIOReference.hpp"
#include "Transport/GPIO/AMDGPIOInput.hpp"
#include "Transport/GPIO/AMDGPIOOutput.hpp"
#include "Transport/GPIO/MappedGPIOWindow.hpp"
#include "Transport/SPI/Intel/IntelGPIOInput.hpp"

namespace cirrus::transport {
    // Longest controller _HID, including the terminator.
    inline constexpr size_t kControllerHIDBytes = 16;

    inline bool isSupportedGPIOController(const char* hid) { return amd::supportsGPIO(hid) || intel::supportsGPIO(hid); }

    /* Finds the hardware ID of a GPIO controller
     * @hid Receives the ID
     * @maxLen Size of *hid* in bytes
     *
     * _HID, _CID and the registry name are tried in this order. The first ID with
     * driver support wins, otherwise the first ID found.
     *
     * @return *true* if an ID was found, even if it is not supported
     */
    inline bool extractGPIOProviderHID(IOACPIPlatformDevice* provider, char* hid, size_t maxLen) {
        if (!provider || !hid || maxLen < 2) {
            return false;
        }
        hid[0] = '\0';
        const auto accept = [&](OSObject* object) {
            char candidate[kControllerHIDBytes]{};
            if (auto* text = OSDynamicCast(OSString, object)) {
                if (const char* characters = text->getCStringNoCopy()) {
                    snprintf(candidate, sizeof(candidate), "%s", characters);
                }
            } else if (auto* data = OSDynamicCast(OSData, object)) {
                const size_t length = data->getLength() < sizeof(candidate) - 1 ? data->getLength() : sizeof(candidate) - 1;
                if (length && data->getBytesNoCopy()) {
                    memcpy(candidate, data->getBytesNoCopy(), length);
                }
            }
            const bool supported = isSupportedGPIOController(candidate);
            if (candidate[0] && (supported || !hid[0])) {
                snprintf(hid, maxLen, "%s", candidate);
            }
            return supported;
        };
        constexpr const char* kIdentityMethods[]{"_HID", "_CID"};
        for (const char* method : kIdentityMethods) {
            OSObject* object = nullptr;
            const bool supported = provider->evaluateObject(method, &object) == kIOReturnSuccess && object && accept(object);
            OSSafeReleaseNULL(object);
            if (supported) {
                return true;
            }
        }
        accept(provider->getProperty("name"));
        return hid[0] != '\0';
    }

    /* Controller and registers of one pin
     * @provider GPIO controller, retained
     * @pad Register position on an Intel controller
     */
    struct ACPIGPIOTarget {
        ACPIGPIOResource gpio{};
        IOACPIPlatformDevice* provider{nullptr};
        intel::IntelGPIOPad pad{};
        bool isAMD{false};

        ACPIGPIOTarget() = default;
        ACPIGPIOTarget(const ACPIGPIOTarget&) = delete;
        ACPIGPIOTarget& operator=(const ACPIGPIOTarget&) = delete;
        ~ACPIGPIOTarget() { OSSafeReleaseNULL(provider); }

        /* Finds the controller and checks that it is supported and powered
         * @reason Receives the failure code
         *
         * @return *true* on success
         */
        bool resolve(IOACPIPlatformDevice* source, uint32_t resource, uint32_t pin, GPIOUse use, const char*& reason) {
            provider = resolveACPIGPIOProvider(source, resource, pin, gpio, use);
            if (!provider) {
                return false;
            }
            char hid[kControllerHIDBytes]{};
            extractGPIOProviderHID(provider, hid, sizeof(hid));
            isAMD = amd::supportsGPIO(hid);
            if (!isAMD && !intel::lookupIntelGPIOPad(hid, gpio.pin, pad)) {
                reason = "GPIO_CONTROLLER_UNSUPPORTED";
                return false;
            }
            if (!isACPIDevicePowered(provider)) {
                reason = "GPIO_CONTROLLER_NOT_POWERED";
                return false;
            }
            return true;
        }

        /* @return Mapping of the pin registers, retained for the caller, may be *nullptr* */
        IOMemoryMap* map() const { return provider->mapDeviceMemoryWithIndex(isAMD ? amd::kGPIOMemoryIndex : pad.memoryIndex); }
    };

    /* Reads the logical level of an input pin without changing its configuration
     * @source Device whose _CRS holds the GPIO resource
     * @resource Index among its GPIO resources
     * @pin Index in the pin table of the resource
     * @activeLow *true* to invert the level
     * @owner Service that receives the Cirrus_GPIO_Input properties, may be *nullptr*
     * @value Receives *0* or *1*
     *
     * @return *true* on success
     */
    inline bool readACPIGPIOInput(IOACPIPlatformDevice* source, uint32_t resource, uint32_t pin, bool activeLow, IOService* owner,
                                  uint32_t& value) {
        const char* reason = "GPIO_RESOURCE_OR_CONTROLLER_UNAVAILABLE";
        ACPIGPIOTarget target;
        bool read = false;
        if (target.resolve(source, resource, pin, GPIOUse::Input, reason)) {
            auto* map = target.map();
            reason = "GPIO_MEMORY_UNAVAILABLE";
            if (isRegisterMap(map)) {
                MappedGPIOWindow window{map};
                if (target.isAMD) {
                    read = amd::readGPIOInput(window, map->getLength(), target.gpio.pin, activeLow, value, reason);
                } else {
                    intel::IntelGPIOInputEvidence evidence{};
                    read = intel::readIntelGPIOInput(window, map->getLength(), target.pad, activeLow, value, evidence) == kIOReturnSuccess;
                    reason = evidence.reason;
                }
            }
            OSSafeReleaseNULL(map);
        }
        if (owner) {
            owner->setProperty("Cirrus_GPIO_Input_Reason", reason);
            owner->setProperty("Cirrus_GPIO_Input_Resource", uint64_t(resource), 32);
            owner->setProperty("Cirrus_GPIO_Input_Pin", uint64_t(target.gpio.pin), 32);
            if (read) {
                owner->setProperty("Cirrus_GPIO_Input_Value", uint64_t(value), 32);
            } else {
                owner->removeProperty("Cirrus_GPIO_Input_Value");
            }
        }
        return read;
    }

    /* Pulses a reset pin and leaves it released
     * @owner Service that opens the GPIO controller during the pulse and receives the Cirrus_I2C_Reset properties
     *
     * The other parameters are the same as for *readACPIGPIOInput*. Call it only for a
     * board whose reset line is known.
     *
     * @return *true* if both levels were read back correctly
     */
    inline bool pulseACPIGPIOReset(IOACPIPlatformDevice* source, uint32_t resource, uint32_t pin, bool activeLow, IOService* owner) {
        const char* reason = "RESET_RESOURCE_INVALID";
        ACPIGPIOTarget target;
        bool complete = false;
        if (target.resolve(source, resource, pin, GPIOUse::Reset, reason)) {
            reason = "RESET_PROVIDER_BUSY";
            if (owner && target.provider->open(owner)) {
                auto* map = target.map();
                reason = "RESET_MEMORY_UNAVAILABLE";
                if (isRegisterMap(map)) {
                    MappedGPIOWindow window{map};
                    const auto delay = [](uint32_t ms) { IOSleep(ms); };
                    complete = target.isAMD ? amd::pulseGPIOReset(window, map->getLength(), target.gpio.pin, activeLow, delay, reason)
                                            : intel::pulseGPIOReset(window, map->getLength(), target.pad, activeLow, delay, reason);
                }
                OSSafeReleaseNULL(map);
                target.provider->close(owner);
            }
        }
        if (owner) {
            owner->setProperty("Cirrus_I2C_Reset_Reason", reason);
            owner->setProperty("Cirrus_I2C_Reset_Pin", uint64_t(target.gpio.pin), 32);
            owner->setProperty("Cirrus_I2C_Reset_Resource", uint64_t(resource), 32);
        }
        return complete;
    }

}
