#pragma once
// Embedded firmware files and the rules that select one for a board.
// Finding a resource does not authorize writes to the board.
// See LICENSE for distribution terms.

#include <stddef.h>
#include <stdint.h>

namespace cirrus::firmware {

    /* Firmware, coefficients and tuning for one board and speaker identity
     *
     * All pointers refer to static data in the kext. *bin* and *tuningLeft* belong to the left
     * channel, *binRight* and *tuningRight* to the right one. A missing tuning file means the
     * Linux default gain; the file of the other channel is never used instead.
     */
    struct FirmwareResource {
        uint32_t subsystemVendor;
        uint32_t subsystemDevice;
        // Speaker ID from the board. Ignored when genericSpeaker is set.
        uint32_t spkid;
        const char* fwName;
        const char* binName;
        const uint8_t* wmfw;
        size_t wmfwSize;
        const uint8_t* bin;
        size_t binSize;
        const uint8_t* binRight;
        size_t binRightSize;
        // Placeholder entry without usable coefficients.
        bool isDummy;
        const uint8_t* tuningLeft{nullptr};
        size_t tuningLeftSize{0};
        const uint8_t* tuningRight{nullptr};
        size_t tuningRightSize{0};
        const char* tuningLeftName{nullptr};
        const char* tuningRightName{nullptr};
        // The Linux file name has no speaker ID. This differs from speaker ID 0.
        bool genericSpeaker{false};
    };

    // One file from linux-firmware.
    struct FirmwareFile {
        const char* name;
        const uint8_t* data;
        size_t size;
    };

    /* Compares two file names byte by byte
     *
     * @return 0 if equal, a negative value if *requested* sorts first, a positive value otherwise.
     * A null name sorts before any other name.
     */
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

    /* Tells whether a resource fits a speaker identity
     * @speaker Speaker ID, or UINT32_MAX if the board has none
     *
     * @return *true* for the same speaker ID, or for a generic resource when the board has no speaker ID
     */
    template <typename Resource> bool matchesSpeaker(const Resource& resource, uint32_t speaker) {
        return resource.genericSpeaker ? speaker == UINT32_MAX : speaker != UINT32_MAX && resource.spkid == speaker;
    }

    /* Finds a catalog entry by its Linux system name
     * @entries    Catalog
     * @count      Number of entries
     * @systemName Exact name from linux-firmware, which is not always a hexadecimal subsystem ID
     * @speaker    Speaker ID, or UINT32_MAX if the board has none
     *
     * @return The entry, or *nullptr* if none or more than one matches
     */
    template <typename Entry>
    const Entry* selectSystemFirmware(const Entry* entries, size_t count, const char* systemName, uint32_t speaker) {
        if (!entries || !systemName || !*systemName) {
            return nullptr;
        }
        const Entry* selected = nullptr;
        for (size_t i = 0; i < count; ++i) {
            if (entries[i].systemName && !compareFirmwareNames(systemName, entries[i].systemName) &&
                matchesSpeaker(entries[i].resource, speaker)) {
                if (selected) {
                    return nullptr;
                }
                selected = &entries[i];
            }
        }
        return selected;
    }

    /* Finds an embedded file by name
     * @files File table with unique names in ascending order
     * @count Number of files
     * @name  Exact file name
     *
     * @return The file, or *nullptr* if it is not embedded
     */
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

    /* Selects the coefficient file for one channel
     * @resource Firmware resource
     * @right    *true* for the right channel, *false* for the left channel
     * @bytes    Receives the file size, or 0 on failure
     *
     * @return The file contents, or *nullptr* if the channel has no usable coefficients
     */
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

    /* Selects the resource for a board and speaker
     * @resources Resource table
     * @count     Number of resources
     * @vendor    PCI subsystem vendor ID
     * @device    PCI subsystem device ID
     * @speaker   Speaker ID, or UINT32_MAX if the board has none
     *
     * An exact speaker match wins over a generic resource.
     *
     * @return The resource, or *nullptr* if none matches or the match is ambiguous
     */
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

    /* Selects a resource from the production table, then from the linux-firmware catalog
     * @production      Resources for boards with confirmed wiring
     * @productionCount Number of production resources
     * @catalog         Imported linux-firmware entries
     * @catalogCount    Number of catalog entries
     * @vendor          PCI subsystem vendor ID
     * @device          PCI subsystem device ID
     * @speaker         Speaker ID, or UINT32_MAX if the board has none
     *
     * The catalog is not searched for a board that has any production resource, even when its
     * speaker is not covered there.
     *
     * @return The resource, or *nullptr* if none matches or the match is ambiguous
     */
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
                matchesSpeaker(resource, speaker)) {
                if (selected) {
                    return nullptr;
                }
                selected = &resource;
            }
        }
        return selected;
    }
}
