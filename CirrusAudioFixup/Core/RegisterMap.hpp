// SPDX-License-Identifier: GPL-2.0-only
#pragma once
// Register access over a raw bus. The configuration follows the ideas of Linux regmap.
// Nothing is cached, because power, mailbox and clear-on-read registers must not be replayed.

#include "RegisterBus.hpp"
#include "RegisterIO.hpp"
#include <string.h>
namespace cirrus::core {
    enum class RegisterEndian { Big, Little };

    /* Frame format and register access rules of a device
     *
     * A frame holds the address, padding and value in this order. A null callback places no limit
     * on the registers, except for the noIncrement callbacks, which must be set to permit access.
     */
    struct RegisterMapConfig {
        uint8_t addressBytes{4};
        uint8_t valueBytes{4};
        uint8_t paddingBytes{0};
        RegisterEndian addressEndian{RegisterEndian::Big};
        RegisterEndian valueEndian{RegisterEndian::Big};
        // Address distance between two registers.
        uint32_t stride{4};
        uint32_t maxRegister{0xfffffffcU};
        // Bits set in the first address byte. Register addresses must not use them.
        uint8_t readFlag{0};
        uint8_t writeFlag{0};
        bool (*readable)(uint32_t){nullptr};
        bool (*writable)(uint32_t){nullptr};
        // Registers that change when read. updateBits and diagnostic reads refuse them.
        bool (*precious)(uint32_t){nullptr};
    };

