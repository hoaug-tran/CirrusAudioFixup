// SPDX-License-Identifier: GPL-2.0-only
#include "Devices/Amplifiers/CS35L56/CS35L56Internal.hpp"
#include "Firmware/Calibration/EFICalibration.hpp"
#include "Firmware/Calibration/EFICalibrationSource.hpp"
#include "Firmware/WMFW/WMFWUploader.hpp"
#include "Support/BitUtils.hpp"
#include "Support/ScopedAllocation.hpp"
#include <IOKit/IOService.h>
#include <libkern/c++/OSData.h>

namespace cirrus::devices::amplifiers::cs35l56 {
    namespace {
        bool validMemory(const MappedImage& mapped) {
            for (uint32_t i = 0; i < mapped.regionCount; ++i) {
                const auto& r = mapped.regions[i];
                if (r.dspRegister != firmware::wmfw::kUnmappedRegister && !registers::dspMemoryRange(r.dspRegister, r.size)) {
                    return false;
                }
            }
            return true;
        }
    }
    bool CS35L56Driver::applyCalibration(FirmwareImage& image) {
        firmware::EFICalibration calibration{};
        OSObject* property = firmware::copyEFICalibrationProperty();
        auto* data = OSDynamicCast(OSData, property);
        uint64_t uid = 0;
        if (data && !DSPControl::readSiliconUid(mContext.io, uid)) {
            OSSafeReleaseNULL(property);
            transferFailure(diagnostics::DIAG_DSP_BOOT, registers::kRegOtpMemory53);
            return false;
        }
        const bool selected = data && firmware::EFICalibration::select(static_cast<const uint8_t*>(data->getBytesNoCopy()),
                                                                       data->getLength(), uid, binding().channelIndex, calibration);
        OSSafeReleaseNULL(property);
        if (!selected) {
            publishState("CALIBRATION_UNAVAILABLE_OUTPUT_DISABLED");
            return false;
        }
        constexpr const char* names[]{"CAL_AMBIENT", "CAL_R", "CAL_STATUS", "CAL_CHECKSUM"};
        constexpr size_t count = support::arraySize(names);
        const uint32_t values[count]{uint32_t(calibration.ambient), calibration.resistance, calibration.status, calibration.resistance + 1};
        uint32_t addresses[count]{};
        for (size_t i = 0; i < count; ++i) {
            if (!WMFWParser::resolveWordControl(image, names[i], registers::kCalibrationAlgorithmId, RegionType::YmUnpacked,
                                                addresses[i])) {
                return false;
            }
        }
        for (size_t i = 0; i < count; ++i) {
            uint32_t value = 0;
            if (!mContext.io.write(addresses[i], values[i]) || !mContext.io.read(addresses[i], &value)) {
                transferFailure(diagnostics::DIAG_DSP_BOOT, addresses[i]);
                return false;
            }
            if ((value ^ values[i]) & firmware::wmfw::kDspWordMask) {
                fail(kIOReturnNotReady, diagnostics::DIAG_DSP_BOOT, addresses[i]);
                return false;
            }
        }
        return true;
    }
    IOReturn CS35L56Driver::uploadProgram(FirmwareImage& image, MappedImage& mapped) {
        if (!WMFWMemoryMapper::mapFirmwareImage(image, mapped) || !validMemory(mapped)) {
            return fail(kIOReturnBadArgument, diagnostics::DIAG_FIRMWARE_MISSING);
        }
        if (!DSPControl::shutdown(mContext.io, delayUs)) {
            return transferFailure(diagnostics::DIAG_DSP_BOOT, registers::kRegDspPowerState);
        }
        mAmplifier.booted = false;
        UploadSession session{};
        return WMFWUploadScheduler::run(mHost.name(), mContext.io, mapped, session) ? kIOReturnSuccess
                                                                                    : fail(session.nativeError, diagnostics::DIAG_DSP_BOOT);
    }
    IOReturn CS35L56Driver::uploadCoefficients(FirmwareImage& image, MappedImage& mapped) {
        size_t bytes = 0;
        const auto* coefficients = selectChannelCoefficients(*mResource, binding().channelIndex == 1, bytes);
        if (!WMFWParser::parseBIN(coefficients, bytes, &image) || !WMFWMemoryMapper::mapCoefficients(image, mapped) ||
            !validMemory(mapped)) {
            return fail(kIOReturnBadArgument, diagnostics::DIAG_FIRMWARE_MISSING);
        }
        UploadSession session{};
        return WMFWUploadScheduler::run(mHost.name(), mContext.io, mapped, session) ? kIOReturnSuccess
                                                                                    : fail(session.nativeError, diagnostics::DIAG_DSP_BOOT);
    }
    IOReturn CS35L56Driver::configureInterface() {
        using namespace registers;
        struct RegisterValue {
            uint32_t reg, value;
            bool verify{true};
        };
        // IRQ20 is not read back because its reserved bits need not read as ones.
        constexpr RegisterValue configuration[]{{kRegAspEnables, 0},
                                                {kRegUserMute, 1},
                                                {kRegUserVolume, 0},
                                                {kRegPosture, 0},
                                                {kRegSoundWireInput1, kSourceVoltageMonitor},
                                                {kRegSoundWireInput2, kSourceCurrentMonitor},
                                                {kRegSoundWireInput3, kSourceBoostMonitor},
                                                {kRegSoundWireInput4, kSourceSupplyMonitor},
                                                {kRegIrqMask18, kValIrqMask18},
                                                {kRegIrqMask20, kValAllIrqsMasked, false},
                                                {kRegAspControl1, kValAspBclk3072k},
                                                {kRegAspControl2, kValAspFormatI2S},
                                                {kRegAspControl3, kValAspHighImpedanceUnused},
                                                {kRegAspFrame1, kValAspTxSlots},
                                                {kRegAspFrame5, kValAspRxSlots},
                                                {kRegAspData5, kValAspWordLength24},
                                                {kRegAspData1, kValAspWordLength24},
                                                {kRegAspTx1, kSourceVoltageMonitor},
                                                {kRegAspTx2, kSourceCurrentMonitor},
                                                {kRegAspTx3, kSourceErrorVolume},
                                                {kRegAspTx4, kSourceSupplyMonitor}};
        mHost.setDiagnosticStage(diagnostics::STAGE_ASP);
        for (const auto& entry : configuration) {
            uint32_t value = 0;
            if (!mContext.io.write(entry.reg, entry.value) || (entry.verify && !mContext.io.read(entry.reg, &value))) {
                return transferFailure(diagnostics::DIAG_ASP_CONFIG, entry.reg);
            }
            if (entry.verify && value != entry.value) {
                return fail(kIOReturnNotReady, diagnostics::DIAG_ASP_CONFIG, entry.reg, entry.value, value);
            }
        }
        mHost.markDiagnosticSuccess(diagnostics::STAGE_ASP);
        return kIOReturnSuccess;
    }
    IOReturn CS35L56Driver::loadFirmware() {
        using namespace registers;
        if (!writable() || mAmplifier.faulted || !mAmplifier.booted || !mResource || !mAmplifier.hardwareTouched ||
            mAmplifier.firmwareValidated) {
            return kIOReturnNotReady;
        }
        support::ScopedAllocation<FirmwareImage> image;
        support::ScopedAllocation<MappedImage> mapped;
        if (!image || !mapped) {
            return fail(kIOReturnNoMemory, diagnostics::DIAG_FIRMWARE_MISSING);
        }
        if (!WMFWParser::parseWMFW(mResource->wmfw, mResource->wmfwSize, image.get())) {
            return fail(kIOReturnBadArgument, diagnostics::DIAG_FIRMWARE_MISSING);
        }
        mHost.setDiagnosticStage(diagnostics::STAGE_FIRMWARE_UPLOAD);
        if (mAmplifier.firmwareMissing) {
            const auto result = uploadProgram(*image, *mapped);
            if (result != kIOReturnSuccess) {
                return result;
            }
        }
        if (!DSPControl::readAlgorithms(mContext.io, *image, kFirmwareId, mRequiredFirmwareVersion)) {
            return transferFailure(diagnostics::DIAG_DSP_BOOT, kRegDspXMemory);
        }
        mAmplifier.firmwareVersion = image->haloFirmwareVersion;
        auto result = uploadCoefficients(*image, *mapped);
        if (result != kIOReturnSuccess) {
            return result;
        }
        if (mAmplifier.firmwareMissing && !DSPControl::resetSPI(mContext.io, delayUs)) {
            return transferFailure(diagnostics::DIAG_DSP_BOOT, kRegDspVirtualMailbox2);
        }
        mAmplifier.booted = true;
        if (!DSPControl::sendMailbox(mContext.io, kCommandPreventHibernate, delayUs)) {
            return transferFailure(diagnostics::DIAG_DSP_BOOT);
        }
        result = configureInterface();
        if (result != kIOReturnSuccess) {
            return result;
        }
        mHost.setDiagnosticStage(diagnostics::STAGE_DSP_BOOT);
        if (!mContext.io.updateBits(kRegProtectionStatus, kFirmwareMissingMask, 0)) {
            return transferFailure(diagnostics::DIAG_DSP_BOOT, kRegProtectionStatus);
        }
        mAmplifier.calibrated = applyCalibration(*image);
        if (mAmplifier.faulted) {
            return mAmplifier.latestFailure;
        }
        if (!DSPControl::sendMailbox(mContext.io, kCommandAudioReinit, delayUs)) {
            return transferFailure(diagnostics::DIAG_DSP_BOOT);
        }
        mAmplifier.firmwareMissing = false;
        mAmplifier.firmwareValidated = true;
        mHost.markDiagnosticSuccess(diagnostics::STAGE_DSP_BOOT);
        stopAt("firmware");
        return kIOReturnSuccess;
    }
}
