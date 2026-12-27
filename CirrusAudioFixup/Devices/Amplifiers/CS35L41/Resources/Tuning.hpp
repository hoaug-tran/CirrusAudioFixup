// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2021 Cirrus Logic, Inc.
//
// Tuning files that accompany the CS35L41 firmware in linux-firmware. Their
// values are used by the driver and are not uploaded to the DSP.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace cirrus::devices::amplifiers::cs35l41::tuning {

    // Gain codes of kRegAmplifierGainControl. The defaults are 17.5 dB for PCM and 19.5 dB for PDM.
    constexpr uint32_t kDefaultPcmGain = 17;
    constexpr uint32_t kMaximumPcmGain = 20;
    constexpr uint32_t kPdmGain = 19;
    constexpr uint32_t kPcmGainShift = 5;

    constexpr uint32_t kMagic = 0x109A4A35;
    constexpr uint32_t kVersion = 1;
    // Byte offsets in the file header and in a record.
    constexpr size_t kVersionOffset = 4, kFileSizeOffset = 8, kEntryCountOffset = 12;
    constexpr size_t kRecordTypeOffset = 4, kRecordSizeOffset = 8;
    constexpr size_t kMaximumSize = 65536;
    constexpr size_t kHeaderSize = 16;
    constexpr size_t kRecordHeaderSize = 12;
    constexpr uint32_t kGainRecordType = 0;
    constexpr size_t kGainRecordSize = kRecordHeaderSize + sizeof(uint32_t);

    /* Values of a tuning file
     * @pcmGain    PCM gain code, 0 to kMaximumPcmGain
     * @overridden *true* if the file contains a gain, *false* if *pcmGain* is the default
     */
    struct Parameters {
        uint32_t pcmGain{kDefaultPcmGain};
        bool overridden{false};
    };

    inline uint32_t readLittle32(const uint8_t* data) {
        return uint32_t(data[0]) | (uint32_t(data[1]) << 8) | (uint32_t(data[2]) << 16) | (uint32_t(data[3]) << 24);
    }

    /* Parses a tuning file
     * @data   File contents, or *null* with size 0 if the board has no tuning file
     * @size   File size in bytes
     * @output Receives the values. It holds the defaults if there is no file or parsing fails.
     *
     * The layout follows cs35l41_hda.c in Linux v6.12: a 16-byte header, then
     * records with an index, a type and a size word. The size includes these
     * 12 bytes. Records of an unknown type are skipped.
     *
     * @return *true* on success, *false* if the file is malformed
     */
    inline bool parse(const uint8_t* data, size_t size, Parameters& output) {
        output = {};
        if (!data && !size) {
            return true;
        }
        if (!data || size < kHeaderSize || size > kMaximumSize || (size & 3) || readLittle32(data) != kMagic ||
            readLittle32(data + kVersionOffset) != kVersion || readLittle32(data + kFileSizeOffset) != size) {
            return false;
        }
        const uint32_t entries = readLittle32(data + kEntryCountOffset);
        if (entries > (size - kHeaderSize) / kRecordHeaderSize) {
            return false;
        }
        Parameters pending{};
        size_t offset = kHeaderSize;
        for (uint32_t i = 0; i < entries; ++i) {
            if (size - offset < kRecordHeaderSize) {
                return false;
            }
            const uint32_t type = readLittle32(data + offset + kRecordTypeOffset);
            const uint32_t recordSize = readLittle32(data + offset + kRecordSizeOffset);
            if (recordSize < kRecordHeaderSize || (recordSize & 3) || recordSize > size - offset) {
                return false;
            }
            if (type == kGainRecordType) {
                if (recordSize != kGainRecordSize || pending.overridden) {
                    return false;
                }
                const uint32_t gain = readLittle32(data + offset + kRecordHeaderSize);
                if (gain > kMaximumPcmGain) {
                    return false;
                }
                pending.pcmGain = gain;
                pending.overridden = true;
            }
            offset += recordSize;
        }
        // Bytes left over mean that the entry count is wrong and a gain may have been missed.
        if (offset != size) {
            return false;
        }
        output = pending;
        return true;
    }

    /* @return The value of kRegAmplifierGainControl for a PCM gain code and the default PDM gain */
    inline uint32_t encodeGain(uint32_t pcmGain) { return (pcmGain << kPcmGainShift) | kPdmGain; }

}
