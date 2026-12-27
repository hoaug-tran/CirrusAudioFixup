// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include "Transport/SPI/Intel/LPSSSPIEngine.hpp"
#include <IOKit/IOService.h>
#include <IOKit/pci/IOPCIDevice.h>
#if defined(KERNEL)
#include "Diagnostics/PropertyPublishing.hpp"
#include "Support/Logging.hpp"
#include "Transport/SPI/Intel/IntelSPIChipSelects.hpp"
#endif

namespace cirrus::transport::intel {

    /* Intel LPSS SPI controller on the PCI bus
     *
     * Opens the PCI device, keeps it in D0 through a power management child and runs
     * the transfers. The owner serializes *bind*, *suspend*, *resume* and *shutdown*
     * and stops all users before *shutdown*. Transfers have their own lock.
     */
    class IntelLPSSSPIController final : public SPIController {
      public:
        IntelLPSSSPIController() : mEngine(mWindow) {}
        IntelLPSSSPIController(const IntelLPSSSPIController&) = delete;
        IntelLPSSSPIController& operator=(const IntelLPSSSPIController&) = delete;
        ~IntelLPSSSPIController() override;

        /* Opens the PCI device and requests power for it
         * @pci PCI device of the controller
         * @owner Service that opens the device and receives the diagnostics
         *
         * @return *kIOReturnSuccess* once the controller is ready, *kIOReturnNotReady* while *powerPending* is set,
         *         an error code otherwise. *bindFailureReason* explains it.
         */
        IOReturn bind(IOPCIDevice* pci, IOService* owner);
        /* Continues a *bind* or *resume* that waits for power. Returns the same codes as *bind*. */
        IOReturn continueBind();
        bool powerPending() const { return mPowerPending; }
#if defined(KERNEL)
        // GPIO access, see IntelSPIChipSelects.
        IOReturn prepareGPIOGroup(IOACPIPlatformDevice* source, const char* property) {
            return mChipSelects.prepareGPIOGroup(source, property);
        }
        IOReturn writeGPIOGroup(bool level);
        IOReturn readGPIO(IOACPIPlatformDevice* source, const char* property, size_t index, uint32_t& value) {
            return mChipSelects.readGPIO(source, property, index, value);
        }
        /* Sets up the GPIO chip selects of the controller and publishes them */
        IOReturn configureChipSelects(IOACPIPlatformDevice* controller, IOService* owner) {
            traceStage(owner, "CHIP_SELECT_BIND_BEGIN");
            const auto result = mChipSelects.bind(controller, owner, traceStage, gCirrusDebug);
            traceStage(owner, "CHIP_SELECT_BIND_END", result);
            if (owner) {
                diagnostics::publishNumber(*owner, "Cirrus_Intel_SPI_GPIO_Bind_Return", result);
                diagnostics::publishNumber(*owner, "Cirrus_Intel_SPI_CS_Map_Count", mChipSelects.count());
                for (size_t i = 0; i < mChipSelects.count(); ++i) {
                    char key[64]{};
                    snprintf(key, sizeof(key), "Cirrus_Intel_SPI_CS_%u_Source", unsigned(i));
                    owner->setProperty(key, mChipSelects.usesGPIO(i) ? "GPIO" : "NATIVE_OR_UNRESOLVED");
                    snprintf(key, sizeof(key), "Cirrus_Intel_SPI_CS_%u_GPIO_Pin", unsigned(i));
                    diagnostics::publishNumber(*owner, key, mChipSelects.pin(i));
                }
            }
            return result;
        }
#endif
        const char* bindFailureReason() const { return mBindFailureReason; }
        // Register values found by *bind*, for diagnostics.
        uint32_t initialCapabilities() const { return mEngine.initialCapabilities(); }
        uint32_t initialStatus() const { return mEngine.initialStatus(); }
        uint32_t initialClock() const { return mEngine.initialClock(); }
        uint32_t preparedClock() const { return mEngine.preparedClock(); }
        uint32_t initialClockGate() const { return mEngine.initialClockGate(); }
        /* Restores the registers and closes the PCI device */
        void shutdown();
        /* @return *true* if the controller is powered and its chip selects can be used */
        bool accessible();
        /* Stops the engine and drops the power request. Must run before the PCI device leaves D0. */
        void suspend();
        /* @return *kIOReturnSuccess* once the controller is ready, *kIOReturnNotReady* while *powerPending* is set */
        IOReturn resume();
        size_t maxTransferBytes() const override { return LPSSSPIEngine::kMaxFrameBytes; }
        IOReturn exchange(const SPIEndpoint& endpoint, const uint8_t* tx, uint8_t* rx, size_t length) override;
        IOReturn writeSequence(const SPIEndpoint& endpoint, const uint8_t* frames, size_t frameBytes, size_t count,
                               uint32_t delayUs) override;

