// SPDX-License-Identifier: GPL-2.0-only
#include "Devices/Amplifiers/CS35L41/CS35L41Internal.hpp"
#include "Devices/Amplifiers/CS35L41/Resources/FirmwareResolver.hpp"
#include "Firmware/Calibration/EFICalibration.hpp"
#include "Firmware/Calibration/EFICalibrationSource.hpp"
#include "Firmware/WMFW/WMFWParser.hpp"
#include "Firmware/WMFW/WMFWUploader.hpp"
#include "Support/ScopedAllocation.hpp"

namespace cirrus::devices::amplifiers::cs35l41 {
    namespace {
        constexpr uint32_t kCalibrationAlgorithmId = 0xCD;
        constexpr const char* kCalibrationControls[] = {"CAL_AMBIENT", "CAL_R", "CAL_STATUS", "CAL_CHECKSUM"};
        constexpr size_t kCalibrationControlCount = support::arraySize(kCalibrationControls);

        // Controls whose name contains one of these words are sampled during playback diagnostics.
        constexpr const char* kLevelControlWords[] = {"PCM", "LEVEL", "PEAK", "RMS", "STREAM", "ACTIVE"};
        constexpr uint32_t kMaximumLevelControls = RuntimeState::kMaximumDiagnosticControls - kCalibrationControlCount;

        constexpr unsigned kBootPollAttempts = 15;
        constexpr unsigned kBootPollIntervalUs = 1000;
        constexpr unsigned kHeartbeatSampleUs = 2000;
        constexpr uint32_t kMaximumLiveAlgorithms = 31;

        constexpr uint64_t kCodecIdentityTimeoutMs = 30000;
        constexpr uint32_t kRealtekVendorId = 0x10EC;
        constexpr uint32_t kMaximumSpeakerId = 255;

        // Laptops whose HDA subsystem ID differs from the ID in the vendor firmware name.
        struct SubsystemAlias {
            uint32_t reported;
            uint32_t firmware;
        };
        constexpr SubsystemAlias kSubsystemAliases[] = {
            {0x17AA382B, 0x17AA3847},
            {0x17AA385C, 0x17AA3877},
            {0x17AA3D3B, 0x17AA38F9},
        };

        constexpr uint32_t makeSubsystemId(uint32_t vendor, uint32_t device) { return (vendor << 16) | (device & 0xFFFF); }

        char upperAscii(char c) { return c >= 'a' && c <= 'z' ? char(c - 'a' + 'A') : c; }

        bool containsIgnoringCase(const char* text, const char* word) {
            for (; *text; ++text) {
                size_t matched = 0;
                while (word[matched] && upperAscii(text[matched]) == upperAscii(word[matched])) {
                    ++matched;
                }
                if (!word[matched]) {
                    return true;
                }
            }
            return false;
        }

        bool isLevelControl(const char* name) {
            for (const char* word : kLevelControlWords) {
                if (containsIgnoringCase(name, word)) {
                    return true;
                }
            }
            return false;
        }

        bool firmwareResourceExists(uint32_t vendor, uint32_t device) {
            for (size_t i = 0; i < cs35l41FirmwareCount; ++i) {
                if (cs35l41Firmware[i].subsystemVendor == vendor && cs35l41Firmware[i].subsystemDevice == device) {
                    return true;
                }
            }
            for (size_t i = 0; i < cs35l41FirmwareCatalogCount; ++i) {
                const auto& entry = cs35l41FirmwareCatalog[i];
                if (entry.runtimeEligible && entry.resource.subsystemVendor == vendor && entry.resource.subsystemDevice == device) {
                    return true;
                }
            }
            const uint32_t ssid = makeSubsystemId(vendor, device);
            for (const auto& alias : kSubsystemAliases) {
                if (alias.reported == ssid || alias.firmware == ssid) {
                    return true;
                }
            }
            return false;
        }

        // Returns the published status for an unusable resource, or null when it can be parsed.
        const char* firmwareResourceError(const FirmwareResource& resource) {
            using namespace firmware::wmfw;
            if (!resource.wmfw || !resource.bin) {
                return "FILE_NOT_FOUND";
            }
            if (!resource.wmfwSize || !resource.binSize) {
                return "INVALID_RESOURCE";
            }
            if (resource.wmfwSize % 4 || resource.binSize % 4) {
                return "INVALID_ALIGNMENT";
            }
            return memcmp(resource.wmfw, kFirmwareMagic, kMagicBytes) ? "INVALID_RESOURCE" : nullptr;
        }

        // Reads a little-endian integer registry property. Returns false if it is missing or too short.
        bool readIdentityData(IORegistryEntry* entry, const char* key, size_t minimumBytes, uint32_t& value) {
            OSData* data = OSDynamicCast(OSData, entry->getProperty(key));
            const size_t length = data ? data->getLength() : 0;
            const auto* bytes = length >= minimumBytes ? static_cast<const uint8_t*>(data->getBytesNoCopy()) : nullptr;
            if (!bytes) {
                return false;
            }
            const size_t used = length >= sizeof(uint32_t) ? sizeof(uint32_t) : minimumBytes;
            value = 0;
            for (size_t i = 0; i < used; ++i) {
                value |= uint32_t(bytes[i]) << (8 * i);
            }
            return true;
        }

        // An absent PCI function reads as all ones.
        uint32_t validPciId(uint32_t value) { return (value & 0xFFFF) == 0xFFFF ? 0 : value & 0xFFFF; }
    }

    bool protectionResourceAvailable(uint16_t vendor, uint16_t device, uint32_t speaker) {
        // The revision is not known yet. It is checked when the firmware is loaded.
        const auto* resource = resolveFirmwareResource(vendor, device, speaker, registers::kRevisionB2);
        size_t left = 0, right = 0;
        return resource && resource->wmfw && resource->wmfwSize && !(resource->wmfwSize % 4) &&
               selectChannelCoefficients(*resource, false, left) && selectChannelCoefficients(*resource, true, right);
    }

