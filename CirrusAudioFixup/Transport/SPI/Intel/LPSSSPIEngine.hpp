// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2003 Russell King
// Copyright (C) 2005 Stephen Street / StreetFire Sound Labs
// Copyright (C) 2013-2021 Intel Corporation
//
// Intel LPSS SPI controller, see intel-lpss.c, spi-pxa2xx.c and pxa2xx_ssp.h in Linux v6.12.
#pragma once

#include "LPSSSPIProfiles.hpp"
#include "Transport/SPI/SPIController.hpp"

namespace cirrus::transport::intel {

    /* Register and time access of the engine
     *
     * Offsets are in bytes. *stage* reports the progress for diagnostics.
     */
    class RegisterWindow {
      public:
        virtual ~RegisterWindow() = default;
        virtual uint32_t read32(uint32_t offset) = 0;
        virtual void write32(uint32_t offset, uint32_t value) = 0;
        virtual uint64_t nowUs() = 0;
        virtual void delayUs(uint32_t delay) = 0;
        virtual void stage(const char*, IOReturn = kIOReturnSuccess) {}
    };

    /* Runs SPI transfers by polling, without interrupts or DMA
     *
     * The caller owns the controller and serializes all calls, including power
     * transitions.
     */
    class LPSSSPIEngine {
      public:
        static constexpr size_t kMaxFrameBytes = 4096;
        static constexpr uint32_t kMinimumWindowBytes = 0x300;
        // Number of native chip selects that can have their own first frame record.
        static constexpr uint32_t kMaxNativeSelects = 4;

        // SSP registers.
        static constexpr uint32_t kControl0 = 0x00;
        static constexpr uint32_t kControl1 = 0x04;
        static constexpr uint32_t kStatus = 0x08;
        static constexpr uint32_t kData = 0x10;
        static constexpr uint32_t kTimeout = 0x28;
        static constexpr uint32_t kProtocol = 0x2c;
        // LPSS private registers.
        static constexpr uint32_t kClock = 0x200;
        static constexpr uint32_t kReset = 0x204;
        static constexpr uint32_t kChipSelect = 0x224;
        static constexpr uint32_t kClockGate = 0x238;
        static constexpr uint32_t kCapabilities = 0x2fc;

        // kControl0 bits.
        static constexpr uint32_t kDataSize8 = 7;
        static constexpr uint32_t kEnabled = 1U << 7;
        static constexpr uint32_t kDividerShift = 8;
        static constexpr uint32_t kMaxDivider = 4096;
        // kControl1 bits.
        static constexpr uint32_t kClockPolarity = 1U << 3;
        static constexpr uint32_t kClockPhase = 1U << 4;
        // kStatus bits. Writing 1 clears the error bits.
        static constexpr uint32_t kTxReady = 1U << 2;
        static constexpr uint32_t kRxReady = 1U << 3;
        static constexpr uint32_t kBusy = 1U << 4;
        static constexpr uint32_t kOverrun = 1U << 7;
        static constexpr uint32_t kTimeoutStatus = 1U << 19;
        static constexpr uint32_t kBitError = 1U << 23;
        static constexpr uint32_t kErrorStatus = kOverrun | kTimeoutStatus | kBitError;
        // kClock bits. The output is rootClockHz * numerator / denominator.
        static constexpr uint32_t kClockEnable = 1U << 0;
        static constexpr uint32_t kClockNumeratorShift = 1;
        static constexpr uint32_t kClockDenominatorShift = 16;
        static constexpr uint32_t kClockFractionMask = 0x7fff;
        static constexpr uint32_t kClockRatioBits = 0x7ffffffe;
        static constexpr uint32_t kClockUpdate = 1U << 31;
        // kReset bits. A set bit takes the block out of reset.
        static constexpr uint32_t kFunctionReleased = 3;
        static constexpr uint32_t kDMAReleased = 1U << 2;
        // kChipSelect bits.
        static constexpr uint32_t kSelectSoftware = 1U << 0;
        static constexpr uint32_t kSelectHigh = 1U << 1;
        static constexpr uint32_t kSelectInactive = kSelectSoftware | kSelectHigh;
        static constexpr uint32_t kSelectOutputShift = 8;
        // kClockGate bits.
        static constexpr uint32_t kClockForcedOn = 3;
        // kCapabilities fields. The default describes an SPI controller with one chip select.
        static constexpr uint32_t kTypeShift = 4;
        static constexpr uint32_t kTypeSPI = 2;
        static constexpr uint32_t kSelectsShift = 9;
        static constexpr uint32_t kDefaultCapabilities = (1U << kSelectsShift) | (kTypeSPI << kTypeShift);

