// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include "Core/AmplifierDevice.hpp"
#include "Core/RegisterIO.hpp"
#include "Devices/Amplifiers/CS35L41/Hardware/OTPMap.hpp"
#include "Devices/Amplifiers/CS35L41/Hardware/Registers.hpp"
#include "Devices/Amplifiers/CS35L41/PowerConfiguration.hpp"
#include "Devices/Amplifiers/CS35L41/SignalRouting.hpp"
#include "Support/BitUtils.hpp"
#include "Support/Delay.hpp"
#include "Support/Logging.hpp"
#include <IOKit/IOLib.h>

namespace cirrus::devices::amplifiers::cs35l41 {

    constexpr uint8_t kNoI2cAddress = 0xFF;
    constexpr uint8_t kMaximumSevenBitAddress = 0x7F;
    constexpr unsigned kSoftwareResetSettleUs = 3000;
    constexpr uint32_t kOtpBootTimeoutMs = 100;

    /* Register sequences of the CS35L41 that need neither firmware nor the audio route */
    class CS35L41Device final : public core::AmplifierDevice {
      private:
        const char* mName{"unknown"};
        core::BusEndpoint mEndpoint{};
        uint32_t mDeviceId{0};
        uint32_t mRevisionId{0};
        bool mPresent{false};

      public:
        /* @address 7-bit I2C address */
        CS35L41Device(const char* name, uint8_t address) : mName(name) { mEndpoint.i2cAddress = address; }
        CS35L41Device(const char* name, core::BusEndpoint endpoint) : mName(name), mEndpoint(endpoint) {}

        const char* name() const override { return mName; }
        uint8_t address() const override {
            return mEndpoint.transport == core::BusTransportType::I2C && !mEndpoint.tenBitAddress &&
                           mEndpoint.i2cAddress <= kMaximumSevenBitAddress
                       ? uint8_t(mEndpoint.i2cAddress)
                       : kNoI2cAddress;
        }
        core::BusEndpoint endpoint() const override { return mEndpoint; }
        uint32_t deviceId() const { return mDeviceId; }
        uint32_t revisionId() const { return mRevisionId; }

        bool isPresent() const { return mPresent; }

        bool probe(core::RegisterIO& io) override {
            uint32_t devid = 0;
            uint32_t revid = 0;
            if (!io.read(registers::kRegDeviceId, &devid) || !io.read(registers::kRegRevisionId, &revid)) {
                return false;
            }
            mDeviceId = devid;
            mRevisionId = revid;

            mPresent = (devid == registers::kValDeviceId);
            return mPresent;
        }

        core::AmplifierDevice::InitResult initialize(core::RegisterIO& io) override {
            if (!mPresent) {
                return core::AmplifierDevice::InitResult::DeviceNotFound;
            }

            if (!io.write(registers::kRegSoftwareReset, registers::kValSoftwareReset)) {
                return core::AmplifierDevice::InitResult::ResetFailed;
            }

            support::delayUs(kSoftwareResetSettleUs);

            if (!maskInterrupts(io)) {
                return core::AmplifierDevice::InitResult::ResetFailed;
            }

            if (!io.pollBit(registers::kRegIrq1Status4, registers::kMaskOtpBootDone, registers::kMaskOtpBootDone, kOtpBootTimeoutMs)) {
                return core::AmplifierDevice::InitResult::BootTimeout;
            }

            uint32_t otpStatus = 0;
            if (!io.read(registers::kRegIrq1Status3, &otpStatus)) {
                return core::AmplifierDevice::InitResult::ResetFailed;
            }

            if (otpStatus & registers::kMaskOtpBootError) {
                return core::AmplifierDevice::InitResult::BootError;
            }

            return core::AmplifierDevice::InitResult::Success;
        }

        /* Masks all interrupt sources. Every mask is written, even after a failed write.
         *
         * @return *true* if all writes succeeded, *false* otherwise
         */
        static bool maskInterrupts(core::RegisterIO& io) {
            using namespace registers;
            const uint32_t masks[] = {kRegIrq1Mask1, kRegIrq1Mask2, kRegIrq1Mask3, kRegIrq1Mask4,
                                      kRegIrq2Mask1, kRegIrq2Mask2, kRegIrq2Mask3, kRegIrq2Mask4};
            bool ok = true;
            for (const uint32_t mask : masks) {
                ok = io.write(mask, kValAllIrqsMasked) && ok;
            }
            return ok;
        }

        /* Selects the serial port bit clock as PLL input and a sample rate of 48 kHz
         * @locked Receives the current lock status, may be *null*
         *
         * The PLL can only lock while the HDA controller drives the bit clock.
         *
         * @return *true* if all transfers succeeded, whether or not the PLL is locked
         */
        bool setupPLL(core::RegisterIO& io, bool* locked) {
            bool ok = true;
            ok = io.write(registers::kRegPllClockControl, registers::kValPllBclkInput) && ok;
            ok = io.write(registers::kRegDspClockControl, registers::kValDspClockEnable) && ok;
            ok = io.write(registers::kRegGlobalClockControl, registers::kValGlobalSampleRate48k) && ok;
            if (!ok) {
                return false;
            }

            uint32_t sts = 0;
            if (!io.read(registers::kRegIrq1RawStatus3, &sts)) {
                return false;
            }
            if (locked) {
                *locked = (sts & registers::kMaskPllLock) != 0;
            }
            return true;
        }

