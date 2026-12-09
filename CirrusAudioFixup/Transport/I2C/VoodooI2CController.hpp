// Adapt the VoodooI2CDeviceNub transfer ABI to a generic I2CController.
// No native Intel/AMD I2C register layout is assumed.
#pragma once
#include "I2CController.hpp"
#include "VoodooI2CProvider.hpp"
namespace cirrus::transport {
    class VoodooI2CController final : public I2CController {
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
        size_t maxWriteBytes() const override { return 252; }
        size_t maxReadBytes() const override { return 252; }
        IOReturn transfer(const I2CEndpoint& ep, const uint8_t* tx, size_t nt, uint8_t* rx, size_t nr) override {
            const uint16_t maxAddress = ep.tenBit ? 0x3FF : 0x7F;
            if (ep.address > maxAddress || !tx || !nt || nt > maxWriteBytes() || nr > maxReadBytes() || (nr && !rx)) {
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
