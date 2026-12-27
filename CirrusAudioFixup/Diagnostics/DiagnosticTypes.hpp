// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include "Diagnostics/TraceTypes.hpp"
#include <stddef.h>
#include <stdint.h>

#if defined(__APPLE__) && (defined(KERNEL) || defined(_KERNEL) || defined(__KERNEL__))
#include <IOKit/IOTypes.h>
#else
using IOReturn = int;
constexpr int kIOReturnSuccess = 0;
#endif

namespace cirrus::diagnostics {

    // The numeric values of DriverStage and DiagnosticFailure are published in the I/O Registry.
    enum class DriverStage : uint32_t {
        None = 0,
        Probe,
        Reset,
        OtpBoot,
        Errata,
        Clock,
        Asp,
        Gpio,
        Platform,
        FirmwareDiscovery,
        FirmwareUpload,
        DspBoot,
        IdleVerify,
        HdaDetect,
        PlaybackOpen,
        PlaybackPrepare,
        PlaybackActive,
        PlaybackCleanup,
        PlaybackClose,
        SafeIdle,
    };

    inline constexpr DriverStage STAGE_NONE = DriverStage::None;
    inline constexpr DriverStage STAGE_PROBE = DriverStage::Probe;
    inline constexpr DriverStage STAGE_RESET = DriverStage::Reset;
    inline constexpr DriverStage STAGE_OTP_BOOT = DriverStage::OtpBoot;
    inline constexpr DriverStage STAGE_ERRATA = DriverStage::Errata;
    inline constexpr DriverStage STAGE_CLOCK = DriverStage::Clock;
    inline constexpr DriverStage STAGE_ASP = DriverStage::Asp;
    inline constexpr DriverStage STAGE_GPIO = DriverStage::Gpio;
    inline constexpr DriverStage STAGE_PLATFORM = DriverStage::Platform;
    inline constexpr DriverStage STAGE_FIRMWARE_DISCOVERY = DriverStage::FirmwareDiscovery;
    inline constexpr DriverStage STAGE_FIRMWARE_UPLOAD = DriverStage::FirmwareUpload;
    inline constexpr DriverStage STAGE_DSP_BOOT = DriverStage::DspBoot;
    inline constexpr DriverStage STAGE_IDLE_VERIFY = DriverStage::IdleVerify;
    inline constexpr DriverStage STAGE_HDA_DETECT = DriverStage::HdaDetect;
    inline constexpr DriverStage STAGE_PLAYBACK_OPEN = DriverStage::PlaybackOpen;
    inline constexpr DriverStage STAGE_PLAYBACK_PREPARE = DriverStage::PlaybackPrepare;
    inline constexpr DriverStage STAGE_PLAYBACK_ACTIVE = DriverStage::PlaybackActive;
    inline constexpr DriverStage STAGE_PLAYBACK_CLEANUP = DriverStage::PlaybackCleanup;
    inline constexpr DriverStage STAGE_PLAYBACK_CLOSE = DriverStage::PlaybackClose;
    inline constexpr DriverStage STAGE_SAFE_IDLE = DriverStage::SafeIdle;

    enum class DiagnosticFailure : uint32_t {
        Ok = 0,
        ProviderMissing,
        I2cTransfer,
        ResetGpio,
        DeviceId,
        ResetWrite,
        OtpTimeout,
        Errata,
        OtpUnpack,
        PllConfig,
        AspConfig,
        GpioConfig,
        PlatformConfig,
        FirmwareMissing,
        FirmwareParse,
        FirmwareUpload,
        CoefficientParse,
        CoefficientUpload,
        DspBoot,
        DspMailbox,
        IdleInvariant,
        HdaController,
        HdaStreamFormat,
        PllUnlocked,
        PowerUpTimeout,
        PlaybackInvariant,
        PowerDownTimeout,
        IdleRollback,
        OtpBootError,
        AmpProtection,
        Calibration,
        // Out of order because new values go last. Published numbers must not change.
        SpiTransfer,
    };

