// SPDX-License-Identifier: GPL-2.0-only
#pragma once
// WMFW and coefficient parsing, memory mapping and control lookup.
// Parsed views borrow the input buffer. Keep it alive until upload and control
// lookup have finished.

#include "Firmware/WMFW/WMFWFormat.hpp"
#include "Support/Logging.hpp"

#include <IOKit/IOLib.h>

enum class MappingStatus {
    OK = 0,
    UnsupportedRegion,
    Overflow,
};

struct FirmwareSpan {
    const uint8_t* begin;
    uint32_t size;
};

struct FirmwareRegion {
    RegionType regionType;
    uint32_t baseWordOffset;
    const uint8_t* data;
    uint32_t length;
};

// Base addresses count DSP words. They come from the table of the running firmware.
struct AlgorithmInfo {
    uint32_t id;
    uint32_t baseWordOffset;
    uint32_t ymBaseWordOffset;
};

struct CoefficientBlock {
    uint32_t id;
    uint16_t type;
    uint32_t offset;
    uint32_t length;
    const uint8_t* data;
};

// Control descriptor from the WMFW file. The offset counts words from the algorithm base.
struct WMFWControl {
    uint16_t offset;
    RegionType type;
    char name[cirrus::firmware::wmfw::kMaxNameBytes];
    uint32_t len;
};

struct WMFWAlgorithm {
    uint32_t id;
    char name[cirrus::firmware::wmfw::kMaxNameBytes];
    uint32_t firstControl;
    uint32_t controlCount;
};

struct WMFWControlRef {
    const WMFWAlgorithm* algorithm;
    const WMFWControl* control;
};

/* Parsed firmware, its live algorithm table and the current coefficient file
 *
 * parseWMFW fills the regions, algorithms and controls described by the file.
 * parseAlgorithmTable fills the addresses used by the running DSP, and parseBIN fills the
 * coefficient blocks. The object is too large for the kernel stack.
 */
struct FirmwareImage {
    uint32_t firmwareId;
    uint32_t haloFirmwareVersion;
    uint32_t algorithmTotal;

    uint32_t algorithmCount;
    AlgorithmInfo algorithms[cirrus::firmware::wmfw::kMaxAlgorithms];

    uint32_t wmfwAlgorithmCount;
    WMFWAlgorithm wmfwAlgorithms[cirrus::firmware::wmfw::kMaxAlgorithms];

    uint32_t wmfwControlCount;
    WMFWControl wmfwControls[cirrus::firmware::wmfw::kMaxControls];

    uint32_t regionCount;
    FirmwareRegion regions[cirrus::firmware::wmfw::kMaxFirmwareRegions];

    uint32_t coefficientCount;
    CoefficientBlock coefficients[cirrus::firmware::wmfw::kMaxCoefficients];
    uint32_t totalCoeffPayloadBytes;
};

struct MappedRegion {
    RegionType regionType;
    uint32_t firmwareAddress;
    uint32_t dspRegister;
    uint32_t size;
    FirmwareSpan data;
};

struct MappedImage {
    MappedRegion regions[cirrus::firmware::wmfw::kMaxMappedRegions];
    uint32_t regionCount;
};

