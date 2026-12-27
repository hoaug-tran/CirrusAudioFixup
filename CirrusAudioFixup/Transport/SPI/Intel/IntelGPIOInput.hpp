// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Transport/SPI/Intel/IntelGPIOOutput.hpp"
namespace cirrus::transport::intel {
    /* Register values of the last read, published for diagnostics */
    struct IntelGPIOInputEvidence {
        const char* reason{"LAYOUT_REJECTED"};
        uint32_t revision{0}, padbar{0}, ownership{0}, config{0}, offset{0};
    };
    /* Reads the logical level of a host-owned pad that is configured as GPIO input
     * @window Registers of the community
     * @bytes Size of the window
     * @activeLow *true* to invert the level
     * @value Receives *0* or *1*, *0* on failure
     *
     * Nothing is written.
     *
     * @return *kIOReturnSuccess* on success, an error code explained by *evidence.reason* otherwise
     */
    inline IOReturn readIntelGPIOInput(IntelGPIOWindow& window, size_t bytes, const IntelGPIOPad& pad, bool activeLow, uint32_t& value,
                                       IntelGPIOInputEvidence& evidence) {
        value = 0;
        evidence = {};
        if (!isPadWindowValid(pad, bytes)) {
            return kIOReturnBadArgument;
        }
        uint32_t offset = 0;
        if (!locatePadConfig(window, bytes, pad, evidence.revision, evidence.padbar, offset)) {
            return kIOReturnUnsupported;
        }
        const uint32_t own = readPadOwnership(window, pad);
        const uint32_t config = window.read32(offset);
        evidence.ownership = own;
        evidence.config = config;
        evidence.offset = offset;
        if (own == gpio_registers::kUnavailable || config == gpio_registers::kUnavailable) {
            evidence.reason = "REGISTER_UNAVAILABLE";
            return kIOReturnNoDevice;
        }
        if (!isHostOwned(own, pad)) {
            evidence.reason = "PAD_NOT_HOST_OWNED";
            return kIOReturnNotPermitted;
        }
        if ((config & (gpio_registers::kModeMask | gpio_registers::kRxDisable)) || !(config & gpio_registers::kTxDisable)) {
            evidence.reason = "PAD_NOT_GPIO_INPUT";
            return kIOReturnNotPermitted;
        }
        value = uint32_t((config & gpio_registers::kRxState) != 0) ^ uint32_t(activeLow);
        evidence.reason = "INPUT_READ_WITHOUT_WRITES";
        return kIOReturnSuccess;
    }
}