      private:
        /* Access to BAR0. With *capture* set it records the last accesses for *publish*. */
        class MMIOWindow final : public RegisterWindow {
          public:
            static constexpr uint32_t kMaxAccesses = 64;

            volatile uint8_t* base{nullptr};
            IOService* owner{nullptr};
            bool capture{false}, initializing{false};
            struct Access {
                uint32_t offset{0}, value{0};
                bool write{false};
            };
            Access accesses[kMaxAccesses]{};
            uint64_t accessCount{0};
            const char* lastPhase{"NONE"};
            const char* firstFailedPhase{nullptr};
            IOReturn firstPhaseReturn{kIOReturnSuccess};
            void record(uint32_t offset, uint32_t value, bool write) {
                if (!capture) {
                    return;
                }
                accesses[accessCount % kMaxAccesses] = {offset, value, write};
                ++accessCount;
            }
            void publish() const;
            uint32_t read32(uint32_t offset) override;
            void write32(uint32_t offset, uint32_t value) override;
            uint64_t nowUs() override;
            void stage(const char*, IOReturn = kIOReturnSuccess) override;
            void delayUs(uint32_t delay) override { IODelay(delay); }
        };

        bool identityMatches() const;
        /* @return Offset of the PCI power management capability, *0* if there is none */
        uint8_t powerCapability() const;
        /* @return *true* if the device is present and in D0, or has no power management capability */
        bool pciIsD0() const;
        bool memoryEnabled() const;
        /* @return *true* if BAR0 is mapped and can be accessed */
        bool registersReady() const;
        /* Creates the power management child that keeps the PCI device powered */
        IOReturn createPowerClient();
        /* Requests power, or checks a pending request. Called repeatedly until *mPowerPending* is cleared. */
        IOReturn acquirePower();
        /* Writes D0 to PMCSR
         * @pmcsrOffset Offset of PMCSR in the configuration space
         * @before Current value of PMCSR
         * @attempt Number of the poll, for diagnostics
         */
        IOReturn enterD0(uint8_t pmcsrOffset, uint16_t before, unsigned attempt);
        /* Enables memory access and restores the engine after a power change. Needs *mLock*. */
        IOReturn restoreEngine();
        void publishPowerSnapshot(const char* phase, unsigned attempt, IOReturn result, uint64_t startedNs);
        void publishTransactionEvidence(const char* prefix, const LPSSSPIEngine::TransactionEvidence& evidence);
        void releasePower();
        static void traceStage(IOService* owner, const char* stage, IOReturn result = kIOReturnSuccess);
        uint16_t mDeviceId{0};
        LPSSSPIProfile mProfile{};
        MMIOWindow mWindow;
        LPSSSPIEngine mEngine;
#if defined(KERNEL)
        IntelSPIChipSelects mChipSelects;
#endif
        IOPCIDevice* mPCI{nullptr};
        IOService* mOwner{nullptr};
        IOService* mPowerClient{nullptr};
        uint64_t mPowerStartedNs{0};
        unsigned mPowerSamples{0};
        bool mPowerPending{false};
        bool mSuspended{false};
        IOPMPowerState mPowerStates[2]{};
        IOMemoryMap* mMap{nullptr};
        IOLock* mLock{nullptr};
        // Memory access bit before *bind*, restored by *shutdown*.
        bool mMemoryWasEnabled{false};
        bool mMemoryChanged{false};
        // One bit for each chip select whose first transfer was published.
        uint32_t mTracedSelects{0};
        const char* mBindFailureReason{"NONE"};
    };

}
