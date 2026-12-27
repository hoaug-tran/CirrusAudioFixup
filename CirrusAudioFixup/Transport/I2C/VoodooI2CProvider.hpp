// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Transport/I2C/I2CController.hpp"
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <stddef.h>

#ifndef kVoodooI2CTransferKey
#define kVoodooI2CTransferKey "VoodooI2CTransfer"
#endif

#ifndef kVoodooI2CTransfer10Bit
#define kVoodooI2CTransfer10Bit 0x0001
#endif

/* Argument of the VoodooI2CTransfer platform function of VoodooI2CDeviceNub
 * @writeBuffer Bytes to send, *nullptr* if *writeLength* is *0*
 * @readBuffer Receives the bytes read, *nullptr* if *readLength* is *0*
 * @address Address without the read/write bit
 * @flags *0* or *kVoodooI2CTransfer10Bit*
 *
 * The layout is shared with VoodooI2C and must not change, see docs/hardware/i2c_provider.md.
 */
struct VoodooI2CTransferRequest {
    const uint8_t* writeBuffer;
    uint8_t* readBuffer;
    uint16_t writeLength;
    uint16_t readLength;
    uint16_t address;
    uint16_t flags;
};

#if defined(__LP64__) && __LP64__
static_assert(sizeof(VoodooI2CTransferRequest) == 24 && alignof(VoodooI2CTransferRequest) == 8, "VoodooI2C transfer request ABI");
static_assert(offsetof(VoodooI2CTransferRequest, writeBuffer) == 0 && offsetof(VoodooI2CTransferRequest, readBuffer) == 8 &&
                  offsetof(VoodooI2CTransferRequest, writeLength) == 16 && offsetof(VoodooI2CTransferRequest, readLength) == 18 &&
                  offsetof(VoodooI2CTransferRequest, address) == 20 && offsetof(VoodooI2CTransferRequest, flags) == 22,
              "VoodooI2C transfer request field offsets");
#endif

namespace cirrus::transport {
    /* Calls VoodooI2CTransfer on a device nub
     * @provider Device nub, borrowed
     * @transferSymbol Name of the function as OSSymbol. With *nullptr* the name is looked up on each call.
     */
    class VoodooI2CProvider final {
      public:
        VoodooI2CProvider(IOService* provider, uint16_t targetAddress, bool tenBit = false, const OSSymbol* transferSymbol = nullptr)
            : mProvider(provider), mTransferSymbol(transferSymbol), mTargetAddress(targetAddress), mTenBit(tenBit) {}
        IOReturn lastReturn() const { return mLastReturn; }
        /* Writes, then reads after a repeated START. *lastReturn* holds the result.
         *
         * @return *true* on success
         */
        bool transfer(const uint8_t* writeBuf, uint16_t writeLen, uint8_t* readBuf, uint16_t readLen) {
            if (!I2CEndpoint{mTargetAddress, mTenBit}.valid() || (writeLen && !writeBuf) || (readLen && !readBuf) ||
                (!writeLen && !readLen)) {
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
        IOService* mProvider{nullptr};
        const OSSymbol* mTransferSymbol{nullptr};
        uint16_t mTargetAddress{0};
        bool mTenBit{false};
        IOReturn mLastReturn{kIOReturnSuccess};
    };
}