    inline constexpr DiagnosticFailure DIAG_OK = DiagnosticFailure::Ok;
    inline constexpr DiagnosticFailure DIAG_PROVIDER_MISSING = DiagnosticFailure::ProviderMissing;
    inline constexpr DiagnosticFailure DIAG_I2C_TRANSFER = DiagnosticFailure::I2cTransfer;
    inline constexpr DiagnosticFailure DIAG_SPI_TRANSFER = DiagnosticFailure::SpiTransfer;
    inline constexpr DiagnosticFailure DIAG_RESET_GPIO = DiagnosticFailure::ResetGpio;
    inline constexpr DiagnosticFailure DIAG_DEVICE_ID = DiagnosticFailure::DeviceId;
    inline constexpr DiagnosticFailure DIAG_RESET_WRITE = DiagnosticFailure::ResetWrite;
    inline constexpr DiagnosticFailure DIAG_OTP_TIMEOUT = DiagnosticFailure::OtpTimeout;
    inline constexpr DiagnosticFailure DIAG_ERRATA = DiagnosticFailure::Errata;
    inline constexpr DiagnosticFailure DIAG_OTP_UNPACK = DiagnosticFailure::OtpUnpack;
    inline constexpr DiagnosticFailure DIAG_PLL_CONFIG = DiagnosticFailure::PllConfig;
    inline constexpr DiagnosticFailure DIAG_ASP_CONFIG = DiagnosticFailure::AspConfig;
    inline constexpr DiagnosticFailure DIAG_GPIO_CONFIG = DiagnosticFailure::GpioConfig;
    inline constexpr DiagnosticFailure DIAG_PLATFORM_CONFIG = DiagnosticFailure::PlatformConfig;
    inline constexpr DiagnosticFailure DIAG_FIRMWARE_MISSING = DiagnosticFailure::FirmwareMissing;
    inline constexpr DiagnosticFailure DIAG_FIRMWARE_PARSE = DiagnosticFailure::FirmwareParse;
    inline constexpr DiagnosticFailure DIAG_FIRMWARE_UPLOAD = DiagnosticFailure::FirmwareUpload;
    inline constexpr DiagnosticFailure DIAG_COEFFICIENT_PARSE = DiagnosticFailure::CoefficientParse;
    inline constexpr DiagnosticFailure DIAG_COEFFICIENT_UPLOAD = DiagnosticFailure::CoefficientUpload;
    inline constexpr DiagnosticFailure DIAG_DSP_BOOT = DiagnosticFailure::DspBoot;
    inline constexpr DiagnosticFailure DIAG_DSP_MAILBOX = DiagnosticFailure::DspMailbox;
    inline constexpr DiagnosticFailure DIAG_IDLE_INVARIANT = DiagnosticFailure::IdleInvariant;
    inline constexpr DiagnosticFailure DIAG_HDA_CONTROLLER = DiagnosticFailure::HdaController;
    inline constexpr DiagnosticFailure DIAG_HDA_STREAM_FORMAT = DiagnosticFailure::HdaStreamFormat;
    inline constexpr DiagnosticFailure DIAG_PLL_UNLOCKED = DiagnosticFailure::PllUnlocked;
    inline constexpr DiagnosticFailure DIAG_POWER_UP_TIMEOUT = DiagnosticFailure::PowerUpTimeout;
    inline constexpr DiagnosticFailure DIAG_PLAYBACK_INVARIANT = DiagnosticFailure::PlaybackInvariant;
    inline constexpr DiagnosticFailure DIAG_POWER_DOWN_TIMEOUT = DiagnosticFailure::PowerDownTimeout;
    inline constexpr DiagnosticFailure DIAG_IDLE_ROLLBACK = DiagnosticFailure::IdleRollback;
    inline constexpr DiagnosticFailure DIAG_OTP_BOOT_ERROR = DiagnosticFailure::OtpBootError;
    inline constexpr DiagnosticFailure DIAG_AMP_PROTECTION = DiagnosticFailure::AmpProtection;
    inline constexpr DiagnosticFailure DIAG_CALIBRATION = DiagnosticFailure::Calibration;

    // Larger ACPI resource buffers are not copied into the IORegistry.
    inline constexpr uint32_t kMaximumPublishedResourceBytes = 64 * 1024;

    /* Diagnostic state of one amplifier
     *
     * The *first* fields keep the original fault. *latestFailure* and the fields
     * after it change with every later failure, including those of a cleanup or retry.
     */
    struct DiagnosticState {
        DriverStage stage{STAGE_NONE};
        DriverStage lastGoodStage{STAGE_NONE};
        DiagnosticFailure firstFailure{DIAG_OK};
        DriverStage firstStage{STAGE_NONE};
        uint32_t firstReg{0}, firstExpected{0}, firstActual{0};
        IOReturn firstIOReturn{kIOReturnSuccess};
        DiagnosticFailure latestFailure{DIAG_OK};
        uint32_t failureCount{0};
        uint32_t reg{0};
        uint32_t expected{0};
        uint32_t actual{0};
        IOReturn ioReturn{kIOReturnSuccess};
        DiagnosticFailure snapshotFailure{DIAG_OK};
    };

    /* Lifecycle status as last published, kept to publish only changes
     *
     * IOReturn codes are stored as raw 32-bit values. The initial *stage* matches no
     * real stage, so the first update always publishes.
     */
    struct RuntimeDiagnosticSnapshot {
        uint32_t stage{UINT32_MAX}, failureStage{0}, firstFailure{0}, latestFailure{0}, cleanup{0}, failures{0};
        /* Stores *next*
         *
         * @return *true* if it differs from the stored snapshot
         */
        bool update(const RuntimeDiagnosticSnapshot& next) {
            const bool changed = stage != next.stage || failureStage != next.failureStage || firstFailure != next.firstFailure ||
                                 latestFailure != next.latestFailure || cleanup != next.cleanup || failures != next.failures;
            *this = next;
            return changed;
        }
    };

    /* One register transfer in the trace buffer
     * @value Register value, or the length in bytes of a bulk transfer
     */
    struct TraceEntry {
        uint64_t timestamp;
        uint8_t amp;
        bool isWrite;
        bool isBulk;
        uint32_t reg;
        uint32_t value;
        IOReturn ret;
        TraceSource source;
    };

    struct TraceStats {
        uint32_t readSuccess;
        uint32_t readFail;
        uint32_t writeSuccess;
        uint32_t writeFail;
        uint32_t bulkSuccess;
        uint32_t bulkFail;
        uint32_t noackCount;
        uint32_t retries;
    };

}