    void CS35L41Driver::initializeFirmware(AmplifierState& amp) {
        CIRRUS_LOG("starting full initialization for amplifier: %s", amp.name);
        amp.firmwareValidated = false;
        amp.dspAlive = false;
        amp.dspMode = false;

        if (!amp.wmfwData || amp.wmfwSize == 0 || !amp.binData || amp.binSize == 0) {
            CIRRUS_ERR("firmware or tuning data missing for %s; keeping DSP stopped", amp.name);
            recordDiagnosticFailure(amp, DIAG_FIRMWARE_MISSING, 0, 1, 0);
            return;
        }
        if (!stopDSP(amp)) {
            recordDiagnosticFailure(amp, DIAG_DSP_BOOT);
            amp.playbackFaulted = true;
            return;
        }
        amp.haloStateRegister = amp.haloHeartbeatRegister = 0;
        amp.diagnosticControlCount = 0;

        support::ScopedAllocation<FirmwareImage> image;
        if (!image) {
            CIRRUS_ERR("failed to allocate memory for firmware image on %s", amp.name);
            recordDiagnosticFailure(amp, DIAG_FIRMWARE_UPLOAD, 0, uint32_t(sizeof(FirmwareImage)), 0, kIOReturnNoMemory, false);
            return;
        }
        if (!uploadProgram(amp, *image) || !resolveFirmwareControls(amp, *image)) {
            return;
        }
        if (!uploadCoefficients(amp, *image)) {
            stopDSP(amp);
            return;
        }

        if (!applyCalibration(amp, image.get())) {
            CIRRUS_ERR("calibration failed on %s; keeping DSP stopped", amp.name);
            recordDiagnosticFailure(amp, DIAG_CALIBRATION);
            stopDSP(amp);
            return;
        }
        amp.firmwareValidated = true;

        CIRRUS_LOG("bringing up dsp controller on %s", amp.name);
        if (stopAfterDebugStage("firmware")) {
            return;
        }
        bool booted = bringUpDSP(amp);

        if (booted && verifyDSPAlive(amp)) {
            CIRRUS_LOG("dsp is successfully verified alive on %s", amp.name);
            amp.dspAlive = true;
            amp.dspMode = true;
        } else {
            CIRRUS_ERR("dsp bringup failed or dsp is unresponsive on %s; disabling DSP mode", amp.name);
            recordDiagnosticFailure(amp, DIAG_DSP_BOOT);
            amp.firmwareValidated = false;
            amp.dspAlive = false;
            amp.dspMode = false;
            stopDSP(amp);
        }

        logDSPBootReport(amp);
        CIRRUS_LOG("full firmware init complete for amplifier %s", amp.name);
    }

    bool CS35L41Driver::uploadProgram(AmplifierState& amp, FirmwareImage& image) {
        if (!WMFWParser::parseWMFW(amp.wmfwData, amp.wmfwSize, &image)) {
            CIRRUS_ERR("wmfw parsing failed for %s", amp.name);
            recordDiagnosticFailure(amp, DIAG_FIRMWARE_PARSE);
            return false;
        }
        CIRRUS_LOG("wmfw parsing successful on %s: %u regions, %u controls", amp.name, image.regionCount, image.wmfwControlCount);

        support::ScopedAllocation<MappedImage> mapped;
        const bool addressable = mapped && WMFWMemoryMapper::mapFirmwareImage(image, *mapped);
        if (mapped && !addressable) {
            CIRRUS_ERR("failed to map wmfw image on %s", amp.name);
            recordDiagnosticFailure(amp, DIAG_FIRMWARE_PARSE);
        }
        UploadSession session{};
        DriverRegisterIO io(this, amp);
        if (!addressable || !WMFWUploadScheduler::run(amp.name, io, *mapped, session)) {
            CIRRUS_ERR("wmfw upload failed on %s; keeping DSP stopped", amp.name);
            recordDiagnosticFailure(amp, DIAG_FIRMWARE_UPLOAD);
            return false;
        }
        return true;
    }

    bool CS35L41Driver::resolveFirmwareControls(AmplifierState& amp, FirmwareImage& image) {
        if (!parseDSPAlgorithms(amp, image) ||
            !WMFWParser::resolveWordControl(image, "HALO_STATE", image.firmwareId, RegionType::XmUnpacked, amp.haloStateRegister) ||
            !WMFWParser::resolveWordControl(image, "HALO_HEARTBEAT", image.firmwareId, RegionType::XmUnpacked, amp.haloHeartbeatRegister)) {
            amp.haloStateRegister = amp.haloHeartbeatRegister = 0;
            recordDiagnosticFailure(amp, DIAG_FIRMWARE_PARSE);
            return false;
        }
        CIRRUS_LOG("HALO controls on %s: state=0x%08X heartbeat=0x%08X firmware=0x%06X", amp.name, amp.haloStateRegister,
                   amp.haloHeartbeatRegister, image.firmwareId);
        amp.firmwareIdVersion = image.haloFirmwareVersion;
        CIRRUS_LOG("HALO firmware ID version on %s: 0x%06X", amp.name, amp.firmwareIdVersion);
        publish(amp, "Cirrus_FW_ID_Version", uint64_t(amp.firmwareIdVersion));

        amp.diagnosticControlCount = 0;
        auto registerControl = [&](const char* name, uint32_t address) {
            auto& control = amp.diagnosticControls[amp.diagnosticControlCount++];
            strlcpy(control.name, name, sizeof(control.name));
            control.address = address;
        };
        for (uint32_t i = 0; i < image.wmfwControlCount && amp.diagnosticControlCount < kMaximumLevelControls; i++) {
            const WMFWControl& control = image.wmfwControls[i];
            WMFWControlRef ref{};
            uint32_t address = 0;
            if (isLevelControl(control.name) && control.len == sizeof(uint32_t) &&
                (control.type == RegionType::XmUnpacked || control.type == RegionType::YmUnpacked) &&
                WMFWParser::findControl(&image, control.name, ref) && WMFWParser::resolveControl(image, ref, address)) {
                registerControl(control.name, address);
                CIRRUS_LOG("registered diagnostic control '%s' at 0x%08X on %s", control.name, address, amp.name);
            }
        }
        for (const char* name : kCalibrationControls) {
            uint32_t address = 0;
            if (WMFWParser::resolveWordControl(image, name, kCalibrationAlgorithmId, RegionType::XmUnpacked, address)) {
                registerControl(name, address);
            }
        }
        publish(amp, "Cirrus_Calibration_Status", "NOT_APPLIED_BY_DRIVER");
        CIRRUS_LOG("found %u matching diagnostic controls on %s", amp.diagnosticControlCount, amp.name);
        return true;
    }

