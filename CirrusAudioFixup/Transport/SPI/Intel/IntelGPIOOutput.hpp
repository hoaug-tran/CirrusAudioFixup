// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2015-2023 Intel Corporation
//
// Intel GPIO community registers, see pinctrl-intel.c in Linux v6.12.
#pragma once
#include "Support/BitUtils.hpp"
#include "Transport/GPIO/ResetPulse.hpp"
#include "Transport/SPI/SPIController.hpp"
#include <string.h>

namespace cirrus::transport::intel {
    namespace gpio_registers {
        inline constexpr uint32_t kRevision = 0x00;
        inline constexpr uint32_t kPadBase = 0x0c;
        // Smallest community that can hold the registers read here.
        inline constexpr size_t kMinimumBytes = 0x200;
        // Revisions with four configuration words per pad. Newer ones are not supported.
        inline constexpr uint32_t kFirstRevision = 0x92;
        inline constexpr uint32_t kEndRevision = 0x110;
        inline constexpr uint32_t kPadBytes = 16;

        // Each pad has four ownership bits. Zero means that the host owns the pad.
        inline constexpr uint32_t kOwnershipBits = 4;
        inline constexpr uint32_t kPadsPerOwnershipWord = 8;
        inline constexpr uint32_t kLockStride = 8;

        // PADCFG0 bits.
        inline constexpr uint32_t kTxState = 1U << 0;
        inline constexpr uint32_t kRxState = 1U << 1;
        inline constexpr uint32_t kTxDisable = 1U << 8;
        inline constexpr uint32_t kRxDisable = 1U << 9;
        inline constexpr uint32_t kModeMask = 0xfU << 10;
        inline constexpr uint32_t kInterruptRoutes = 0xfU << 17;

        // A register of a powered-down or missing device reads as all ones.
        inline constexpr uint32_t kUnavailable = 0xffffffffU;
    }

    /* Register position of one pad
     * @memoryIndex Index of the ACPI memory resource of its community
     * @group Index of the pad group within the community
     * @ownershipWord Index of the ownership register
     * @pad Index of the pad within the community
     * @bit Index of the pad within its group
     * @ownershipBase Offset of the first ownership register
     * @lockTxBase Offset of the first PADCFGLOCKTX register
     */
    struct IntelGPIOPad {
        uint8_t memoryIndex, group, ownershipWord;
        uint16_t pad, bit;
        uint16_t ownershipBase, lockTxBase;
    };

    /* Consecutive GPIO numbers that share one pad group
     * @gpio First GPIO number. The numbering has gaps between groups.
     * @pin Number of the first pad on the chip, without gaps
     * @count Number of pads
     * @communityBase Number of the first pad of the community
     * @memory Index of the ACPI memory resource
     * @group Index of the group within the community
     * @ownershipWord Index of the first ownership register of the group
     */
    struct IntelGPIOGroup {
        uint16_t gpio, pin, count, communityBase;
        uint8_t memory, group, ownershipWord;
    };
    struct IntelGPIOLayout {
        const IntelGPIOGroup* groups;
        size_t count;
        uint16_t ownershipBase, lockTxBase;
    };