        // A powered-down or missing controller reads as all ones.
        static constexpr uint32_t kUnavailable = 0xffffffff;

        // Bytes in flight, below the FIFO depth of every supported controller.
        static constexpr size_t kMaxOutstandingBytes = 8;
        static constexpr unsigned kMaxDrainReads = 256;
        // Longest time a frame may take on the wire, and the time allowed on top of it.
        static constexpr uint64_t kMaxWireUs = 200000;
        static constexpr uint64_t kTransferMarginUs = 10000;
        static constexpr uint64_t kMicrosecondsPerSecond = 1000000;
        static constexpr uint64_t kSelectSettleClocks = 2;

        /* Record of one transfer, published for diagnostics
         * @externalCS *true* if an *SPIChipSelect* was used
         * @configured *true* once the frame settings were read back
         * @sequence Number of the transfer, starting at *1*
         * @requestedHz Highest clock allowed for the device
         * @actualHz Clock calculated from the dividers
         * @length Number of bytes requested
         * @tx First bytes sent
         * @rx First bytes received
         * @phase Step that was reached
         * @result Result returned to the caller
         * @primaryResult Result before the cleanup
         * @cleanupResult First error of the cleanup
         *
         * The register fields hold the values used for this transfer. A cleanup step
         * with *kIOReturnNotReady* was not reached.
         */
        struct TransactionEvidence {
            bool valid{false}, externalCS{false}, configured{false};
            uint64_t sequence{0};
            uint32_t chipSelect{0}, requestedHz{0}, actualHz{0}, mode{0};
            size_t length{0}, sent{0}, received{0};
            uint8_t tx[32]{}, rx[32]{};
            uint32_t clock{0}, reset{0}, gate{0}, status{0};
            uint32_t control0{0}, control1{0}, timeout{0}, protocol{0};
            uint32_t csInactive{0}, csActive{0}, csFinal{0};
            const char* phase{"PREFLIGHT"};
            IOReturn result{kIOReturnNotReady};
            IOReturn primaryResult{kIOReturnNotReady};
            IOReturn cleanupResult{kIOReturnSuccess};
            bool cleanupAttempted{false};
            IOReturn cleanupController{kIOReturnNotReady};
            IOReturn cleanupNativeCS{kIOReturnNotReady};
            IOReturn cleanupExternalCS{kIOReturnNotReady};
            IOReturn cleanupDrain{kIOReturnNotReady};
        };
        const TransactionEvidence& lastTransaction() const { return mTransaction; }
        const TransactionEvidence& firstFailure() const { return mFirstFailure; }
        /* @return First transfer on a native chip select, *nullptr* if there was none or *cs* is out of range */
        const TransactionEvidence* firstTransaction(uint32_t cs) const {
            return cs < kMaxNativeSelects && mFirstTransactions[cs].valid ? &mFirstTransactions[cs] : nullptr;
        }

        explicit LPSSSPIEngine(RegisterWindow& window) : mWindow(window) {}

        // Register values found by *initialize*.
        uint32_t initialCapabilities() const { return mInitialCapabilities; }
        uint32_t initialStatus() const { return mInitialStatus; }
        uint32_t initialClock() const { return mSavedClock; }
        uint32_t preparedClock() const { return mPreparedClock; }
        uint32_t initialClockGate() const { return mSavedGate; }

