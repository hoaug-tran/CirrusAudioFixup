// SPDX-License-Identifier: GPL-2.0-only
#pragma once
// Upload plan built by WMFWUploadPlanner and executed by WMFWUploader.

#include "Firmware/WMFW/WMFWFormat.hpp"

#include <stddef.h>
#include <stdint.h>

namespace cirrus::firmware::wmfw {

    constexpr size_t kMaxUploadTransactions = 1024;
    // Largest payload of one register transfer. Must be a multiple of four.
    constexpr uint32_t kMaxTransferBytes = 252;

    struct UploadTransaction {
        uint32_t dspRegister;
        uint32_t payloadOffset;
        uint32_t size;
        const uint8_t* payload;
    };

    /* One region split into consecutive register transfers
     *
     * Payload pointers borrow the parsed firmware image. The object is too large for the
     * kernel stack.
     */
    struct UploadPlan {
        RegionType regionType;
        UploadTransaction transactions[kMaxUploadTransactions];
        uint32_t transactionCount;
        uint32_t totalSize;
    };

}

using UploadTransaction = cirrus::firmware::wmfw::UploadTransaction;
using UploadPlan = cirrus::firmware::wmfw::UploadPlan;
