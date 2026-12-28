// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Core/BusEndpoint.hpp"
#include "Core/RegisterIO.hpp"
#include "Devices/Amplifiers/CS35L56/DSPControl.hpp"
#include "Devices/Amplifiers/CS35L56/Hardware/Registers.hpp"
#include "Devices/Amplifiers/CS35L56/InstanceState.hpp"
#include "Support/BitUtils.hpp"
#include "Support/Delay.hpp"

namespace cirrus::devices::amplifiers::cs35l56 {

    // Identifies the silicon. All transfers are reads.
    class CS35L56Device final {
      public:
        CS35L56Device(const char* name, core::BusEndpoint endpoint) : mName(name), mEndpoint(endpoint) {}
        const char* name() const { return mName; }
        core::BusEndpoint endpoint() const { return mEndpoint; }
        const InstanceState& state() const { return mState; }
        /* Wakes the chip and waits for the firmware to boot before the identity is checked
         * @io Register access for the amplifier
         *
         * @return *kIOReturnSuccess* when a B0 part has booted, *kIOReturnUnsupported* for another
         * revision, *kIOReturnTimeout* if it did not boot in time, or the transfer error
         */
        static IOReturn prepareIdentity(core::RegisterIO& io) {
            DSPControl::wake(io, support::delayUs);
            uint32_t revision = 0;
            if (!io.read(registers::kRegRevisionId, &revision)) {
                return io.lastError() == kIOReturnSuccess ? kIOReturnError : io.lastError();
            }
            if ((revision & registers::kRevisionIdMask) != registers::kRevisionB0) {
                return kIOReturnUnsupported;
            }
            if (DSPControl::waitForBoot(io, support::delayUs)) {
                return kIOReturnSuccess;
            }
            return io.lastError() == kIOReturnSuccess ? kIOReturnTimeout : io.lastError();
        }
        /* Reads the identity registers into *state*
         * @io Register access for the amplifier
         *
         * Reading stops at the first failed transfer or a wrong device ID. An unknown revision is
         * recorded in *revisionSupported* and does not fail the probe.
         *
         * @return *true* if the device is a CS35L56 and every register was read, *false* otherwise
         */
        bool probe(core::RegisterIO& io) {
            mState = {};
            auto& result = mState;
            const uint32_t addresses[]{registers::kRegDeviceId, registers::kRegRevisionId, registers::kRegReleaseId, registers::kRegOtpId};
            uint32_t* values[]{&result.deviceId, &result.revisionId, &result.releaseId, &result.otpId};
            for (size_t i = 0; i < support::arraySize(addresses); ++i) {
                if (!io.readForDiagnostic(addresses[i], values[i])) {
                    result.failedRegister = addresses[i];
                    result.result = io.lastError() == kIOReturnSuccess ? kIOReturnError : io.lastError();
                    return false;
                }
                result.readMask |= uint8_t(1U << i);
                if (i == 0) {
                    result.identified = (result.deviceId & registers::kDeviceIdMask) == registers::kValDeviceId;
                    if (!result.identified) {
                        result.result = kIOReturnNotFound;
                        return false;
                    }
                }
                if (i == 1) {
                    result.revisionSupported = (result.revisionId & registers::kRevisionIdMask) == registers::kRevisionB0;
                }
            }
            result.result = kIOReturnSuccess;
            return true;
        }

      private:
        const char* mName;
        core::BusEndpoint mEndpoint;
        InstanceState mState{};
    };
}