    /* @return Pad layout of a GPIO controller, *nullptr* if the ACPI ID is not supported */
    inline const IntelGPIOLayout* findIntelGPIOLayout(const char* hid) {
        // tgllp_communities in pinctrl-tigerlake.c, Linux v6.12.
        static constexpr IntelGPIOGroup tigerLakeLP[] = {
            {0, 0, 26, 0, 0, 0, 0},       {32, 26, 16, 0, 0, 1, 4},     {64, 42, 25, 0, 0, 2, 6},     {96, 67, 8, 67, 1, 0, 0},
            {128, 75, 24, 67, 1, 1, 1},   {160, 99, 21, 67, 1, 2, 4},   {192, 120, 24, 67, 1, 3, 7},  {224, 144, 27, 67, 1, 4, 10},
            {256, 171, 24, 171, 2, 0, 0}, {288, 195, 25, 171, 2, 1, 3}, {320, 226, 25, 171, 2, 3, 8}, {352, 260, 8, 260, 3, 0, 0},
        };
        // tglh_communities in pinctrl-tigerlake.c, Linux commit 7be4bc52fd9e.
        static constexpr IntelGPIOGroup tigerLakeH[] = {
            {0, 0, 25, 0, 0, 0, 0},       {32, 25, 20, 0, 0, 1, 4},     {64, 45, 26, 0, 0, 2, 7},     {96, 71, 8, 0, 0, 3, 11},
            {128, 79, 26, 79, 1, 0, 0},   {160, 105, 24, 79, 1, 1, 4},  {192, 129, 8, 79, 1, 2, 7},   {224, 137, 17, 79, 1, 3, 8},
            {256, 154, 27, 79, 1, 4, 11}, {288, 181, 13, 181, 2, 0, 0}, {320, 194, 24, 181, 2, 1, 2}, {352, 218, 24, 218, 3, 0, 0},
            {384, 242, 10, 218, 3, 1, 3}, {416, 252, 15, 218, 3, 2, 5}, {448, 267, 15, 267, 4, 0, 0},
        };
        // adls_communities in pinctrl-alderlake.c, Linux v6.12.
        static constexpr IntelGPIOGroup alderLake[] = {
            {0, 0, 25, 0, 0, 0, 0},       {32, 25, 23, 0, 0, 1, 4},     {64, 48, 12, 0, 0, 2, 7},     {96, 60, 27, 0, 0, 3, 9},
            {128, 87, 8, 0, 0, 4, 13},    {160, 95, 24, 95, 1, 0, 0},   {192, 119, 8, 95, 1, 1, 3},   {224, 127, 24, 95, 1, 2, 4},
            {256, 160, 16, 151, 2, 1, 2}, {288, 176, 24, 151, 2, 2, 4}, {320, 200, 8, 200, 3, 0, 0},  {352, 208, 23, 200, 3, 1, 1},
            {384, 231, 15, 200, 3, 2, 4}, {416, 246, 24, 200, 3, 3, 6}, {448, 270, 25, 270, 4, 0, 0},
        };
        // mtlp_community*_gpps in pinctrl-meteorlake.c, Linux commit 7be4bc52fd9e.
        static constexpr IntelGPIOGroup meteorLakeP[] = {
            {0, 0, 5, 0, 0, 0, 0},         {32, 5, 24, 0, 0, 1, 1},      {64, 29, 24, 0, 0, 2, 4},     {96, 53, 25, 53, 1, 0, 0},
            {128, 78, 25, 53, 1, 1, 4},    {160, 103, 26, 103, 2, 0, 0}, {192, 129, 26, 103, 2, 1, 4}, {224, 155, 15, 103, 2, 2, 8},
            {256, 170, 14, 103, 2, 3, 10}, {288, 184, 8, 184, 3, 0, 0},  {320, 192, 12, 184, 3, 1, 1}, {352, 204, 25, 204, 4, 0, 0},
            {384, 229, 25, 204, 4, 1, 4},  {416, 254, 32, 204, 4, 2, 8}, {448, 286, 3, 204, 4, 3, 12},
        };
        // adln_communities in pinctrl-alderlake.c, Linux commit 7be4bc52fd9e.
        static constexpr IntelGPIOGroup alderLakeN[] = {
            {0, 0, 26, 0, 0, 0, 0},       {32, 26, 16, 0, 0, 1, 4},     {64, 42, 25, 0, 0, 2, 6},     {96, 67, 8, 67, 1, 0, 0},
            {128, 75, 20, 67, 1, 1, 1},   {160, 95, 24, 67, 1, 2, 4},   {192, 119, 21, 67, 1, 3, 7},  {224, 140, 29, 67, 1, 4, 10},
            {256, 169, 24, 169, 2, 0, 0}, {288, 193, 25, 169, 2, 1, 3}, {320, 224, 25, 169, 2, 3, 8}, {352, 249, 8, 249, 3, 0, 0},
        };
        // mtls_communities in pinctrl-meteorlake.c, Linux commit 7be4bc52fd9e.
        static constexpr IntelGPIOGroup meteorLakeS[] = {
            {0, 0, 28, 0, 0, 0, 0},    {32, 28, 19, 0, 0, 1, 4},   {64, 47, 27, 0, 0, 2, 7},     {96, 74, 20, 74, 1, 0, 0},
            {128, 94, 2, 74, 1, 1, 3}, {160, 96, 24, 74, 1, 2, 4}, {192, 120, 16, 120, 2, 0, 0}, {224, 136, 12, 120, 2, 1, 2},
        };
        // mtps_communities in pinctrl-meteorpoint.c, Linux commit 7be4bc52fd9e.
        static constexpr IntelGPIOGroup meteorPointS[] = {
            {0, 0, 25, 0, 0, 0, 0},        {32, 25, 14, 0, 0, 1, 4},     {64, 39, 18, 0, 0, 2, 6},     {96, 57, 31, 0, 0, 3, 9},
            {128, 88, 15, 88, 1, 0, 0},    {160, 103, 12, 88, 1, 1, 2},  {192, 115, 22, 88, 1, 2, 4},  {224, 137, 9, 137, 2, 0, 0},
            {256, 146, 24, 137, 2, 1, 2},  {288, 170, 20, 137, 2, 2, 5}, {320, 190, 4, 137, 2, 3, 8},  {352, 194, 8, 137, 2, 4, 9},
            {384, 202, 31, 137, 2, 5, 10}, {416, 233, 8, 233, 3, 0, 0},  {448, 241, 23, 233, 3, 1, 1}, {480, 264, 14, 233, 3, 2, 4},
            {512, 278, 24, 233, 3, 3, 6},  {544, 302, 21, 302, 4, 0, 0}, {576, 323, 16, 302, 4, 1, 3},
        };
        static constexpr IntelGPIOLayout tigerLakeLayout{tigerLakeLP, support::arraySize(tigerLakeLP), 0x20, 0x84};
        static constexpr IntelGPIOLayout alderLakeLayout{alderLake, support::arraySize(alderLake), 0xa0, 0x114};
        static constexpr IntelGPIOLayout meteorLakeLayout{meteorLakeP, support::arraySize(meteorLakeP), 0xb0, 0x114};
        static constexpr IntelGPIOLayout tigerLakeHLayout{tigerLakeH, support::arraySize(tigerLakeH), 0x20, 0x94};
        static constexpr IntelGPIOLayout alderLakeNLayout{alderLakeN, support::arraySize(alderLakeN), 0x20, 0x84};
        static constexpr IntelGPIOLayout meteorLakeSLayout{meteorLakeS, support::arraySize(meteorLakeS), 0xb0, 0xf4};
        static constexpr IntelGPIOLayout meteorPointSLayout{meteorPointS, support::arraySize(meteorPointS), 0xb0, 0x114};
        static constexpr struct {
            const char* hid;
            const IntelGPIOLayout& layout;
        } controllers[] = {
            {"INTC1055", tigerLakeLayout},    {"INT34C5", tigerLakeLayout},   {"INTC1056", alderLakeLayout},
            {"INTC1085", alderLakeLayout},    {"INTC1083", meteorLakeLayout}, {"INTC105E", meteorLakeLayout},
            {"INT34C6", tigerLakeHLayout},    {"INTC1057", alderLakeNLayout}, {"INTC1082", meteorLakeSLayout},
            {"INTC1084", meteorPointSLayout},
        };
        for (const auto& controller : controllers) {
            if (hid && !strcmp(hid, controller.hid)) {
                return &controller.layout;
            }
        }
        return nullptr;
    }
    inline bool supportsGPIO(const char* hid) { return findIntelGPIOLayout(hid) != nullptr; }

