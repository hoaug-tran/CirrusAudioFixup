#pragma once
#include "Platform/ACPI/ACPIResourceTemplate.hpp"
#include <string.h>

namespace cirrus::transport {
    /* One I2cSerialBus resource
     * @address 7-bit or 10-bit device address
     * @clockHz Bus speed requested by the firmware
     * @source ACPI path of the I2C controller, as written in the resource
     */
    struct ACPII2CResource {
        uint16_t address{0};
        bool tenBit{false};
        uint32_t clockHz{0};
        char source[acpi::kResourceSourceBytes]{};
    };
    struct ACPII2CResources {
        static constexpr size_t kCapacity = 16;
        ACPII2CResource endpoints[kCapacity]{};
        size_t count{0};
    };

    namespace acpi::i2c {
        inline constexpr size_t kSpeed = serial_bus::kTypeData;
        inline constexpr size_t kAddress = serial_bus::kTypeData + 4;
        inline constexpr size_t kSource = serial_bus::kTypeData + 6;
        inline constexpr uint16_t kTenBitAddress = 1;
        inline constexpr uint16_t kLastAddress = 0x7f;
        inline constexpr uint16_t kLastTenBitAddress = 0x3ff;
    }

    /* Reads the I2C devices from an evaluated _CRS buffer
     * @data Resource template
     * @length Size of the template in bytes
     * @output Receives the devices in resource order, unchanged on failure
     *
     * All devices must be on one controller and have different addresses.
     *
     * @return *true* on success, *false* if the template is malformed, not supported or has no I2C device
     */
    inline bool parseACPII2CResources(const uint8_t* data, size_t length, ACPII2CResources& output) {
        namespace serial = acpi::serial_bus;
        if (!data || !length) {
            return false;
        }
        ACPII2CResources parsed{};
        acpi::ResourceDescriptor descriptor;
        for (size_t offset = 0; offset < length; offset += descriptor.size) {
            if (!acpi::readDescriptor(data, length, offset, descriptor) || descriptor.isDependentFunction()) {
                return false;
            }
            if (descriptor.isEndTag()) {
                if (!parsed.count || !acpi::isValidEndTag(data, length, descriptor)) {
                    return false;
                }
                output = parsed;
                return true;
            }
            const auto* d = descriptor.data;
            if (d[0] != acpi::kSerialBusDescriptor) {
                continue;
            }
            // The shortest source string is one character and its terminator.
            if (descriptor.size < acpi::i2c::kSource + 2) {
                return false;
            }
            const uint8_t revision = d[serial::kRevision], flags = d[serial::kFlags];
            const uint16_t typeFlags = acpi::readLE16(d + serial::kTypeFlags);
            const uint16_t dataBytes = acpi::readLE16(d + serial::kTypeDataLength);
            if ((revision != 1 && revision != 2) || d[serial::kSourceIndex] || d[serial::kType] != serial::kTypeI2C ||
                d[serial::kTypeRevision] != 1 || dataBytes != acpi::i2c::kSource - serial::kTypeData) {
                return false;
            }
            if ((flags & ~uint8_t(serial::kConsumer | serial::kShared)) || !(flags & serial::kConsumer) ||
                (revision == 1 && (flags & serial::kShared)) || (typeFlags & ~acpi::i2c::kTenBitAddress)) {
                return false;
            }
            if (parsed.count == ACPII2CResources::kCapacity) {
                return false;
            }
            auto& endpoint = parsed.endpoints[parsed.count];
            endpoint.clockHz = acpi::readLE32(d + acpi::i2c::kSpeed);
            endpoint.address = acpi::readLE16(d + acpi::i2c::kAddress);
            endpoint.tenBit = (typeFlags & acpi::i2c::kTenBitAddress) != 0;
            if (!endpoint.clockHz || endpoint.address > (endpoint.tenBit ? acpi::i2c::kLastTenBitAddress : acpi::i2c::kLastAddress) ||
                !acpi::copyResourceSource(d + acpi::i2c::kSource, descriptor.size - acpi::i2c::kSource, endpoint.source)) {
                return false;
            }
            for (size_t i = 0; i < parsed.count; ++i) {
                const auto& other = parsed.endpoints[i];
                if (strcmp(endpoint.source, other.source) || (endpoint.address == other.address && endpoint.tenBit == other.tenBit)) {
                    return false;
                }
            }
            ++parsed.count;
        }
        return false;
    }
}