        /* Releases the controller from reset, enables its clock and saves its registers
         * @profile Profile of the PCI device
         *
         * The PCI function must be in D0 with memory access enabled.
         *
         * @return *kIOReturnSuccess* on success, an error code otherwise. The registers are restored after a failure.
         */
        IOReturn initialize(const LPSSSPIProfile& profile = kCannonLake100MHzProfile) {
            if (mInitialized) {
                return kIOReturnBusy;
            }
            mInitialCapabilities = mInitialStatus = 0;
            mPreparedClock = 0;
            mProfile = profile;
            if (!mProfile.rootClockHz) {
                return kIOReturnBadArgument;
            }
            mWindow.stage("PRIVATE_STATE_BEGIN");
            uint32_t caps = mProfile.capabilities ? mWindow.read32(kCapabilities) : kDefaultCapabilities;
            mInitialCapabilities = caps;
            if (caps == kUnavailable || controllerType(caps) != kTypeSPI) {
                mWindow.stage("PRIVATE_STATE_END", kIOReturnUnsupported);
                return kIOReturnUnsupported;
            }
            uint32_t selectMask = nativeSelects(caps);
            // The enabled chip selects must be consecutive, starting at 0.
            if (!selectMask || (selectMask & (selectMask + 1))) {
                mWindow.stage("PRIVATE_STATE_END", kIOReturnUnsupported);
                return kIOReturnUnsupported;
            }
            mSelectCount = 0;
            for (uint32_t bits = selectMask; bits; bits >>= 1) {
                ++mSelectCount;
            }
            // The SSP registers can be read only after the reset is released and the clock runs.
            mSavedSelect = mWindow.read32(kChipSelect);
            mSavedClock = mWindow.read32(kClock);
            mSavedGate = mWindow.read32(kClockGate);
            mSavedReset = mWindow.read32(kReset);
            if (mSavedSelect == kUnavailable || mSavedClock == kUnavailable || mSavedGate == kUnavailable || mSavedReset == kUnavailable) {
                mWindow.stage("PRIVATE_STATE_END", kIOReturnNoDevice);
                return kIOReturnNoDevice;
            }
            mWindow.stage("PRIVATE_STATE_END");
            mWindow.stage("FUNCTION_PREPARE_BEGIN");
            const auto prepared = prepareHardware();
            mWindow.stage("FUNCTION_PREPARE_END", prepared);
            if (prepared != kIOReturnSuccess) {
                restorePrerequisites();
                return prepared;
            }
            mWindow.stage("SSP_CONTEXT_BEGIN");
            const uint32_t status = mWindow.read32(kStatus);
            mInitialStatus = status;
            if (status == kUnavailable || (status & kBusy)) {
                mWindow.stage("SSP_CONTEXT_END", status == kUnavailable ? kIOReturnNoDevice : kIOReturnBusy);
                restorePrerequisites();
                return status == kUnavailable ? kIOReturnNoDevice : kIOReturnBusy;
            }
            mSavedControl0 = mWindow.read32(kControl0);
            mSavedControl1 = mWindow.read32(kControl1);
            mSavedTimeout = mWindow.read32(kTimeout);
            mSavedProtocol = mWindow.read32(kProtocol);
            if (mSavedControl0 == kUnavailable || mSavedControl1 == kUnavailable || mSavedTimeout == kUnavailable ||
                mSavedProtocol == kUnavailable) {
                mWindow.stage("SSP_CONTEXT_END", kIOReturnNoDevice);
                restorePrerequisites();
                return kIOReturnNoDevice;
            }
            mWindow.stage("SSP_CONTEXT_END");
            mInitialized = true;
            mOnline = true;
            return kIOReturnSuccess;
        }

        /* @return Clock of the last transfer in Hz */
        uint32_t actualClockHz() const { return mActualClockHz; }
        bool online() const { return mInitialized && mOnline; }
        bool accessible() { return online() && hardwareReady(); }

        /* Stops the controller. Must run while the PCI function is still in D0. */
        void suspend() {
            if (online() && mTouched && hardwareReady()) {
                quiesce();
            }
            mOnline = false;
        }