    /* Finds the registers of a pin
     * @hid ACPI _HID of the GPIO controller
     * @gpio Pin number from the ACPI resource
     *
     * @return *true* on success, *false* if the controller or the pin is not known
     */
    inline bool lookupIntelGPIOPad(const char* hid, uint16_t gpio, IntelGPIOPad& output) {
        const auto* layout = findIntelGPIOLayout(hid);
        for (size_t i = 0; layout && i < layout->count; ++i) {
            const auto& group = layout->groups[i];
            if (gpio >= group.gpio && gpio - group.gpio < group.count) {
                const uint16_t bit = gpio - group.gpio;
                output = {group.memory,
                          group.group,
                          uint8_t(group.ownershipWord + bit / gpio_registers::kPadsPerOwnershipWord),
                          uint16_t(group.pin + bit - group.communityBase),
                          bit,
                          layout->ownershipBase,
                          layout->lockTxBase};
                return true;
            }
        }
        return false;
    }

    /* 32-bit register access to one GPIO community. Offsets are in bytes and already checked by the caller. */
    class IntelGPIOWindow {
      public:
        virtual ~IntelGPIOWindow() = default;
        virtual uint32_t read32(uint32_t offset) = 0;
        virtual void write32(uint32_t offset, uint32_t value) = 0;
    };
    /* @return *true* if the ownership register of *pad* is inside a window of *bytes* bytes */
    inline bool isPadWindowValid(const IntelGPIOPad& pad, size_t bytes) {
        return bytes >= gpio_registers::kMinimumBytes && pad.bit < 32 &&
               uint32_t(pad.ownershipBase) + (uint32_t(pad.ownershipWord) + 1) * sizeof(uint32_t) <= bytes;
    }

