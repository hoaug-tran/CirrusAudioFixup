// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include "Devices/Amplifiers/CS35L41/PowerConfiguration.hpp"

namespace cirrus::devices::amplifiers::cs35l41 {

    /* Serial port enables and mux codes of one signal path. Each member is the value of one register. */
    struct SignalRouting {
        uint32_t serialPortEnables;
        uint32_t highImpedanceControl;
        uint32_t dacSource;
        uint32_t aspTx3Source;
        uint32_t aspTx4Source;
        uint32_t dspRx1Source;
        uint32_t dspRx2Source;
        uint32_t dspRx3Source;
        uint32_t dspRx4Source;
        uint32_t dspRx5Source;
        uint32_t dspRx6Source;
    };

    /* Routing for bring-up, playback and verification
     * @dsp   *true* to send the audio through the DSP, *false* to connect the serial port to the DAC
     * @power Boost topology, which selects the supply monitored by the DSP
     */
    inline SignalRouting signalRouting(bool dsp, const PowerConfiguration& power) {
        using namespace registers;
        if (dsp) {
            return {kValSerialPortRx1Tx1,  kValHighImpedanceUnusedAndDisabled,
                    kSourceDsp1Tx1,        kSourceSupplyMonitor,
                    kSourceBoostMonitor,   kSourceAspRx1,
                    kSourceAspRx1,         kSourceVoltageMonitor,
                    kSourceCurrentMonitor, power.dspSupplyMonitorSource(),
                    kSourceBoostMonitor};
        }
        return {kValSerialPortRx1, kValHighImpedanceUnused, kSourceAspRx1,         kSourceNone,        kSourceNone,  kSourceAspRx1,
                kSourceAspRx2,     kSourceVoltageMonitor,   kSourceCurrentMonitor, kSourceErrorVolume, kSourceClassH};
    }

}
