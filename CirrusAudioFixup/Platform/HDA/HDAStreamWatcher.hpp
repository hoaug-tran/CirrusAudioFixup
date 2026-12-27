// SPDX-License-Identifier: GPL-2.0-only
// HDA stream-format decoding and the playback format gate.
// The gate accepts 48 kHz PCM, which is the rate the amplifier clocks are set up for. Decoding another rate does not make that rate safe
// for playback.
#pragma once

#include <stdint.h>

namespace cirrus::platform::hda {

    // The vendor ID of a PCI device that has been removed or powered off reads as all ones.
    constexpr uint16_t kUnavailablePCIVendor = 0xFFFF;

    // HD Audio controller registers, as offsets into the BAR.
    namespace registers {
        // Offset of the BAR in PCI configuration space.
        constexpr uint8_t kBarOffset = 0x10;
        constexpr uint32_t kGlobalCapabilities = 0x00;
        // Stream counts in kGlobalCapabilities.
        constexpr uint32_t kBidirectionalStreamsShift = 3, kBidirectionalStreamsMask = 0x1F;
        constexpr uint32_t kInputStreamsShift = 8, kOutputStreamsShift = 12, kStreamCountMask = 0x0F;
        constexpr uint32_t kGlobalControl = 0x08;
        constexpr uint32_t kGlobalControlRunning = 1U << 0;
        constexpr uint32_t kStreamDescriptorBase = 0x80;
        constexpr uint32_t kStreamDescriptorStride = 0x20;
        constexpr uint32_t kStreamControl = 0x00;
        constexpr uint32_t kStreamFormat = 0x12;
        constexpr uint32_t kStreamReset = 1U << 0;
        constexpr uint32_t kStreamRun = 1U << 1;
        // Direction of a bidirectional stream: set for output.
        constexpr uint32_t kStreamOutputDirection = 1U << 19;
        constexpr uint32_t kStreamTagShift = 20, kStreamTagMask = 0x0F;
    }

    // Fields of the stream format, HD Audio specification 3.7.1. Multiplier, divisor and channel count are stored minus one.
    namespace stream_format {
        constexpr uint16_t kNonPCM = 1U << 15;
        constexpr uint16_t kBase44100 = 1U << 14;
        constexpr uint16_t kReserved = 1U << 7;
        constexpr uint32_t kMultiplierShift = 11, kDivisorShift = 8, kSampleSizeShift = 4;
        constexpr uint32_t kFieldMask = 7, kChannelsMask = 0x0F;
        constexpr uint32_t kMaxMultiplier = 4;
        constexpr uint32_t kSampleRate44100 = 44100, kSampleRate48000 = 48000;
        constexpr uint32_t kSize8 = 0, kSize16 = 1, kSize20 = 2, kSize24 = 3, kSize32 = 4;
    }

    class HDAStreamWatcher {
      public:
        static bool isFormatSupported(uint16_t format) {
            // Bit 15 selects non-PCM; bit 7 is reserved. Channels are encoded as
            // count minus one. Compare the rate ratio exactly to avoid rounding
            // an unsupported format into the fixed 48 kHz clock profile.
            const uint32_t channels = decodeChannelCount(format), sampleSize = decodeField(format, stream_format::kSampleSizeShift);
            return !(format & (stream_format::kNonPCM | stream_format::kReserved)) && multiplier(format) <= stream_format::kMaxMultiplier &&
                   baseRate(format) * multiplier(format) == stream_format::kSampleRate48000 * divisor(format) &&
                   (channels == 2 || channels == 4) && sampleSize >= stream_format::kSize16 && sampleSize <= stream_format::kSize24;
        }

        static uint32_t decodeSampleRate(uint16_t format) { return baseRate(format) * multiplier(format) / divisor(format); }

        static unsigned decodeChannelCount(uint16_t format) { return (format & stream_format::kChannelsMask) + 1; }

        /* @return The sample size in bits, or 0 for a reserved encoding */
        static uint8_t decodeBitsPerSample(uint16_t format) {
            switch (decodeField(format, stream_format::kSampleSizeShift)) {
            case stream_format::kSize8:
                return 8;
            case stream_format::kSize16:
                return 16;
            case stream_format::kSize20:
                return 20;
            case stream_format::kSize24:
                return 24;
            case stream_format::kSize32:
                return 32;
            default:
                return 0;
            }
        }

      private:
        static uint32_t decodeField(uint16_t format, uint32_t shift) { return (format >> shift) & stream_format::kFieldMask; }
        static uint32_t baseRate(uint16_t format) {
            return (format & stream_format::kBase44100) ? stream_format::kSampleRate44100 : stream_format::kSampleRate48000;
        }
        static uint32_t multiplier(uint16_t format) { return decodeField(format, stream_format::kMultiplierShift) + 1; }
        static uint32_t divisor(uint16_t format) { return decodeField(format, stream_format::kDivisorShift) + 1; }
    };

}