/* Converts DSP word addresses to register addresses */
class WMFWMemoryMapper {
  public:
    /* Maps a word offset in one DSP memory to a register address
     * @type       DSP memory that holds the word
     * @wordOffset Offset from the start of that memory, in DSP words
     * @byteOffset Extra offset added to the register address, in bytes
     * @regAddress Receives the register address; unchanged on failure
     *
     * Packed XM and YM store four 24-bit words in three registers, so the base is rounded
     * down to a register boundary before the byte offset is added.
     *
     * @return *OK* on success, *UnsupportedRegion* if the type is not DSP memory, *Overflow*
     * if the result does not fit in 32 bits
     */
    static MappingStatus mapPackedAddress(RegionType type, uint32_t wordOffset, uint32_t byteOffset, uint32_t& regAddress) {
        // Register windows of the HALO DSP memories, the same in every supported amplifier.
        constexpr uint64_t kXmPackedBase = 0x02000000, kXmUnpackedBase = 0x02800000;
        constexpr uint64_t kYmPackedBase = 0x02C00000, kYmUnpackedBase = 0x03400000;
        constexpr uint64_t kPmPackedBase = 0x03800000;
        // Register bytes per DSP word.
        constexpr uint64_t kPmStride = 5, kPackedXmYmStride = 3, kUnpackedStride = 4;
        uint64_t base = 0, stride = 0;
        switch (type) {
        case RegionType::PmPacked:
            base = kPmPackedBase;
            stride = kPmStride;
            break;
        case RegionType::XmPacked:
            base = kXmPackedBase;
            stride = kPackedXmYmStride;
            break;
        case RegionType::YmPacked:
            base = kYmPackedBase;
            stride = kPackedXmYmStride;
            break;
        case RegionType::XmUnpacked:
            base = kXmUnpackedBase;
            stride = kUnpackedStride;
            break;
        case RegionType::YmUnpacked:
            base = kYmUnpackedBase;
            stride = kUnpackedStride;
            break;
        default:
            return MappingStatus::UnsupportedRegion;
        }
        uint64_t address = base + uint64_t(wordOffset) * stride;
        if (stride == kPackedXmYmStride) {
            address &= ~uint64_t(3);
        }
        address += byteOffset;
        if (address > UINT32_MAX) {
            return MappingStatus::Overflow;
        }
        regAddress = static_cast<uint32_t>(address);
        return MappingStatus::OK;
    }

    /* Maps every region of a parsed WMFW file
     * @image     Image filled by parseWMFW
     * @outMapped Receives the mapped regions
     *
     * Text, metadata and descriptor regions are kept with *kUnmappedRegister* as address.
     *
     * @return *true* if every region was mapped, *false* otherwise
     */
    static bool mapFirmwareImage(const FirmwareImage& image, MappedImage& outMapped) {
        using namespace cirrus::firmware::wmfw;
        outMapped.regionCount = 0;
        if (image.regionCount > kMaxFirmwareRegions) {
            return false;
        }
        for (uint32_t i = 0; i < image.regionCount; i++) {
            const FirmwareRegion& source = image.regions[i];
            uint32_t dspRegister = kUnmappedRegister;
            if (isMemoryRegion(source.regionType) &&
                mapPackedAddress(source.regionType, source.baseWordOffset, 0, dspRegister) != MappingStatus::OK) {
                CIRRUS_ERR("mapping failed for firmware region %u", i);
                return false;
            }
            outMapped.regions[outMapped.regionCount++] = {
                source.regionType, source.baseWordOffset, dspRegister, source.length, {source.data, source.length}};
        }
        return true;
    }

    /* Maps the coefficient blocks against the live algorithm table
     * @image     Image filled by parseAlgorithmTable and parseBIN
     * @outMapped Receives the mapped regions; text and metadata blocks are left out
     *
     * @return *true* on success, *false* if a block names an unknown algorithm, an unsupported
     * memory or an address outside the register space
     */
    static bool mapCoefficients(const FirmwareImage& image, MappedImage& outMapped) {
        using namespace cirrus::firmware::wmfw;
        outMapped.regionCount = 0;
        if (image.coefficientCount > kMaxCoefficients || image.algorithmCount > kMaxAlgorithms) {
            return false;
        }
        for (uint32_t i = 0; i < image.coefficientCount; i++) {
            const CoefficientBlock& block = image.coefficients[i];
            if (isCoefficientText(block.type)) {
                continue;
            }
            const auto type = RegionType(block.type);
            uint32_t base = 0;
            if (!isCoefficientMemory(block.type) || !algorithmBase(image, block.id, type, base)) {
                CIRRUS_ERR("coefficient block %u has no target: algorithm=0x%06X type=0x%X", i, block.id, block.type);
                return false;
            }
            uint32_t dspRegister = 0;
            if (mapPackedAddress(type, base, block.offset, dspRegister) != MappingStatus::OK) {
                return false;
            }
            outMapped.regions[outMapped.regionCount++] = {type, base, dspRegister, block.length, {block.data, block.length}};
        }
        return true;
    }