    bool CS35L41Driver::uploadCoefficients(AmplifierState& amp, FirmwareImage& image) {
        if (!WMFWParser::parseBIN(amp.binData, amp.binSize, &image)) {
            CIRRUS_ERR("bin file parsing failed on %s", amp.name);
            recordDiagnosticFailure(amp, DIAG_COEFFICIENT_PARSE);
            return false;
        }
        CIRRUS_LOG("bin parsing successful on %s, found %u coefficient blocks", amp.name, image.coefficientCount);
        support::ScopedAllocation<MappedImage> mapped;
        if (mapped && (!WMFWMemoryMapper::mapCoefficients(image, *mapped) || !mapped->regionCount)) {
            CIRRUS_ERR("coefficient mapping produced no uploadable regions on %s", amp.name);
            recordDiagnosticFailure(amp, DIAG_COEFFICIENT_PARSE);
            return false;
        }
        UploadSession session{};
        DriverRegisterIO io(this, amp);
        if (!mapped || !WMFWUploadScheduler::run(amp.name, io, *mapped, session)) {
            CIRRUS_ERR("coefficient upload failed on %s; keeping DSP stopped and output disabled", amp.name);
            recordDiagnosticFailure(amp, DIAG_COEFFICIENT_UPLOAD);
            return false;
        }
        return true;
    }

    bool CS35L41Driver::applyCalibration(AmplifierState& amp, const FirmwareImage* image) {
        constexpr const char* kCalibrationKeys[]{"Cirrus_Calibration_Status",   "Cirrus_Calibration_R0",
                                                 "Cirrus_Calibration_Ambient",  "Cirrus_Calibration_Valid",
                                                 "Cirrus_Calibration_Checksum", "Cirrus_Calibration_Selection"};
        for (const char* key : kCalibrationKeys) {
            unpublish(amp, key);
        }
        if (!image) {
            return false;
        }
        if (bootArgEnabled("-cirrusnocal")) {
            publish(amp, "Cirrus_Calibration_Status", "SKIPPED_BY_BOOT_ARG");
            return true;
        }
        auto reject = [&](const char* status) {
            CIRRUS_ERR("calibration rejected on %s: %s", amp.name, status);
            publish(amp, "Cirrus_Calibration_Status", status);
            return false;
        };

        uint32_t addresses[kCalibrationControlCount]{};
        for (size_t i = 0; i < kCalibrationControlCount; ++i) {
            if (!WMFWParser::resolveWordControl(*image, kCalibrationControls[i], kCalibrationAlgorithmId, RegionType::XmUnpacked,
                                                addresses[i])) {
                return reject("CONTROL_RESOLUTION_FAILED");
            }
        }

        const bool isRight = amp.channel == cirrus::core::AudioChannel::Right;
        firmware::EFICalibration calibration{};
        const char* source = nullptr;
        bool invalidData = false;
        bool uidReadFailed = false;

        OSObject* property = firmware::copyEFICalibrationProperty();
        if (property) {
            OSData* data = OSDynamicCast(OSData, property);
            const uint32_t length = data ? data->getLength() : 0;
            const auto* bytes = data ? static_cast<const uint8_t*>(data->getBytesNoCopy()) : nullptr;
            uint32_t count = 0;
            invalidData = !firmware::EFICalibration::recordCount(bytes, length, count);
            if (!invalidData) {
                // A table without speaker targets is selected by channel, so skip the UID transfers.
                const bool targeted = firmware::EFICalibration::hasTargetedRecord(bytes, length);
                uint32_t high = 0, low = 0;
                uidReadFailed = targeted && (!readRegister(amp, registers::kRegDieStatus2, &high, TRACE_FIRMWARE) ||
                                             !readRegister(amp, registers::kRegDieStatus1, &low, TRACE_FIRMWARE));
                const uint64_t siliconUid = (uint64_t(high) << 32) | low;
                const auto selected = uidReadFailed ? firmware::EFICalibration::RecordSelection{}
                                                    : firmware::EFICalibration::selectRecord(bytes, length, siliconUid, isRight ? 1 : 0);
                const uint64_t target = selected.record ? firmware::EFICalibration::target(selected.record) : 0;
                const char* reason = uidReadFailed          ? "UID_READ_FAILED"
                                     : !selected.record     ? "NO_MATCHING_EFI_RECORD"
                                     : siliconUid && target ? "EXACT_SILICON_UID"
                                                            : "INDEX_FALLBACK_ZERO_UID_OR_TARGET";
                char selection[256]{};
                snprintf(selection, sizeof(selection), "reason=%s records=%u index=%u uid=0x%016llx target=0x%016llx uid_read_required=%u",
                         reason, count, selected.index, static_cast<unsigned long long>(siliconUid),
                         static_cast<unsigned long long>(target), unsigned(targeted));
                publish(amp, "Cirrus_Calibration_Selection", selection);
                // The first matching record wins and its values are used as stored, as in Linux.
                if (selected.record) {
                    calibration = firmware::EFICalibration::decode(selected.record);
                    source = "APPLIED_FROM_EFI_VARIABLE";
                }
            }
            property->release();
        }
        if (uidReadFailed) {
            return reject("UID_READ_FAILED");
        }
        if (invalidData) {
            return reject("INVALID_EFI_DATA");
        }

        uint32_t resistance = 0;
        if (!source && (parseBootArgument(isRight ? "-cirruscalr0r" : "-cirruscalr0l", &resistance, sizeof(resistance)) ||
                        parseBootArgument("-cirruscalr0", &resistance, sizeof(resistance)))) {
            calibration = {0, resistance, firmware::EFICalibration::kStatusValid};
            parseBootArgument("-cirruscalstatus", &calibration.status, sizeof(calibration.status));
            const bool hasAmbient = parseBootArgument("-cirruscalambient", &calibration.ambient, sizeof(calibration.ambient));
            // The limits match the field widths of an EFI calibration record.
            if (!hasAmbient || !resistance || resistance > UINT16_MAX || calibration.status > UINT8_MAX || calibration.ambient < INT8_MIN ||
                calibration.ambient > INT8_MAX) {
                return reject("INVALID_BOOT_ARG_DATA");
            }
            source = "APPLIED_FROM_BOOT_ARG";
        }
        if (!source) {
            publish(amp, "Cirrus_Calibration_Status", "NOT_AVAILABLE");
            return true;
        }

        // XM words are 24 bits wide, so a negative ambient temperature reads back truncated.
        constexpr uint32_t kAmbientMask = firmware::wmfw::kDspWordMask;
        const uint32_t checksum = calibration.resistance + 1;
        const uint32_t values[]{uint32_t(calibration.ambient) & kAmbientMask, calibration.resistance, calibration.status, checksum};
        bool verified = true;
        for (size_t i = 0; verified && i < kCalibrationControlCount; ++i) {
            verified = writeRegister(amp, addresses[i], values[i], TRACE_FIRMWARE);
        }
        for (size_t i = 0; verified && i < kCalibrationControlCount; ++i) {
            uint32_t readback = 0;
            verified =
                readRegister(amp, addresses[i], &readback, TRACE_FIRMWARE) && (i == 0 ? readback & kAmbientMask : readback) == values[i];
        }
        if (!verified) {
            return reject("VERIFY_FAILED");
        }
        publish(amp, "Cirrus_Calibration_Status", source);
        publish(amp, "Cirrus_Calibration_R0", uint64_t(calibration.resistance));
        publish(amp, "Cirrus_Calibration_Ambient", uint64_t(calibration.ambient));
        publish(amp, "Cirrus_Calibration_Valid", uint64_t(calibration.status));
        publish(amp, "Cirrus_Calibration_Checksum", uint64_t(checksum));
        CIRRUS_LOG("calibration applied and verified on %s from %s: R0=%u, Ambient=%d, Status=%u, Checksum=%u", amp.name, source,
                   calibration.resistance, calibration.ambient, calibration.status, checksum);
        return true;
    }

