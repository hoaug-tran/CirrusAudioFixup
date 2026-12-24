#pragma once
// See LICENSE for distribution terms.
#include "Devices/Amplifiers/CS35L41/CS35L41Device.hpp"
#include "Devices/Amplifiers/CS35L41/CS35L41Driver.hpp"
#include "Devices/Amplifiers/CS35L41/DSPControl.hpp"
#include "Devices/Amplifiers/CS35L41/DeviceConfiguration.hpp"
#include "Devices/Amplifiers/CS35L41/Resources/Tuning.hpp"
#include "Diagnostics/FailureNames.hpp"
#include "Support/Crc32.hpp"
#include "Support/Delay.hpp"
#include "Support/Logging.hpp"
#include <IOKit/pci/IOPCIDevice.h>
#include <libkern/OSByteOrder.h>
#include <libkern/c++/OSData.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSString.h>

using namespace cirrus::diagnostics;
namespace cirrus::devices::amplifiers::cs35l41 {
    // The interrupt output of the amplifier is its GPIO2 pad.
    constexpr uint32_t kInterruptGpio = 2;
    // Support scripts and user reports read this property, so the name is kept for compatibility.
    constexpr const char* kFirmwareStatusProperty = "Cirrus_Phase5A_Status";
    constexpr uint64_t kNanosecondsPerMicrosecond = 1000;
    constexpr uint64_t kNanosecondsPerMillisecond = 1000000;

    /* @return Monotonic time in milliseconds */
    inline uint64_t playbackTimeMilliseconds() {
        uint64_t nanos = 0;
        absolutetime_to_nanoseconds(mach_absolute_time(), &nanos);
        return nanos / kNanosecondsPerMillisecond;
    }
    /* Register access that traces every transfer with the given source. Bulk transfers count as firmware. */
    class DriverRegisterIO final : public core::RegisterIO {
        CS35L41Driver* mDriver;
        CS35L41Driver::AmplifierState& mAmplifier;
        TraceSource mSource;

      public:
        DriverRegisterIO(CS35L41Driver* driver, CS35L41Driver::AmplifierState& amp, TraceSource source = TRACE_PROBE)
            : mDriver(driver), mAmplifier(amp), mSource(source) {}
        int32_t lastError() const override { return mDriver->mLastTransferReturn; }
        bool read(uint32_t r, uint32_t* v) override { return mDriver->readRegister(mAmplifier, r, v, mSource); }
        bool write(uint32_t r, uint32_t v) override { return mDriver->writeRegister(mAmplifier, r, v, mSource); }
        bool updateBits(uint32_t r, uint32_t m, uint32_t v) override { return mDriver->updateRegisterBits(mAmplifier, r, m, v, mSource); }
        bool bulkRead(uint32_t r, uint8_t* p, size_t n) override { return mDriver->bulkRead(mAmplifier, r, p, n, TRACE_FIRMWARE); }
        bool bulkWrite(uint32_t r, const uint8_t* p, size_t n) override { return mDriver->bulkWrite(mAmplifier, r, p, n, TRACE_FIRMWARE); }
        bool pollBit(uint32_t r, uint32_t m, uint32_t v, uint32_t n) override {
            return mDriver->pollRegisterBit(mAmplifier, r, m, v, n, TRACE_PROBE);
        }
    };

    /* Adds one register to a checksum of the register map
     * @crc   Checksum of the registers added so far, or 0 for the first one
     * @reg   Register address
     * @value Register value
     *
     * Address and value are hashed in host byte order, which is little-endian on every supported Mac.
     *
     * @return The updated checksum
     */
    inline uint32_t addRegisterToChecksum(uint32_t crc, uint32_t reg, uint32_t value) {
        crc = support::updateCrc32(crc, reinterpret_cast<const uint8_t*>(&reg), sizeof(reg));
        return support::updateCrc32(crc, reinterpret_cast<const uint8_t*>(&value), sizeof(value));
    }
}
