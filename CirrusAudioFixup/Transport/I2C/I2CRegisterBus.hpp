// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Support/Delay.hpp"
#include "Transport/I2C/I2CController.hpp"
namespace cirrus::transport {
    /* Runs register transactions on one I2C device. The controller is borrowed. */
    class I2CRegisterBus final : public core::RegisterBus {
        static constexpr size_t kMaxSequenceFrames = 256;

      public:
        I2CRegisterBus(I2CController* controller, I2CEndpoint endpoint) : mController(controller), mEndpoint(endpoint) {}
        ~I2CRegisterBus() override = default;
        size_t maxPayloadBytes(size_t header, bool read) const override {
            if (!mController || !mEndpoint.valid()) {
                return 0;
            }
            size_t limit = mController->maxWriteBytes();
            if (limit < header) {
                return 0;
            }
            return read ? mController->maxReadBytes() : limit - header;
        }
        IOReturn command(const uint8_t* tx, size_t nt, uint8_t* rx, size_t nr) override {
            if (!mEndpoint.valid()) {
                return kIOReturnBadArgument;
            }
            if (!mController) {
                return kIOReturnNotReady;
            }
            if (!tx || !nt || (nr && !rx) || nt > mController->maxWriteBytes() || nr > mController->maxReadBytes()) {
                return kIOReturnBadArgument;
            }
            return mController->transfer(mEndpoint, tx, nt, rx, nr);
        }
        IOReturn writeSequence(const uint8_t* frames, size_t frameBytes, size_t count, uint32_t delayUs) override {
            if (!mEndpoint.valid()) {
                return kIOReturnBadArgument;
            }
            if (!mController) {
                return kIOReturnNotReady;
            }
            if (!frames || !frameBytes || !count || frameBytes > mController->maxWriteBytes() || count > kMaxSequenceFrames ||
                uint64_t(count) * delayUs > core::kMaxSequenceDelayUs) {
                return kIOReturnBadArgument;
            }
            IOReturn result = kIOReturnSuccess;
            for (size_t i = 0; i < count; ++i) {
                const IOReturn transferResult = mController->transfer(mEndpoint, frames + i * frameBytes, frameBytes, nullptr, 0);
                if (result == kIOReturnSuccess) {
                    result = transferResult;
                }
                support::delayUs(delayUs);
            }
            return result;
        }

      private:
        I2CController* mController;
        I2CEndpoint mEndpoint;
    };
}
