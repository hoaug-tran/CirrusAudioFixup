// VoodooI2C addressed-transfer provider ABI. This adapter dispatches a combined
// transaction; register width, endian and silicon rules belong to RegisterMap.
#pragma once
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <stddef.h>

#ifndef kVoodooI2CTransferKey
#define kVoodooI2CTransferKey "VoodooI2CTransfer"
#endif

#ifndef kVoodooI2CTransfer10Bit
#define kVoodooI2CTransfer10Bit 0x0001
#endif

struct VoodooI2CTransferRequest {
    // Layout must match VoodooI2CDeviceNub::callPlatformFunction.
    // Buffers are borrowed for the synchronous call and must remain valid.
    const uint8_t* writeBuffer;
    uint8_t* readBuffer;
    uint16_t writeLength;
    uint16_t readLength;
    uint16_t address;
    uint16_t flags;
};

// Request layout shared with VoodooI2CDeviceNub; see docs/hardware/i2c_provider.md.
// Never pack or reorder this ABI.
#if defined(__LP64__) && __LP64__
static_assert(sizeof(VoodooI2CTransferRequest) == 24 && alignof(VoodooI2CTransferRequest) == 8, "VoodooI2C transfer request ABI");
static_assert(offsetof(VoodooI2CTransferRequest, writeBuffer) == 0 && offsetof(VoodooI2CTransferRequest, readBuffer) == 8 &&
                  offsetof(VoodooI2CTransferRequest, writeLength) == 16 && offsetof(VoodooI2CTransferRequest, readLength) == 18 &&
                  offsetof(VoodooI2CTransferRequest, address) == 20 && offsetof(VoodooI2CTransferRequest, flags) == 22,
              "VoodooI2C transfer request field offsets");
#endif

namespace cirrus::transport {
    class VoodooI2CProvider final {
      public:
        VoodooI2CProvider(IOService* provider, uint16_t targetAddress, bool tenBit = false, const OSSymbol* transferSymbol = nullptr)
            : mProvider(provider), mTransferSymbol(transferSymbol), mTargetAddress(targetAddress), mTenBit(tenBit) {}
        IOReturn lastReturn() const { return mLastReturn; }
        bool transfer(const uint8_t* writeBuf, uint16_t writeLen, uint8_t* readBuf, uint16_t readLen) {
            const uint16_t maxAddress = mTenBit ? 0x3FF : 0x7F;
            if (mTargetAddress > maxAddress || (writeLen && !writeBuf) || (readLen && !readBuf) || (!writeLen && !readLen)) {
                mLastReturn = kIOReturnBadArgument;
                return false;
            }
            if (!mProvider) {
                mLastReturn = kIOReturnNotReady;
                return false;
            }

            VoodooI2CTransferRequest request{};
            request.writeBuffer = writeBuf;
            request.readBuffer = readBuf;
            request.writeLength = writeLen;
            request.readLength = readLen;
            request.address = mTargetAddress;
            request.flags = mTenBit ? kVoodooI2CTransfer10Bit : 0;

            mLastReturn = mTransferSymbol
                              ? mProvider->callPlatformFunction(mTransferSymbol, false, &request, nullptr, nullptr, nullptr)
                              : mProvider->callPlatformFunction(kVoodooI2CTransferKey, false, &request, nullptr, nullptr, nullptr);
            return mLastReturn == kIOReturnSuccess;
        }

      private:
        // Borrowed through the synchronous call.
        IOService* mProvider{nullptr};
        const OSSymbol* mTransferSymbol{nullptr};
        uint16_t mTargetAddress{0};
        bool mTenBit{false};
        IOReturn mLastReturn{kIOReturnSuccess};
    };
}