        /* Rejects transfers without touching the registers, for a controller that lost power */
        void markOffline() { mOnline = false; }
        /* Forgets the saved registers without writing them back */
        void abandon() {
            mInitialized = mOnline = mTouched = false;
            mClockChanged = mResetChanged = false;
            mSelectCount = 0;
        }

        /* Restores the registers after the PCI function returned to D0
         *
         * @return *kIOReturnSuccess* on success, an error code otherwise
         */
        IOReturn resume() {
            if (!mInitialized) {
                return kIOReturnNotReady;
            }
            mOnline = false;
            uint32_t caps = mProfile.capabilities ? mWindow.read32(kCapabilities) : kDefaultCapabilities;
            if (caps == kUnavailable || controllerType(caps) != kTypeSPI || nativeSelects(caps) != ((1U << mSelectCount) - 1)) {
                return kIOReturnUnsupported;
            }
            mWindow.stage("RESUME_FUNCTION_PREPARE_BEGIN");
            const auto prepared = prepareHardware();
            mWindow.stage("RESUME_FUNCTION_PREPARE_END", prepared);
            if (prepared != kIOReturnSuccess) {
                return prepared;
            }
            mWindow.stage("RESUME_SSP_RESTORE_BEGIN");
            mWindow.write32(kChipSelect, mSavedSelect | kSelectInactive);
            mWindow.write32(kClockGate, mProfile.forceClockGate ? mSavedGate | kClockForcedOn : mSavedGate);
            mWindow.write32(kControl1, mSavedControl1);
            mWindow.write32(kTimeout, mSavedTimeout);
            mWindow.write32(kProtocol, mSavedProtocol);
            mWindow.write32(kControl0, mSavedControl0 & ~kEnabled);
            const auto drained = drainRx();
            if (drained != kIOReturnSuccess) {
                return drained;
            }
            mWindow.write32(kStatus, kErrorStatus);
            mWindow.write32(kClockGate, mSavedGate);
            mWindow.stage("RESUME_SSP_RESTORE_END");
            mOnline = true;
            return kIOReturnSuccess;
        }

        /* Writes the saved registers back
         *
         * Must run in D0. The SSP stays disabled even if it was enabled before, so that
         * no old transfer starts again.
         */
        void shutdown() {
            if (online() && mTouched && hardwareReady()) {
                quiesce();
                mWindow.write32(kControl1, mSavedControl1);
                mWindow.write32(kTimeout, mSavedTimeout);
                mWindow.write32(kProtocol, mSavedProtocol);
                mWindow.write32(kControl0, mSavedControl0 & ~kEnabled);
                mWindow.write32(kChipSelect, mSavedSelect | kSelectInactive);
                mWindow.write32(kClockGate, mSavedGate);
            }
            restorePrerequisites();
            mInitialized = mOnline = mTouched = false;
        }

        /* Sends and receives one frame, see *SPIController::exchange*
         * @external Chip select to use instead of the native one, may be *nullptr*
         *
         * A frame that needs more than *kMaxWireUs* is rejected.
         *
         * @return *kIOReturnSuccess* on success, an error code otherwise
         */
        IOReturn exchange(const SPIEndpoint& endpoint, const uint8_t* tx, uint8_t* rx, size_t length, SPIChipSelect* external = nullptr) {
            mTransaction = {};
            mTransaction.valid = true;
            mTransaction.sequence = ++mSequence;
            mTransaction.chipSelect = endpoint.chipSelect;
            mTransaction.requestedHz = endpoint.clockHz;
            mTransaction.mode = endpoint.mode;
            mTransaction.length = length;
            mTransaction.externalCS = external != nullptr;
            // Copy first, because rx may be the same buffer.
            if (tx && length <= kMaxFrameBytes) {
                for (size_t i = 0; i < length && i < sizeof(mTransaction.tx); ++i) {
                    mTransaction.tx[i] = tx[i];
                }
            }
            const auto result = exchangeImpl(endpoint, tx, rx, length, external);
            mTransaction.result = result;
            if (!mTransaction.cleanupAttempted) {
                mTransaction.primaryResult = result;
            }
            if (endpoint.chipSelect < kMaxNativeSelects && !mFirstTransactions[endpoint.chipSelect].valid) {
                mFirstTransactions[endpoint.chipSelect] = mTransaction;
            }
            if (result != kIOReturnSuccess && !mFirstFailure.valid) {
                mFirstFailure = mTransaction;
            }
            return result;
        }

