// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Platform/Board/BoardConfiguration.hpp"
namespace cirrus::platform {
    /* Device properties of the amplifier, for example from _DSD */
    class PlatformProperties {
      public:
        virtual ~PlatformProperties() = default;
        /* @return *true* if the property exists, even if its value is malformed */
        virtual bool contains(const char* name) const = 0;
        /* Reads a list of numbers
         *
         * @return *true* if the list has exactly *count* elements and all of them fit into 32 bits
         */
        virtual bool array(const char* name, uint32_t* output, size_t count) const = 0;
    };
    /* Input of a driver that discovers its board
     * @endpoints Bus addresses in the order of the _CRS
     * @count Number of endpoints
     * @gpio GPIO access, *nullptr* if there is none
     */
    struct BoardDiscoveryContext {
        BoardIdentity identity;
        const core::BusEndpoint* endpoints;
        size_t count;
        const PlatformProperties& properties;
        class GPIOAccess {
          public:
            virtual ~GPIOAccess() = default;
            /* Reads the logical level of a pin in a GPIO property
             * @index Index of the reference in the property
             */
            virtual bool read(const char* property, size_t index, uint32_t& value) = 0;
            /* Reads the level of a pin in the _CRS of the amplifier
             * @param1 Index of the GPIO resource
             * @param2 Index in the pin table of the resource
             * @param3 *true* to invert the level
             * @param4 Receives the level
             */
            virtual bool readResource(uint32_t, uint32_t, bool, uint32_t&) { return false; }
            /* Pulses the reset line
             * @param1 GPIO property that names the line, *nullptr* to use the resource
             * @param2 Index of the GPIO resource in the _CRS, negative if there is none
             */
            virtual bool reset(const char*, int32_t) { return false; }
        };
        GPIOAccess* gpio{nullptr};
    };
    /* Board found by a driver. Owns everything *configuration* points to. */
    class DiscoveredBoard {
      public:
        virtual ~DiscoveredBoard() = default;
        /* Runs before the first register access, for example to reset the amplifiers */
        virtual bool prepareHardware(BoardDiscoveryContext::GPIOAccess&) const { return true; }
        BoardConfiguration configuration{};
    };
}
