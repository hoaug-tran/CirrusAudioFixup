// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2020 Advanced Micro Devices, Inc.
//
// AMD SPI controller with ACPI ID AMDI0061, AMDI0062 or AMDI0063, see spi-amd.c in Linux at 7be4bc52fd9e.
#pragma once
#include "Transport/SPI/SPIController.hpp"
namespace cirrus::transport::amd {
    /* Register and time access of the engine. Offsets are in bytes. */
    class RegisterWindow {
      public:
        virtual ~RegisterWindow() = default;
        virtual uint8_t read8(uint32_t offset) = 0;
        virtual void write8(uint32_t offset, uint8_t value) = 0;
        virtual uint32_t read32(uint32_t offset) = 0;
        virtual void write32(uint32_t offset, uint32_t value) = 0;
        virtual uint64_t nowUs() = 0;
        virtual void delayUs(uint32_t delay) = 0;
    };
    // V1 is AMDI0061. V2 is AMDI0062 and AMDI0063, whose DMA engine for flash memory is not used.
    enum class AMDSPIRevision { V1, V2 };
    /* Runs half-duplex transfers through the command FIFO
     *
     * The controller sends up to *kFIFOBytes* bytes and then receives into the same
     * FIFO. The caller serializes all calls, including power transitions.
     */
    class AMDSPIEngine final : public SPIController {
        // Registers.
        static constexpr uint32_t kControl = 0x00;
        static constexpr uint32_t kChipSelect = 0x1d;
        static constexpr uint32_t kEnable = 0x20;
        static constexpr uint32_t kOpcode = 0x45;
        static constexpr uint32_t kTrigger = 0x47;
        static constexpr uint32_t kTxCount = 0x48;
        static constexpr uint32_t kRxCount = 0x4b;
        static constexpr uint32_t kStatus = 0x4c;
        static constexpr uint32_t kSpeed = 0x6c;
        static constexpr uint32_t kFIFO = 0x80;

        // kControl bits. V2 has its own opcode, trigger and status registers.
        static constexpr uint32_t kOpcodeMask = 0xff;
        static constexpr uint32_t kExecute = 1U << 16;
        static constexpr uint32_t kFIFOClear = 1U << 20;
        static constexpr uint32_t kBusy = 1U << 31;
        static constexpr uint8_t kTriggerExecute = 1U << 7;
        static constexpr uint8_t kChipSelectMask = 3;
        // kEnable and kSpeed fields.
        static constexpr uint32_t kSPI100Enable = 1U << 0;
        static constexpr uint32_t kSpeedSelectorShift = 20;
        static constexpr uint32_t kSpeedSelectorMask = 0xfU << kSpeedSelectorShift;
        static constexpr uint32_t kSpeedDividerShift = 8;
        static constexpr uint32_t kSpeedDividerMask = 0x3fU << kSpeedDividerShift;

        // A powered-down or missing controller reads as all ones.
        static constexpr uint32_t kUnavailable = 0xffffffff;
        static constexpr uint32_t kPollIntervalUs = 20;
        static constexpr uint32_t kCommandTimeoutUs = 2000000;

        /* Supported clock
         * @hz Clock in Hz
         * @selector Value of the selector field in kEnable
         * @divider Value of the divider field in kSpeed, *0* if it is not used
         */
        struct Rate {
            uint32_t hz, selector, divider;
        };
        // Ordered from fastest to slowest.
        static constexpr uint32_t kSPI100Hz = 100000000;
        static constexpr Rate kRates[] = {{kSPI100Hz, 4, 0}, {66660000, 0, 0},   {50000000, 7, 4},   {33330000, 1, 0}, {22220000, 2, 0},
                                          {16660000, 3, 0},  {4000000, 7, 0x32}, {3170000, 7, 0x3f}, {800000, 5, 0}};

      public:
        static constexpr uint32_t kMinimumWindowBytes = 0xc8;
        static constexpr size_t kFIFOBytes = 64;

