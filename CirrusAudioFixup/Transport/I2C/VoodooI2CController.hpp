// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "I2CController.hpp"
#include "VoodooI2CProvider.hpp"
namespace cirrus::transport {
    /* I2C controller access through a VoodooI2CDeviceNub */
    class VoodooI2CController final : public I2CController {
        // Longest write or read part of one transfer.
        static constexpr size_t kMaxMessageBytes = 252;

      public:
        explicit VoodooI2CController(IOService* provider) : mProvider(provider) {
#if defined(KERNEL)
            mTransferSymbol = OSSymbol::withCString(kVoodooI2CTransferKey);
#endif
        }
        VoodooI2CController(const VoodooI2CController&) = delete;
        VoodooI2CController& operator=(const VoodooI2CController&) = delete;
        ~VoodooI2CController() override {
#if defined(KERNEL)
            OSSafeReleaseNULL(mTransferSymbol);
#endif
        }
        size_t maxWriteBytes() const override { return kMaxMessageBytes; }
        size_t maxReadBytes() const override { return kMaxMessageBytes; }
        IOReturn transfer(const I2CEndpoint& ep, const uint8_t* tx, size_t nt, uint8_t* rx, size_t nr) override {
            if (!ep.valid() || !tx || !nt || nt > maxWriteBytes() || nr > maxReadBytes() || (nr && !rx)) {
                return kIOReturnBadArgument;
            }
            VoodooI2CProvider provider(mProvider, ep.address, ep.tenBit, mTransferSymbol);
            provider.transfer(tx, uint16_t(nt), rx, uint16_t(nr));
            return provider.lastReturn();
        }

      private:
        IOService* mProvider{nullptr};
        const OSSymbol* mTransferSymbol{nullptr};
    };
}
