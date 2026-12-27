// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2005 Stephen Street / StreetFire Sound Labs
// Copyright (C) 2013-2021 Intel Corporation
//
// PCI IDs and clocks from intel-lpss-pci.c, register layout from spi-pxa2xx.c, both in Linux at 7be4bc52fd9e.
#pragma once
#include <stdint.h>
namespace cirrus::transport::intel {
    inline constexpr uint16_t kIntelVendorId = 0x8086;

    /* Differences between the controller generations
     * @rootClockHz Input clock of the fractional divider in Hz
     * @capabilities *true* if the capabilities register exists
     * @forceClockGate *true* if the clock must be forced on while the chip select changes
     * @selectMask Bits that select the native chip select, *0* if there is only one
     */
    struct LPSSSPIProfile {
        uint32_t rootClockHz;
        bool capabilities;
        bool forceClockGate;
        uint32_t selectMask;
    };
    inline constexpr uint32_t kClock100MHz = 100000000;
    inline constexpr uint32_t kClock120MHz = 120000000;
    inline constexpr uint32_t kNativeSelectMask = 3U << 8;
    inline constexpr LPSSSPIProfile kSunrisePointProfile{kClock120MHz, false, false, 0};
    inline constexpr LPSSSPIProfile kCannonLake100MHzProfile{kClock100MHz, true, true, kNativeSelectMask};
    inline constexpr LPSSSPIProfile kCannonLake120MHzProfile{kClock120MHz, true, true, kNativeSelectMask};

    /* @return *true* and the profile of a PCI device, *false* if it is not a supported controller */
    inline bool lookupLPSSSPIProfile(uint16_t vendor, uint16_t device, LPSSSPIProfile& result) {
        if (vendor != kIntelVendorId) {
            return false;
        }
        switch (device) {
        case 0x9d29:
        case 0x9d2a:
        case 0xa129:
        case 0xa12a:
        case 0xa2a9:
        case 0xa2aa:
        case 0xa3a9:
        case 0xa3aa:
            result = kSunrisePointProfile;
            return true;
        case 0x0ac2:
        case 0x0ac4:
        case 0x0ac6:
        case 0x1ac2:
        case 0x1ac4:
        case 0x1ac6:
        case 0x31c2:
        case 0x31c4:
        case 0x31c6:
        case 0x4b2a:
        case 0x4b2b:
        case 0x4b37:
        case 0x5ac2:
        case 0x5ac4:
        case 0x5ac6:
        case 0x98aa:
            // Broxton controllers use the same registers and clock.
            result = kCannonLake100MHzProfile;
            return true;
        case 0x02aa:
        case 0x02ab:
        case 0x02fb:
        case 0x06aa:
        case 0x06ab:
        case 0x06fb:
        case 0x34aa:
        case 0x34ab:
        case 0x34fb:
        case 0x4daa:
        case 0x4dab:
        case 0x4dfb:
        case 0x9daa:
        case 0x9dab:
        case 0x9dfb:
        case 0xa0aa:
        case 0xa0ab:
        case 0xa0de:
        case 0xa0df:
        case 0xa0fb:
        case 0xa0fd:
        case 0xa0fe:
        case 0xa32a:
        case 0xa32b:
        case 0xa37b:
            result = kCannonLake120MHzProfile;
            return true;
        case 0x43aa:
        case 0x43ab:
        case 0x43fb:
        case 0x43fd:
        case 0x4d27:
        case 0x4d30:
        case 0x4d46:
        case 0x51aa:
        case 0x51ab:
        case 0x51fb:
        case 0x54aa:
        case 0x54ab:
        case 0x54fb:
        case 0x6e2a:
        case 0x6e2b:
        case 0x6e5e:
        case 0x7727:
        case 0x7730:
        case 0x7746:
        case 0x7a2a:
        case 0x7a2b:
        case 0x7a79:
        case 0x7a7b:
        case 0x7aaa:
        case 0x7aab:
        case 0x7af9:
        case 0x7afb:
        case 0x7e27:
        case 0x7e30:
        case 0x7e46:
        case 0x7f2a:
        case 0x7f2b:
        case 0x7f5e:
        case 0x7f5f:
        case 0xa827:
        case 0xa830:
        case 0xa846:
        case 0xd327:
        case 0xd330:
        case 0xd347:
        case 0xe327:
        case 0xe330:
        case 0xe346:
        case 0xe427:
        case 0xe430:
        case 0xe446:
            result = kCannonLake100MHzProfile;
            return true;
        default:
            return false;
        }
    }
}
