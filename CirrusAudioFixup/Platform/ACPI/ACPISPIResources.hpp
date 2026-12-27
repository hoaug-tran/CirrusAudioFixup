// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Platform/ACPI/ACPIResourceTemplate.hpp"
#include "Transport/SPI/SPIController.hpp"
#include <string.h>

namespace cirrus::transport {

    /* One SpiSerialBus resource
     * @endpoint Chip select, clock and SPI mode
     * @sourceIndex ResourceSourceIndex field
     * @shared *true* if the firmware marked the connection as shared
     * @source ACPI path of the SPI controller, as written in the resource
     */
    struct ACPISPIResource {
        SPIEndpoint endpoint{};
        uint8_t sourceIndex{0};
        bool shared{false};
        char source[acpi::kResourceSourceBytes]{};
    };

    struct ACPISPIResources {
        static constexpr size_t kMaxEndpoints = 16;
        ACPISPIResource endpoints[kMaxEndpoints]{};
        size_t count{0};
    };

    // The numeric value is published in Cirrus_SPI_Failure_Detail.
    enum class ACPISPIResult { Success, NoSPI, Malformed, Unsupported, TooManyEndpoints };

    namespace acpi::spi {
        inline constexpr size_t kSpeed = serial_bus::kTypeData;
        inline constexpr size_t kWordBits = serial_bus::kTypeData + 4;
        inline constexpr size_t kClockPhase = serial_bus::kTypeData + 5;
        inline constexpr size_t kClockPolarity = serial_bus::kTypeData + 6;
        inline constexpr size_t kChipSelect = serial_bus::kTypeData + 7;
        inline constexpr size_t kTypeDataBytes = 9;
    }

    /* Decodes one SPI descriptor
     *
     * Only a 4-wire, 8-bit device with an active-low chip select is supported.
     *
     * @return *Success* or the reason why the descriptor was rejected
     */
    inline ACPISPIResult parseSPIDescriptor(const acpi::ResourceDescriptor& descriptor, ACPISPIResources& output) {
        namespace serial = acpi::serial_bus;
        const auto* d = descriptor.data;
        const size_t dataBytes = acpi::readLE16(d + serial::kTypeDataLength);
        const size_t available = descriptor.size - serial::kTypeData;
        if (dataBytes < acpi::spi::kTypeDataBytes || dataBytes > available || available - dataBytes < 2) {
            return ACPISPIResult::Malformed;
        }
        const uint8_t revision = d[serial::kRevision], flags = d[serial::kFlags];
        if ((revision != 1 && revision != 2) || d[serial::kTypeRevision] != 1) {
            return ACPISPIResult::Unsupported;
        }
        // Bit 0 of the flags is slave mode. The type flags select 3-wire mode and an active-high chip select.
        if ((flags & ~uint8_t(serial::kConsumer | serial::kShared)) || !(flags & serial::kConsumer) ||
            (revision == 1 && (flags & serial::kShared)) || acpi::readLE16(d + serial::kTypeFlags) || d[acpi::spi::kWordBits] != 8) {
            return ACPISPIResult::Unsupported;
        }
        const uint8_t phase = d[acpi::spi::kClockPhase], polarity = d[acpi::spi::kClockPolarity];
        const uint32_t speed = acpi::readLE32(d + acpi::spi::kSpeed);
        if (phase > 1 || polarity > 1 || !speed) {
            return ACPISPIResult::Malformed;
        }
        const size_t sourceOffset = serial::kTypeData + dataBytes;
        const size_t sourceBytes = descriptor.size - sourceOffset;
        ACPISPIResource resource{};
        if (sourceBytes > sizeof(resource.source)) {
            return ACPISPIResult::Unsupported;
        }
        if (!acpi::copyResourceSource(d + sourceOffset, sourceBytes, resource.source)) {
            return ACPISPIResult::Malformed;
        }
        if (output.count == ACPISPIResources::kMaxEndpoints) {
            return ACPISPIResult::TooManyEndpoints;
        }
        // Vendor data could change the framing.
        if (dataBytes != acpi::spi::kTypeDataBytes) {
            return ACPISPIResult::Unsupported;
        }
        resource.endpoint = {acpi::readLE16(d + acpi::spi::kChipSelect), speed, uint8_t((polarity << 1) | phase)};
        resource.sourceIndex = d[serial::kSourceIndex];
        resource.shared = (flags & serial::kShared) != 0;
        output.endpoints[output.count++] = resource;
        return ACPISPIResult::Success;
    }

    /* Reads the SPI devices from an evaluated _CRS buffer
     * @data Resource template
     * @length Size of the template in bytes
     * @output Receives the devices in resource order, unchanged unless the template is well formed
     * @hasI2C Set to *true* if the template also has an I2C device, may be *nullptr*
     *
     * @return *Success*, *NoSPI* for a valid template without SPI devices, otherwise the reason of the failure
     */
    inline ACPISPIResult parseACPISPIResources(const uint8_t* data, size_t length, ACPISPIResources& output, bool* hasI2C = nullptr) {
        namespace serial = acpi::serial_bus;
        if (!data || !length) {
            return ACPISPIResult::Malformed;
        }
        ACPISPIResources parsed{};
        bool foundI2C = false;
        acpi::ResourceDescriptor descriptor;
        for (size_t offset = 0; offset < length; offset += descriptor.size) {
            if (!acpi::readDescriptor(data, length, offset, descriptor)) {
                return ACPISPIResult::Malformed;
            }
            if (descriptor.isDependentFunction()) {
                return ACPISPIResult::Unsupported;
            }
            if (descriptor.isEndTag()) {
                if (!acpi::isValidEndTag(data, length, descriptor)) {
                    return ACPISPIResult::Malformed;
                }
                output = parsed;
                if (hasI2C) {
                    *hasI2C = foundI2C;
                }
                return parsed.count ? ACPISPIResult::Success : ACPISPIResult::NoSPI;
            }
            const auto* d = descriptor.data;
            if (d[0] != acpi::kSerialBusDescriptor) {
                continue;
            }
            if (descriptor.size < serial::kTypeData) {
                return ACPISPIResult::Malformed;
            }
            if (d[serial::kType] == serial::kTypeI2C) {
                constexpr size_t kI2CTypeDataBytes = 6;
                const size_t dataBytes = acpi::readLE16(d + serial::kTypeDataLength);
                const size_t available = descriptor.size - serial::kTypeData;
                if (dataBytes < kI2CTypeDataBytes || dataBytes > available || available - dataBytes < 2 || d[descriptor.size - 1]) {
                    return ACPISPIResult::Malformed;
                }
                foundI2C = true;
            } else if (d[serial::kType] == serial::kTypeSPI) {
                const auto result = parseSPIDescriptor(descriptor, parsed);
                if (result != ACPISPIResult::Success) {
                    return result;
                }
            }
        }
        return ACPISPIResult::Malformed;
    }

}
