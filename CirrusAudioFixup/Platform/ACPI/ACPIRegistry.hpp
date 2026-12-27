// SPDX-License-Identifier: GPL-2.0-only
// Lookup of ACPI devices through the IOACPIPlane of the I/O Registry.
#pragma once
#include "Platform/ACPI/ACPIPath.hpp"
#include "Support/KernelDeviceCast.hpp"
#include <IOKit/IORegistryEntry.h>
#include <IOKit/acpi/IOACPIPlatformDevice.h>
#include <libkern/c++/OSString.h>

namespace cirrus::transport {
    /* Writes the canonical ACPI path of a registry entry, such as \_SB.PC00.SPI0
     *
     * @return *true* on success, *false* if the entry is not in the IOACPIPlane or its path is not a valid ACPI path
     */
    inline bool canonicalACPIPath(IORegistryEntry* entry, char (&output)[kACPIPathBytes]) {
        const auto* plane = IORegistryEntry::getPlane("IOACPIPlane");
        char path[kACPIPathBytes]{};
        int length = sizeof(path);
        return entry && plane && entry->getPath(path, &length, plane) && canonicalACPIPath(path, output, sizeof(output));
    }

    /* Finds the device named by a ResourceSource string
     * @device Device that owns the resource
     * @source Absolute path, or a name relative to *device*
     *
     * A relative name without a ^ prefix is also searched in the parent scopes.
     *
     * @return The device, retained for the caller, *nullptr* if there is none or more than one
     */
    inline IOACPIPlatformDevice* resolveACPIDevice(IOACPIPlatformDevice* device, const char* source) {
        const auto* plane = IORegistryEntry::getPlane("IOACPIPlane");
        if (!device || !source || !plane) {
            return nullptr;
        }
        IORegistryEntry* scope = device;
        do {
            char scopePath[kACPIPathBytes]{}, wanted[kACPIPathBytes]{};
            if (!canonicalACPIPath(scope, scopePath) || !resolveACPIPath(scopePath, source, wanted, sizeof(wanted))) {
                return nullptr;
            }
            auto* iterator = IORegistryIterator::iterateOver(IORegistryEntry::getRegistryRoot(), plane, kIORegistryIterateRecursively);
            if (!iterator) {
                return nullptr;
            }
            IOACPIPlatformDevice* found = nullptr;
            bool duplicate = false;
            while (auto* entry = iterator->getNextObject()) {
                auto* candidate = support::acpiDeviceCast(entry);
                char path[kACPIPathBytes]{};
                if (candidate && canonicalACPIPath(candidate, path) && !strcmp(path, wanted)) {
                    if (found) {
                        duplicate = true;
                        break;
                    }
                    found = candidate;
                }
            }
            if (found && !duplicate) {
                found->retain();
            }
            iterator->release();
            if (duplicate) {
                return nullptr;
            }
            if (found) {
                return found;
            }
            if (*source == '\\' || *source == '^') {
                break;
            }
            scope = scope->getParentEntry(plane);
        } while (scope);
        return nullptr;
    }

    /* Finds the device behind a reference in a _DSD package
     * @scope Device that owns the package
     * @object Device object, ACPI path or IOACPIPlane path
     *
     * @return The device, retained for the caller, *nullptr* if it was not found
     */
    inline IOACPIPlatformDevice* resolveACPIReference(IOACPIPlatformDevice* scope, OSObject* object) {
        if (auto* device = support::acpiDeviceCast(object)) {
            device->retain();
            return device;
        }
        auto* path = OSDynamicCast(OSString, object);
        if (!path) {
            return nullptr;
        }
        const char* text = path->getCStringNoCopy();
        char canonical[kACPIPathBytes]{};
        if (!strncmp(text, kACPIPlanePrefix, sizeof(kACPIPlanePrefix) - 1) || *text == '/') {
            return canonicalACPIPath(text, canonical, sizeof(canonical)) ? resolveACPIDevice(scope, canonical) : nullptr;
        }
        return resolveACPIDevice(scope, text);
    }
}
