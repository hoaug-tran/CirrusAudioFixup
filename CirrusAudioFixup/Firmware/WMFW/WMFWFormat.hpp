// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2012 Wolfson Microelectronics plc
// Copyright (C) 2015-2021 Cirrus Logic, Inc. and Cirrus Logic International Semiconductor Ltd.
//
#pragma once
// Layout of the WMFW firmware container, the WMDR coefficient container and the
// algorithm table that a running HALO DSP exposes in XM memory.
// Container addresses count DSP words. Convert them with WMFWMemoryMapper before
// using them as register addresses.

#include <stddef.h>
#include <stdint.h>

namespace cirrus::firmware::wmfw {

    /* Region types stored in the top byte of a WMFW region header
     *
     * The same codes appear as memory types in control descriptors and coefficient blocks.
     */
    enum class RegionType : uint32_t {
        XmUnpacked = 0x05,
        YmUnpacked = 0x06,
        PmPacked = 0x10,
        XmPacked = 0x11,
        YmPacked = 0x12,
        AlgorithmData = 0xF2,
        Metadata = 0xFC,
        NameText = 0xFE,
        InfoText = 0xFF,
    };

    // Capacity of the parsed views. A file that needs more is rejected.
    constexpr size_t kMaxFirmwareRegions = 96;
    constexpr size_t kMaxMappedRegions = 192;
    constexpr size_t kMaxAlgorithms = 64;
    constexpr size_t kMaxControls = 512;
    constexpr size_t kMaxCoefficients = 128;
    constexpr size_t kMaxNameBytes = 64;

    // WMFW file header: magic, length, revision, core, version, memory sizes and footer.
    constexpr char kFirmwareMagic[] = "WMFW";
    constexpr size_t kMagicBytes = 4;
    constexpr size_t kHeaderLengthOffset = 4;
    constexpr size_t kFirmwareCoreOffset = 10;
    constexpr size_t kFirmwareVersionOffset = 11;
    constexpr size_t kFirmwareHeaderBytes = 40;
    constexpr uint8_t kFirmwareCoreHalo = 4;
    constexpr uint8_t kFirmwareVersionHalo = 3;

    // WMFW region header: 24-bit word offset and 8-bit type, then the payload length.
    constexpr size_t kRegionLengthOffset = 4;
    constexpr size_t kRegionHeaderBytes = 8;
    constexpr uint32_t kRegionTypeShift = 24;
    constexpr uint32_t kRegionAddressMask = 0x00FFFFFF;

    // WMDR file header. The format revision is the low byte of a big-endian word.
    constexpr char kCoefficientMagic[] = "WMDR";
    constexpr size_t kCoefficientRevisionOffset = 11;
    constexpr size_t kCoefficientHeaderBytes = 16;
    // Linux cs_dsp_load_coeff accepts format revisions 1, 2 and 3.
    constexpr uint8_t kCoefficientRevisionMin = 1;
    constexpr uint8_t kCoefficientRevisionMax = 3;

    // WMDR block header: byte offset, type, algorithm ID, version, sample rate, length.
    constexpr size_t kBlockTypeOffset = 2;
    constexpr size_t kBlockAlgorithmOffset = 4;
    constexpr size_t kBlockLengthOffset = 16;
    constexpr size_t kBlockHeaderBytes = 20;
    // Text and metadata blocks carry their type code in the high byte.
    constexpr uint32_t kBlockTextTypeShift = 8;

    // Algorithm table in unpacked XM. One 32-bit big-endian word holds each 24-bit value.
    // Word 0 starts the header, and the firmware's own entry begins at word 3.
    constexpr uint32_t kTableFirmwareEntryWord = 3;
    constexpr uint32_t kTableCountWord = 9;
    constexpr uint32_t kTableHeaderWords = 10;
    constexpr uint32_t kTableEntryWords = 6;
    constexpr size_t kTableWordBytes = 4;
    constexpr size_t kTableHeaderBytes = kTableHeaderWords * kTableWordBytes;
    constexpr size_t kTableEntryBytes = kTableEntryWords * kTableWordBytes;
    // Word positions inside one entry.
    constexpr uint32_t kEntryIdWord = 0;
    constexpr uint32_t kEntryVersionWord = 1;
    constexpr uint32_t kEntryXmBaseWord = 2;
    constexpr uint32_t kEntryYmBaseWord = 4;
    // Algorithm IDs and base addresses are 24 bits wide.
    constexpr uint32_t kDspWordMask = 0x00FFFFFF;

    // Published by WMFWMemoryMapper for regions that have no register address.
    constexpr uint32_t kUnmappedRegister = 0xFFFFFFFF;

    /* Tells DSP memory apart from text, metadata and control descriptors
     * @type Region type to classify
     *
     * @return *true* if the region is uploaded to DSP memory, *false* otherwise
     */
    constexpr bool isMemoryRegion(RegionType type) {
        return type == RegionType::PmPacked || type == RegionType::XmPacked || type == RegionType::YmPacked ||
               type == RegionType::XmUnpacked || type == RegionType::YmUnpacked;
    }

    /* Identifies coefficient blocks that hold text or metadata
     * @type Raw type field of a WMDR block
     *
     * @return *true* if the block must be skipped during upload, *false* otherwise
     */
    constexpr bool isCoefficientText(uint32_t type) {
        return type == uint32_t(RegionType::NameText) << kBlockTextTypeShift ||
               type == uint32_t(RegionType::InfoText) << kBlockTextTypeShift ||
               type == uint32_t(RegionType::Metadata) << kBlockTextTypeShift;
    }

    /* Identifies coefficient blocks that target XM or YM memory
     * @type Raw type field of a WMDR block
     *
     * @return *true* if the block holds coefficients, *false* otherwise
     */
    constexpr bool isCoefficientMemory(uint32_t type) {
        return isMemoryRegion(RegionType(type)) && RegionType(type) != RegionType::PmPacked;
    }

}

using RegionType = cirrus::firmware::wmfw::RegionType;
