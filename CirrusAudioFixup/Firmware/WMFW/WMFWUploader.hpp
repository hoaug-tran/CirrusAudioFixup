// Bounded firmware upload plans and transfer verification.
// Validate the entire region and transaction limits before writing DSP memory.
// A successful transfer alone does not establish a running DSP or safe playback.
// See LICENSE for distribution terms.
#pragma once

#include "Core/RegisterIO.hpp"
#include "Firmware/WMFW/WMFWParser.hpp"
#include "Support/Logging.hpp"

#include "Firmware/WMFW/WMFWUploadPlan.hpp"

class WMFWUploadPlanner {
  public:
    static bool generatePlan(uint32_t regionIndex, const MappedRegion& region, const UploadPolicy& policy, UploadPlan& outPlan) {
        outPlan.regionType = region.regionType;
        outPlan.regionIndex = regionIndex;
        outPlan.transactionCount = 0;
        outPlan.totalSize = 0;
        outPlan.planCrc = 0xFFFFFFFF;

        uint32_t mappedBase = 0;
        if (WMFWMemoryMapper::mapPackedAddress(region.regionType, 0, 0, mappedBase) != MappingStatus::OK || policy.maxPayloadBytes < 4 ||
            policy.maxPayloadBytes > 252 || (region.size && !region.data.begin) || region.data.size < region.size ||
            (region.dspRegister & 3) || (region.size & 3) || uint64_t(region.dspRegister) + region.size > 0x100000000ULL) {
            return false;
        }
        if (!region.size) {
            return true;
        }
        uint32_t chunkLimit = policy.maxPayloadBytes & ~uint32_t(3);
        if ((uint64_t(region.size) + chunkLimit - 1) / chunkLimit > MAX_UPLOAD_TRANSACTIONS) {
            return false;
        }

        uint32_t remaining = region.size;
        uint32_t currentOffset = 0;

        while (remaining > 0) {
            if (outPlan.transactionCount >= MAX_UPLOAD_TRANSACTIONS) {
                CIRRUS_ERR("UPLOAD_PLAN_INVALID: Too many transactions");
                return false;
            }

            uint32_t chunkSize = remaining > chunkLimit ? chunkLimit : remaining;

            UploadTransaction& tx = outPlan.transactions[outPlan.transactionCount];
            tx.firmwareAddress = region.firmwareAddress;
            tx.payloadOffset = currentOffset;
            tx.payload = region.data.begin + currentOffset;
            tx.size = chunkSize;

            tx.dspRegister = region.dspRegister + currentOffset;

            if (policy.alignRegister && (tx.dspRegister % 4 != 0)) {
                CIRRUS_ERR("UPLOAD_PLAN_INVALID: dspRegister 0x%08X is not 4-byte aligned", tx.dspRegister);
                return false;
            }
            if (policy.alignPayload && (tx.size % 4 != 0)) {
                CIRRUS_ERR("UPLOAD_PLAN_INVALID: payload size %d is not 4-byte aligned", tx.size);
                return false;
            }

            uint32_t crcFields[3] = {tx.dspRegister, tx.firmwareAddress, tx.size};
            const uint8_t* crcData = (const uint8_t*)crcFields;
            for (size_t k = 0; k < sizeof(crcFields); k++) {
                outPlan.planCrc ^= crcData[k];
                for (size_t j = 0; j < 8; j++) {
                    outPlan.planCrc = (outPlan.planCrc >> 1) ^ (0xEDB88320 & (-(outPlan.planCrc & 1)));
                }
            }

            outPlan.totalSize += tx.size;
            outPlan.transactionCount++;

            currentOffset += chunkSize;
            remaining -= chunkSize;
        }

        if (outPlan.totalSize != region.size) {
            CIRRUS_ERR("UPLOAD_PLAN_INVALID: Continuity check failed (%d vs %d)", outPlan.totalSize, region.size);
            return false;
        }

        outPlan.planCrc = ~outPlan.planCrc;
        return true;
    }
};

