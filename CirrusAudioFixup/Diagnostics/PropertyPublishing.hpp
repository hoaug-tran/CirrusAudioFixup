// SPDX-License-Identifier: GPL-2.0-only
// Helpers for diagnostic properties. The collectors in Tools read them by name, so the names must stay stable.
#pragma once

#include <stddef.h>
#include <stdint.h>
// The kernel declares snprintf in libkern. Host tests may define KERNEL but have no such header.
#if __has_include(<libkern/libkern.h>)
#include <libkern/libkern.h>
#else
#include <stdio.h>
#endif

namespace cirrus::diagnostics {
    constexpr size_t kPropertyNameBytes = 96;

    /* Publishes a value as an unsigned 32-bit number. IOReturn codes keep their bit pattern. */
    template <typename Service, typename Number> void publishNumber(Service& service, const char* key, Number value) {
        service.setProperty(key, uint64_t(uint32_t(value)), 32);
    }

    /* Publish Cirrus_<group>_<index>_<field>, for example Cirrus_SPI_0_DeviceID
     * @group Property group, such as SPI, I2C or Runtime
     * @index Endpoint or amplifier index
     * @field Last part of the property name
     */
    template <typename Service, typename Number>
    void publishIndexedNumber(Service& service, const char* group, size_t index, const char* field, Number value) {
        char key[kPropertyNameBytes]{};
        snprintf(key, sizeof(key), "Cirrus_%s_%lu_%s", group, static_cast<unsigned long>(index), field);
        publishNumber(service, key, value);
    }
    template <typename Service>
    void publishIndexedText(Service& service, const char* group, size_t index, const char* field, const char* value) {
        char key[kPropertyNameBytes]{};
        snprintf(key, sizeof(key), "Cirrus_%s_%lu_%s", group, static_cast<unsigned long>(index), field);
        service.setProperty(key, value);
    }

    /* Publish Cirrus_Diag_<field>_<amplifier>, for example Cirrus_Diag_Stage_left */
    template <typename Service, typename Number>
    void publishDiagnosticNumber(Service& service, const char* field, const char* amplifier, Number value) {
        char key[kPropertyNameBytes]{};
        snprintf(key, sizeof(key), "Cirrus_Diag_%s_%s", field, amplifier);
        publishNumber(service, key, value);
    }
    template <typename Service> void publishDiagnosticText(Service& service, const char* field, const char* amplifier, const char* value) {
        char key[kPropertyNameBytes]{};
        snprintf(key, sizeof(key), "Cirrus_Diag_%s_%s", field, amplifier);
        service.setProperty(key, value);
    }
}
