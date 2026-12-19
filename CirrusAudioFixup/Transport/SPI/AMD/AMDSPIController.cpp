#include "AMDSPIController.hpp"
#include <kern/clock.h>
#include <libkern/c++/OSString.h>
#include <mach/mach_time.h>
namespace cirrus::transport::amd {
    uint8_t AMDSPIController::MMIOWindow::read8(uint32_t o) {
        uint8_t v = base[o];
        OSSynchronizeIO();
        return v;
    }
    void AMDSPIController::MMIOWindow::write8(uint32_t o, uint8_t v) {
        base[o] = v;
        OSSynchronizeIO();
    }
    uint32_t AMDSPIController::MMIOWindow::read32(uint32_t o) {
        uint32_t v = *reinterpret_cast<volatile uint32_t*>(base + o);
        OSSynchronizeIO();
        return v;
    }
    void AMDSPIController::MMIOWindow::write32(uint32_t o, uint32_t v) {
        *reinterpret_cast<volatile uint32_t*>(base + o) = v;
        OSSynchronizeIO();
    }
    uint64_t AMDSPIController::MMIOWindow::nowUs() {
        uint64_t ns = 0;
        absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
        return ns / 1000;
    }
    bool AMDSPIController::providerIsD0() const {
        if (!mProvider) {
            return false;
        }
        // Missing _PSC is legal. The owning service must still order all power
        // resources before bind/resume and call suspend before removing power.
        if (mProvider->validateObject("_PSC") != kIOReturnSuccess) {
            return true;
        }
        UInt32 state = 0;
        return mProvider->evaluateInteger("_PSC", &state) == kIOReturnSuccess && state == 0;
    }
    bool AMDSPIController::resolveRevision(IOACPIPlatformDevice* provider, AMDSPIRevision& revision) {
        if (!provider) {
            return false;
        }
        OSObject* object = nullptr;
        const auto result = provider->evaluateObject("_HID", &object);
        auto* hid = OSDynamicCast(OSString, object);
        bool supported = false;
        if (result == kIOReturnSuccess && hid) {
            if (hid->isEqualTo("AMDI0061")) {
                supported = true;
                revision = AMDSPIRevision::V1;
            } else if (hid->isEqualTo("AMDI0062")) {
                supported = true;
                revision = AMDSPIRevision::V2;
            }
        }
        if (object) {
            object->release();
        }
        return supported;
    }

    bool AMDSPIController::supportsProvider(IOACPIPlatformDevice* provider) {
        AMDSPIRevision revision{};
        return resolveRevision(provider, revision);
    }

    IOReturn AMDSPIController::bind(IOACPIPlatformDevice* provider, IOService* owner) {
        if (mProvider || mLock) {
            return kIOReturnBusy;
        }
        if (!provider || !owner) {
            return kIOReturnBadArgument;
        }
        AMDSPIRevision revision{};
        if (!resolveRevision(provider, revision)) {
            return kIOReturnUnsupported;
        }
        IOReturn result = kIOReturnSuccess;
        mLock = IOLockAlloc();
        if (!mLock) {
            return kIOReturnNoMemory;
        }
        mProvider = provider;
        mProvider->retain();
        mOwner = owner;
        if (provider->isOpen() || !provider->open(owner)) {
            provider->release();
            mProvider = nullptr;
            mOwner = nullptr;
            IOLockFree(mLock);
            mLock = nullptr;
            return kIOReturnExclusiveAccess;
        }
        if (!providerIsD0()) {
            shutdown();
            return kIOReturnNotReady;
        }
        mMap = provider->mapDeviceMemoryWithIndex(0);
        if (!mMap || mMap->getLength() < AMDSPIEngine::kMinimumWindowBytes || !mMap->getVirtualAddress() ||
            (mMap->getVirtualAddress() & 3) != 0) {
            shutdown();
            return kIOReturnNoResources;
        }
        mWindow.base = reinterpret_cast<volatile uint8_t*>(mMap->getVirtualAddress());
        result = mEngine.initialize(revision);
        if (result != kIOReturnSuccess) {
            shutdown();
            return result;
        }
        IOLockLock(mLock);
        mPowerAvailable = true;
        IOLockUnlock(mLock);
        return result;
    }
    IOReturn AMDSPIController::command(const SPIEndpoint& ep, const uint8_t* tx, size_t nt, uint8_t* rx, size_t nr) {
        if (!mLock) {
            return kIOReturnNotReady;
        }
        // The owner serializes lifecycle and borrowers. AML must never run under
        // the controller transaction lock; it may acquire unrelated IOKit locks.
        IOLockLock(mLock);
        const bool ready = mWindow.base && mPowerAvailable;
        IOLockUnlock(mLock);
        const bool powered = ready && providerIsD0();
        IOLockLock(mLock);
        IOReturn result = (powered && mWindow.base && mPowerAvailable) ? mEngine.command(ep, tx, nt, rx, nr) : kIOReturnNotReady;
        IOLockUnlock(mLock);
        return result;
    }
    void AMDSPIController::suspend() {
        if (!mLock) {
            return;
        }
        IOLockLock(mLock);
        mEngine.suspend();
        mPowerAvailable = false;
        IOLockUnlock(mLock);
    }
    IOReturn AMDSPIController::resume() {
        if (!mLock) {
            return kIOReturnNotReady;
        }
        IOLockLock(mLock);
        const bool hasWindow = mWindow.base != nullptr;
        IOLockUnlock(mLock);
        const bool powered = hasWindow && providerIsD0();
        IOLockLock(mLock);
        IOReturn result = (powered && mWindow.base) ? mEngine.resume() : kIOReturnNotReady;
        mPowerAvailable = result == kIOReturnSuccess;
        IOLockUnlock(mLock);
        return result;
    }
    void AMDSPIController::shutdown() {
        // The owner has stopped/joined clients; no caller can wait on this lock.
        bool hasPower = false;
        if (mLock) {
            IOLockLock(mLock);
            hasPower = mWindow.base && mPowerAvailable;
            IOLockUnlock(mLock);
        } else {
            hasPower = mWindow.base && mPowerAvailable;
        }
        const bool powered = hasPower && providerIsD0();
        if (mLock) {
            IOLockLock(mLock);
        }
        if (powered) {
            mEngine.shutdown();
        } else {
            mEngine.abandon();
        }
        mWindow.base = nullptr;
        mPowerAvailable = false;
        if (mLock) {
            IOLockUnlock(mLock);
        }
        if (mMap) {
            mMap->release();
            mMap = nullptr;
        }
        if (mProvider) {
            mProvider->close(mOwner);
            mProvider->release();
            mProvider = nullptr;
        }
        mOwner = nullptr;
        if (mLock) {
            IOLockFree(mLock);
            mLock = nullptr;
        }
    }
}