        explicit AMDSPIEngine(RegisterWindow& window) : mWindow(window) {}
        ~AMDSPIEngine() override = default;
        /* Saves the controller registers
         *
         * @return *kIOReturnSuccess* on success, *kIOReturnBusy* during a transfer, *kIOReturnNoDevice* without power
         */
        IOReturn initialize(AMDSPIRevision revision) {
            if (mInitialized) {
                return kIOReturnBusy;
            }
            if (revision != AMDSPIRevision::V1 && revision != AMDSPIRevision::V2) {
                return kIOReturnUnsupported;
            }
            mRevision = revision;
            uint32_t status = mWindow.read32(statusOffset());
            if (status == kUnavailable) {
                return kIOReturnNoDevice;
            }
            if (status & kBusy) {
                return kIOReturnBusy;
            }
            mSavedEnable = mWindow.read32(kEnable);
            mSavedSpeed = mWindow.read32(kSpeed);
            mSavedCS = mWindow.read8(kChipSelect);
            mInitialized = mOnline = true;
            return kIOReturnSuccess;
        }
        size_t maxTransferBytes() const override { return kFIFOBytes; }
        /* @return Clock of the last transfer in Hz */
        uint32_t actualClockHz() const { return mActualClockHz; }
        /* Not supported. The controller cannot send and receive at the same time. */
        IOReturn exchange(const SPIEndpoint&, const uint8_t*, uint8_t*, size_t) override { return kIOReturnUnsupported; }
        /* See *SPIController::command*
         *
         * Uses the fastest clock that is not above the clock of the device. A timeout
         * leaves the controller offline until *resume*.
         */
        IOReturn command(const SPIEndpoint& ep, const uint8_t* tx, size_t txLength, uint8_t* rx, size_t rxLength) override {
            if (!mInitialized || !mOnline) {
                return kIOReturnNotReady;
            }
            if (!tx || !txLength || txLength > kFIFOBytes || rxLength > kFIFOBytes - txLength || (rxLength && !rx) ||
                ep.chipSelect > kChipSelectMask || !ep.clockHz) {
                return kIOReturnBadArgument;
            }
            if (ep.mode != 0) {
                return kIOReturnUnsupported;
            }
            uint32_t status = mWindow.read32(statusOffset());
            if (status == kUnavailable) {
                mOnline = false;
                return kIOReturnNoDevice;
            }
            if (status & kBusy) {
                return kIOReturnBusy;
            }
            const Rate* rate = nullptr;
            for (const auto& candidate : kRates) {
                if (candidate.hz <= ep.clockHz) {
                    rate = &candidate;
                    break;
                }
            }
            if (!rate) {
                return kIOReturnUnsupported;
            }
            mActualClockHz = rate->hz;
            mTouched = true;
            uint32_t enable = mWindow.read32(kEnable);
            mWindow.write32(kEnable, (enable & ~(kSpeedSelectorMask | kSPI100Enable)) | (rate->selector << kSpeedSelectorShift) |
                                         (rate->hz == kSPI100Hz ? kSPI100Enable : 0));
            if (rate->divider) {
                mWindow.write32(kSpeed, (mWindow.read32(kSpeed) & ~kSpeedDividerMask) | (rate->divider << kSpeedDividerShift));
            }
            mWindow.write8(kChipSelect, uint8_t((mWindow.read8(kChipSelect) & ~kChipSelectMask) | ep.chipSelect));
            mWindow.write32(kControl, mWindow.read32(kControl) | kFIFOClear);
            // The first byte goes to the opcode field, the others to the FIFO.
            for (size_t i = 1; i < txLength; ++i) {
                mWindow.write8(uint32_t(kFIFO + i - 1), tx[i]);
            }
            if (mRevision == AMDSPIRevision::V1) {
                mWindow.write32(kControl, (mWindow.read32(kControl) & ~kOpcodeMask) | tx[0]);
            } else {
                mWindow.write8(kOpcode, tx[0]);
            }
            mWindow.write8(kTxCount, uint8_t(txLength - 1));
            mWindow.write8(kRxCount, uint8_t(rxLength));
            uint64_t start = mWindow.nowUs();
            // Also limits the number of polls, in case the time source stops.
            uint32_t pollsRemaining = kCommandTimeoutUs / kPollIntervalUs + 1;
            if (mRevision == AMDSPIRevision::V1) {
                mWindow.write32(kControl, mWindow.read32(kControl) | kExecute);
            } else {
                mWindow.write8(kTrigger, uint8_t(mWindow.read8(kTrigger) | kTriggerExecute));
            }
            while (true) {
                status = mWindow.read32(statusOffset());
                if (status == kUnavailable) {
                    mOnline = false;
                    return kIOReturnNoDevice;
                }
                if (!(status & kBusy)) {
                    break;
                }
                if (!--pollsRemaining || mWindow.nowUs() - start >= kCommandTimeoutUs) {
                    // The command still runs and holds the chip select, so no other transfer may start.
                    mOnline = false;
                    return kIOReturnTimeout;
                }
                mWindow.delayUs(kPollIntervalUs);
            }
            for (size_t i = 0; i < rxLength; ++i) {
                rx[i] = mWindow.read8(uint32_t(kFIFO + txLength - 1 + i));
            }
            return kIOReturnSuccess;
        }
        void suspend() { mOnline = false; }
        IOReturn resume() {
            if (!mInitialized) {
                return kIOReturnNotReady;
            }
            uint32_t s = mWindow.read32(statusOffset());
            if (s == kUnavailable) {
                return kIOReturnNoDevice;
            }
            if (s & kBusy) {
                return kIOReturnBusy;
            }
            mOnline = true;
            return kIOReturnSuccess;
        }
        /* Forgets the saved registers without writing them back */
        void abandon() { mInitialized = mOnline = mTouched = false; }
        /* Writes the saved registers back. Must run while the controller is powered. */
        void shutdown() {
            if (mInitialized && mOnline && mTouched) {
                uint32_t s = mWindow.read32(statusOffset());
                if (s != kUnavailable && !(s & kBusy)) {
                    mWindow.write32(kEnable, mSavedEnable);
                    mWindow.write32(kSpeed, mSavedSpeed);
                    mWindow.write8(kChipSelect, mSavedCS);
                }
            }
            abandon();
        }

      private:
        uint32_t statusOffset() const { return mRevision == AMDSPIRevision::V1 ? kControl : kStatus; }
        RegisterWindow& mWindow;
        AMDSPIRevision mRevision{AMDSPIRevision::V1};
        bool mInitialized{false}, mOnline{false}, mTouched{false};
        uint32_t mSavedEnable{0}, mSavedSpeed{0}, mActualClockHz{0};
        uint8_t mSavedCS{0};
    };
}
