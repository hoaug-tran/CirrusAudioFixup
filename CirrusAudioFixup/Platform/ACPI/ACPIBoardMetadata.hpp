// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Platform/ACPI/ACPIDeviceProperties.hpp"

namespace cirrus::support {
    /* Builds the board data read by ACPIDeviceProperties
     *
     * The data is a list of pairs, each with a canonical device path and the
     * properties of that device in _DSD form. It is published on the kext service,
     * so the ACPI devices stay unchanged.
     */
    class ACPIBoardMetadata {
        static constexpr size_t kMaxValues = 16;

        OSArray* mNodes{OSArray::withCapacity(4)};

      public:
        ACPIBoardMetadata() = default;
        ACPIBoardMetadata(const ACPIBoardMetadata&) = delete;
        ACPIBoardMetadata& operator=(const ACPIBoardMetadata&) = delete;
        ~ACPIBoardMetadata() { OSSafeReleaseNULL(mNodes); }
        /* Adds a device
         *
         * @return Its property list, owned by this object, *nullptr* on failure
         */
        OSArray* node(IOACPIPlatformDevice* device) {
            char name[transport::kACPIPathBytes]{};
            if (!mNodes || !transport::canonicalACPIPath(device, name)) {
                return nullptr;
            }
            auto* entries = OSArray::withCapacity(16);
            auto* pair = OSArray::withCapacity(2);
            auto* key = OSString::withCString(name);
            const bool ok = entries && pair && key && pair->setObject(key) && pair->setObject(entries) && mNodes->setObject(pair);
            OSSafeReleaseNULL(key);
            OSSafeReleaseNULL(pair);
            auto* result = ok ? entries : nullptr;
            OSSafeReleaseNULL(entries);
            return result;
        }
        /* Adds a property to a list returned by *node* */
        static bool property(OSArray* entries, const char* name, OSObject* value) {
            auto* key = OSString::withCString(name);
            auto* pair = OSArray::withCapacity(2);
            const bool ok = entries && key && pair && value && pair->setObject(key) && pair->setObject(value) && entries->setObject(pair);
            OSSafeReleaseNULL(key);
            OSSafeReleaseNULL(pair);
            return ok;
        }
        static bool appendNumber(OSArray* values, uint32_t value) {
            auto* number = OSNumber::withNumber(value, 32);
            const bool ok = number && values && values->setObject(number);
            OSSafeReleaseNULL(number);
            return ok;
        }
        /* Adds a property that holds a list of numbers */
        static bool array(OSArray* entries, const char* name, const uint32_t* values, size_t count) {
            if (!values || !count || count > kMaxValues) {
                return false;
            }
            auto* array = OSArray::withCapacity(unsigned(count));
            bool ok = array != nullptr;
            for (size_t i = 0; ok && i < count; ++i) {
                ok = appendNumber(array, values[i]);
            }
            ok = ok && property(entries, name, array);
            OSSafeReleaseNULL(array);
            return ok;
        }
        /* Adds a GPIO property
         * @source Device whose _CRS holds the GPIO resource
         * @resource Index among the GPIO resources
         * @pin Index in the pin table of the resource
         * @count Number of times the reference is repeated, once for each amplifier that shares the line
         * @nativePrefix Number of leading zero entries, one for each native SPI chip select
         *
         * @return *true* on success
         */
        static bool references(OSArray* entries, const char* name, IOACPIPlatformDevice* source, uint16_t resource, uint16_t pin,
                               bool activeLow, unsigned count, unsigned nativePrefix = 0) {
            char namePath[transport::kACPIPathBytes]{};
            if (!count || count > kMaxValues || nativePrefix > kMaxValues || !transport::canonicalACPIPath(source, namePath)) {
                return false;
            }
            auto* values = OSArray::withCapacity(count * 4 + nativePrefix);
            bool ok = values != nullptr;
            for (unsigned i = 0; ok && i < nativePrefix; ++i) {
                ok = appendNumber(values, 0);
            }
            for (unsigned i = 0; ok && i < count; ++i) {
                auto* reference = OSString::withCString(namePath);
                ok = reference && values->setObject(reference) && appendNumber(values, resource) && appendNumber(values, pin) &&
                     appendNumber(values, activeLow);
                OSSafeReleaseNULL(reference);
            }
            ok = ok && property(entries, name, values);
            OSSafeReleaseNULL(values);
            return ok;
        }
        /* Stores the data on the kext service */
        bool publish(IOService* owner) const { return mNodes && owner && owner->setProperty(transport::kBoardMetadataProperty, mNodes); }
    };
}
