// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Platform/ACPI/ACPIGPIOAccess.hpp"
#include "Platform/ACPI/ACPII2CResources.hpp"
#include "Platform/ACPI/ACPIPlatformProperties.hpp"
namespace cirrus::transport {
    /* ACPI data of an I2C amplifier, used while its board is being discovered
     *
     * *load* reads the _CRS and _DSD of the ACPI device behind a VoodooI2C device nub.
     * The endpoints point to a path stored here, so discovery must copy what it keeps.
     */
    class I2CPlatformResources final : public platform::BoardDiscoveryContext::GPIOAccess {
        IOACPIPlatformDevice* mACPI{nullptr};
        IOService* mOwner{nullptr};
        OSData* mCRSData{nullptr};
        IOReturn mCRSReturn{kIOReturnNotReady};
        const char* mCRSObjectType{"NONE"};
        bool mResetExecuted{false};
        char mPath[kACPIPathBytes]{};

      public:
        ~I2CPlatformResources() override {
            OSSafeReleaseNULL(mCRSData);
            OSSafeReleaseNULL(mACPI);
        }
        void setDiagnosticOwner(IOService* owner) { mOwner = owner; }
        bool resetExecuted() const { return mResetExecuted; }
        IOReturn crsReturn() const { return mCRSReturn; }
        const char* crsObjectType() const { return mCRSObjectType; }
        OSData* crsData() const { return mCRSData; }
        bool readResource(uint32_t resource, uint32_t pin, bool low, uint32_t& value) override {
            return readACPIGPIOInput(mACPI, resource, pin, low, mOwner, value);
        }
        bool read(const char* property, size_t index, uint32_t& value) override {
            auto* values = OSDynamicCast(OSArray, properties.get(property));
            ACPIGPIOReference reference;
            if (index >= countGPIOReferences(values) ||
                !readGPIOReference(values, unsigned(index) * ACPIGPIOReference::kFields, reference)) {
                return false;
            }
            auto* source = resolveACPIReference(mACPI, values->getObject(unsigned(index) * ACPIGPIOReference::kFields));
            const bool result = readACPIGPIOInput(source, reference.resource, reference.pin, reference.activeLow, mOwner, value);
            OSSafeReleaseNULL(source);
            return result;
        }
        bool reset(const char* property, int32_t resourceIndex) override {
            mResetExecuted = false;
            if (!property) {
                if (resourceIndex < 0) {
                    return false;
                }
                mResetExecuted = pulseACPIGPIOReset(mACPI, uint32_t(resourceIndex), 0, true, mOwner);
                return mResetExecuted;
            }
            auto* values = OSDynamicCast(OSArray, properties.get(property));
            const unsigned references = countGPIOReferences(values);
            // All amplifiers must share one reset line. Check every reference before touching the hardware.
            IOACPIPlatformDevice* source = nullptr;
            ACPIGPIOReference shared;
            for (unsigned i = 0; i < references; ++i) {
                ACPIGPIOReference reference;
                auto* candidate = resolveACPIReference(mACPI, values->getObject(i * ACPIGPIOReference::kFields));
                const bool valid = candidate && readGPIOReference(values, i * ACPIGPIOReference::kFields, reference) &&
                                   (!source || (source == candidate && shared.resource == reference.resource &&
                                                shared.pin == reference.pin && shared.activeLow == reference.activeLow));
                if (!valid) {
                    OSSafeReleaseNULL(candidate);
                    OSSafeReleaseNULL(source);
                    return false;
                }
                if (!source) {
                    source = candidate;
                    shared = reference;
                } else {
                    candidate->release();
                }
            }
            if (!source) {
                return false;
            }
            mResetExecuted = pulseACPIGPIOReset(source, shared.resource, shared.pin, shared.activeLow, mOwner);
            source->release();
            return mResetExecuted;
        }
        core::BusEndpoint endpoints[ACPII2CResources::kCapacity]{};
        size_t count{0};
        ACPIDeviceProperties properties;
        /* Reads the resources of an I2C device
         * @provider VoodooI2C device nub
         * @reason Receives the result code published in the I/O Registry
         *
         * @return *true* if the nub matches one of the I2C resources and _DSD is usable or absent
         */
        bool load(IOService* provider, const char*& reason) {
            count = 0;
            mResetExecuted = false;
            mCRSReturn = kIOReturnNotReady;
            mCRSObjectType = "NONE";
            OSSafeReleaseNULL(mCRSData);
            OSSafeReleaseNULL(mACPI);
            reason = "I2C_ACPI_DEVICE_UNAVAILABLE";
            auto* acpi = provider ? support::acpiDeviceCast(provider->getProperty("acpi-device")) : nullptr;
            if (!acpi) {
                return false;
            }
            reason = "I2C_ACPI_RESOURCES_INVALID";
            OSObject* object = nullptr;
            const auto result = acpi->evaluateObject("_CRS", &object);
            mCRSReturn = result;
            mCRSObjectType = ACPIDeviceProperties::objectType(object);
            auto* bytes = OSDynamicCast(OSData, object);
            if (bytes) {
                mCRSData = bytes;
                mCRSData->retain();
            }
            ACPII2CResources resources;
            const bool valid = result == kIOReturnSuccess && bytes &&
                               parseACPII2CResources(static_cast<const uint8_t*>(bytes->getBytesNoCopy()), bytes->getLength(), resources);
            OSSafeReleaseNULL(object);
            if (!valid) {
                return false;
            }
            auto* address = OSDynamicCast(OSNumber, provider->getProperty("i2cAddress"));
            auto* width = OSDynamicCast(OSNumber, provider->getProperty("addrWidth"));
            bool matched = false;
            for (size_t i = 0; i < resources.count; ++i) {
                matched |= address && width && address->unsigned64BitValue() == resources.endpoints[i].address &&
                           width->unsigned64BitValue() == (resources.endpoints[i].tenBit ? 10U : 7U);
            }
            int length = sizeof(mPath);
            if (!matched || !provider->getPath(mPath, &length, gIOServicePlane)) {
                reason = "I2C_PROVIDER_ENDPOINT_UNMATCHED";
                return false;
            }
            if (properties.load(acpi) != kIOReturnSuccess && !properties.missingNativeMetadata()) {
                reason = properties.reason();
                return false;
            }
            mACPI = acpi;
            mACPI->retain();
            count = resources.count;
            for (size_t i = 0; i < count; ++i) {
                endpoints[i] = {core::BusTransportType::I2C, mPath, resources.endpoints[i].address, resources.endpoints[i].tenBit};
            }
            reason = "I2C_ACPI_RESOURCES_RESOLVED";
            return true;
        }
    };
}