    // Every public operation holds the lock for its whole duration, except pollBit, which
    // releases it between two reads.
    class RegisterMap : public RegisterIO {
      public:
        static constexpr size_t kFrameBytes = 262;
        static constexpr size_t kPayloadBytes = 256;
        /* Creates a register map
         * @bus         Bus used for the transfers; must outlive the map
         * @config      Frame format. An invalid one makes every access fail.
         * @allowWrites *false* to refuse all writes
         * @lock        Optional lock shared with other users of the device
         */
        RegisterMap(RegisterBus& bus, RegisterMapConfig config, bool allowWrites = false, RegisterOperationLock* lock = nullptr)
            : mBus(bus), mConfig(config), mAllowWrites(allowWrites), mLock(lock) {}
        /* @return *true* if the widths, stride and address range are consistent, *false* otherwise */
        static bool isValidConfig(const RegisterMapConfig& config) {
            return config.addressBytes >= 1 && config.addressBytes <= 4 && config.valueBytes >= 1 && config.valueBytes <= 4 &&
                   config.paddingBytes <= 4 && config.stride && !(config.maxRegister % config.stride) &&
                   (config.addressBytes == 4 || config.maxRegister < (uint32_t(1) << (config.addressBytes * 8))) &&
                   (config.addressEndian == RegisterEndian::Big || config.addressEndian == RegisterEndian::Little) &&
                   (config.valueEndian == RegisterEndian::Big || config.valueEndian == RegisterEndian::Little);
        }
        /* @return Result of the last operation, *kIOReturnSuccess* included */
        IOReturn lastReturn() const { return mLastReturn; }
        int32_t lastError() const override { return mLastReturn; }
        bool read(uint32_t reg, uint32_t* value) override {
            Guard guard(mLock);
            return readUnlocked(reg, value);
        }
        bool readForDiagnostic(uint32_t reg, uint32_t* value) override {
            Guard guard(mLock);
            if (mConfig.precious && mConfig.precious(reg)) {
                return fail(kIOReturnNotPermitted);
            }
            return readUnlocked(reg, value);
        }
        bool bulkReadForDiagnostic(uint32_t reg, uint8_t* data, size_t bytes) override {
            Guard guard(mLock);
            if (!validConfig() || !bytes || bytes % mConfig.valueBytes || reg % mConfig.stride || reg > mConfig.maxRegister) {
                return fail(kIOReturnBadArgument);
            }
            size_t count = bytes / mConfig.valueBytes;
            if (count - 1 > size_t((mConfig.maxRegister - reg) / mConfig.stride)) {
                return fail(kIOReturnBadArgument);
            }
            if (mConfig.precious) {
                for (size_t i = 0; i < count; ++i) {
                    if (mConfig.precious(reg + uint32_t(i) * mConfig.stride)) {
                        return fail(kIOReturnNotPermitted);
                    }
                }
            }
            return transfer(reg, nullptr, data, bytes);
        }
        bool write(uint32_t reg, uint32_t value) override {
            Guard guard(mLock);
            return writeUnlocked(reg, value);
        }
        bool writeSequence(const uint32_t* registers, const uint32_t* values, size_t count, uint32_t delayUs) override {
            Guard guard(mLock);
            if (!validConfig() || !registers || !values || !count) {
                return fail(kIOReturnBadArgument);
            }
            if (!mAllowWrites) {
                return fail(kIOReturnNotPermitted);
            }
            const size_t header = mConfig.addressBytes + mConfig.paddingBytes;
            const size_t frameBytes = header + mConfig.valueBytes;
            if (count > kFrameBytes / frameBytes || mBus.maxPayloadBytes(header, false) < mConfig.valueBytes) {
                return fail(kIOReturnBadArgument);
            }
            uint8_t frames[kFrameBytes]{};
            for (size_t i = 0; i < count; ++i) {
                const auto reg = registers[i];
                if (reg % mConfig.stride || reg > mConfig.maxRegister || (values[i] & ~valueMask())) {
                    return fail(kIOReturnBadArgument);
                }
                if (mConfig.writable && !mConfig.writable(reg)) {
                    return fail(kIOReturnNotPermitted);
                }
                auto* frame = frames + i * frameBytes;
                encode(frame, reg, mConfig.addressBytes, mConfig.addressEndian);
                if (frame[0] & (mConfig.readFlag | mConfig.writeFlag)) {
                    return fail(kIOReturnBadArgument);
                }
                frame[0] |= mConfig.writeFlag;
                encode(frame + header, values[i], mConfig.valueBytes, mConfig.valueEndian);
            }
            mLastReturn = mBus.writeSequence(frames, frameBytes, count, delayUs);
            return mLastReturn == kIOReturnSuccess;
        }
        bool updateBits(uint32_t reg, uint32_t mask, uint32_t value) override {
            Guard guard(mLock);
            if (!validConfig() || (mask & ~valueMask())) {
                return fail(kIOReturnBadArgument);
            }
            if (mConfig.precious && mConfig.precious(reg)) {
                return fail(kIOReturnNotPermitted);
            }
            uint32_t current = 0;
            if (!readUnlocked(reg, &current)) {
                return false;
            }
            uint32_t next = (current & ~mask) | (value & mask);
            return next == current || writeUnlocked(reg, next);
        }
        bool bulkRead(uint32_t reg, uint8_t* data, size_t bytes) override {
            Guard guard(mLock);
            return transfer(reg, nullptr, data, bytes);
        }
        bool bulkWrite(uint32_t reg, const uint8_t* data, size_t bytes) override {
            Guard guard(mLock);
            return transfer(reg, data, nullptr, bytes);
        }
        bool pollBit(uint32_t reg, uint32_t mask, uint32_t target, uint32_t attempts) override {
            if (!validConfig() || !attempts || (target & ~mask) || (mask & ~valueMask())) {
                Guard guard(mLock);
                return fail(kIOReturnBadArgument);
            }
            for (uint32_t i = 0; i < attempts; ++i) {
                uint32_t value = 0;
                if (!read(reg, &value)) {
                    return false;
                }
                if ((value & mask) == target) {
                    return true;
                }
                if (i + 1 < attempts) {
                    IOSleep(1);
                }
            }
            Guard guard(mLock);
            return fail(kIOReturnTimeout);
        }

      private:
        class Guard {
          public:
            explicit Guard(RegisterOperationLock* lock) : mLock(lock) {
                if (mLock) {
                    mLock->lock();
                }
            }
            ~Guard() {
                if (mLock) {
                    mLock->unlock();
                }
            }

