// Identifiers shared by platform profiles and device code.
// Channel, transport and model enums describe possible hardware; their
// presence here does not mean the current driver can drive every value.
// See LICENSE for distribution terms.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace cirrus::core {

    enum class AudioChannel : uint8_t {
        Left = 0,
        Right = 1,
        LeftTweeter = 2,
        RightTweeter = 3,
        MaxChannels = 4,
    };

    enum class BusTransportType : uint8_t {
        I2C = 0,
        SPI,
        SoundWire,
    };

    enum class AmplifierModel : uint16_t {
        Unknown = 0,
        CS35L41 = 0x3541,
        CS35L45 = 0x3545,
        CS35L51 = 0x3551,
        CS35L56 = 0x3556,
    };

}
