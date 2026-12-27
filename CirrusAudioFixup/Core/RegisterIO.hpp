// SPDX-License-Identifier: GPL-2.0-only
#pragma once
// Register access shared by the amplifier drivers, the service and the host tests.

#include "Diagnostics/TraceTypes.hpp"
#include <stddef.h>
#include <stdint.h>

namespace cirrus::core {

    /* Access to the registers of one amplifier
     *
     * Addresses and scalar values are in host byte order. Bulk buffers hold the bytes in the order
     * in which the device transfers them. Every function that returns bool returns *true* on
     * success and *false* on failure; *lastError* then holds the reason.
     */
    class RegisterIO {
      public:
        virtual ~RegisterIO() = default;

        /* Error of the last failed access. Read it before the next transfer.
         *
         * @return An IOReturn code, or -1 if the implementation has no error code
         */
        virtual int32_t lastError() const { return -1; }

        virtual bool read(uint32_t reg, uint32_t* value) = 0;
        virtual bool write(uint32_t reg, uint32_t value) = 0;

        /* Reads for a register dump. Registers that change when read are refused. */
        virtual bool readForDiagnostic(uint32_t reg, uint32_t* value) { return read(reg, value); }
        virtual bool bulkReadForDiagnostic(uint32_t reg, uint8_t* data, size_t length) { return bulkRead(reg, data, length); }

        /* Writes several registers without other bus traffic in between
         * @registers Register addresses
         * @values    Values, in the same order
         * @count     Number of registers
         * @delayUs   Delay after every write, including the last one, in microseconds
         *
         * All frames are checked before the first transfer. After a failed write the remaining
         * ones are still sent, because they can be needed to end a reset sequence.
         *
         * @return *true* if every write succeeded, *false* otherwise or if the bus has no such operation
         */
        virtual bool writeSequence(const uint32_t* registers, const uint32_t* values, size_t count, uint32_t delayUs) {
            (void)registers, (void)values, (void)count, (void)delayUs;
            return false;
        }

        /* Same accesses, labelled with their origin for the trace buffer. Buses without a trace ignore the label. */
        virtual bool readWithTrace(uint32_t reg, uint32_t* value, diagnostics::TraceSource source) {
            return source == diagnostics::TRACE_DUMP ? readForDiagnostic(reg, value) : read(reg, value);
        }
        virtual bool writeWithTrace(uint32_t reg, uint32_t value, diagnostics::TraceSource) { return write(reg, value); }
        virtual bool bulkReadWithTrace(uint32_t reg, uint8_t* data, size_t n, diagnostics::TraceSource source) {
            return source == diagnostics::TRACE_DUMP ? bulkReadForDiagnostic(reg, data, n) : bulkRead(reg, data, n);
        }
        virtual bool bulkWriteWithTrace(uint32_t reg, const uint8_t* data, size_t n, diagnostics::TraceSource) {
            return bulkWrite(reg, data, n);
        }

        /* Changes the bits in *mask* to those of *value* and keeps all others. An unchanged value is not written. */
        virtual bool updateBits(uint32_t reg, uint32_t mask, uint32_t value) = 0;

        /* Transfer consecutive registers
         * @reg    First register address
         * @length Size in bytes, a multiple of the register size
         */
        virtual bool bulkRead(uint32_t reg, uint8_t* data, size_t length) = 0;
        virtual bool bulkWrite(uint32_t reg, const uint8_t* data, size_t length) = 0;

        /* Reads a register about once per millisecond until its masked bits match
         * @mask      Bits to compare
         * @targetVal Expected value of these bits
         * @timeoutMs Number of attempts, which is roughly the time limit in milliseconds
         *
         * @return *true* on a match, *false* on timeout or a failed read
         */
        virtual bool pollBit(uint32_t reg, uint32_t mask, uint32_t targetVal, uint32_t timeoutMs) = 0;
    };

}