    /* Finds the configuration register of a pad
     * @revision Receives the revision register
     * @padBase Receives the offset of the first configuration register
     * @offset Receives the offset of PADCFG0 of *pad*
     *
     * @return *true* on success, *false* if the community layout is not supported or the pad is outside of the window
     */
    inline bool locatePadConfig(IntelGPIOWindow& window, size_t bytes, const IntelGPIOPad& pad, uint32_t& revision, uint32_t& padBase,
                                uint32_t& offset) {
        revision = window.read32(gpio_registers::kRevision);
        padBase = window.read32(gpio_registers::kPadBase);
        const uint32_t version = revision >> 16;
        if (revision == gpio_registers::kUnavailable || version < gpio_registers::kFirstRevision ||
            version >= gpio_registers::kEndRevision || !padBase || (padBase & 3) || padBase > bytes ||
            uint64_t(pad.pad) * gpio_registers::kPadBytes + sizeof(uint32_t) > bytes - padBase) {
            return false;
        }
        offset = padBase + uint32_t(pad.pad) * gpio_registers::kPadBytes;
        return true;
    }
    inline uint32_t readPadOwnership(IntelGPIOWindow& window, const IntelGPIOPad& pad) {
        return window.read32(pad.ownershipBase + uint32_t(pad.ownershipWord) * sizeof(uint32_t));
    }
    inline bool isHostOwned(uint32_t ownership, const IntelGPIOPad& pad) {
        const uint32_t shift = (pad.bit % gpio_registers::kPadsPerOwnershipWord) * gpio_registers::kOwnershipBits;
        return !(ownership & (support::genMask(gpio_registers::kOwnershipBits - 1, 0) << shift));
    }

