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
        if (!requested || !candidate) {
            return requested == candidate ? 0 : (requested ? 1 : -1);
        }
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
            if (entries[i].systemName && !compareFirmwareNames(systemName, entries[i].systemName) &&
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
            if (!files[middle].name) {
                return nullptr;
            }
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

    template <typename Resource> const uint8_t* selectChannelCoefficients(const Resource& resource, bool right, size_t& bytes) {
        bytes = 0;
        if (resource.isDummy) {
            return nullptr;
        }
        const auto* data = right ? resource.binRight : resource.bin;
        const size_t size = right ? resource.binRightSize : resource.binSize;
        if (!data || !size || size % 4) {
            return nullptr;
        }
        bytes = size;
        return data;
    }

    template <typename Resource>
    const Resource* selectFirmwareResource(const Resource* resources, size_t count, uint16_t vendor, uint16_t device, uint32_t speaker) {
        if (!resources || !vendor || !device) {
            return nullptr;
        }
        const Resource* exact = nullptr;
        const Resource* generic = nullptr;
        unsigned exactCount = 0, genericCount = 0;
        for (size_t i = 0; i < count; ++i) {
            const auto& resource = resources[i];
            if (resource.subsystemVendor != vendor || resource.subsystemDevice != device) {
                continue;
            }
            if (resource.genericSpeaker) {
                generic = &resource;
                ++genericCount;
            } else if (speaker != UINT32_MAX && resource.spkid == speaker) {
                exact = &resource;
                ++exactCount;
            }
        }
        return exactCount ? (exactCount == 1 ? exact : nullptr) : (genericCount == 1 ? generic : nullptr);
    }

    // Existing production entries shadow all upstream speakers for that SSID.
    template <typename Resource, typename CatalogEntry>
    const Resource* resolveCatalogFirmwareResource(const Resource* production, size_t productionCount, const CatalogEntry* catalog,
                                                   size_t catalogCount, uint16_t vendor, uint16_t device, uint32_t speaker) {
        if (!vendor || !device || (productionCount && !production) || (catalogCount && !catalog)) {
            return nullptr;
        }
        for (size_t i = 0; i < productionCount; ++i) {
            if (production[i].subsystemVendor == vendor && production[i].subsystemDevice == device) {
                return selectFirmwareResource(production, productionCount, vendor, device, speaker);
            }
        }
        const Resource* selected = nullptr;
        for (size_t i = 0; i < catalogCount; ++i) {
            const auto& resource = catalog[i].resource;
            if (catalog[i].runtimeEligible && resource.subsystemVendor == vendor && resource.subsystemDevice == device &&
                (resource.genericSpeaker ? speaker == UINT32_MAX : speaker != UINT32_MAX && resource.spkid == speaker)) {
                if (selected) {
                    return nullptr;
                }
                selected = &resource;
            }
        }
        return selected;
    }
}
