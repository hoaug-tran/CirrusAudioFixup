// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2024 Cirrus Logic, Inc. and Cirrus Logic International Semiconductor Ltd.
//
#pragma once
// Speaker calibration stored by the vendor firmware in an EFI variable.
// The layout follows Linux cs-amp-lib and is shared by all smart amplifier drivers.

#include <stddef.h>
#include <stdint.h>

namespace cirrus::firmware {

    /* One decoded calibration record and the functions that read the table
     *
     * The table has an 8-byte header (total size, record count) followed by 20-byte records:
     * target silicon UID (8 bytes), calibration time (8), ambient (1), status (1), resistance (2).
     * All integers are little-endian.
     */
    struct EFICalibration {
        static constexpr size_t kHeaderBytes = 8;
        static constexpr size_t kRecordBytes = 20;
        // Byte offsets in the header and in a record.
        static constexpr size_t kRecordCountOffset = 4;
        static constexpr size_t kTimeOffset = 8;
        static constexpr size_t kAmbientOffset = 16;
        static constexpr size_t kStatusOffset = 17;
        static constexpr size_t kResistanceOffset = 18;
        static constexpr uint32_t kMaximumRecords = 128;
        static constexpr uint32_t kStatusValid = 1;
        static constexpr uint32_t kResistanceErased = 0xFFFF;

        // Values for the CAL_AMBIENT, CAL_R and CAL_STATUS firmware controls, exactly as stored.
        int32_t ambient{0};
        uint32_t resistance{0};
        uint32_t status{0};

        static uint32_t little32(const uint8_t* p) {
            return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
        }

        /* Reads the record count and checks that all records fit
         * @data  Table contents, may be null
         * @bytes Table size in bytes
         * @count Receives the number of records, or 0 on failure
         *
         * @return *true* if the table is complete, *false* otherwise. An empty table is valid.
         */
        static bool recordCount(const uint8_t* data, size_t bytes, uint32_t& count) {
            count = 0;
            if (!data || bytes < kHeaderBytes) {
                return false;
            }
            const uint32_t declared = little32(data + kRecordCountOffset);
            if (declared > (bytes - kHeaderBytes) / kRecordBytes) {
                return false;
            }
            count = declared;
            return true;
        }

        /* Locates one record. The caller must have checked the index with *recordCount*. */
        static const uint8_t* recordAt(const uint8_t* data, size_t index) { return data + kHeaderBytes + index * kRecordBytes; }

        /* @return Silicon UID the record belongs to, or 0 if it is not tied to a device */
        static uint64_t target(const uint8_t* record) { return uint64_t(little32(record)) | uint64_t(little32(record + 4)) << 32; }

        /* @return *true* if the record has a calibration time, *false* if the slot is unused */
        static bool occupied(const uint8_t* record) {
            return little32(record + kTimeOffset) || little32(record + kTimeOffset + sizeof(uint32_t));
        }

        static EFICalibration decode(const uint8_t* record) {
            return {int8_t(record[kAmbientOffset]), uint32_t(record[kResistanceOffset]) | uint32_t(record[kResistanceOffset + 1]) << 8,
                    record[kStatusOffset]};
        }

        /* Tells whether selection needs the silicon UID
         * @data  Table contents, may be null
         * @bytes Table size in bytes
         *
         * @return *true* if any used record names a silicon UID, *false* otherwise
         */
        static bool hasTargetedRecord(const uint8_t* data, size_t bytes) {
            uint32_t count = 0;
            recordCount(data, bytes, count);
            for (uint32_t i = 0; i < count; ++i) {
                const auto* record = recordAt(data, i);
                if (occupied(record) && target(record)) {
                    return true;
                }
            }
            return false;
        }

        struct RecordSelection {
            const uint8_t* record{nullptr};
            uint32_t index{UINT32_MAX};
            bool duplicateTarget{false};
        };

        /* Selects the record for one amplifier
         * @data  Table contents, may be null
         * @bytes Table size in bytes
         * @uid   Silicon UID, or 0 if unknown
         * @index Channel index used when no record names the UID
         *
         * A record for this UID wins. Otherwise the record at the channel index is used, but
         * only if it is not tied to a different device. The values are not validated.
         *
         * @return The selected record, or a null record if none fits. *duplicateTarget* is set when
         * several records name the UID; the first one is returned.
         */
        static RecordSelection selectRecord(const uint8_t* data, size_t bytes, uint64_t uid, size_t index) {
            uint32_t count = 0;
            RecordSelection selected;
            recordCount(data, bytes, count);
            for (uint32_t i = 0; uid && i < count; ++i) {
                const auto* record = recordAt(data, i);
                if (!occupied(record) || target(record) != uid) {
                    continue;
                }
                if (selected.record) {
                    selected.duplicateTarget = true;
                } else {
                    selected.record = record;
                    selected.index = i;
                }
            }
            if (!selected.record && index < count) {
                const auto* record = recordAt(data, index);
                if (occupied(record) && (!uid || !target(record))) {
                    selected.record = record;
                    selected.index = uint32_t(index);
                }
            }
            return selected;
        }

        /* Selects, validates and decodes the record for one amplifier
         * @data  Table contents, may be null
         * @bytes Table size in bytes
         * @uid   Silicon UID, or 0 if unknown
         * @index Channel index used when no record names the UID
         * @out   Receives the record, or zeroes on failure
         *
         * @return *true* if exactly one record fits and holds a valid measurement, *false* if there is
         * none, the UID is ambiguous, the values are unusable or the table exceeds *kMaximumRecords*
         */
        static bool select(const uint8_t* data, size_t bytes, uint64_t uid, size_t index, EFICalibration& out) {
            out = {};
            uint32_t count = 0;
            if (!recordCount(data, bytes, count) || count > kMaximumRecords) {
                return false;
            }
            const auto selected = selectRecord(data, bytes, uid, index);
            if (!selected.record || selected.duplicateTarget) {
                return false;
            }
            const auto value = decode(selected.record);
            if (value.status != kStatusValid || !value.resistance || value.resistance == kResistanceErased) {
                return false;
            }
            out = value;
            return true;
        }
    };

}
