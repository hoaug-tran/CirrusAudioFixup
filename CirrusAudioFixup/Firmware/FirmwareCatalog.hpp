// Immutable embedded file view. Availability never grants a board write access.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace cirrus::firmware {
    struct FirmwareFile {
        const char* name;
        const uint8_t* data;
        size_t size;
    };

    inline int compareFirmwareNames(const char* requested, const char* candidate) {
        while (*requested && *requested == *candidate) {
            ++requested;
            ++candidate;
        }
        return int(static_cast<unsigned char>(*requested)) - int(static_cast<unsigned char>(*candidate));
    }

    // System names are exact upstream identities, including nonnumeric names.
    // Generic tuning is eligible only when the physical speaker ID is absent.
    template <typename Entry>
    const Entry* selectSystemFirmware(const Entry* entries, size_t count, const char* systemName, uint32_t speaker) {
        if (!entries || !systemName || !*systemName) {
            return nullptr;
        }
        const Entry* selected = nullptr;
        for (size_t i = 0; i < count; ++i) {
            const auto& resource = entries[i].resource;
            if (!compareFirmwareNames(systemName, entries[i].systemName) &&
                (resource.genericSpeaker ? speaker == UINT32_MAX : speaker != UINT32_MAX && resource.spkid == speaker)) {
                if (selected) {
                    return nullptr;
                }
                selected = &entries[i];
            }
        }
        return selected;
    }

    // Generated names are unique and sorted. Return borrowed static storage.
    inline const FirmwareFile* findFirmwareFile(const FirmwareFile* files, size_t count, const char* name) {
        if (!files || !name || !*name) {
            return nullptr;
        }
        size_t first = 0;
        while (first < count) {
            const size_t middle = first + (count - first) / 2;
            const int order = compareFirmwareNames(name, files[middle].name);
            if (!order) {
                return &files[middle];
            }
            if (order < 0) {
                count = middle;
            } else {
                first = middle + 1;
            }
        }
        return nullptr;
    }
}