    bool CS35L41Driver::sendMailboxCommand(AmplifierState& amp, UInt32 command, UInt32 expectedStatus) {
        using namespace registers;
        constexpr unsigned kMaximumRetries = 5;
        constexpr unsigned kRetryDelayMs = 1;
        if (!writeRegister(amp, kRegDspVirtual1Mailbox1, command, TRACE_PLAYBACK)) {
            recordDiagnosticFailure(amp, DIAG_DSP_MAILBOX, kRegDspVirtual1Mailbox1, command, 0, mLastTransferReturn);
            return false;
        }

        UInt32 status = 0;
        for (unsigned attempt = 0; attempt <= kMaximumRetries; ++attempt) {
            if (attempt != 0) {
                IOSleep(kRetryDelayMs);
            }
            if (!readRegister(amp, kRegDspMailbox2, &status, TRACE_PLAYBACK)) {
                recordDiagnosticFailure(amp, DIAG_DSP_MAILBOX, kRegDspMailbox2, expectedStatus, status, mLastTransferReturn);
                return false;
            }
            if (status == kValRegisterUnreadable || status == kValMailboxUnreadable) {
                CIRRUS_ERR("DSP mailbox reported error on %s for command %u: 0x%08X", amp.name, command, status);
                recordDiagnosticFailure(amp, DIAG_DSP_MAILBOX, kRegDspMailbox2, expectedStatus, status);
                return false;
            }
            if (status == expectedStatus) {
                return true;
            }
        }

        CIRRUS_ERR("DSP mailbox command %u timed out on %s (expected=%u status=0x%08X)", command, amp.name, expectedStatus, status);
        recordDiagnosticFailure(amp, DIAG_DSP_MAILBOX, kRegDspMailbox2, expectedStatus, status);
        return false;
    }

    bool CS35L41Driver::stopDSP(AmplifierState& amp) {
        DriverRegisterIO io(this, amp);
        return DSPControl::halt(io, amp, [](uint32_t delay) { IODelay(delay); });
    }

    uint32_t CS35L41Driver::readHostSubsystemId(AmplifierState& amp) {
        IOService* controller = getAudioController();
        if (!controller) {
            return 0;
        }
        uint32_t vendor = 0, device = 0, revision = 0, subVendor = 0, subDevice = 0;
#if defined(KERNEL)
        auto* pci = static_cast<IOPCIDevice*>(controller->metaCast("IOPCIDevice"));
#else
        auto* pci = OSDynamicCast(IOPCIDevice, controller);
#endif
        if (pci) {
            vendor = validPciId(pci->configRead16(kIOPCIConfigVendorID));
            device = validPciId(pci->configRead16(kIOPCIConfigDeviceID));
            subVendor = validPciId(pci->configRead16(kIOPCIConfigSubSystemVendorID));
            subDevice = validPciId(pci->configRead16(kIOPCIConfigSubSystemID));
            revision = pci->configRead8(kIOPCIConfigRevisionID);
            if (revision == 0xFF) {
                revision = 0;
            }
        }
        if (!subVendor || !subDevice) {
            uint32_t raw = 0;
            if (readIdentityData(controller, "subsystem-vendor-id", sizeof(uint16_t), raw)) {
                subVendor = validPciId(raw);
            }
            if (readIdentityData(controller, "subsystem-id", sizeof(uint16_t), raw)) {
                const uint32_t low = raw & 0xFFFF, high = raw >> 16;
                if (!subVendor && high) {
                    // Some platforms publish both halves in one property, in either order.
                    const bool swapped = firmwareResourceExists(low, high) && !firmwareResourceExists(high, low);
                    subVendor = validPciId(swapped ? low : high);
                    subDevice = validPciId(swapped ? high : low);
                } else {
                    subDevice = validPciId(low);
                }
            }
        }
        if (!vendor || !device) {
            uint32_t raw = 0;
            if (readIdentityData(controller, "vendor-id", sizeof(uint16_t), raw)) {
                vendor = validPciId(raw);
            }
            if (readIdentityData(controller, "device-id", sizeof(uint16_t), raw)) {
                device = validPciId(raw);
            }
        }
        if (!revision) {
            readIdentityData(controller, "revision-id", sizeof(uint8_t), revision);
        }

        char path[512]{};
        int pathLength = sizeof(path);
        if (controller->getPath(path, &pathLength, gIOServicePlane)) {
            publish(amp, "Cirrus_PCI_Path", path);
        }
        if (OSString* location = OSDynamicCast(OSString, controller->getProperty("pcidebug"))) {
            publish(amp, "Cirrus_PCI_BDF", location->getCStringNoCopy());
        }
        publish(amp, "Cirrus_PCI_Vendor", uint64_t(vendor));
        publish(amp, "Cirrus_PCI_Device", uint64_t(device));
        publish(amp, "Cirrus_PCI_Revision", uint64_t(revision));
        publish(amp, "Cirrus_PCI_SubVendor", uint64_t(subVendor));
        publish(amp, "Cirrus_PCI_SubDevice", uint64_t(subDevice));
        controller->release();
        return subVendor && subDevice ? makeSubsystemId(subVendor, subDevice) : 0;
    }

