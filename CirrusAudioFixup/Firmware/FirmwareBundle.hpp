// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
namespace cirrus::firmware {
    /* Kind of firmware in a bundle
     *
     * *None* has no program, *Deferred* leaves the choice of the files to the driver.
     */
    enum class FirmwareFormat { None, WMFW, Vendor, Deferred };
    /* Amplifier a bundle is made for
     * @siliconId Value of the device ID register
     * @speakerId Speaker variant of the machine
     * @channelIndex Speaker channel, *0* is left and *1* is right
     * @resourceId Name of the tuning
     */
    struct FirmwareTarget {
        uint32_t siliconId{0};
        uint16_t subsystemVendor{0}, subsystemDevice{0};
        uint32_t speakerId{0}, channelIndex{0};
        const char* resourceId{nullptr};
        bool matches(const FirmwareTarget& other) const {
            return siliconId && subsystemVendor && subsystemDevice && resourceId && *resourceId && other.resourceId &&
                   siliconId == other.siliconId && subsystemVendor == other.subsystemVendor && subsystemDevice == other.subsystemDevice &&
                   speakerId == other.speakerId && channelIndex == other.channelIndex && !strcmp(resourceId, other.resourceId);
        }
    };
    /* Firmware linked into the kext or supplied by a board. The data is borrowed.
     * @program DSP program, *nullptr* if there is none
     * @tuning Coefficients, *nullptr* if there are none
     */
    struct FirmwareBundle {
        FirmwareTarget target{};
        FirmwareFormat format{FirmwareFormat::None};
        const uint8_t* program{nullptr};
        size_t programBytes{0};
        const uint8_t* tuning{nullptr};
        size_t tuningBytes{0};
        /* Checks the target and that the fields fit the format. The driver still has to validate the data.
         *
         * @return *true* if this bundle can be used for *expected*
         */
        bool matches(const FirmwareTarget& expected) const {
            if (!target.matches(expected) || bool(tuning) != bool(tuningBytes)) {
                return false;
            }
            if (format == FirmwareFormat::Deferred) {
                return !program && !programBytes && !tuning && !tuningBytes;
            }
            if (format == FirmwareFormat::None) {
                return !program && !programBytes;
            }
            return (format == FirmwareFormat::WMFW || format == FirmwareFormat::Vendor) && program && programBytes;
        }
    };
}
