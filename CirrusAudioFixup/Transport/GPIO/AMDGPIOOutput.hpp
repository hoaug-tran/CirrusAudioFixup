// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Transport/GPIO/AMDGPIOInput.hpp"
#include "Transport/GPIO/ResetPulse.hpp"
namespace cirrus::transport::amd {
    /* Pulses a reset pin and leaves it released as an output
     * @window Register window with *read32* and *write32*
     * @bytes Size of the window
     * @activeLow *true* if a low level asserts the reset
     * @delay Called with a time in milliseconds
     * @reason Receives the result code published in the I/O Registry
     *
     * The pin is released even if the assertion could not be read back, because
     * other devices may share it.
     *
     * @return *true* if both levels were read back correctly
     */
    template <class Window, class Delay>
    bool pulseGPIOReset(Window& window, size_t bytes, uint16_t pin, bool activeLow, Delay delay, const char*& reason) {
        reason = "RESET_MEMORY_UNAVAILABLE";
        if (!validGPIOOffset(bytes, pin)) {
            return false;
        }
        const uint32_t offset = uint32_t(pin) * kPinRegisterBytes;
        const uint32_t config = window.read32(offset);
        reason = "RESET_REGISTER_UNAVAILABLE";
        if (config == UINT32_MAX) {
            return false;
        }
        const uint32_t low = (config & ~(kPinInterruptStatus | kPinWakeStatus | kPinOutputLevel)) | kPinOutputEnable;
        const uint32_t high = low | kPinOutputLevel;
        const auto drive = [&](uint32_t target) {
            constexpr uint32_t mask = kPinOutputEnable | kPinOutputLevel;
            window.write32(offset, target);
            const uint32_t readback = window.read32(offset);
            return readback != UINT32_MAX && (readback & mask) == (target & mask);
        };
        const bool asserted = drive(activeLow ? low : high);
        delay(kResetAssertMs);
        const bool released = drive(activeLow ? high : low);
        delay(kResetSettleMs);
        reason = asserted && released ? "RESET_PULSE_COMPLETE" : "RESET_READBACK_FAILED";
        return asserted && released;
    }
}