    uint32_t CS35L41Driver::readCodecSubsystemId() {
        constexpr unsigned kVendorSearchDepth = 3;
        constexpr const char* kIdentityKeys[]{"subsystem-id", "SubsystemID", "IOHDACodecFunctionSubsystemID"};
        constexpr const char* kCodecClasses[]{"IOHDACodecFunction", "IOHDACodecDevice", "AppleHDACodecGeneric", "AppleHDACodec"};
        for (const char* className : kCodecClasses) {
            OSDictionary* match = serviceMatching(className);
            if (!match) {
                continue;
            }
            OSIterator* iterator = getMatchingServices(match);
            match->release();
            if (!iterator) {
                continue;
            }
            uint32_t identity = 0;
            while (auto* entry = OSDynamicCast(IORegistryEntry, iterator->getNextObject())) {
                // HDMI and GPU codecs also publish a subsystem ID, but it does not name the speakers.
                uint32_t codecVendor = 0;
                IORegistryEntry* ancestor = entry;
                for (unsigned depth = 0; ancestor && depth < kVendorSearchDepth && !codecVendor; ++depth) {
                    auto* vendor = OSDynamicCast(OSNumber, ancestor->getProperty("IOHDACodecVendorID"));
                    if (!vendor) {
                        vendor = OSDynamicCast(OSNumber, ancestor->getProperty("vendorcodecID"));
                    }
                    codecVendor = vendor ? vendor->unsigned32BitValue() : 0;
                    ancestor = ancestor->getParentEntry(gIOServicePlane);
                }
                if (codecVendor && (codecVendor >> 16) != kRealtekVendorId) {
                    continue;
                }
                for (const char* key : kIdentityKeys) {
                    if (identity || readIdentityData(entry, key, sizeof(uint32_t), identity)) {
                        break;
                    }
                }
                for (const char* key : kIdentityKeys) {
                    if (identity) {
                        break;
                    }
                    if (auto* number = OSDynamicCast(OSNumber, entry->getProperty(key))) {
                        identity = number->unsigned32BitValue();
                    }
                }
                if (identity) {
                    break;
                }
            }
            iterator->release();
            if (identity) {
                return identity;
            }
        }
        return 0;
    }

    uint32_t CS35L41Driver::resolveSubsystemId(AmplifierState& amp) {
        const uint32_t hostIdentity = readHostSubsystemId(amp);
        const uint32_t codecIdentity = readCodecSubsystemId();
        uint32_t ssid = codecIdentity ? codecIdentity : hostIdentity;
        if (amp.firmwareSubsystemId) {
            // The verified board identity also covers machines that spoof the HDA IDs.
            ssid = amp.firmwareSubsystemId;
        } else {
            for (const auto& alias : kSubsystemAliases) {
                if (ssid == alias.reported) {
                    ssid = alias.firmware;
                    CIRRUS_LOG("firmware subsystem alias: 0x%08X -> 0x%08X", alias.reported, alias.firmware);
                    break;
                }
            }
        }
        uint32_t explicitIdentity = 0;
        if (parseBootArgument("-cirrusssid", &explicitIdentity, sizeof(explicitIdentity))) {
            ssid = explicitIdentity;
            CIRRUS_LOG("Explicit firmware SSID override: 0x%08X", ssid);
        }
        return ssid;
    }

    void CS35L41Driver::reportMissingFirmware(AmplifierState& amp, uint32_t ssid, uint32_t speakerId) {
        const bool speakerUnknown = speakerId == UINT32_MAX;
        if (speakerUnknown) {
            CIRRUS_ERR("Speaker identity unknown on %s; specific tuning requires verified speaker ID (-cirrusspkidl/-cirrusspkidr or "
                       "-cirrusspkid)",
                       amp.name);
        }
        CIRRUS_ERR("No firmware resource matched Subsystem ID 0x%08X (spkid=%u) on %s", ssid, speakerId, amp.name);
        if (!gCirrusDebug) {
            CIRRUS_ERR("To dump full hardware profile, add '-cirrusdbg' to boot-args and reboot");
            CIRRUS_ERR("Report your hardware profile to: https://github.com/hoaug-tran/CirrusAudioFixup/issues");
        } else {
            IOLog(CIRRUS_LOG_PREFIX "=== CIRRUS AUDIO HARDWARE PROFILE DUMP ===\n");
            IOLog(CIRRUS_LOG_PREFIX "SSID: 0x%08X\n", ssid);
            IOLog(CIRRUS_LOG_PREFIX "Amp: %s, I2C Address: 0x%02X\n", amp.name, amp.address);
            IOLog(CIRRUS_LOG_PREFIX "Hardware ID: DEVID=0x%08X REVID=0x%08X\n", amp.deviceId, amp.revisionId);
            IOLog(CIRRUS_LOG_PREFIX "Speaker ID: %u\n", speakerId);
            IOLog(CIRRUS_LOG_PREFIX "HDA Stream: Tag=%u Format=0x%04X\n", mHdaState.lastStreamTag, mHdaState.lastFormat);
            IOLog(CIRRUS_LOG_PREFIX "=== END HARDWARE PROFILE DUMP ===\n");
        }
        recordDiagnosticFailure(amp, DIAG_FIRMWARE_MISSING, 0, 0, ssid);
        publish(amp, kFirmwareStatusProperty, speakerUnknown ? "SPEAKER_ID_REQUIRED" : "UNSUPPORTED_SSID_OR_SPEAKER");
    }