static inline const char* regionTypeName(RegionType t) {
    switch (t) {
    case RegionType::PM_PACKED:
        return "PM_PACKED";
    case RegionType::XM_PACKED:
        return "XM_PACKED";
    case RegionType::YM_PACKED:
        return "YM_PACKED";
    case RegionType::XM_UNPACKED:
        return "XM_UNPACKED";
    case RegionType::YM_UNPACKED:
        return "YM_UNPACKED";
    case RegionType::ALGORITHM_DATA:
        return "ALGORITHM";
    case RegionType::METADATA:
        return "METADATA";
    case RegionType::NAME_TEXT:
        return "NAME_TEXT";
    case RegionType::INFO_TEXT:
        return "INFO_TEXT";
    default:
        return "UNKNOWN";
    }
}

class WMFWUploader {
  public:
    static bool upload(const char* deviceName, cirrus::core::RegisterIO& io, const UploadPlan& plan, UploadStats* outStats = nullptr) {
        if (outStats) {
            *outStats = {};
        }
        if (!deviceName || plan.transactionCount > MAX_UPLOAD_TRANSACTIONS) {
            return false;
        }
        if (!plan.transactionCount) {
            return plan.totalSize == 0;
        }
        uint64_t covered = 0;
        for (uint32_t i = 0; i < plan.transactionCount; ++i) {
            const auto& tx = plan.transactions[i];
            if (!tx.payload || !tx.size || tx.size > 252 || (tx.size & 3) || (tx.dspRegister & 3) || tx.payloadOffset != covered ||
                uint64_t(tx.dspRegister) + tx.size > 0x100000000ULL ||
                uint64_t(plan.transactions[0].dspRegister) + covered != tx.dspRegister) {
                return false;
            }
            covered += tx.size;
        }
        if (covered != plan.totalSize) {
            return false;
        }

        uint32_t totalSize = plan.totalSize;

        bool isPM = (plan.regionType == RegionType::PM_PACKED);
        uint8_t* backupBuffer = isPM ? nullptr : static_cast<uint8_t*>(IOMallocData(totalSize));
        uint8_t* verifyBuffer = isPM ? nullptr : static_cast<uint8_t*>(IOMallocData(totalSize));
        if (!isPM && (!backupBuffer || !verifyBuffer)) {
            CIRRUS_ERR("Amp %s: Failed to allocate Backup/Verify buffers", deviceName);
            if (backupBuffer) {
                IOFreeData(backupBuffer, totalSize);
            }
            if (verifyBuffer) {
                IOFreeData(verifyBuffer, totalSize);
            }
            return false;
        }

        auto toMs = [&](uint64_t diff) -> uint32_t {
            uint64_t nsecs = 0;
            absolutetime_to_nanoseconds(diff, &nsecs);
            return (uint32_t)(nsecs / 1000000);
        };

        if (!isPM) {
            for (uint32_t i = 0; i < plan.transactionCount; ++i) {
                const auto& tx = plan.transactions[i];
                if (!io.bulkRead(tx.dspRegister, backupBuffer + tx.payloadOffset, tx.size)) {
                    if (outStats) {
                        outStats->nativeError = io.lastError();
                    }
                    IOFreeData(backupBuffer, totalSize);
                    IOFreeData(verifyBuffer, totalSize);
                    return false;
                }
            }
        }
        auto restoreRegion = [&](uint32_t writtenCount) -> bool {
            if (isPM || !backupBuffer || !verifyBuffer) {
                return true;
            }
            bool restored = true;
            for (uint32_t k = 0; k < writtenCount; ++k) {
                const auto& tx = plan.transactions[k];
                bool written = io.bulkWrite(tx.dspRegister, backupBuffer + tx.payloadOffset, tx.size);
                bool read = io.bulkRead(tx.dspRegister, verifyBuffer + tx.payloadOffset, tx.size);
                restored =
                    written && read && !memcmp(backupBuffer + tx.payloadOffset, verifyBuffer + tx.payloadOffset, tx.size) && restored;
            }
            if (!restored) {
                CIRRUS_ERR("Amp %s: WMFW rollback verification failed for %u chunks", deviceName, writtenCount);
            }
            return restored;
        };

        uint64_t t_total_start = mach_absolute_time();
        uint32_t accWriteMs = 0, accRbMs = 0, accCrcMs = 0, accRetries = 0;

        for (uint32_t i = 0; i < plan.transactionCount; i++) {
            const UploadTransaction& tx = plan.transactions[i];

            uint64_t t0 = mach_absolute_time();
            bool writeOk = false;
            for (int attempt = 1; attempt <= 2; attempt++) {
                if (io.bulkWrite(tx.dspRegister, tx.payload, tx.size)) {
                    writeOk = true;
                    break;
                }
                if (attempt < 2) {
                    accRetries++;
                    IOSleep(10);
                }
            }
            uint32_t writeMs = toMs(mach_absolute_time() - t0);
            accWriteMs += writeMs;

            if (!writeOk) {
                if (outStats) {
                    outStats->nativeError = io.lastError();
                }
                (void)restoreRegion(i + 1);
                if (backupBuffer) {
                    IOFreeData(backupBuffer, totalSize);
                }
                if (verifyBuffer) {
                    IOFreeData(verifyBuffer, totalSize);
                }
                return false;
            }

            if (isPM) {
                continue;
            }

            t0 = mach_absolute_time();
            uint8_t* rbSlot = verifyBuffer + tx.payloadOffset;
            bool readOk = io.bulkRead(tx.dspRegister, rbSlot, tx.size);
            uint32_t rbMs = toMs(mach_absolute_time() - t0);
            accRbMs += rbMs;

            if (!readOk) {
                if (outStats) {
                    outStats->nativeError = io.lastError();
                }
                (void)restoreRegion(i + 1);
                if (backupBuffer) {
                    IOFreeData(backupBuffer, totalSize);
                }
                if (verifyBuffer) {
                    IOFreeData(verifyBuffer, totalSize);
                }
                return false;
            }

            t0 = mach_absolute_time();
            uint32_t payCrc = 0xFFFFFFFF, rbCrc = 0xFFFFFFFF;
            const uint8_t* paySlice = tx.payload;
            for (uint32_t b = 0; b < tx.size; b++) {
                payCrc ^= paySlice[b];
                rbCrc ^= rbSlot[b];
                for (int j = 0; j < 8; j++) {
                    payCrc = (payCrc >> 1) ^ (0xEDB88320 & (-(payCrc & 1)));
                    rbCrc = (rbCrc >> 1) ^ (0xEDB88320 & (-(rbCrc & 1)));
                }
            }
            payCrc = ~payCrc;
            rbCrc = ~rbCrc;
            uint32_t crcMs = toMs(mach_absolute_time() - t0);
            accCrcMs += crcMs;

            if (payCrc != rbCrc || memcmp(paySlice, rbSlot, tx.size)) {
                (void)restoreRegion(i + 1);
                if (backupBuffer) {
                    IOFreeData(backupBuffer, totalSize);
                }
                if (verifyBuffer) {
                    IOFreeData(verifyBuffer, totalSize);
                }

                return false;
            }
        }

        uint32_t totalMs = toMs(mach_absolute_time() - t_total_start);

        if (outStats) {
            outStats->writeMs = accWriteMs;
            outStats->readbackMs = accRbMs;
            outStats->crcMs = accCrcMs;
            outStats->totalMs = totalMs;
            outStats->retries = accRetries;
        }

        if (backupBuffer) {
            IOFreeData(backupBuffer, totalSize);
        }
        if (verifyBuffer) {
            IOFreeData(verifyBuffer, totalSize);
        }
        return true;
    }
};