          private:
            RegisterOperationLock* mLock;
        };
        bool validConfig() const { return isValidConfig(mConfig); }
        uint32_t valueMask() const { return mConfig.valueBytes == 4 ? 0xffffffffU : ((uint32_t(1) << (mConfig.valueBytes * 8)) - 1); }
        static void encode(uint8_t* bytes, uint32_t value, size_t width, RegisterEndian endian) {
            for (size_t i = 0; i < width; ++i) {
                bytes[i] = uint8_t(value >> (8 * (endian == RegisterEndian::Big ? width - i - 1 : i)));
            }
        }
        static uint32_t decode(const uint8_t* bytes, size_t width, RegisterEndian endian) {
            uint32_t value = 0;
            for (size_t i = 0; i < width; ++i) {
                value |= uint32_t(bytes[i]) << (8 * (endian == RegisterEndian::Big ? width - i - 1 : i));
            }
            return value;
        }
        bool readUnlocked(uint32_t reg, uint32_t* value) {
            if (!value || !validConfig()) {
                return fail(kIOReturnBadArgument);
            }
            uint8_t bytes[4]{};
            if (!transfer(reg, nullptr, bytes, mConfig.valueBytes)) {
                return false;
            }
            *value = decode(bytes, mConfig.valueBytes, mConfig.valueEndian);
            return true;
        }
        bool writeUnlocked(uint32_t reg, uint32_t value) {
            if (!validConfig() || (value & ~valueMask())) {
                return fail(kIOReturnBadArgument);
            }
            uint8_t bytes[4]{};
            encode(bytes, value, mConfig.valueBytes, mConfig.valueEndian);
            return transfer(reg, bytes, nullptr, mConfig.valueBytes);
        }
        bool fail(IOReturn result) {
            mLastReturn = result;
            return false;
        }
        bool transfer(uint32_t reg, const uint8_t* tx, uint8_t* rx, size_t bytes) {
            if (!validConfig() || (!tx && !rx) || !bytes || bytes % mConfig.valueBytes || reg % mConfig.stride ||
                reg > mConfig.maxRegister) {
                return fail(kIOReturnBadArgument);
            }
            const size_t count = bytes / mConfig.valueBytes;
            if (count - 1 > size_t((mConfig.maxRegister - reg) / mConfig.stride)) {
                return fail(kIOReturnBadArgument);
            }
            if (tx && !mAllowWrites) {
                return fail(kIOReturnNotPermitted);
            }
            // Check all registers first, so that nothing is transferred if one is not accessible.
            for (size_t i = 0; i < count; ++i) {
                const uint32_t address = reg + uint32_t(i) * mConfig.stride;
                uint8_t encoded[4]{};
                encode(encoded, address, mConfig.addressBytes, mConfig.addressEndian);
                if (encoded[0] & (mConfig.readFlag | mConfig.writeFlag)) {
                    return fail(kIOReturnBadArgument);
                }
                auto permitted = rx ? mConfig.readable : mConfig.writable;
                if (permitted && !permitted(address)) {
                    return fail(kIOReturnNotPermitted);
                }
            }
            const size_t header = mConfig.addressBytes + mConfig.paddingBytes;
            size_t limit = mBus.maxPayloadBytes(header, rx != nullptr);
            if (limit > kPayloadBytes) {
                limit = kPayloadBytes;
            }
            if (limit > kFrameBytes - header) {
                limit = kFrameBytes - header;
            }
            limit -= limit % mConfig.valueBytes;
            if (!limit) {
                return fail(kIOReturnNotReady);
            }
            for (size_t offset = 0; offset < bytes;) {
                size_t chunk = bytes - offset;
                if (chunk > limit) {
                    chunk = limit;
                }
                uint8_t frame[kFrameBytes]{};
                const uint32_t address = reg + uint32_t(offset / mConfig.valueBytes) * mConfig.stride;
                encode(frame, address, mConfig.addressBytes, mConfig.addressEndian);
                frame[0] |= rx ? mConfig.readFlag : mConfig.writeFlag;
                if (tx) {
                    memcpy(frame + header, tx + offset, chunk);
                }
                mLastReturn = mBus.command(frame, rx ? header : header + chunk, rx ? rx + offset : nullptr, rx ? chunk : 0);
                if (mLastReturn != kIOReturnSuccess) {
                    return false;
                }
                offset += chunk;
            }
            return true;
        }
        RegisterBus& mBus;
        RegisterMapConfig mConfig;
        bool mAllowWrites;
        RegisterOperationLock* mLock;
        IOReturn mLastReturn{kIOReturnSuccess};
    };
}
