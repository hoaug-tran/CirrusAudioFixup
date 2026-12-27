// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Platform/ACPI/ACPIResourceTemplate.hpp"

namespace cirrus::transport {
    /* Pin of a GpioIo resource
     * @pin Pin number on the GPIO controller
     * @source ACPI path of the GPIO controller, as written in the resource
     */
    struct ACPIGPIOResource {
        uint16_t pin{0};
        char source[acpi::kResourceSourceBytes]{};
    };

    /* What the caller wants to do with the pin. It decides which I/O restrictions are accepted.
     *
     * Output needs an exclusive pin marked output only. Input accepts any pin that is
     * not output only, Reset any pin that is not input only. Both may be shared.
     */
    enum class GPIOUse { Output, Input, Reset };

    namespace acpi::gpio {
        // Byte offsets in the GPIO descriptor.
        inline constexpr size_t kRevision = 3;
        inline constexpr size_t kConnectionType = 4;
        inline constexpr size_t kFlags = 5;
        inline constexpr size_t kIOFlags = 7;
        inline constexpr size_t kPinTableOffset = 14;
        inline constexpr size_t kSourceIndex = 16;
        inline constexpr size_t kSourceOffset = 17;
        inline constexpr size_t kVendorOffset = 19;
        inline constexpr size_t kVendorLength = 21;
        inline constexpr size_t kHeaderBytes = 23;

        inline constexpr uint8_t kConnectionIO = 1;
        inline constexpr uint16_t kConsumer = 1;

        inline constexpr uint16_t kRestrictionMask = 3;
        inline constexpr uint16_t kInputOnly = 1;
        inline constexpr uint16_t kOutputOnly = 2;
        inline constexpr uint16_t kShared = 1U << 3;
        inline constexpr uint16_t kWakeCapable = 1U << 4;

        inline bool permits(uint16_t flags, GPIOUse use) {
            const uint16_t restriction = flags & kRestrictionMask;
            if (use == GPIOUse::Output) {
                return flags == kOutputOnly;
            }
            if (flags & ~uint32_t(kRestrictionMask | kShared | kWakeCapable)) {
                return false;
            }
            return restriction != (use == GPIOUse::Reset ? kInputOnly : kOutputOnly);
        }
    }

    /* Finds a pin in an evaluated _CRS buffer
     * @data Resource template
     * @length Size of the template in bytes
     * @resourceIndex Index among the GPIO descriptors of the template
     * @pinIndex Index in the pin table of that descriptor
     * @output Receives the pin, unchanged on failure
     * @use Intended use of the pin
     *
     * @return *true* on success, *false* if the template is malformed, the pin does not
     *         exist or the descriptor does not allow the intended use
     */
    inline bool parseACPIGPIOResource(const uint8_t* data, size_t length, uint32_t resourceIndex, uint32_t pinIndex,
                                      ACPIGPIOResource& output, GPIOUse use = GPIOUse::Output) {
        if (!data || !length) {
            return false;
        }
        ACPIGPIOResource parsed{};
        bool found = false;
        uint32_t index = 0;
        acpi::ResourceDescriptor descriptor;
        for (size_t offset = 0; offset < length; offset += descriptor.size) {
            if (!acpi::readDescriptor(data, length, offset, descriptor) || descriptor.isDependentFunction()) {
                return false;
            }
            if (descriptor.isEndTag()) {
                if (!found || !acpi::isValidEndTag(data, length, descriptor)) {
                    return false;
                }
                output = parsed;
                return true;
            }
            const auto* d = descriptor.data;
            if (d[0] != acpi::kGPIODescriptor || index++ != resourceIndex) {
                continue;
            }
            const size_t size = descriptor.size;
            if (size < acpi::gpio::kHeaderBytes || d[acpi::gpio::kRevision] != 1 ||
                d[acpi::gpio::kConnectionType] != acpi::gpio::kConnectionIO ||
                acpi::readLE16(d + acpi::gpio::kFlags) != acpi::gpio::kConsumer ||
                !acpi::gpio::permits(acpi::readLE16(d + acpi::gpio::kIOFlags), use) || d[acpi::gpio::kSourceIndex] != 0) {
                return false;
            }
            const size_t pins = acpi::readLE16(d + acpi::gpio::kPinTableOffset);
            const size_t source = acpi::readLE16(d + acpi::gpio::kSourceOffset);
            const size_t vendor = acpi::readLE16(d + acpi::gpio::kVendorOffset);
            const size_t vendorBytes = acpi::readLE16(d + acpi::gpio::kVendorLength);
            // The pin table ends where the source string starts. Vendor data is not supported.
            if (pins < acpi::gpio::kHeaderBytes || source <= pins || source > size || ((source - pins) & 1) ||
                pinIndex >= (source - pins) / 2 || vendorBytes || (vendor && vendor != size)) {
                return false;
            }
            if (!acpi::copyResourceSource(d + source, size - source, parsed.source)) {
                return false;
            }
            parsed.pin = acpi::readLE16(d + pins + pinIndex * 2);
            found = true;
        }
        return false;
    }
}