      private:
        IOReturn exchangeImpl(const SPIEndpoint& endpoint, const uint8_t* tx, uint8_t* rx, size_t length, SPIChipSelect* external) {
            if (!online()) {
                return kIOReturnNotReady;
            }
            if (!tx || !length || length > kMaxFrameBytes || !endpoint.clockHz || endpoint.mode > 3 ||
                (!external && endpoint.chipSelect >= mSelectCount)) {
                return kIOReturnBadArgument;
            }
            // The SSP registers must not be read while the controller is in reset. Only resume can repair that.
            if (!hardwareReady()) {
                markOffline();
                return kIOReturnNotReady;
            }
            uint32_t status = mWindow.read32(kStatus);
            mTransaction.status = status;
            if (status == kUnavailable) {
                markOffline();
                return kIOReturnNoDevice;
            }
            if (status & kBusy) {
                return kIOReturnBusy;
            }

            // The firmware programs the fractional divider. All zeros mean that it is bypassed.
            uint32_t clock = mWindow.read32(kClock);
            mTransaction.clock = clock;
            mTransaction.reset = mWindow.read32(kReset);
            uint32_t numerator = (clock >> kClockNumeratorShift) & kClockFractionMask;
            uint32_t denominator = (clock >> kClockDenominatorShift) & kClockFractionMask;
            if (!numerator && !denominator) {
                numerator = denominator = 1;
            }
            if (!numerator || !denominator || numerator > denominator) {
                return kIOReturnUnsupported;
            }
            uint64_t clockNumerator = uint64_t(mProfile.rootClockHz) * numerator;
            uint64_t divisorDenominator = uint64_t(denominator) * endpoint.clockHz;
            uint64_t divisor = (clockNumerator + divisorDenominator - 1) / divisorDenominator;
            if (!divisor || divisor > kMaxDivider) {
                return kIOReturnUnsupported;
            }
            uint64_t actualDenominator = uint64_t(denominator) * divisor;
            mActualClockHz = static_cast<uint32_t>(clockNumerator / actualDenominator);
            mTransaction.actualHz = mActualClockHz;
            uint64_t bitCount = uint64_t(length) * 8;
            uint64_t wireUs = (bitCount * actualDenominator * kMicrosecondsPerSecond + clockNumerator - 1) / clockNumerator;
            if (wireUs > kMaxWireUs) {
                return kIOReturnUnsupported;
            }
            uint64_t budgetUs = wireUs * 2 + kTransferMarginUs;
            uint64_t started = mWindow.nowUs();
            // Also limits the number of polls, in case the time source stops. Iterations with progress do not wait.
            uint64_t pollsRemaining = budgetUs + uint64_t(length) * 2 + kMaxDrainReads;

            mTouched = true;
            uint32_t gate = mWindow.read32(kClockGate);
            mTransaction.gate = gate;
            mTransaction.phase = "CONFIGURE";
            if (mProfile.forceClockGate) {
                mWindow.write32(kClockGate, gate | kClockForcedOn);
            }
            mWindow.write32(kControl0, mWindow.read32(kControl0) & ~kEnabled);
            uint32_t inactive = (mWindow.read32(kChipSelect) & ~mProfile.selectMask) |
                                (external ? 0 : endpoint.chipSelect << kSelectOutputShift) | kSelectInactive;
            mWindow.write32(kChipSelect, inactive);
            mTransaction.csInactive = mWindow.read32(kChipSelect);
            // The new selection takes effect after kSelectSettleClocks input clock cycles.
            uint64_t selectDelay = (kSelectSettleClocks * kMicrosecondsPerSecond * denominator + clockNumerator - 1) / clockNumerator;
            mWindow.delayUs(static_cast<uint32_t>(selectDelay ? selectDelay : 1));
            const auto drained = drainRx(true);
            if (drained != kIOReturnSuccess) {
                return finish(drained, inactive, gate, nullptr, drained == kIOReturnNoDevice);
            }
            mWindow.write32(kStatus, kErrorStatus);
            // SPI master with 8-bit words, without interrupt or DMA requests.
            uint32_t cr0 = (static_cast<uint32_t>(divisor - 1) << kDividerShift) | kDataSize8;
            uint32_t cr1 = ((endpoint.mode & 2) ? kClockPolarity : 0) | ((endpoint.mode & 1) ? kClockPhase : 0);
            mWindow.write32(kControl1, cr1);
            mWindow.write32(kTimeout, 0);
            mWindow.write32(kProtocol, 0);
            mWindow.write32(kControl0, cr0 | kEnabled);
            mTransaction.control0 = mWindow.read32(kControl0);
            mTransaction.control1 = mWindow.read32(kControl1);
            mTransaction.timeout = mWindow.read32(kTimeout);
            mTransaction.protocol = mWindow.read32(kProtocol);
            mTransaction.configured = true;
            const uint32_t selectBits = mProfile.selectMask | kSelectInactive;
            const uint32_t active = external ? inactive : inactive & ~kSelectHigh;
            if (mTransaction.control0 != (cr0 | kEnabled) || mTransaction.control1 != cr1 || mTransaction.timeout != 0 ||
                mTransaction.protocol != 0 || (mTransaction.csInactive & selectBits) != (inactive & selectBits)) {
                return finish(kIOReturnIOError, inactive, gate);
            }
            mTransaction.phase = "ASSERT_CS";
            if (external) {
                const auto result = external->setActive(true);
                if (result != kIOReturnSuccess) {
                    return finish(result, inactive, gate, external);
                }
            } else {
                mWindow.write32(kChipSelect, active);
            }
            mTransaction.csActive = mWindow.read32(kChipSelect);
            if ((mTransaction.csActive & selectBits) != (active & selectBits)) {
                return finish(kIOReturnIOError, inactive, gate, external);
            }
            mTransaction.phase = "TRANSFER";

            size_t sent = 0, received = 0;
            while (received < length) {
                if (!pollsRemaining--) {
                    return finish(kIOReturnTimeout, inactive, gate, external);
                }
                size_t previousSent = sent, previousReceived = received;
                status = mWindow.read32(kStatus);
                mTransaction.status = status;
                if (status == kUnavailable) {
                    return finish(kIOReturnNoDevice, inactive, gate, external, true);
                }
                if (status & (kOverrun | kBitError)) {
                    return finish(kIOReturnIOError, inactive, gate, external);
                }
                // Every sent byte returns one, also when the caller does not want it.
                if (status & kRxReady) {
                    if (received == sent) {
                        return finish(kIOReturnIOError, inactive, gate, external);
                    }
                    uint8_t value = static_cast<uint8_t>(mWindow.read32(kData));
                    if (received < sizeof(mTransaction.rx)) {
                        mTransaction.rx[received] = value;
                    }
                    if (rx) {
                        rx[received] = value;
                    }
                    ++received;
                    mTransaction.received = received;
                }
                if (sent < length && sent - received < kMaxOutstandingBytes && (status & kTxReady)) {
                    mWindow.write32(kData, tx[sent++]);
                    mTransaction.sent = sent;
                }
                if (mWindow.nowUs() - started >= budgetUs) {
                    return finish(kIOReturnTimeout, inactive, gate, external);
                }
                if (sent == previousSent && received == previousReceived) {
                    mWindow.delayUs(1);
                }
            }
            mTransaction.phase = "WAIT_IDLE";
            do {
                if (!pollsRemaining--) {
                    return finish(kIOReturnTimeout, inactive, gate, external);
                }
                status = mWindow.read32(kStatus);
                mTransaction.status = status;
                if (status == kUnavailable) {
                    return finish(kIOReturnNoDevice, inactive, gate, external, true);
                }
                if (status & (kOverrun | kBitError)) {
                    return finish(kIOReturnIOError, inactive, gate, external);
                }
                if (!(status & kBusy)) {
                    break;
                }
                if (mWindow.nowUs() - started >= budgetUs) {
                    return finish(kIOReturnTimeout, inactive, gate, external);
                }
                mWindow.delayUs(1);
            } while (true);
            return finish(kIOReturnSuccess, inactive, gate, external);
        }