        /* Configures the audio serial port and the signal path, with the output muted
         * @isRight           *true* to play the second slot of the stream, *false* for the first
         * @firmwareValidated *true* to route the audio through the DSP
         * @power             Boost converter, which affects the monitored supply
         *
         * @return *true* if all transfers succeeded, *false* otherwise
         */
        bool setupASP(core::RegisterIO& io, bool isRight, bool firmwareValidated,
                      const PowerConfiguration& power = kLegacyPowerConfiguration) {
            using namespace registers;
            const SignalRouting routing = signalRouting(firmwareValidated, power);
            bool ok = true;
            ok = io.write(kRegSerialPortRateControl, kValSerialPortBclk3072k) && ok;
            ok = io.write(kRegSerialPortFormat, kValSerialPortFormatI2S) && ok;
            ok = io.write(kRegSerialPortTxWordLength, kValSerialPortWordLength24) && ok;
            ok = io.write(kRegSerialPortRxWordLength, kValSerialPortWordLength24) && ok;
            ok = io.write(kRegAmplifierGainControl, 0) && ok;
            ok = io.write(kRegDacPcm1Source, routing.dacSource) && ok;
            ok = io.write(kRegAspTx1Source, kSourceVoltageMonitor) && ok;
            ok = io.write(kRegAspTx2Source, kSourceCurrentMonitor) && ok;
            ok = io.write(kRegAspTx3Source, routing.aspTx3Source) && ok;
            ok = io.write(kRegAspTx4Source, routing.aspTx4Source) && ok;
            ok = io.write(kRegDsp1Rx1Source, routing.dspRx1Source) && ok;
            ok = io.write(kRegDsp1Rx2Source, routing.dspRx2Source) && ok;
            ok = io.write(kRegDsp1Rx3Source, routing.dspRx3Source) && ok;
            ok = io.write(kRegDsp1Rx4Source, routing.dspRx4Source) && ok;
            ok = io.write(kRegDsp1Rx5Source, routing.dspRx5Source) && ok;
            ok = io.write(kRegDsp1Rx6Source, routing.dspRx6Source) && ok;
            ok = io.write(kRegSerialPortHighImpedanceControl, routing.highImpedanceControl) && ok;
            ok = io.write(kRegSerialPortEnables, routing.serialPortEnables) && ok;

            uint32_t rxSlotVal = 0;
            if (!io.read(kRegSerialPortFrameRxSlot, &rxSlotVal)) {
                return false;
            }
            rxSlotVal &= ~kMaskAspRx1Slot;
            rxSlotVal |= (isRight ? 1 : 0);
            ok = io.write(kRegSerialPortFrameRxSlot, rxSlotVal) && ok;

            return ok;
        }

        /* Unlock and lock the protected test registers. @return *true* if both key writes succeeded */
        bool unlockTestKey(core::RegisterIO& io) {
            return io.write(registers::kRegTestKeyControl, registers::kValTestKeyUnlock1) &&
                   io.write(registers::kRegTestKeyControl, registers::kValTestKeyUnlock2);
        }

        bool lockTestKey(core::RegisterIO& io) {
            return io.write(registers::kRegTestKeyControl, registers::kValTestKeyLock1) &&
                   io.write(registers::kRegTestKeyControl, registers::kValTestKeyLock2);
        }

