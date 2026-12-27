// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <stddef.h>
#include <string.h>
namespace cirrus::transport {
    // Size of every buffer that holds an ACPI path, including the terminator.
    inline constexpr size_t kACPIPathBytes = 256;
    inline constexpr char kACPIPlanePrefix[] = "IOACPIPlane:";

    /* Converts an absolute AML or IOACPIPlane path to one form, such as \_SB.PC00.SPI0
     * @path Path to convert, for example \_SB_.PC00.SPI0 or IOACPIPlane:/_SB/PC00@0/SPI0@1
     * @out Receives the path without trailing underscores and unit addresses
     * @capacity Size of *out* in bytes
     *
     * @return *true* on success, *false* if the path is relative, not a valid ACPI name or too long
     */
    inline bool canonicalACPIPath(const char* path, char* out, size_t capacity) {
        if (!path || !out || capacity < 2) {
            return false;
        }
        const char* p = path;
        if (!strncmp(p, kACPIPlanePrefix, sizeof(kACPIPlanePrefix) - 1)) {
            p += sizeof(kACPIPlanePrefix) - 1;
        }
        if (*p != '/' && *p != '\\') {
            return false;
        }
        ++p;
        // Some IOACPIPlane roots retain the AML root prefix.
        if (*p == '\\') {
            ++p;
        }
        size_t n = 0;
        out[n++] = '\\';
        while (*p) {
            if (*p == '/' || *p == '.' || *p == '@' || (*p >= '0' && *p <= '9')) {
                return false;
            }
            char segment[5]{};
            size_t bytes = 0;
            while (*p && *p != '/' && *p != '.' && *p != '@') {
                if (bytes == 4 || !((*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '_')) {
                    return false;
                }
                segment[bytes++] = *p++;
            }
            // The unit address after @ is not part of the ACPI name.
            while (*p && *p != '/' && *p != '.') {
                ++p;
            }
            while (bytes > 1 && segment[bytes - 1] == '_') {
                --bytes;
            }
            if (n > 1) {
                if (n + 1 >= capacity) {
                    return false;
                }
                out[n++] = '.';
            }
            if (n + bytes >= capacity) {
                return false;
            }
            memcpy(out + n, segment, bytes);
            n += bytes;
            if (*p) {
                ++p;
                if (!*p) {
                    return false;
                }
            }
        }
        out[n] = 0;
        return true;
    }
    /* Joins a ResourceSource string with the scope it is relative to
     * @scope Canonical path of the scope
     * @source Absolute path, or a name relative to *scope*. Each leading ^ goes up one level.
     *
     * Parent scopes are not searched here.
     *
     * @return *true* on success, *false* if the result is not a valid path
     */
    inline bool resolveACPIPath(const char* scope, const char* source, char* out, size_t capacity) {
        if (!scope || !source || !*source) {
            return false;
        }
        // An I/O Registry path is not a valid ResourceSource.
        for (const char* c = source; *c; ++c) {
            if (*c == '/' || *c == '@') {
                return false;
            }
        }
        if (*source == '\\') {
            return canonicalACPIPath(source, out, capacity);
        }
        char joined[kACPIPathBytes]{};
        size_t length = strlen(scope);
        if (length >= sizeof(joined)) {
            return false;
        }
        memcpy(joined, scope, length + 1);
        while (*source == '^') {
            if (length <= 1) {
                return false;
            }
            while (length > 1 && joined[length - 1] != '.') {
                --length;
            }
            if (length > 1) {
                --length;
            }
            joined[length] = 0;
            ++source;
        }
        if (!*source || length + strlen(source) + 2 > sizeof(joined)) {
            return false;
        }
        if (length > 1) {
            joined[length++] = '.';
        }
        memcpy(joined + length, source, strlen(source) + 1);
        return canonicalACPIPath(joined, out, capacity);
    }
}