        static constexpr uint32_t controllerType(uint32_t capabilities) { return (capabilities >> kTypeShift) & 0xf; }
        static constexpr uint32_t nativeSelects(uint32_t capabilities) { return (capabilities >> kSelectsShift) & 0xf; }
        bool hardwareReady() {
            const uint32_t reset = mWindow.read32(kReset), clock = mWindow.read32(kClock);
            return reset != kUnavailable && clock != kUnavailable && (reset & kFunctionReleased) == kFunctionReleased &&
                   (clock & kClockEnable);
        }
        IOReturn prepareHardware() {
            const uint32_t reset = mWindow.read32(kReset), clock = mWindow.read32(kClock);
            if (reset == kUnavailable || clock == kUnavailable) {
                return kIOReturnNoDevice;
            }
            constexpr uint32_t released = kFunctionReleased | kDMAReleased;
            if ((reset & released) != released) {
                mResetChanged = true;
                mWindow.write32(kReset, reset | mSavedReset | released);
                if ((mWindow.read32(kReset) & kFunctionReleased) != kFunctionReleased) {
                    return kIOReturnNotReady;
                }
            }
            // Keep the ratio set by the firmware. It is lost if the controller was reset while suspended.
            uint32_t targetClock = clock;
            if ((mSavedClock & kClockRatioBits) && !(targetClock & kClockRatioBits)) {
                targetClock |= (mSavedClock & kClockRatioBits);
            }
            if ((targetClock & kClockRatioBits) != (clock & kClockRatioBits) ||
                (targetClock & (kClockEnable | kClockUpdate)) != (kClockEnable | kClockUpdate)) {
                mClockChanged = true;
                targetClock |= kClockEnable | kClockUpdate;
                mWindow.write32(kClock, targetClock);
            }
            mPreparedClock = mWindow.read32(kClock);
            if (mPreparedClock == kUnavailable || !(mPreparedClock & kClockEnable) ||
                (mPreparedClock & kClockRatioBits) != (targetClock & kClockRatioBits)) {
                return kIOReturnNotReady;
            }
            return hardwareReady() ? kIOReturnSuccess : kIOReturnNotReady;
        }
        void restorePrerequisites() {
            if ((mClockChanged || mResetChanged) && mWindow.read32(kClock) != kUnavailable && mWindow.read32(kReset) != kUnavailable) {
                if (mClockChanged) {
                    mWindow.write32(kClock, mSavedClock);
                }
                if (mResetChanged) {
                    mWindow.write32(kReset, mSavedReset);
                }
            }
            mClockChanged = mResetChanged = false;
        }
        IOReturn drainRx(bool captureStatus = false) {
            for (unsigned i = 0; i < kMaxDrainReads; ++i) {
                uint32_t status = mWindow.read32(kStatus);
                if (captureStatus) {
                    mTransaction.status = status;
                }
                if (status == kUnavailable) {
                    return kIOReturnNoDevice;
                }
                if (!(status & kRxReady)) {
                    return kIOReturnSuccess;
                }
                (void)mWindow.read32(kData);
            }
            return kIOReturnIOError;
        }