        /* Copies the factory trim values from the OTP memory to their registers
         *
         * The test registers must be unlocked.
         *
         * @return *true* on success, *false* if the OTP layout is unknown or a transfer failed
         */
        bool unpackOTP(core::RegisterIO& io) {
            const OtpMapElement* otpMapMatch = nullptr;
            const OtpPackedElement* otpMap;
            int bitOffset, wordOffset;
            uint32_t otpVal;
            uint32_t otpIdReg;
            uint32_t otpMem[kOtpWordCount];

            if (!io.read(registers::kRegOtpId, &otpIdReg)) {
                return false;
            }

            for (size_t mapIdx = 0; mapIdx < support::arraySize(kCs35l41OtpMapEntries); mapIdx++) {
                if (kCs35l41OtpMapEntries[mapIdx].id == otpIdReg) {
                    otpMapMatch = &kCs35l41OtpMapEntries[mapIdx];
                    break;
                }
            }

            if (!otpMapMatch) {
                return false;
            }

            uint8_t otpRawBuf[kOtpWordCount * sizeof(uint32_t)];
            if (!io.bulkRead(registers::kRegOtpMemory, otpRawBuf, sizeof(otpRawBuf))) {
                return false;
            }

            for (int memIdx = 0; memIdx < kOtpWordCount; memIdx++) {
                otpMem[memIdx] = (uint32_t(otpRawBuf[memIdx * 4]) << 24) | (uint32_t(otpRawBuf[memIdx * 4 + 1]) << 16) |
                                 (uint32_t(otpRawBuf[memIdx * 4 + 2]) << 8) | uint32_t(otpRawBuf[memIdx * 4 + 3]);
            }

            otpMap = otpMapMatch->map;
            bitOffset = otpMapMatch->bitOffset;
            wordOffset = otpMapMatch->wordOffset;

            for (size_t elemIdx = 0; elemIdx < otpMapMatch->elementCount; elemIdx++) {
                if (wordOffset >= kOtpWordCount) {
                    return false;
                }
                if (bitOffset + otpMap[elemIdx].size - 1 >= 32) {
                    // The field continues in the next word.
                    if (wordOffset + 1 >= kOtpWordCount) {
                        return false;
                    }
                    otpVal = (otpMem[wordOffset] & support::genMask(31, bitOffset)) >> bitOffset;
                    otpVal |= (otpMem[++wordOffset] & support::genMask(bitOffset + otpMap[elemIdx].size - 33, 0)) << (32 - bitOffset);
                    bitOffset += otpMap[elemIdx].size - 32;
                } else if (bitOffset + otpMap[elemIdx].size - 1 >= 0) {
                    otpVal = (otpMem[wordOffset] & support::genMask(bitOffset + otpMap[elemIdx].size - 1, bitOffset)) >> bitOffset;
                    bitOffset += otpMap[elemIdx].size;
                } else {
                    otpVal = 0;
                }

                if (bitOffset == 32) {
                    bitOffset = 0;
                    wordOffset++;
                }

                if (otpMap[elemIdx].reg != 0) {
                    if (!io.updateBits(otpMap[elemIdx].reg,
                                       support::genMask(otpMap[elemIdx].shift + otpMap[elemIdx].size - 1, otpMap[elemIdx].shift),
                                       otpVal << otpMap[elemIdx].shift)) {
                        return false;
                    }
                }
            }
            return true;
        }

        /* Sets direction and function of the GPIO pads
         * @gpio1Function  High impedance, or GPIO to drive the VSPK switch
         * @gpio2Function  High impedance, or the open-drain interrupt output
         * @configureGPIO1 *true* to set the function of GPIO1, *false* to keep it
         *
         * @return *true* on success, *false* for an unsupported function or a failed transfer
         */
        bool setupGPIO(core::RegisterIO& io, uint8_t gpio1Function = registers::kGpioFunctionHighImpedance,
                       uint8_t gpio2Function = registers::kGpio2FunctionInterruptOpenDrain, bool configureGPIO1 = false) {
            using namespace registers;
            if ((gpio1Function != kGpioFunctionHighImpedance && gpio1Function != kGpio1FunctionGpio) ||
                (gpio2Function != kGpioFunctionHighImpedance && gpio2Function != kGpio2FunctionInterruptOpenDrain)) {
                return false;
            }
            const bool switchOutput = configureGPIO1 && gpio1Function == kGpio1FunctionGpio;
            bool ok = io.updateBits(kRegGpio1Control1, kMaskGpioDirectionAndPolarity, switchOutput ? 0 : kGpioDirectionInput);
            ok = io.updateBits(kRegGpio2Control1, kMaskGpioDirectionAndPolarity, kGpioDirectionInput) && ok;
            if (configureGPIO1) {
                ok = io.updateBits(kRegGpioPadControl, kMaskGpio1Function, uint32_t(gpio1Function) << kShiftGpio1Function) && ok;
            }
            return io.updateBits(kRegGpioPadControl, kMaskGpio2Function, uint32_t(gpio2Function) << kShiftGpio2Function) && ok;
        }

        bool startPlayback(core::RegisterIO&) override {
            // Playback also depends on the firmware, the route and the other amplifier. CS35L41Driver starts it.
            return false;
        }

        bool stopPlayback(core::RegisterIO& io) override {
            // Mutes and disables the output stage only. Playback::shutdown also turns off the boost converter.
            bool ok = io.write(registers::kRegAmplifierGainControl, 0);
            ok = io.write(registers::kRegAmplifierDigitalVolumeControl, registers::kValMutedDigitalVolume) && ok;
            return io.updateBits(registers::kRegPowerControl2, registers::kMaskAmpEnable, 0) && ok;
        }

        bool powerDown(core::RegisterIO& io) override {
            const bool muted = stopPlayback(io);
            uint32_t global = 0, power = 0;
            const bool idle = io.read(registers::kRegPowerControl1, &global) && io.read(registers::kRegPowerControl2, &power) &&
                              !(global & registers::kMaskGlobalEnable) && !(power & registers::kMaskActivePowerFields);
            return muted && idle;
        }

        bool isAlive(core::RegisterIO& io) override {
            uint32_t val = 0;

            return io.read(registers::kRegDeviceId, &val) && val == registers::kValDeviceId;
        }
    };

}