struct RegionResult {
    uint32_t regionIndex;
    RegionType type;
    uint32_t bytes;
    uint32_t transactionCount;
    bool success;
    uint32_t planCrc;
    uint32_t elapsedMs;
};

struct UploadSession {
    RegionResult results[MAX_MAPPED_REGIONS];
    uint32_t regionCount;
    uint32_t passCount;
    uint32_t totalBytes;
    uint32_t totalTransactions;
    uint32_t totalMs;
    bool complete;
    int32_t nativeError{0};
};

class WMFWUploadScheduler {
  public:
    static bool run(const char* deviceName, cirrus::core::RegisterIO& io, MappedImage& mappedImg, UploadSession& session) {
        // Avoid an aggregate temporary on the kernel stack in Debug builds.
        memset(static_cast<void*>(&session), 0, sizeof(session));
        if (mappedImg.regionCount > MAX_MAPPED_REGIONS) {
            return false;
        }
        uint32_t expectedRegions = 0;
        UploadPolicy policy{252, true, true};
        UploadPlan* plan = static_cast<UploadPlan*>(IOMalloc(sizeof(UploadPlan)));
        if (!plan) {
            return false;
        }
        bool valid = true;
        for (uint32_t i = 0; i < mappedImg.regionCount; ++i) {
            const auto& region = mappedImg.regions[i];
            if (region.regionType == RegionType::INFO_TEXT || region.regionType == RegionType::NAME_TEXT ||
                region.regionType == RegionType::METADATA || region.regionType == RegionType::ALGORITHM_DATA) {
                continue;
            }
            if (++expectedRegions > MAX_MAPPED_REGIONS || !WMFWUploadPlanner::generatePlan(i, region, policy, *plan)) {
                valid = false;
                break;
            }
        }
        if (!valid || !expectedRegions) {
            IOFree(plan, sizeof(UploadPlan));
            return false;
        }

        uint64_t t_session_start = mach_absolute_time();

        for (uint32_t i = 0; i < mappedImg.regionCount; i++) {
            const MappedRegion& region = mappedImg.regions[i];

            const char* rname = regionTypeName(region.regionType);

            if (region.regionType == RegionType::INFO_TEXT || region.regionType == RegionType::ALGORITHM_DATA ||
                region.regionType == RegionType::METADATA || region.regionType == RegionType::NAME_TEXT) {
                continue;
            }

            bool planOk = WMFWUploadPlanner::generatePlan(i, region, policy, *plan);
            if (!planOk) {
                CIRRUS_ERR("Amp %s: Region %d plan FAIL", deviceName, i);
                RegionResult& res = session.results[session.regionCount++];
                res = {i, region.regionType, region.size, 0, false, 0, 0};
                break;
            }

            uint64_t t0 = mach_absolute_time();
            UploadStats stats = {};
            bool ok = WMFWUploader::upload(deviceName, io, *plan, &stats);
            uint64_t t1 = mach_absolute_time();

            uint64_t nsecs = 0;
            absolutetime_to_nanoseconds(t1 - t0, &nsecs);
            uint32_t elapsedMs = (uint32_t)(nsecs / 1000000);

            RegionResult& res = session.results[session.regionCount++];
            res.regionIndex = i;
            res.type = region.regionType;
            res.bytes = plan->totalSize;
            res.transactionCount = plan->transactionCount;
            res.success = ok;
            res.planCrc = plan->planCrc;
            res.elapsedMs = elapsedMs;

            if (ok) {
                session.passCount++;
                session.totalBytes += res.bytes;
                session.totalTransactions += res.transactionCount;
            } else {
                session.nativeError = stats.nativeError;
                CIRRUS_ERR("Amp %s:   Region %d (%s) FAIL — stopping", deviceName, i, rname);
                break;
            }
        }
        IOFree(plan, sizeof(UploadPlan));

        uint64_t t_ns = 0;
        absolutetime_to_nanoseconds(mach_absolute_time() - t_session_start, &t_ns);
        session.totalMs = (uint32_t)(t_ns / 1000000);
        session.complete = session.regionCount == expectedRegions && session.passCount == expectedRegions;

        if (!session.complete) {
            CIRRUS_ERR("Amp %s: WMFW UPLOAD INCOMPLETE — %d/%d regions passed", deviceName, session.passCount, session.regionCount);
        }

        return session.complete;
    }
};
