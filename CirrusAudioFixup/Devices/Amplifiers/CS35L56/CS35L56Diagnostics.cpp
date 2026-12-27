// SPDX-License-Identifier: GPL-2.0-only
#include "Devices/Amplifiers/CS35L56/CS35L56Device.hpp"
#include "Devices/Amplifiers/CS35L56/CS35L56Driver.hpp"

namespace cirrus::devices::amplifiers::cs35l56 {
    void CS35L56Driver::probeAmplifier() {
        CS35L56Device device(mHost.name(), mContext.endpoint);
        device.probe(mContext.io);
        const auto runtime = static_cast<const RuntimeState&>(mAmplifier);
        mAmplifier = device.state();
        static_cast<RuntimeState&>(mAmplifier) = runtime;
    }
    void CS35L56Driver::inspect() {
        probeAmplifier();
        mHost.publish("Cirrus_CS35L56_Access", "READ_ONLY_NO_WAKE_OR_RESET");
        publish("DeviceID", mAmplifier.deviceId);
        publish("RevisionID", mAmplifier.revisionId);
        publish("ReleaseID", mAmplifier.releaseId);
        publish("OTPID", mAmplifier.otpId);
        publish("Probe_Return", uint32_t(mAmplifier.result));
        publish("Probe_Failed_Register", mAmplifier.failedRegister);
        publish("Probe_Read_Mask", uint32_t(mAmplifier.readMask));
        publish("Probe_Status", mAmplifier.result != kIOReturnSuccess ? "FAILED_NO_WAKE_ATTEMPT"
                                : mAmplifier.revisionSupported        ? "IDENTIFIED_B0_READ_ONLY"
                                                                      : "IDENTIFIED_UNVERIFIED_REVISION");
    }
}
