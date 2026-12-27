// SPDX-License-Identifier: GPL-2.0-only
#pragma once
// Firmware upload and transfer verification.
// A successful transfer does not prove that the DSP runs or that playback is safe.

#include "Core/RegisterIO.hpp"
#include "Firmware/WMFW/WMFWParser.hpp"
#include "Firmware/WMFW/WMFWUploadPlan.hpp"
#include "Support/Logging.hpp"
#include "Support/ScopedAllocation.hpp"

namespace cirrus::firmware::wmfw {

    /* Checks that a register range is word aligned and fits in the 32-bit register space
     * @dspRegister First register address
     * @size        Range length in bytes
     *
     * @return *true* if the range is valid, *false* otherwise
     */
    constexpr bool isRegisterRange(uint32_t dspRegister, uint32_t size) {
        return !(dspRegister & 3) && !(size & 3) && uint64_t(dspRegister) + size <= uint64_t(UINT32_MAX) + 1;
    }

}

class WMFWUploadPlanner {
  public:
    /* Splits one mapped region into register transfers
     * @region          Region returned by WMFWMemoryMapper
     * @maxPayloadBytes Transfer limit in bytes, from 4 to *kMaxTransferBytes*
     * @outPlan         Receives the plan
     *
     * An empty region gives an empty plan. The function does not access hardware.
     *
     * @return *true* on success, *false* if the region is not DSP memory, is misaligned, leaves
     * the register space or needs more than *kMaxUploadTransactions* transfers
     */
    static bool generatePlan(const MappedRegion& region, uint32_t maxPayloadBytes, UploadPlan& outPlan) {
        using namespace cirrus::firmware::wmfw;
        outPlan.regionType = region.regionType;
        outPlan.transactionCount = 0;
        outPlan.totalSize = 0;

        if (!isMemoryRegion(region.regionType) || maxPayloadBytes < 4 || maxPayloadBytes > kMaxTransferBytes ||
            (region.size && !region.data.begin) || region.data.size < region.size || !isRegisterRange(region.dspRegister, region.size)) {
            return false;
        }
        const uint32_t chunkLimit = maxPayloadBytes & ~uint32_t(3);
        if ((uint64_t(region.size) + chunkLimit - 1) / chunkLimit > kMaxUploadTransactions) {
            return false;
        }
        while (outPlan.totalSize < region.size) {
            const uint32_t offset = outPlan.totalSize;
            const uint32_t remaining = region.size - offset;
            const uint32_t size = remaining > chunkLimit ? chunkLimit : remaining;
            outPlan.transactions[outPlan.transactionCount++] = {region.dspRegister + offset, offset, size, region.data.begin + offset};
            outPlan.totalSize += size;
        }
        return true;
    }
};

class WMFWUploader {
  public:
    /* Writes one plan to DSP memory and verifies it
     * @deviceName  Name used in log messages
     * @io          Register access for the target amplifier
     * @plan        Plan returned by WMFWUploadPlanner
     * @nativeError Optional; receives the transport error, or *0* if a comparison failed
     *
     * XM and YM regions are read back and compared after each write, PM regions are not.
     * The first failure ends the upload. DSP memory is then partly overwritten and is not
     * restored, so the caller must keep the output disabled until a new upload succeeds.
     *
     * @return *true* if every transfer succeeded and matched, *false* otherwise
     */
    static bool upload(const char* deviceName, cirrus::core::RegisterIO& io, const UploadPlan& plan, int32_t* nativeError = nullptr) {
        if (nativeError) {
            *nativeError = 0;
        }
        if (!deviceName || !isConsistent(plan)) {
            return false;
        }
        if (!plan.transactionCount) {
            return true;
        }
        auto transferFailed = [&]() {
            if (nativeError) {
                *nativeError = io.lastError();
            }
            return false;
        };
        const bool verify = plan.regionType != RegionType::PmPacked;
        uint8_t readback[cirrus::firmware::wmfw::kMaxTransferBytes];
        for (uint32_t i = 0; i < plan.transactionCount; ++i) {
            const auto& tx = plan.transactions[i];
            if (!writeWithRetry(io, tx) || (verify && !io.bulkRead(tx.dspRegister, readback, tx.size))) {
                return transferFailed();
            }
            if (verify && memcmp(tx.payload, readback, tx.size)) {
                CIRRUS_ERR("Amp %s: firmware readback mismatch at 0x%08X", deviceName, tx.dspRegister);
                return false;
            }
        }
        return true;
    }