    /* Finds the base address of an algorithm in one DSP memory
     * @image Image filled by parseAlgorithmTable
     * @id    Algorithm ID
     * @type  XM or YM, packed or unpacked
     * @base  Receives the base in DSP words; unchanged on failure
     *
     * @return *true* if the algorithm is present and the memory is XM or YM, *false* otherwise
     */
    static bool algorithmBase(const FirmwareImage& image, uint32_t id, RegionType type, uint32_t& base) {
        const bool xm = type == RegionType::XmPacked || type == RegionType::XmUnpacked;
        const bool ym = type == RegionType::YmPacked || type == RegionType::YmUnpacked;
        if ((!xm && !ym) || image.algorithmCount > cirrus::firmware::wmfw::kMaxAlgorithms) {
            return false;
        }
        for (uint32_t i = 0; i < image.algorithmCount; ++i) {
            if (image.algorithms[i].id == id) {
                base = xm ? image.algorithms[i].baseWordOffset : image.algorithms[i].ymBaseWordOffset;
                return true;
            }
        }
        return false;
    }
};

/* Parses firmware files and resolves controls. Every function rejects truncated input. */
class WMFWParser {
  public:
    /* Checks the WMFW header and walks the region list
     * @data File contents
     * @size File size in bytes
     *
     * @return *true* if the file targets a HALO core and every region lies inside it, *false* otherwise
     */
    static bool validateWMFW(const uint8_t* data, size_t size) {
        using namespace cirrus::firmware::wmfw;
        if (!data || size < kFirmwareHeaderBytes || size > UINT32_MAX || memcmp(data, kFirmwareMagic, kMagicBytes)) {
            return false;
        }
        if (readLE32(data + kHeaderLengthOffset) != kFirmwareHeaderBytes || data[kFirmwareCoreOffset] != kFirmwareCoreHalo ||
            data[kFirmwareVersionOffset] != kFirmwareVersionHalo) {
            return false;
        }
        size_t pos = kFirmwareHeaderBytes;
        uint32_t count = 0;
        while (pos < size) {
            if (size - pos < kRegionHeaderBytes || ++count > kMaxFirmwareRegions) {
                return false;
            }
            const uint32_t length = readLE32(data + pos + kRegionLengthOffset);
            pos += kRegionHeaderBytes;
            if (length > size - pos) {
                return false;
            }
            pos += length;
        }
        return count != 0;
    }

    static inline uint32_t readLE32(const uint8_t* p) {
        return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
    }

