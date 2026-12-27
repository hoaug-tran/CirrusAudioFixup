// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2014,2015 AMD Corporation
//
// AMD GPIO controller registers, see pinctrl-amd.c and pinctrl-amd.h in Linux at 7be4bc52fd9e.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
namespace cirrus::transport::amd {
    // Memory resource that holds the pin registers.
    inline constexpr uint32_t kGPIOMemoryIndex = 0;
    // Every pin has one 32-bit register at pin * 4.
    inline constexpr uint32_t kPinRegisterBytes = 4;

    // Controller registers between the pin registers.
    inline constexpr uint32_t kInterruptMasterRegister = 0xfc;
    inline constexpr uint32_t kWakeStatusRegister0 = 0x2f8;
    inline constexpr uint32_t kWakeStatusRegister1 = 0x2fc;

    inline constexpr uint32_t kPinInputLevel = 1U << 16;
    inline constexpr uint32_t kPinOutputLevel = 1U << 22;
    inline constexpr uint32_t kPinOutputEnable = 1U << 23;
    // Writing 1 clears these status bits.
    inline constexpr uint32_t kPinInterruptStatus = 1U << 28;
    inline constexpr uint32_t kPinWakeStatus = 1U << 29;

    inline bool supportsGPIO(const char* hid) {
        return hid && (!strcmp(hid, "AMD0030") || !strcmp(hid, "AMDI0030") || !strcmp(hid, "AMDI0031") || !strcmp(hid, "AMDI0033"));
    }

    /* Checks that a pin has a register of its own
     * @bytes Size of the register window
     *
     * @return *true* if the pin can be accessed
     */
    inline bool validGPIOOffset(size_t bytes, uint16_t pin) {
        const size_t offset = size_t(pin) * kPinRegisterBytes;
        return offset <= bytes && bytes - offset >= kPinRegisterBytes && offset != kInterruptMasterRegister &&
               offset != kWakeStatusRegister0 && offset != kWakeStatusRegister1;
    }

    /* Reads the logical level of a pin that the firmware configured as input
     * @window Register window with *read32*
     * @bytes Size of the window
     * @activeLow *true* to invert the level
     * @value Receives *0* or *1*
     * @reason Receives the result code published in the I/O Registry
     *
     * @return *true* on success, *false* if the pin is an output or cannot be read
     */
    template <class Window>
    bool readGPIOInput(Window& window, size_t bytes, uint16_t pin, bool activeLow, uint32_t& value, const char*& reason) {
        reason = "GPIO_INPUT_BOUNDS_INVALID";
        if (!validGPIOOffset(bytes, pin)) {
            return false;
        }
        const uint32_t config = window.read32(uint32_t(pin) * kPinRegisterBytes);
        reason = "GPIO_REGISTER_UNAVAILABLE";
        if (config == UINT32_MAX) {
            return false;
        }
        reason = "GPIO_PIN_IS_OUTPUT";
        if (config & kPinOutputEnable) {
            return false;
        }
        value = uint32_t((config & kPinInputLevel) != 0) ^ uint32_t(activeLow);
        reason = "GPIO_INPUT_READ_WITHOUT_WRITES";
        return true;
    }
}
