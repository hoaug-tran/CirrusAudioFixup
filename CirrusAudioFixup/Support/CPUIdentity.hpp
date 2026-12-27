// SPDX-License-Identifier: GPL-2.0-only
// CPU name for diagnostics. It never selects a driver.
#pragma once
#include <stdint.h>
#include <string.h>
namespace cirrus::support {
    inline const char* cpuVendorName(const char* vendor) {
        return vendor && !strcmp(vendor, "GenuineIntel") ? "INTEL" : vendor && !strcmp(vendor, "AuthenticAMD") ? "AMD" : "UNKNOWN";
    }
    /* CPUID vendor and brand strings, both terminated */
    struct CPUIdentity {
        char vendor[13]{};
        char brand[49]{};
    };
    /* @return The CPU strings, empty on other architectures */
    inline CPUIdentity readCPUIdentity() {
        CPUIdentity info{};
#if defined(__x86_64__) || defined(__i386__)
        auto cpuid = [](uint32_t leaf, uint32_t* words) {
            __asm__ volatile("cpuid" : "=a"(words[0]), "=b"(words[1]), "=c"(words[2]), "=d"(words[3]) : "a"(leaf), "c"(0));
        };
        uint32_t words[4]{};
        cpuid(0, words);
        memcpy(info.vendor, words + 1, 4);
        memcpy(info.vendor + 4, words + 3, 4);
        memcpy(info.vendor + 8, words + 2, 4);
        // The brand string is spread over three extended leaves.
        constexpr uint32_t kExtendedMaximum = 0x80000000, kBrandFirst = 0x80000002, kBrandLast = 0x80000004;
        cpuid(kExtendedMaximum, words);
        if (words[0] >= kBrandLast) {
            for (uint32_t i = 0; i <= kBrandLast - kBrandFirst; ++i) {
                cpuid(kBrandFirst + i, words);
                memcpy(info.brand + i * sizeof(words), words, sizeof(words));
            }
        }
#endif
        return info;
    }
}
