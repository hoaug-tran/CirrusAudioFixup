// SPDX-License-Identifier: GPL-2.0-only
// Descriptor walking shared by the _CRS parsers. Layout follows ACPICA amlresrc.h.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace cirrus::transport::acpi {
    // Tag byte of the large descriptors read by this kext.
    inline constexpr uint8_t kGPIODescriptor = 0x8c;
    inline constexpr uint8_t kSerialBusDescriptor = 0x8e;

    // Tag byte: large descriptors have the top bit set and a 16-bit length. Small ones hold type and length in the tag.
    inline constexpr uint8_t kLargeDescriptorFlag = 0x80;
    inline constexpr size_t kLargeHeaderBytes = 3;
    inline constexpr size_t kSmallHeaderBytes = 1;
    inline constexpr uint8_t kSmallLengthMask = 7;
    inline constexpr uint32_t kSmallTypeShift = 3;
    inline constexpr uint8_t kStartDependentFunctions = 6;
    inline constexpr uint8_t kEndDependentFunctions = 7;
    inline constexpr uint8_t kEndTag = 15;
    // The tag and a checksum.
    inline constexpr size_t kEndTagBytes = 2;

    // Longest ResourceSource string, including the terminator.
    inline constexpr size_t kResourceSourceBytes = 128;

    // Byte offsets common to all serial bus descriptors.
    namespace serial_bus {
        inline constexpr size_t kRevision = 3;
        inline constexpr size_t kSourceIndex = 4;
        inline constexpr size_t kType = 5;
        inline constexpr size_t kFlags = 6;
        inline constexpr size_t kTypeFlags = 7;
        inline constexpr size_t kTypeRevision = 9;
        inline constexpr size_t kTypeDataLength = 10;
        inline constexpr size_t kTypeData = 12;

        inline constexpr uint8_t kTypeI2C = 1;
        inline constexpr uint8_t kTypeSPI = 2;

        inline constexpr uint8_t kConsumer = 1U << 1;
        // Defined since descriptor revision 2.
        inline constexpr uint8_t kShared = 1U << 2;
    }

    inline uint16_t readLE16(const uint8_t* bytes) { return uint16_t(uint16_t(bytes[0]) | uint16_t(bytes[1]) << 8); }
    inline uint32_t readLE32(const uint8_t* bytes) { return uint32_t(readLE16(bytes)) | uint32_t(readLE16(bytes + 2)) << 16; }

    /* One descriptor inside a resource template
     * @data First byte of the descriptor, which is its tag
     * @size Total size in bytes, including the header
     */
    struct ResourceDescriptor {
        const uint8_t* data{nullptr};
        size_t size{0};

        bool isLarge() const { return (data[0] & kLargeDescriptorFlag) != 0; }
        bool isEndTag() const { return !isLarge() && smallType() == kEndTag; }
        // Start or end of a list of alternatives. Choosing one is not supported.
        bool isDependentFunction() const {
            return !isLarge() && (smallType() == kStartDependentFunctions || smallType() == kEndDependentFunctions);
        }

      private:
        uint8_t smallType() const { return data[0] >> kSmallTypeShift; }
    };

    /* Reads the descriptor at *offset*
     * @data Resource template
     * @length Size of the template in bytes
     * @offset Offset of the descriptor, below *length*
     *
     * @return *true* on success, *false* if the descriptor runs past the end
     */
    inline bool readDescriptor(const uint8_t* data, size_t length, size_t offset, ResourceDescriptor& output) {
        output.data = data + offset;
        const size_t header = output.isLarge() ? kLargeHeaderBytes : kSmallHeaderBytes;
        if (length - offset < header) {
            return false;
        }
        output.size = header + (output.isLarge() ? readLE16(output.data + 1) : output.data[0] & kSmallLengthMask);
        return output.size <= length - offset;
    }

    /* Checks the end tag of a template
     *
     * A checksum of zero means that the firmware did not supply one.
     *
     * @return *true* if the end tag is the last descriptor and the checksum matches
     */
    inline bool isValidEndTag(const uint8_t* data, size_t length, const ResourceDescriptor& endTag) {
        if (endTag.size != kEndTagBytes || endTag.data + endTag.size != data + length) {
            return false;
        }
        if (!endTag.data[1]) {
            return true;
        }
        uint8_t sum = 0;
        for (size_t i = 0; i < length; ++i) {
            sum = uint8_t(sum + data[i]);
        }
        return sum == 0;
    }

    /* Copies a ResourceSource string
     * @text First character
     * @bytes Size of the string, including the terminator
     *
     * @return *true* on success, *false* if the string is empty, too long, not terminated or not printable ASCII
     */
    inline bool copyResourceSource(const uint8_t* text, size_t bytes, char (&output)[kResourceSourceBytes]) {
        if (bytes < 2 || bytes > sizeof(output) || text[bytes - 1]) {
            return false;
        }
        for (size_t i = 0; i + 1 < bytes; ++i) {
            if (text[i] < ' ' || text[i] > '~') {
                return false;
            }
            output[i] = char(text[i]);
        }
        output[bytes - 1] = 0;
        return true;
    }
}
