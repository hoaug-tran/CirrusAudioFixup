// SPDX-License-Identifier: GPL-2.0-only
// GPIO references in _DSD packages, such as reset-gpios and cs-gpios.
#pragma once
#include "Platform/ACPI/ACPIGPIOResources.hpp"
#include "Platform/ACPI/ACPIRegistry.hpp"
#include <libkern/c++/OSArray.h>
#include <libkern/c++/OSData.h>
#include <libkern/c++/OSNumber.h>

namespace cirrus::transport {
    /* Reference as stored in the package: device, GPIO resource index, pin index, active-low flag
     * @resource Index among the GPIO resources in the _CRS of the device
     * @pin Index in the pin table of that resource
     * @activeLow *true* if the logical level is inverted
     */
    struct ACPIGPIOReference {
        static constexpr unsigned kFields = 4;
        static constexpr unsigned kMaxReferences = 16;

        uint32_t resource{0};
        uint32_t pin{0};
        bool activeLow{false};
    };

    /* @return Number of references in a property that holds nothing else, *0* if it is malformed or too long */
    inline unsigned countGPIOReferences(OSArray* values) {
        const unsigned count = values ? values->getCount() : 0;
        return count % ACPIGPIOReference::kFields || count > ACPIGPIOReference::kMaxReferences * ACPIGPIOReference::kFields
                   ? 0
                   : count / ACPIGPIOReference::kFields;
    }

    /* Reads the numbers of one reference
     * @first Position of its device in *values*
     *
     * @return *true* on success, *false* if a number is missing or out of range
     */
    inline bool readGPIOReference(OSArray* values, unsigned first, ACPIGPIOReference& output) {
        auto* resource = OSDynamicCast(OSNumber, values->getObject(first + 1));
        auto* pin = OSDynamicCast(OSNumber, values->getObject(first + 2));
        auto* activeLow = OSDynamicCast(OSNumber, values->getObject(first + 3));
        if (!resource || !pin || !activeLow || resource->unsigned64BitValue() > UINT16_MAX || pin->unsigned64BitValue() > UINT16_MAX ||
            activeLow->unsigned64BitValue() > 1) {
            return false;
        }
        output = {resource->unsigned32BitValue(), pin->unsigned32BitValue(), activeLow->unsigned32BitValue() != 0};
        return true;
    }

    /* Finds the GPIO controller and the pin behind a GPIO resource
     * @device Device whose _CRS holds the resource
     * @resource Index among its GPIO resources
     * @pin Index in the pin table of the resource
     * @gpio Receives the pin number and controller path
     * @use Intended use of the pin
     * @crsResult Receives the result of the _CRS evaluation, may be *nullptr*
     *
     * @return The controller, retained for the caller, *nullptr* on failure
     */
    inline IOACPIPlatformDevice* resolveACPIGPIOProvider(IOACPIPlatformDevice* device, uint32_t resource, uint32_t pin,
                                                         ACPIGPIOResource& gpio, GPIOUse use, IOReturn* crsResult = nullptr) {
        OSObject* object = nullptr;
        const auto result = device ? device->evaluateObject("_CRS", &object) : kIOReturnNotFound;
        if (crsResult) {
            *crsResult = result;
        }
        auto* data = OSDynamicCast(OSData, object);
        const bool valid =
            result == kIOReturnSuccess && data &&
            parseACPIGPIOResource(static_cast<const uint8_t*>(data->getBytesNoCopy()), data->getLength(), resource, pin, gpio, use);
        auto* provider = valid ? resolveACPIDevice(device, gpio.source) : nullptr;
        OSSafeReleaseNULL(object);
        return provider;
    }
}