    void CS35L41Driver::discoverFirmware(AmplifierState& amp) {
        CIRRUS_LOG("discovering firmware for amplifier: %s", amp.name);
        amp.firmwareValidated = false;
        amp.tuningPcmGain = tuning::kDefaultPcmGain;
        amp.wmfwData = amp.binData = nullptr;
        amp.wmfwSize = amp.binSize = 0;
        constexpr const char* kTuningKeys[]{"Cirrus_Tuning_Source", "Cirrus_Tuning_PCM_Gain", "Cirrus_Tuning_CRC32"};
        for (const char* key : kTuningKeys) {
            unpublish(amp, key);
        }

        if (bootArgEnabled("-cirrusnodsp")) {
            CIRRUS_LOG("Non-DSP Bypass mode forced via boot-arg for %s", amp.name);
            publish(amp, kFirmwareStatusProperty, "BYPASS");
            return;
        }

        const uint32_t ssid = resolveSubsystemId(amp);
        // Unknown stays UINT32_MAX. Speaker 0 is a real identity, so it cannot be the default.
        uint32_t speakerId = amp.firmwareSpeakerId;
        const bool isRight = amp.channel == core::AudioChannel::Right;
        const bool sharedOverride = parseBootArgument("-cirrusspkid", &speakerId, sizeof(speakerId));
        const bool channelOverride = parseBootArgument(isRight ? "-cirrusspkidr" : "-cirrusspkidl", &speakerId, sizeof(speakerId));
        const bool explicitSpeaker = sharedOverride || channelOverride;
        if (explicitSpeaker && speakerId > kMaximumSpeakerId) {
            publish(amp, kFirmwareStatusProperty, "INVALID_SPEAKER_ID_OVERRIDE");
            CIRRUS_ERR("Speaker ID override outside 0..%u on %s", kMaximumSpeakerId, amp.name);
            return;
        }
        const char* speakerSource = explicitSpeaker ? "BOOT_ARGUMENT" : speakerId != UINT32_MAX ? "BOARD_RESOURCE" : "UNKNOWN";
        CIRRUS_LOG("Firmware identity %s: SSID=0x%08X speaker=%u source=%s", amp.name, ssid, speakerId, speakerSource);
        publish(amp, "Cirrus_Speaker_ID", uint64_t(speakerId));
        publish(amp, "Cirrus_Speaker_ID_Source", speakerSource);
        publish(amp, "Cirrus_SSID", uint64_t(ssid));

        // The codec may publish later than the bus provider, so a missing ID is retried and is
        // not reported as an unsupported board.
        if (!ssid) {
            amp.firmwareIdentityPending = true;
            if (!amp.firmwareIdentityDeadlineMs) {
                amp.firmwareIdentityDeadlineMs = playbackTimeMilliseconds() + kCodecIdentityTimeoutMs;
            }
            publish(amp, kFirmwareStatusProperty, "WAITING_FOR_CODEC_IDENTITY");
            return;
        }
        amp.firmwareIdentityPending = false;
        amp.firmwareIdentityDeadlineMs = 0;

        const FirmwareResource* resource = resolveFirmwareResource(uint16_t(ssid >> 16), uint16_t(ssid), speakerId, amp.revisionId);
        if (!resource) {
            reportMissingFirmware(amp, ssid, speakerId);
            return;
        }
        if (const char* error = firmwareResourceError(*resource)) {
            CIRRUS_ERR("unusable firmware resource for ssid %08X: %s", ssid, error);
            publish(amp, kFirmwareStatusProperty, error);
            return;
        }
        selectFirmware(amp, *resource, isRight);
    }

    void CS35L41Driver::selectFirmware(AmplifierState& amp, const FirmwareResource& resource, bool isRight) {
        using namespace firmware::wmfw;
        constexpr size_t kBinaryVersionOffset = 8;
        const char* channel = isRight ? "RIGHT" : "LEFT";
        publish(amp, "Cirrus_FW_Source", "EmbeddedResource");
        publish(amp, "Cirrus_FW_Type", resource.isDummy ? "Dummy" : "Production");
        publish(amp, "Cirrus_FW_Size", uint64_t(resource.wmfwSize));

        size_t binSize = 0;
        const uint8_t* bin = selectChannelCoefficients(resource, isRight, binSize);
        if (!bin) {
            recordDiagnosticFailure(amp, DIAG_FIRMWARE_MISSING);
            publish(amp, kFirmwareStatusProperty, "INVALID_CHANNEL_TUNING");
            return;
        }
        publish(amp, "Cirrus_BIN_Size", uint64_t(binSize));
        publish(amp, "Cirrus_BIN_Channel", channel);

        const uint8_t* tuningData = isRight ? resource.tuningRight : resource.tuningLeft;
        const size_t tuningSize = isRight ? resource.tuningRightSize : resource.tuningLeftSize;
        const char* tuningName = isRight ? resource.tuningRightName : resource.tuningLeftName;
        tuning::Parameters parameters{};
        if (!tuning::parse(tuningData, tuningSize, parameters)) {
            CIRRUS_ERR("invalid embedded gain tuning for %s; refusing this resource", amp.name);
            recordDiagnosticFailure(amp, DIAG_FIRMWARE_PARSE);
            publish(amp, kFirmwareStatusProperty, "INVALID_GAIN_TUNING");
            return;
        }
        amp.tuningPcmGain = parameters.pcmGain;
        publish(amp, "Cirrus_Tuning_PCM_Gain", uint64_t(amp.tuningPcmGain));
        publish(amp, "Cirrus_Tuning_Source", !parameters.overridden ? "LINUX_DEFAULT" : tuningName ? tuningName : "EMBEDDED_BINCFG");
        publish(amp, "Cirrus_Tuning_CRC32", uint64_t(tuningData ? support::updateCrc32(0, tuningData, tuningSize) : 0));

        const uint32_t firmwareCrc = support::updateCrc32(0, resource.wmfw, resource.wmfwSize);
        const uint32_t binCrc = support::updateCrc32(0, bin, binSize);
        const uint32_t firmwareVersion = resource.wmfwSize > kFirmwareVersionOffset ? resource.wmfw[kFirmwareVersionOffset] : 0;
        const uint32_t binVersion =
            binSize >= kBinaryVersionOffset + sizeof(uint32_t) ? WMFWParser::readLE32(bin + kBinaryVersionOffset) : 0;
        publish(amp, "Cirrus_FW_CRC32", uint64_t(firmwareCrc));
        publish(amp, "Cirrus_BIN_CRC32", uint64_t(binCrc));
        publish(amp, "Cirrus_WMFW_Container_Version", uint64_t(firmwareVersion));
        publish(amp, "Cirrus_BIN_Version", uint64_t(binVersion));

        amp.wmfwData = resource.wmfw;
        amp.wmfwSize = resource.wmfwSize;
        amp.binData = bin;
        amp.binSize = binSize;
        CIRRUS_LOG("firmware selected on %s: %s (size=%lu version=%08X crc=%08X), tuning %s for %s (size=%lu version=%08X crc=%08X)",
                   amp.name, resource.fwName, static_cast<unsigned long>(amp.wmfwSize), firmwareVersion, firmwareCrc, resource.binName,
                   channel, static_cast<unsigned long>(amp.binSize), binVersion, binCrc);
        publish(amp, kFirmwareStatusProperty, "READY");
    }