  private:
    static constexpr unsigned kWriteAttempts = 2;
    static constexpr uint32_t kWriteRetryDelayMs = 10;

    static bool isConsistent(const UploadPlan& plan) {
        using namespace cirrus::firmware::wmfw;
        if (plan.transactionCount > kMaxUploadTransactions) {
            return false;
        }
        uint64_t covered = 0;
        for (uint32_t i = 0; i < plan.transactionCount; ++i) {
            const auto& tx = plan.transactions[i];
            if (!tx.payload || !tx.size || tx.size > kMaxTransferBytes || !isRegisterRange(tx.dspRegister, tx.size) ||
                tx.payloadOffset != covered || uint64_t(plan.transactions[0].dspRegister) + covered != tx.dspRegister) {
                return false;
            }
            covered += tx.size;
        }
        return covered == plan.totalSize;
    }

    static bool writeWithRetry(cirrus::core::RegisterIO& io, const UploadTransaction& tx) {
        for (unsigned attempt = 0; attempt < kWriteAttempts; ++attempt) {
            if (attempt) {
                IOSleep(kWriteRetryDelayMs);
            }
            if (io.bulkWrite(tx.dspRegister, tx.payload, tx.size)) {
                return true;
            }
        }
        return false;
    }
};

/* Outcome of one WMFWUploadScheduler run
 *
 * regionCount counts the regions attempted and passCount those verified. nativeError holds
 * the transport error of the region that stopped the run, kIOReturnNoMemory, or 0.
 */
struct UploadSession {
    uint32_t regionCount;
    uint32_t passCount;
    int32_t nativeError;
    bool complete;
};

class WMFWUploadScheduler {
  public:
    /* Uploads every memory region of an image
     * @deviceName Name used in log messages
     * @io         Register access for the target amplifier
     * @image      Regions returned by WMFWMemoryMapper
     * @session    Receives the outcome; previous contents are discarded
     *
     * All regions are checked before the first write. The run stops at the first failure and
     * leaves regions uploaded earlier in place.
     *
     * @return *true* if at least one region exists and all were uploaded, *false* otherwise
     */
    static bool run(const char* deviceName, cirrus::core::RegisterIO& io, const MappedImage& image, UploadSession& session) {
        using namespace cirrus::firmware::wmfw;
        session = {};
        if (image.regionCount > kMaxMappedRegions) {
            return false;
        }
        cirrus::support::ScopedAllocation<UploadPlan> plan;
        if (!plan) {
            session.nativeError = kIOReturnNoMemory;
            return false;
        }
        uint32_t expected = 0;
        bool valid = true;
        for (uint32_t i = 0; valid && i < image.regionCount; ++i) {
            if (isMemoryRegion(image.regions[i].regionType)) {
                ++expected;
                valid = WMFWUploadPlanner::generatePlan(image.regions[i], kMaxTransferBytes, *plan);
            }
        }
        for (uint32_t i = 0; valid && i < image.regionCount; ++i) {
            const MappedRegion& region = image.regions[i];
            if (!isMemoryRegion(region.regionType)) {
                continue;
            }
            ++session.regionCount;
            valid = WMFWUploadPlanner::generatePlan(region, kMaxTransferBytes, *plan) &&
                    WMFWUploader::upload(deviceName, io, *plan, &session.nativeError);
            if (valid) {
                ++session.passCount;
            } else {
                CIRRUS_ERR("Amp %s: firmware upload stopped at region %u (type 0x%02X)", deviceName, i, uint32_t(region.regionType));
            }
        }
        session.complete = valid && expected && session.passCount == expected;
        return session.complete;
    }
};
