// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Transport/SPI/Intel/IntelGPIOOutput.hpp"
#include <IOKit/IOLib.h>
#include <IOKit/IOMemoryDescriptor.h>

namespace cirrus::transport {
    /* @return *true* if *map* is a valid mapping that can be read as 32-bit registers */
    inline bool isRegisterMap(IOMemoryMap* map) { return map && map->getVirtualAddress() && !(map->getVirtualAddress() & 3); }

    /* Register window over a memory mapping. The caller checks offsets and owns the mapping. */
    struct MappedGPIOWindow : intel::IntelGPIOWindow {
        IOMemoryMap* map{nullptr};

        MappedGPIOWindow() = default;
        explicit MappedGPIOWindow(IOMemoryMap* mapping) : map(mapping) {}
        uint32_t read32(uint32_t offset) override {
            const auto value = *reinterpret_cast<volatile uint32_t*>(map->getVirtualAddress() + offset);
            OSSynchronizeIO();
            return value;
        }
        void write32(uint32_t offset, uint32_t value) override {
            *reinterpret_cast<volatile uint32_t*>(map->getVirtualAddress() + offset) = value;
            OSSynchronizeIO();
        }
    };
}