    bool CS35L41Driver::bringUpDSP(AmplifierState& amp) {
        using namespace registers;
        if (!amp.firmwareValidated || !amp.haloStateRegister || !amp.haloHeartbeatRegister) {
            return false;
        }
        auto failBoot = [&]() -> bool {
            recordDiagnosticFailure(amp, DIAG_DSP_BOOT);
            if (!stopDSP(amp)) {
                amp.playbackFaulted = true;
            }
            return false;
        };

        struct DspStatus {
            uint32_t core, clock, mailbox, systemId, version, coreId;
        };
        auto readStatus = [&](const char* phase, DspStatus& status) {
            const bool readable =
                readRegister(amp, kRegDsp1CcmCoreControl, &status.core) && readRegister(amp, kRegDspClockControl, &status.clock) &&
                readRegister(amp, kRegDspMailbox2, &status.mailbox) && readRegister(amp, kRegDsp1SystemId, &status.systemId) &&
                readRegister(amp, kRegDsp1SystemVersion, &status.version) && readRegister(amp, kRegDsp1SystemCoreId, &status.coreId);
            CIRRUS_LOG("dsp %s registers on %s: core=0x%08X, clk=0x%08X, mbox=0x%08X, sysid=0x%08X, version=0x%08X, coreid=0x%08X", phase,
                       amp.name, status.core, status.clock, status.mailbox, status.systemId, status.version, status.coreId);
            return readable;
        };
        DspStatus status{};
        if (!readStatus("pre-reset", status)) {
            return failBoot();
        }

        for (uint32_t reg : kDspSampleRateRegisters) {
            if (!writeRegister(amp, reg, kValDspSampleRateGlobal, TRACE_FIRMWARE)) {
                CIRRUS_ERR("DSP sample rate setup failed on %s at 0x%08X", amp.name, reg);
                return failBoot();
            }
        }

        bool unlocked = writeRegister(amp, kRegDsp1MpuLockConfig, kValMpuUnlock1, TRACE_FIRMWARE) &&
                        writeRegister(amp, kRegDsp1MpuLockConfig, kValMpuUnlock2, TRACE_FIRMWARE);
        for (uint32_t reg : kDspMpuAccessRegisters) {
            unlocked = unlocked && writeRegister(amp, reg, kValMpuAccessAll, TRACE_FIRMWARE);
        }
        // Lock again even if a grant failed.
        const bool locked = writeRegister(amp, kRegDsp1MpuLockConfig, kValMpuLock);
        if (!unlocked || !locked) {
            return failBoot();
        }
        publish(amp, "Cirrus_DSP_MEM_WINDOW", "OK");
        publish(amp, "Cirrus_DSP_CLOCK_RAW", uint64_t(status.clock));

        const uint64_t resetStart = mach_absolute_time();
        constexpr uint32_t kCoreRun = kValHaloCoreReset | kValHaloCoreEnable;
        if (!updateRegisterBits(amp, kRegDsp1CcmCoreControl, kCoreRun, kCoreRun) ||
            !updateRegisterBits(amp, kRegDsp1CcmCoreControl, kValHaloCoreReset, 0)) {
            return failBoot();
        }
        uint64_t resetNs = 0;
        absolutetime_to_nanoseconds(mach_absolute_time() - resetStart, &resetNs);
        publish(amp, "Cirrus_DSP_RESET_TIME_US", resetNs / kNanosecondsPerMicrosecond);
        publish(amp, "Cirrus_DSP_RESET", "OK");

        if (!readStatus("post-reset", status)) {
            return failBoot();
        }
        publish(amp, "Cirrus_DSP_SYS_ID", uint64_t(status.systemId));
        publish(amp, "Cirrus_DSP_SYS_VER", uint64_t(status.version));
        publish(amp, "Cirrus_DSP_SYS_CORE", uint64_t(status.coreId));
        publish(amp, "Cirrus_DSP_MAILBOX_RAW_INIT", uint64_t(status.mailbox));
        const bool unreachable = status.systemId == kValRegisterUnreadable && status.version == kValRegisterUnreadable &&
                                 status.coreId == kValRegisterUnreadable;
        if (unreachable || (!status.systemId && !status.version && !status.coreId)) {
            publish(amp, "Cirrus_DSP_STATE", unreachable ? "FAIL_SYSINFO (DSP_UNREACHABLE)" : "FAIL_SYSINFO (DSP_IN_RESET)");
            return failBoot();
        }

        uint32_t haloState = 0;
        for (unsigned attempt = 0; attempt < kBootPollAttempts; ++attempt) {
            if (!readRegister(amp, amp.haloStateRegister, &haloState)) {
                return failBoot();
            }
            if (haloState == kValHaloStateRun) {
                break;
            }
            support::delayUs(kBootPollIntervalUs);
        }
        const bool running = haloState == kValHaloStateRun;
        if (running) {
            CIRRUS_LOG("HALO firmware reached RUN state on %s (halo_state=0x%08X)", amp.name, haloState);
            if (!sendMailboxCommand(amp, kCmdMailboxPause, kStatusMailboxPaused)) {
                return failBoot();
            }
        } else {
            CIRRUS_ERR("HALO firmware did not reach RUN on %s (halo_state=0x%08X, expected 0x%X)", amp.name, haloState, kValHaloStateRun);
        }
        publish(amp, "Cirrus_DSP_HALO_STATE", uint64_t(haloState));

        uint32_t heartbeat[3]{};
        bool heartbeatReadable = true;
        for (size_t i = 0; i < support::arraySize(heartbeat); ++i) {
            if (i) {
                support::delayUs(kHeartbeatSampleUs);
            }
            heartbeatReadable = readRegister(amp, amp.haloHeartbeatRegister, &heartbeat[i]) && heartbeatReadable;
        }
        // The firmware is paused here, so a still heartbeat is expected and does not fail the boot.
        const char* heartbeatVerdict = !heartbeatReadable ? "READ_FAILED"
                                       : heartbeat[0] != heartbeat[1] && heartbeat[1] != heartbeat[2]
                                           ? "CHANGING"
                                           : "UNCHANGED_WHILE_PAUSED_NOT_A_BOOT_VERDICT";
        CIRRUS_LOG("dsp heartbeat on %s: t0=0x%08X t1=0x%08X t2=0x%08X -> %s", amp.name, heartbeat[0], heartbeat[1], heartbeat[2],
                   heartbeatVerdict);
        publish(amp, "Cirrus_DSP_HEARTBEAT", uint64_t(heartbeat[2]));
        publish(amp, "Cirrus_DSP_HEARTBEAT_VERDICT", heartbeatVerdict);

        if (!running) {
            DSPFaultRegisters fault{};
            DriverRegisterIO io(this, amp, TRACE_OTHER);
            if (!DSPControl::readFaultRegisters(io, fault)) {
                return failBoot();
            }
            CIRRUS_ERR("DSP memory protection on %s: %s xm=0x%08X@0x%08X ym=0x%08X@0x%08X pm=0x%08X@0x%08X "
                       "scratch=[0x%08X 0x%08X 0x%08X 0x%08X]",
                       amp.name, fault.accessDenied() ? "ACCESS_DENIED" : "no violation", fault.xmStatus, fault.xmAddress, fault.ymStatus,
                       fault.ymAddress, fault.pmStatus, fault.pmAddress, fault.scratch[0], fault.scratch[1], fault.scratch[2],
                       fault.scratch[3]);
            publish(amp, "Cirrus_DSP_MPU_XM_VIO", uint64_t(fault.xmStatus));
            publish(amp, "Cirrus_DSP_MPU_YM_VIO", uint64_t(fault.ymStatus));
            publish(amp, "Cirrus_DSP_MPU_PM_VIO", uint64_t(fault.pmStatus));
            publish(amp, "Cirrus_DSP_MPU_XM_ADDR", uint64_t(fault.xmAddress));
            publish(amp, "Cirrus_DSP_MPU_YM_ADDR", uint64_t(fault.ymAddress));
            publish(amp, "Cirrus_DSP_MPU_PM_ADDR", uint64_t(fault.pmAddress));
            publish(amp, "Cirrus_DSP_SCRATCH1", uint64_t(fault.scratch[0]));
            publish(amp, "Cirrus_DSP_SCRATCH2", uint64_t(fault.scratch[1]));
            publish(amp, "Cirrus_DSP_SCRATCH3", uint64_t(fault.scratch[2]));
            publish(amp, "Cirrus_DSP_SCRATCH4", uint64_t(fault.scratch[3]));
        }
        if (!heartbeatReadable || !running) {
            return failBoot();
        }
        CIRRUS_LOG("dsp bringup complete for %s", amp.name);
        return true;
    }

