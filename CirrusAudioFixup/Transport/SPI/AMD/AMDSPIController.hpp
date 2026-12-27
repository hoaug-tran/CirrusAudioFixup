// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "AMDSPIEngine.hpp"
#include <IOKit/acpi/IOACPIPlatformDevice.h>
namespace cirrus::transport::amd {
    /* AMD SPI controller described by ACPI
     *
     * Opens the ACPI device and maps its registers. It never changes the power state,
     * so the device must already be in D0. The owner serializes *bind*, *suspend*,
     * *resume* and *shutdown*.
     */
    class AMDSPIController final : public SPIController {
      public:
        AMDSPIController() : mEngine(mWindow) {}
        ~AMDSPIController() override { shutdown(); }
        AMDSPIController(const AMDSPIController&) = delete;
        AMDSPIController& operator=(const AMDSPIController&) = delete;

        /* @return *true* if _HID is a supported ACPI ID */
        static bool supportsProvider(IOACPIPlatformDevice* provider);
        /* @return *kIOReturnSuccess* on success, *kIOReturnNotReady* if the device is not in D0, an error code otherwise */
        IOReturn bind(IOACPIPlatformDevice* provider, IOService* owner);
        void suspend();
        IOReturn resume();
        void shutdown();
        size_t maxTransferBytes() const override { return AMDSPIEngine::kFIFOBytes; }
        IOReturn exchange(const SPIEndpoint&, const uint8_t*, uint8_t*, size_t) override { return kIOReturnUnsupported; }
        IOReturn command(const SPIEndpoint&, const uint8_t*, size_t, uint8_t*, size_t) override;

      private:
        class MMIOWindow final : public RegisterWindow {
          public:
            ~MMIOWindow() override = default;
            volatile uint8_t* base{nullptr};
            uint8_t read8(uint32_t) override;
            void write8(uint32_t, uint8_t) override;
            uint32_t read32(uint32_t) override;
            void write32(uint32_t, uint32_t) override;
            uint64_t nowUs() override;
            void delayUs(uint32_t us) override { IODelay(us); }
        };
        /* @return *true* if _PSC reports D0 or does not exist */
        bool providerIsD0() const;
        static bool resolveRevision(IOACPIPlatformDevice* provider, AMDSPIRevision& revision);
        MMIOWindow mWindow;
        AMDSPIEngine mEngine;
        IOACPIPlatformDevice* mProvider{nullptr};
        IOService* mOwner{nullptr};
        IOMemoryMap* mMap{nullptr};
        IOLock* mLock{nullptr};
        bool mPowerAvailable{false};
    };
}