        /* Ends a transfer: stops the clock, releases the chip select and empties the FIFO
         * @result Result of the transfer
         * @inactive Value that releases the native chip select
         * @gate Clock gate value to restore
         * @controllerGone *true* to skip all register access
         *
         * @return *result*, or the first cleanup error if the transfer itself succeeded
         */
        IOReturn finish(IOReturn result, uint32_t inactive, uint32_t gate, SPIChipSelect* external = nullptr, bool controllerGone = false) {
            mTransaction.primaryResult = result;
            mTransaction.cleanupAttempted = true;
            const auto recordCleanup = [&](IOReturn step) {
                if (step != kIOReturnSuccess && mTransaction.cleanupResult == kIOReturnSuccess) {
                    mTransaction.cleanupResult = step;
                }
            };
            const auto releaseExternal = [&]() {
                if (external) {
                    mTransaction.cleanupExternalCS = external->setActive(false);
                    recordCleanup(mTransaction.cleanupExternalCS);
                    if (mTransaction.cleanupExternalCS != kIOReturnSuccess) {
                        mOnline = false;
                    }
                }
            };
            uint32_t control = controllerGone ? kUnavailable : mWindow.read32(kControl0);
            mTransaction.cleanupController = control == kUnavailable ? kIOReturnNoDevice : kIOReturnSuccess;
            recordCleanup(mTransaction.cleanupController);
            if (controllerGone || control == kUnavailable) {
                mOnline = false;
                releaseExternal();
                return result == kIOReturnSuccess ? mTransaction.cleanupResult : result;
            }
            // Stop the clock before releasing the chip select. The clock gate is still forced on.
            mWindow.write32(kControl0, control & ~kEnabled);
            mWindow.write32(kChipSelect, inactive);
            mTransaction.csFinal = mWindow.read32(kChipSelect);
            const uint32_t csMask = mProfile.selectMask | kSelectInactive;
            mTransaction.cleanupNativeCS =
                mTransaction.csFinal == kUnavailable
                    ? kIOReturnNoDevice
                    : ((mTransaction.csFinal & csMask) == (inactive & csMask) ? kIOReturnSuccess : kIOReturnIOError);
            recordCleanup(mTransaction.cleanupNativeCS);
            if (mTransaction.cleanupNativeCS != kIOReturnSuccess) {
                mOnline = false;
            }
            releaseExternal();
            if (mTransaction.cleanupNativeCS == kIOReturnNoDevice) {
                return result == kIOReturnSuccess ? mTransaction.cleanupResult : result;
            }
            const auto drained = drainRx();
            mTransaction.cleanupDrain = drained;
            recordCleanup(drained);
            if (drained == kIOReturnNoDevice) {
                mOnline = false;
                return result == kIOReturnSuccess ? mTransaction.cleanupResult : result;
            }
            mWindow.write32(kStatus, kErrorStatus);
            mWindow.write32(kClockGate, gate);
            return result == kIOReturnSuccess ? mTransaction.cleanupResult : result;
        }