    bool CS35L41Driver::verifyDSPAlive(AmplifierState& amp) {
        using namespace registers;
        uint32_t core = 0, systemId = 0, mailbox = 0, haloState = 0;
        const bool readable =
            amp.haloStateRegister && amp.haloHeartbeatRegister && readRegister(amp, kRegDsp1CcmCoreControl, &core, TRACE_DUMP) &&
            readRegister(amp, kRegDsp1SystemId, &systemId, TRACE_DUMP) && readRegister(amp, kRegDspMailbox2, &mailbox, TRACE_DUMP) &&
            readRegister(amp, amp.haloStateRegister, &haloState, TRACE_DUMP);
        uint8_t memory[4]{};
        const bool memoryReadable = bulkRead(amp, kRegDsp1XMemoryPacked, memory, sizeof(memory), TRACE_DUMP);
        DSPFaultRegisters fault{};
        DriverRegisterIO io(this, amp, TRACE_DUMP);
        const bool faultReadable = DSPControl::readFaultRegisters(io, fault);
        uint32_t heartbeat[2]{};
        bool heartbeatReadable = readRegister(amp, amp.haloHeartbeatRegister, &heartbeat[0], TRACE_DUMP);
        // The second sample is only logged.
        if (gCirrusDebug) {
            support::delayUs(kHeartbeatSampleUs);
            heartbeatReadable = readRegister(amp, amp.haloHeartbeatRegister, &heartbeat[1], TRACE_DUMP) && heartbeatReadable;
        }

        const bool enabled = core & kValHaloCoreEnable;
        const bool released = !(core & kValHaloCoreReset);
        const bool identified = systemId && systemId != kValRegisterUnreadable;
        const bool paused = mailbox == kStatusMailboxPaused;
        const bool running = haloState == kValHaloStateRun;
        const bool alive = readable && memoryReadable && faultReadable && heartbeatReadable && enabled && released && identified &&
                           paused && running && !fault.accessDenied();

        CIRRUS_LOG("dsp state on %s: core=0x%08X sysid=0x%08X mailbox=0x%08X halo_state=0x%08X xm_read=%s heartbeat=0x%08X->0x%08X",
                   amp.name, core, systemId, mailbox, haloState, memoryReadable ? "ok" : "fail", heartbeat[0], heartbeat[1]);
        CIRRUS_LOG("dsp memory protection on %s: %s xm=0x%08X@0x%08X ym=0x%08X@0x%08X pm=0x%08X@0x%08X "
                   "scratch=[0x%08X 0x%08X 0x%08X 0x%08X]",
                   amp.name, fault.accessDenied() ? "ACCESS_DENIED" : "clean", fault.xmStatus, fault.xmAddress, fault.ymStatus,
                   fault.ymAddress, fault.pmStatus, fault.pmAddress, fault.scratch[0], fault.scratch[1], fault.scratch[2],
                   fault.scratch[3]);
        if (!alive) {
            CIRRUS_ERR("dsp verification failed on %s: core=0x%08X sysid=0x%08X mailbox=0x%08X halo=0x%08X mpu=%s; DSP mode disabled",
                       amp.name, core, systemId, mailbox, haloState, fault.accessDenied() ? "ACCESS_DENIED" : "clean");
        }
        return alive;
    }

    bool CS35L41Driver::parseDSPAlgorithms(AmplifierState& amp, FirmwareImage& outImage) {
        using namespace firmware::wmfw;
        uint8_t table[kTableHeaderBytes + kMaximumLiveAlgorithms * kTableEntryBytes]{};
        outImage.algorithmCount = 0;
        if (!bulkRead(amp, registers::kRegDsp1XMemoryUnpacked, table, kTableHeaderBytes, TRACE_FIRMWARE)) {
            return false;
        }
        const uint32_t count = WMFWParser::readUnpacked32BE(table, kTableCountWord);
        if (!count || count > kMaximumLiveAlgorithms) {
            return false;
        }
        const size_t length = kTableHeaderBytes + count * kTableEntryBytes;
        for (size_t offset = kTableHeaderBytes; offset < length;) {
            const size_t remaining = length - offset;
            const size_t chunk = remaining > kMaxTransferBytes ? kMaxTransferBytes : remaining;
            if (!bulkRead(amp, uint32_t(registers::kRegDsp1XMemoryUnpacked + offset), table + offset, chunk, TRACE_FIRMWARE)) {
                return false;
            }
            offset += chunk;
        }
        return WMFWParser::parseAlgorithmTable(table, length, outImage);
    }

}
