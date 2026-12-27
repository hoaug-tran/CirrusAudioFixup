// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <libkern/c++/OSArray.h>
#include <libkern/c++/OSData.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSString.h>
#include <string.h>
namespace cirrus::diagnostics {
    /* Publishes the contents of an evaluated ACPI object as text properties
     *
     * Every node of the package tree becomes one *prefix_Node_nnn* property. Device
     * references are named by type only and never retained.
     */
    class ACPIObjectEvidence {
        static constexpr unsigned kMaxNodes = 256;
        static constexpr unsigned kMaxDepth = 6;
        static constexpr size_t kMaxDataBytes = 64;
        static constexpr size_t kMaxStringBytes = 128;

      public:
        /* Publishes *object* on *owner*
         * @prefix Start of every property name
         *
         * *prefix_Nodes* holds the number of nodes. *prefix_Status* is COMPLETE, or
         * PARTIAL_LIMIT if the object exceeded one of the limits above.
         */
        static void publish(IOService* owner, const char* prefix, OSObject* object) {
            unsigned count = 0;
            bool partial = false;
            node(owner, prefix, object, "0", 0, count, partial);
            char key[128]{};
            snprintf(key, sizeof(key), "%s_Nodes", prefix);
            owner->setProperty(key, uint64_t(count), 32);
            snprintf(key, sizeof(key), "%s_Status", prefix);
            owner->setProperty(key, partial ? "PARTIAL_LIMIT" : "COMPLETE");
        }

      private:
        static void node(IOService* owner, const char* prefix, OSObject* object, const char* path, unsigned depth, unsigned& count,
                         bool& partial) {
            if (count >= kMaxNodes || depth > kMaxDepth) {
                partial = true;
                return;
            }
            char key[128]{}, value[384]{};
            const unsigned index = count++;
            if (auto* array = OSDynamicCast(OSArray, object)) {
                snprintf(value, sizeof(value), "%s OSArray count=%u", path, array->getCount());
            } else if (auto* data = OSDynamicCast(OSData, object)) {
                char hex[kMaxDataBytes * 2 + 1]{};
                const auto* bytes = static_cast<const uint8_t*>(data->getBytesNoCopy());
                const size_t length = data->getLength() < kMaxDataBytes ? data->getLength() : kMaxDataBytes;
                for (size_t i = 0; i < length; ++i) {
                    snprintf(hex + i * 2, 3, "%02x", bytes[i]);
                }
                snprintf(value, sizeof(value), "%s OSData bytes=%llu hex=%s%s", path, static_cast<unsigned long long>(data->getLength()),
                         hex, data->getLength() > length ? " TRUNCATED" : "");
                partial |= data->getLength() > length;
            } else if (auto* string = OSDynamicCast(OSString, object)) {
                const char* text = string->getCStringNoCopy();
                snprintf(value, sizeof(value), "%s OSString value=%.*s", path, int(kMaxStringBytes), text);
                partial |= strlen(text) > kMaxStringBytes;
            } else if (auto* number = OSDynamicCast(OSNumber, object)) {
                snprintf(value, sizeof(value), "%s OSNumber value=0x%016llx", path,
                         static_cast<unsigned long long>(number->unsigned64BitValue()));
            } else {
                snprintf(value, sizeof(value), "%s %s", path, object ? "REFERENCE_OR_OTHER" : "NULL");
            }
            snprintf(key, sizeof(key), "%s_Node_%03u", prefix, index);
            owner->setProperty(key, value);
            if (auto* array = OSDynamicCast(OSArray, object)) {
                for (unsigned i = 0; i < array->getCount(); ++i) {
                    if (count >= kMaxNodes || depth >= kMaxDepth) {
                        partial = true;
                        break;
                    }
                    char child[80]{};
                    snprintf(child, sizeof(child), "%s.%u", path, i);
                    node(owner, prefix, array->getObject(i), child, depth + 1, count, partial);
                }
            }
        }
    };
}