        void quiesce() {
            uint32_t gate = mWindow.read32(kClockGate);
            if (mProfile.forceClockGate) {
                mWindow.write32(kClockGate, gate | kClockForcedOn);
            }
            mWindow.write32(kControl0, mWindow.read32(kControl0) & ~kEnabled);
            mWindow.write32(kChipSelect, mWindow.read32(kChipSelect) | kSelectInactive);
            (void)mWindow.read32(kChipSelect);
            (void)drainRx();
            mWindow.write32(kClockGate, gate);
        }

        uint32_t mInitialCapabilities{0}, mInitialStatus{0};
        LPSSSPIProfile mProfile{kCannonLake100MHzProfile};
        RegisterWindow& mWindow;
        bool mInitialized{false}, mOnline{false}, mTouched{false};
        bool mClockChanged{false}, mResetChanged{false};
        uint32_t mSelectCount{0}, mActualClockHz{0};
        uint32_t mSavedControl0{0}, mSavedControl1{0}, mSavedSelect{0};
        uint32_t mSavedClock{0}, mSavedGate{0}, mSavedReset{0};
        uint32_t mPreparedClock{0};
        uint32_t mSavedTimeout{0}, mSavedProtocol{0};
        uint64_t mSequence{0};
        TransactionEvidence mTransaction{}, mFirstFailure{}, mFirstTransactions[kMaxNativeSelects]{};
    };

}