    /* Drives a pad that the firmware already configured as a host-owned GPIO output
     *
     * Only the output state bit is written. Mode, direction, locks and interrupt
     * routing stay as they are.
     */
    class IntelGPIOOutput final : public SPIChipSelect {
      public:
        ~IntelGPIOOutput() override = default;
        /* Last register values, published for diagnostics
         * @reason State of the pad, "READY" if it can be driven
         * @padbar Offset of the first configuration register
         * @config PADCFG0 before the last write
         * @written Last value written to PADCFG0
         */
        struct Evidence {
            const char* reason{"UNBOUND"};
            uint32_t revision{0}, padbar{0}, ownership{0}, lockTx{0}, config{0}, offset{0}, written{0}, readback{0};
            uint32_t logical0Written{0}, logical0Readback{0}, logical1Written{0}, logical1Readback{0};
        };
        const Evidence& evidence() const { return mEvidence; }
        /* Attaches to a pad without changing it
         * @window Registers of the community, borrowed until *unbind*
         * @bytes Size of the window
         * @activeLow *true* if a low level is the active state
         *
         * @return *kIOReturnSuccess* if the pad can be driven, an error code otherwise
         */
        IOReturn bind(IntelGPIOWindow& window, size_t bytes, const IntelGPIOPad& pad, bool activeLow) {
            if (mWindow || !isPadWindowValid(pad, bytes) || lockOffset(pad) + sizeof(uint32_t) > bytes) {
                return kIOReturnBadArgument;
            }
            mEvidence.reason = "LAYOUT_OR_MAP_REJECTED";
            if (!locatePadConfig(window, bytes, pad, mEvidence.revision, mEvidence.padbar, mOffset)) {
                return kIOReturnUnsupported;
            }
            mWindow = &window;
            mPad = pad;
            mEvidence.offset = mOffset;
            mActiveLow = activeLow;
            const auto result = validate();
            if (result != kIOReturnSuccess) {
                mWindow = nullptr;
            }
            return result;
        }
        /* Checks that the pad is still an unlocked, host-owned GPIO output
         *
         * @return *kIOReturnSuccess* if so, *kIOReturnNotPermitted* if not, *kIOReturnNoDevice* if the registers cannot be read
         */
        IOReturn validate() const {
            if (!mWindow) {
                return kIOReturnNotReady;
            }
            const uint32_t own = readPadOwnership(*mWindow, mPad);
            const uint32_t lockTx = mWindow->read32(lockOffset(mPad));
            const uint32_t config = mWindow->read32(mOffset);
            mEvidence.ownership = own;
            mEvidence.lockTx = lockTx;
            mEvidence.config = config;
            if (own == gpio_registers::kUnavailable || lockTx == gpio_registers::kUnavailable || config == gpio_registers::kUnavailable) {
                mEvidence.reason = "REGISTER_UNAVAILABLE";
                return kIOReturnNoDevice;
            }
            if (!isHostOwned(own, mPad)) {
                mEvidence.reason = "PAD_NOT_HOST_OWNED";
                return kIOReturnNotPermitted;
            }
            if (lockTx & (1U << mPad.bit)) {
                mEvidence.reason = "PAD_TX_LOCKED";
                return kIOReturnNotPermitted;
            }
            if (config & (gpio_registers::kModeMask | gpio_registers::kTxDisable | gpio_registers::kInterruptRoutes)) {
                mEvidence.reason = "PAD_NOT_GPIO_OUTPUT";
                return kIOReturnNotPermitted;
            }
            mEvidence.reason = "READY";
            return kIOReturnSuccess;
        }
        /* Drives the pad and reads it back
         *
         * @return *kIOReturnSuccess* on success, *kIOReturnIOError* if the value did not stick, or an error from *validate*
         */
        IOReturn setActive(bool active) override {
            const auto result = validate();
            if (result != kIOReturnSuccess) {
                return result;
            }
            const uint32_t before = mWindow->read32(mOffset);
            if (before == gpio_registers::kUnavailable) {
                mEvidence.reason = "REGISTER_UNAVAILABLE";
                return kIOReturnNoDevice;
            }
            const uint32_t after = (before & ~gpio_registers::kTxState) | (active != mActiveLow ? gpio_registers::kTxState : 0);
            mEvidence.written = after;
            mWindow->write32(mOffset, after);
            mEvidence.readback = mWindow->read32(mOffset);
            if (active) {
                mEvidence.logical1Written = after;
                mEvidence.logical1Readback = mEvidence.readback;
            } else {
                mEvidence.logical0Written = after;
                mEvidence.logical0Readback = mEvidence.readback;
            }
            // The input state bit follows the pin and may change at any time.
            if ((mEvidence.readback & ~gpio_registers::kRxState) != (after & ~gpio_registers::kRxState)) {
                mEvidence.reason = "PAD_WRITE_READBACK_FAILED";
                return kIOReturnIOError;
            }
            return kIOReturnSuccess;
        }
        void unbind() { mWindow = nullptr; }

      private:
        static uint32_t lockOffset(const IntelGPIOPad& pad) { return pad.lockTxBase + uint32_t(pad.group) * gpio_registers::kLockStride; }

        mutable Evidence mEvidence{};
        IntelGPIOWindow* mWindow{nullptr};
        IntelGPIOPad mPad{};
        uint32_t mOffset{0};
        bool mActiveLow{true};
    };

    /* Pulses a reset pin and leaves it released
     * @activeLow *true* if a low level asserts the reset
     * @delay Called with a time in milliseconds
     * @reason Receives the result code published in the I/O Registry
     *
     * The pin is released even if the assertion failed.
     *
     * @return *true* if both levels were read back correctly
     */
    template <class Delay>
    bool pulseGPIOReset(IntelGPIOWindow& window, size_t bytes, const IntelGPIOPad& pad, bool activeLow, Delay delay, const char*& reason) {
        IntelGPIOOutput output;
        if (output.bind(window, bytes, pad, activeLow) != kIOReturnSuccess) {
            reason = output.evidence().reason;
            return false;
        }
        const auto assertRes = output.setActive(true);
        const char* assertReason = output.evidence().reason;
        if (assertRes == kIOReturnSuccess) {
            delay(kResetAssertMs);
        }
        const auto releaseRes = output.setActive(false);
        if (assertRes == kIOReturnSuccess && releaseRes == kIOReturnSuccess) {
            delay(kResetSettleMs);
            reason = "RESET_PULSE_COMPLETE";
            return true;
        }
        reason = assertRes != kIOReturnSuccess ? assertReason : output.evidence().reason;
        return false;
    }
}
