// SPDX-License-Identifier: GPL-2.0-only
#pragma once
// HALO core operations for CS35L41. The caller serialises access and supplies the
// delay function, so host tests can run the same sequences.

#include "Core/RegisterIO.hpp"
#include "Devices/Amplifiers/CS35L41/Hardware/Registers.hpp"
#include "Devices/Amplifiers/CS35L41/RuntimeState.hpp"

namespace cirrus::devices::amplifiers::cs35l41 {

    // Memory protection violations and the scratch registers used by the DSP firmware.
    struct DSPFaultRegisters {
        uint32_t xmStatus, xmAddress;
        uint32_t ymStatus, ymAddress;
        uint32_t pmStatus, pmAddress;
        uint32_t scratch[4];

        /* @return *true* if the memory protection unit blocked an access, *false* otherwise */
        bool accessDenied() const { return (xmStatus | ymStatus | pmStatus) & registers::kMaskDspMpuViolation; }
    };

    class DSPControl {
      public:
        static constexpr uint32_t kResetSettleUs = 1000;

        /* Stops the HALO core and resets it
         * @io      Register access for the amplifier
         * @state   Driver state; DSP readiness is cleared before the first transfer
         * @delayUs Busy-wait function that takes microseconds
         *
         * The reset is attempted even when clearing the enable bit failed.
         *
         * @return *true* if both writes succeeded and the core reads back as disabled, *false* otherwise
         */
        static bool halt(core::RegisterIO& io, RuntimeState& state, void (*delayUs)(uint32_t)) {
            if (!delayUs) {
                return false;
            }
            state.dspAlive = false;
            state.dspMode = false;
            const bool halted = io.updateBits(registers::kRegDsp1CcmCoreControl, registers::kValHaloCoreEnable, 0);
            const bool reset =
                io.updateBits(registers::kRegDsp1CoreSoftReset, registers::kValDspCoreSoftReset, registers::kValDspCoreSoftReset);
            delayUs(kResetSettleUs);
            uint32_t core = 0;
            return halted && reset && io.read(registers::kRegDsp1CcmCoreControl, &core) && !(core & registers::kValHaloCoreEnable);
        }

        /* Reads the violation and scratch registers
         * @io    Register access for the amplifier
         * @fault Receives the values; registers after a failed read keep their old value
         *
         * @return *true* if every register was read, *false* otherwise
         */
        static bool readFaultRegisters(core::RegisterIO& io, DSPFaultRegisters& fault) {
            using namespace registers;
            return io.read(kRegDsp1MpuXmVioStatus, &fault.xmStatus) && io.read(kRegDsp1MpuXmVioAddr, &fault.xmAddress) &&
                   io.read(kRegDsp1MpuYmVioStatus, &fault.ymStatus) && io.read(kRegDsp1MpuYmVioAddr, &fault.ymAddress) &&
                   io.read(kRegDsp1MpuPmVioStatus, &fault.pmStatus) && io.read(kRegDsp1MpuPmVioAddr, &fault.pmAddress) &&
                   io.read(kRegDsp1Scratch1, &fault.scratch[0]) && io.read(kRegDsp1Scratch2, &fault.scratch[1]) &&
                   io.read(kRegDsp1Scratch3, &fault.scratch[2]) && io.read(kRegDsp1Scratch4, &fault.scratch[3]);
        }
    };

}