    static inline uint16_t readLE16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }

    /* Reads one big-endian word of the algorithm table
     * @data    Start of the table
     * @wordIdx Index of the 32-bit word; the caller checks the bounds
     */
    static inline uint32_t readUnpacked32BE(const uint8_t* data, uint32_t wordIdx) {
        const uint8_t* p = data + size_t(wordIdx) * cirrus::firmware::wmfw::kTableWordBytes;
        return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
    }

    /* Resolves a control to its register address
     * @fw  Image that also holds the live algorithm table
     * @ref Control returned by findControl
     * @reg Receives the register address, or 0 on failure
     *
     * @return *true* on success, *false* if the control is empty, the algorithm is not loaded or
     * the address does not fit
     */
    static bool resolveControl(const FirmwareImage& fw, const WMFWControlRef& ref, uint32_t& reg) {
        reg = 0;
        if (!ref.algorithm || !ref.control || !ref.control->len) {
            return false;
        }
        const auto& control = *ref.control;
        uint32_t base = 0;
        if (!WMFWMemoryMapper::algorithmBase(fw, ref.algorithm->id, control.type, base) || base > UINT32_MAX - control.offset) {
            return false;
        }
        return WMFWMemoryMapper::mapPackedAddress(control.type, base + control.offset, 0, reg) == MappingStatus::OK;
    }

    /* Finds a control by name
     * @fw   Image filled by parseWMFW
     * @name Exact control name
     * @out  Receives pointers into the image, or null pointers on failure
     *
     * @return *true* if the control exists, *false* otherwise. The first match wins when several
     * algorithms use the same name.
     */
    static bool findControl(const FirmwareImage* fw, const char* name, WMFWControlRef& out) {
        using namespace cirrus::firmware::wmfw;
        out = {};
        if (!fw || !name || fw->wmfwAlgorithmCount > kMaxAlgorithms || fw->wmfwControlCount > kMaxControls) {
            return false;
        }
        for (uint32_t i = 0; i < fw->wmfwAlgorithmCount; i++) {
            const WMFWAlgorithm& alg = fw->wmfwAlgorithms[i];
            if (alg.firstControl > fw->wmfwControlCount || alg.controlCount > fw->wmfwControlCount - alg.firstControl) {
                return false;
            }
            for (uint32_t j = 0; j < alg.controlCount; j++) {
                const WMFWControl& ctl = fw->wmfwControls[alg.firstControl + j];
                if (strncmp(ctl.name, name, sizeof(ctl.name)) == 0) {
                    out.algorithm = &alg;
                    out.control = &ctl;
                    return true;
                }
            }
        }
        return false;
    }

    /* Resolves a control that holds one 32-bit word
     * @fw          Image that also holds the live algorithm table
     * @name        Exact control name
     * @algorithmId Algorithm that must own the control
     * @type        DSP memory that must hold the control
     * @reg         Receives the register address, or 0 on failure
     *
     * @return *true* if the control exists with this owner, memory and size, *false* otherwise
     */
    static bool resolveWordControl(const FirmwareImage& fw, const char* name, uint32_t algorithmId, RegionType type, uint32_t& reg) {
        WMFWControlRef ref{};
        reg = 0;
        return findControl(&fw, name, ref) && ref.algorithm->id == algorithmId && ref.control->type == type &&
               ref.control->len == sizeof(uint32_t) && resolveControl(fw, ref, reg);
    }

    /* Parses a WMFW file
     * @data     File contents, borrowed by the image
     * @size     File size in bytes
     * @outImage Receives the parsed file; previous contents are discarded
     *
     * @return *true* on success, *false* if the file is malformed, in which case the image is zeroed
     */
    static bool parseWMFW(const uint8_t* data, size_t size, FirmwareImage* outImage) {
        if (!outImage) {
            return false;
        }
        memset(static_cast<void*>(outImage), 0, sizeof(*outImage));
        if (validateWMFW(data, size) && parseRegions(data, size, *outImage)) {
            return true;
        }
        memset(static_cast<void*>(outImage), 0, sizeof(*outImage));
        return false;
    }

    /* Reads one entry of the algorithm table
     * @table Start of the buffer that holds the entry
     * @word  Index of the first word of the entry
     * @out   Receives the ID and base addresses
     *
     * @return *true* if the ID is non-zero and all values fit in 24 bits, *false* otherwise
     */
    static bool readAlgorithmEntry(const uint8_t* table, uint32_t word, AlgorithmInfo& out) {
        using namespace cirrus::firmware::wmfw;
        out.id = readUnpacked32BE(table, word + kEntryIdWord);
        out.baseWordOffset = readUnpacked32BE(table, word + kEntryXmBaseWord);
        out.ymBaseWordOffset = readUnpacked32BE(table, word + kEntryYmBaseWord);
        return out.id && out.id <= kDspWordMask && out.baseWordOffset <= kDspWordMask && out.ymBaseWordOffset <= kDspWordMask;
    }

    /* Parses a complete algorithm table read from unpacked XM
     * @vmem     Table contents
     * @size     Number of bytes read; must cover every entry named by the header
     * @outImage Receives the firmware ID, its version and the algorithm bases
     *
     * Entry 0 describes the firmware itself, so algorithmCount is one more than algorithmTotal.
     *
     * @return *true* on success, *false* if the table is truncated, too large or repeats an ID.
     * The image then reports no algorithms.
     */
    static bool parseAlgorithmTable(const uint8_t* vmem, size_t size, FirmwareImage& outImage) {
        using namespace cirrus::firmware::wmfw;
        outImage.algorithmCount = 0;
        outImage.firmwareId = outImage.haloFirmwareVersion = outImage.algorithmTotal = 0;
        if (!vmem || size < kTableHeaderBytes) {
            return false;
        }
        const uint32_t count = readUnpacked32BE(vmem, kTableCountWord);
        if (!count || count >= kMaxAlgorithms || size < kTableHeaderBytes + size_t(count) * kTableEntryBytes) {
            return false;
        }
        for (uint32_t i = 0; i <= count; ++i) {
            const uint32_t word = i ? kTableHeaderWords + (i - 1) * kTableEntryWords : kTableFirmwareEntryWord;
            if (!readAlgorithmEntry(vmem, word, outImage.algorithms[i]) || containsAlgorithm(outImage, i, outImage.algorithms[i].id)) {
                return false;
            }
        }
        outImage.firmwareId = outImage.algorithms[0].id;
        outImage.haloFirmwareVersion = readUnpacked32BE(vmem, kTableFirmwareEntryWord + kEntryVersionWord);
        outImage.algorithmTotal = count;
        outImage.algorithmCount = count + 1;
        return true;
    }

    /* Looks for an ID among the first entries of the algorithm table
     * @image Image that holds the entries
     * @count Number of entries to search
     * @id    Algorithm ID
     *
     * @return *true* if the ID is already present, *false* otherwise
     */
    static bool containsAlgorithm(const FirmwareImage& image, uint32_t count, uint32_t id) {
        for (uint32_t i = 0; i < count; ++i) {
            if (image.algorithms[i].id == id) {
                return true;
            }
        }
        return false;
    }

    /* Parses a WMDR coefficient file
     * @data     File contents, borrowed by the image
     * @size     File size in bytes
     * @outImage Receives the coefficient blocks; other parts of the image are kept
     *
     * @return *true* on success, *false* if the file is malformed. The image then holds no
     * coefficients.
     */
    static bool parseBIN(const uint8_t* data, size_t size, FirmwareImage* outImage) {
        using namespace cirrus::firmware::wmfw;
        if (!outImage) {
            return false;
        }
        outImage->coefficientCount = outImage->totalCoeffPayloadBytes = 0;
        if (!data || size < kCoefficientHeaderBytes || size > UINT32_MAX || memcmp(data, kCoefficientMagic, kMagicBytes)) {
            return false;
        }
        const uint8_t revision = data[kCoefficientRevisionOffset];
        const uint32_t headerLength = readLE32(data + kHeaderLengthOffset);
        if (revision < kCoefficientRevisionMin || revision > kCoefficientRevisionMax || headerLength < kCoefficientHeaderBytes ||
            headerLength > size) {
            return false;
        }

        size_t pos = headerLength;
        uint32_t count = 0;
        uint32_t payloadBytes = 0;
        while (pos < size) {
            if (size - pos < kBlockHeaderBytes || count >= kMaxCoefficients) {
                return false;
            }
            const uint8_t* header = data + pos;
            auto& block = outImage->coefficients[count];
            block.offset = readLE16(header);
            block.type = readLE16(header + kBlockTypeOffset);
            block.id = readLE32(header + kBlockAlgorithmOffset);
            block.length = readLE32(header + kBlockLengthOffset);
            if (!isCoefficientMemory(block.type) && !isCoefficientText(block.type)) {
                return false;
            }
            pos += kBlockHeaderBytes;
            const uint64_t padded = (uint64_t(block.length) + 3) & ~uint64_t(3);
            if (padded > size - pos) {
                return false;
            }
            block.data = data + pos;
            pos += static_cast<size_t>(padded);
            payloadBytes += block.length;
            ++count;
        }
        outImage->coefficientCount = count;
        outImage->totalCoeffPayloadBytes = payloadBytes;
        return count != 0;
    }

  private:
    /* Bounded reader for algorithm descriptors. A failed read leaves the position unchanged. */
    struct Cursor {
        const uint8_t* data;
        size_t size;
        size_t pos;

        const uint8_t* take(size_t bytes) {
            if (bytes > size - pos) {
                return nullptr;
            }
            const uint8_t* p = data + pos;
            pos += bytes;
            return p;
        }

        /* Reads a length-prefixed string padded to four bytes
         * @prefixBytes Size of the length prefix, 1 or 2
         * @out         Receives the text, truncated to fit; pass null to skip it
         * @outBytes    Capacity of out, including the terminator
         */
        bool readString(size_t prefixBytes, char* out = nullptr, size_t outBytes = 0) {
            if (prefixBytes > size - pos) {
                return false;
            }
            const size_t length = prefixBytes == 1 ? data[pos] : readLE16(data + pos);
            const uint8_t* field = take((length + prefixBytes + 3) & ~size_t(3));
            if (!field) {
                return false;
            }
            if (out && outBytes) {
                const size_t copied = length < outBytes ? length : outBytes - 1;
                memcpy(out, field + prefixBytes, copied);
                out[copied] = '\0';
            }
            return true;
        }
    };

    static bool parseRegions(const uint8_t* data, size_t size, FirmwareImage& image) {
        using namespace cirrus::firmware::wmfw;
        // validateWMFW has already checked the region count and all lengths.
        for (size_t pos = kFirmwareHeaderBytes; pos < size;) {
            const uint32_t typeAndOffset = readLE32(data + pos);
            const uint32_t length = readLE32(data + pos + kRegionLengthOffset);
            const auto type = RegionType(typeAndOffset >> kRegionTypeShift);
            pos += kRegionHeaderBytes;
            image.regions[image.regionCount++] = {type, typeAndOffset & kRegionAddressMask, data + pos, length};
            switch (type) {
            case RegionType::PmPacked:
            case RegionType::XmPacked:
            case RegionType::YmPacked:
            case RegionType::XmUnpacked:
            case RegionType::YmUnpacked:
            case RegionType::Metadata:
            case RegionType::NameText:
            case RegionType::InfoText:
                break;
            case RegionType::AlgorithmData:
                if (!parseAlgorithmData(data + pos, length, image)) {
                    return false;
                }
                break;
            default:
                return false;
            }
            pos += length;
        }
        return true;
    }

    static bool parseAlgorithmData(const uint8_t* data, size_t size, FirmwareImage& image) {
        using namespace cirrus::firmware::wmfw;
        Cursor cursor{data, size, 0};
        const uint8_t* id = cursor.take(4);
        if (!id || image.wmfwAlgorithmCount >= kMaxAlgorithms) {
            return false;
        }
        WMFWAlgorithm& alg = image.wmfwAlgorithms[image.wmfwAlgorithmCount++];
        alg.id = readLE32(id);
        alg.firstControl = image.wmfwControlCount;
        // The name has a one-byte length and the description a two-byte length.
        if (!cursor.readString(1, alg.name, sizeof(alg.name)) || !cursor.readString(2)) {
            return false;
        }
        const uint8_t* controls = cursor.take(4);
        if (!controls) {
            return false;
        }
        for (uint32_t remaining = readLE32(controls); remaining; --remaining) {
            if (!parseControl(cursor, alg, image)) {
                CIRRUS_ERR("malformed control descriptor in algorithm 0x%06X", alg.id);
                return false;
            }
        }
        return cursor.pos == size;
    }

    static bool parseControl(Cursor& cursor, WMFWAlgorithm& alg, FirmwareImage& image) {
        // Fixed header: 16-bit word offset, 16-bit memory type, 32-bit descriptor size.
        const uint8_t* header = cursor.take(8);
        if (!header || image.wmfwControlCount >= cirrus::firmware::wmfw::kMaxControls) {
            return false;
        }
        const uint32_t bodyBytes = readLE32(header + 4);
        const uint8_t* body = cursor.take(bodyBytes);
        if (!body) {
            return false;
        }
        WMFWControl& ctl = image.wmfwControls[image.wmfwControlCount];
        Cursor fields{body, bodyBytes, 0};
        // Two unused strings follow the name. After them come 16-bit type, 16-bit flags and 32-bit length.
        if (!fields.readString(1, ctl.name, sizeof(ctl.name)) || !fields.readString(1) || !fields.readString(2)) {
            return false;
        }
        const uint8_t* tail = fields.take(8);
        if (!tail) {
            return false;
        }
        ctl.offset = readLE16(header);
        ctl.type = RegionType(readLE16(header + 2));
        ctl.len = readLE32(tail + 4);
        ++image.wmfwControlCount;
        ++alg.controlCount;
        return true;
    }
};
