// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Platform/ACPI/ACPIEvaluation.hpp"
#include "Platform/ACPI/ACPIPowerState.hpp"
#include "Platform/ACPI/ACPIRegistry.hpp"
#include <IOKit/acpi/IOACPIPlatformDevice.h>
#include <libkern/c++/OSArray.h>
#include <libkern/c++/OSData.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSString.h>

namespace cirrus::transport {
    // Property that holds the board data added by ACPIBoardMetadata.
    inline constexpr const char* kBoardMetadataProperty = "Cirrus_Board_Metadata";

    /* Device properties from _DSD, completed by board data of the kext
     *
     * *get* searches _DSD first. Board data only fills in what the firmware lacks.
     * Returned objects belong to this instance.
     */
    class ACPIDeviceProperties {
        static constexpr unsigned kMaxMetadataNodes = 16;
        static constexpr unsigned kMaxProperties = 128;
        // The root holds UUID and package pairs.
        static constexpr unsigned kMaxRootObjects = 64;

      public:
        ACPIDeviceProperties() = default;
        ACPIDeviceProperties(const ACPIDeviceProperties&) = delete;
        ACPIDeviceProperties& operator=(const ACPIDeviceProperties&) = delete;
        ~ACPIDeviceProperties() {
            OSSafeReleaseNULL(mFallback);
            OSSafeReleaseNULL(mObject);
        }
        const char* reason() const { return mReason; }
        IOReturn validationReturn() const { return mValidationReturn; }
        IOReturn evaluationReturn() const { return mEvaluationReturn; }
        unsigned failureIndex() const { return mFailureIndex; }
        OSObject* object() const { return mObject; }
        bool hasNativeProperties() const { return mProperties != nullptr; }
        /* Tells whether board data may replace the missing _DSD
         *
         * @return *true* if the device has no _DSD or it cannot be read on this system,
         *         *false* if _DSD was read or is malformed
         */
        bool missingNativeMetadata() const {
            const bool validationAbsent = ACPIPowerTransition::isAbsentReturn(mValidationReturn);
            const bool evaluationAbsent = !strcmp(mReason ? mReason : "", "DSD_EVALUATION_FAILED") &&
                                          (mEvaluationReturn == kIOReturnNotFound || mEvaluationReturn == kIOReturnLockedWrite);
            const bool interpreterAbsent =
                mReason && (!strcmp(mReason, "DSD_INTERPRETER_UNAVAILABLE") || !strcmp(mReason, "DSD_INTERPRETER_HANDLE_NOT_FOUND"));
            return !mObject && (validationAbsent || evaluationAbsent || interpreterAbsent);
        }
        /* @return Value of the property, *nullptr* if neither source has it */
        OSObject* get(const char* name) const {
            if (!name) {
                return nullptr;
            }
            OSArray* sources[]{mProperties, mFallback};
            for (auto* entries : sources) {
                for (unsigned i = 0; entries && i < entries->getCount(); ++i) {
                    auto* key = pairKey(entries->getObject(i));
                    if (!key) {
                        return nullptr;
                    }
                    if (key->isEqualTo(name)) {
                        return OSDynamicCast(OSArray, entries->getObject(i))->getObject(1);
                    }
                }
            }
            return nullptr;
        }
        const char* source() const { return mSource; }
        IOReturn referenceReturn() const { return mReferenceReturn; }
        const char* nativeObjectType() const { return mNativeObjectType; }
        /* @return Class name of the object as published in the I/O Registry */
        static const char* objectType(OSObject* object) {
            if (!object) {
                return "NONE";
            }
            if (OSDynamicCast(OSArray, object)) {
                return "OSArray";
            }
            if (OSDynamicCast(OSData, object)) {
                return "OSData";
            }
            if (OSDynamicCast(OSString, object)) {
                return "OSString";
            }
            if (OSDynamicCast(OSNumber, object)) {
                return "OSNumber";
            }
            if (support::acpiDeviceCast(object)) {
                return "IOACPIPlatformDevice";
            }
            return "OTHER";
        }
        /* Evaluates _DSD and looks up the board data. Can be called only once.
         * @owner Service that holds the board data, *nullptr* to use _DSD only
         *
         * A device without a _DSD is not an error. *reason* explains the result.
         *
         * @return *kIOReturnSuccess* on success, an error code if the properties cannot be used
         */
        IOReturn load(IOACPIPlatformDevice* device, IOService* owner = nullptr) {
            if (!device || mLoaded) {
                return fail("INVALID_LOAD_ARGUMENT", kIOReturnBadArgument);
            }
            mLoaded = true;
            const auto native = loadNative(device);
            if (!owner) {
                return native;
            }
            auto* nodes = OSDynamicCast(OSArray, owner->getProperty(kBoardMetadataProperty));
            if (!nodes) {
                return native;
            }
            char canonical[kACPIPathBytes]{};
            if (nodes->getCount() > kMaxMetadataNodes || !canonicalACPIPath(device, canonical)) {
                return fail("BOARD_METADATA_INVALID", kIOReturnUnsupported);
            }
            OSArray* selected = nullptr;
            for (unsigned i = 0; i < nodes->getCount(); ++i) {
                auto* node = OSDynamicCast(OSArray, nodes->getObject(i));
                auto* name = node && node->getCount() == 2 ? OSDynamicCast(OSString, node->getObject(0)) : nullptr;
                auto* entries = node && node->getCount() == 2 ? OSDynamicCast(OSArray, node->getObject(1)) : nullptr;
                if (!name || !entries || entries->getCount() > kMaxProperties) {
                    return fail("BOARD_METADATA_INVALID", kIOReturnUnsupported);
                }
                if (name->isEqualTo(canonical)) {
                    if (selected) {
                        return fail("BOARD_METADATA_AMBIGUOUS", kIOReturnUnsupported);
                    }
                    selected = entries;
                }
            }
            if (!selected) {
                return native;
            }
            if (native != kIOReturnSuccess && !missingNativeMetadata()) {
                return native;
            }
            unsigned failed = 0;
            const auto keys = checkKeys(selected, failed);
            if (keys != KeyCheck::Unique) {
                return fail(keys == KeyCheck::Duplicate ? "BOARD_METADATA_AMBIGUOUS" : "BOARD_METADATA_INVALID", kIOReturnUnsupported);
            }
            mFallback = selected;
            mFallback->retain();
            mSource = mProperties ? "FIRMWARE_AND_BOARD_TABLE" : "BOARD_TABLE";
            mReason = "BOARD_METADATA_READY";
            return kIOReturnSuccess;
        }

      private:
        enum class KeyCheck { Unique, Duplicate, Malformed };

        /* @return Key of a key and value pair, *nullptr* if the object is not such a pair */
        static OSString* pairKey(OSObject* object) {
            auto* pair = OSDynamicCast(OSArray, object);
            return pair && pair->getCount() == 2 ? OSDynamicCast(OSString, pair->getObject(0)) : nullptr;
        }
        /* Checks a property list. *index* receives the position of the last pair that was looked at. */
        static KeyCheck checkKeys(OSArray* entries, unsigned& index) {
            for (unsigned current = 0; current < entries->getCount(); ++current) {
                index = current;
                auto* key = pairKey(entries->getObject(current));
                if (!key) {
                    return KeyCheck::Malformed;
                }
                for (unsigned i = 0; i < current; ++i) {
                    if (key->isEqualTo(pairKey(entries->getObject(i)))) {
                        return KeyCheck::Duplicate;
                    }
                }
            }
            return KeyCheck::Unique;
        }
        IOReturn loadNative(IOACPIPlatformDevice* device) {
            mValidationReturn = device->validateObject("_DSD");
            if (mValidationReturn == kIOReturnNotFound) {
                mReason = "DSD_ABSENT";
                return kIOReturnSuccess;
            }
            if (mValidationReturn != kIOReturnSuccess) {
                return fail("DSD_VALIDATION_FAILED", mValidationReturn);
            }
            mEvaluationReturn = device->evaluateObject("_DSD", &mObject);
            mNativeObjectType = objectType(mObject);
            if (!mObject && (mEvaluationReturn == kIOReturnSuccess || mEvaluationReturn == kIOReturnUnsupported)) {
                mReferenceReturn = evaluateNativeProperties(device, &mObject);
                if (mReferenceReturn != kIOReturnSuccess) {
                    return fail(mReferenceReturn == kIOReturnNotReady      ? "DSD_INTERPRETER_UNAVAILABLE"
                                : mReferenceReturn == kIOReturnIOError     ? "DSD_INTERPRETER_EVALUATION_FAILED"
                                : mReferenceReturn == kIOReturnNotFound    ? "DSD_INTERPRETER_HANDLE_NOT_FOUND"
                                : mReferenceReturn == kIOReturnNoMemory    ? "DSD_INTERPRETER_ALLOCATION_FAILED"
                                : mReferenceReturn == kIOReturnBadArgument ? "DSD_INTERPRETER_RESULT_INVALID"
                                                                           : "DSD_REFERENCE_CONVERSION_FAILED",
                                mReferenceReturn);
                }
                mSource = "_DSD_INTERPRETER";
            } else if (mEvaluationReturn != kIOReturnSuccess) {
                return fail("DSD_EVALUATION_FAILED", mEvaluationReturn);
            }
            auto* root = OSDynamicCast(OSArray, mObject);
            if (!root) {
                return fail("DSD_ROOT_TYPE", kIOReturnUnsupported);
            }
            if (root->getCount() > kMaxRootObjects || (root->getCount() & 1)) {
                return fail("DSD_ROOT_SIZE", kIOReturnUnsupported);
            }
            // Device properties UUID daffd814-6eba-4d8c-8a91-bc9bbf4aa301.
            static constexpr uint8_t uuid[] = {0x14, 0xd8, 0xff, 0xda, 0xba, 0x6e, 0x8c, 0x4d,
                                               0x8a, 0x91, 0xbc, 0x9b, 0xbf, 0x4a, 0xa3, 0x01};
            for (unsigned i = 0; i < root->getCount(); i += 2) {
                mFailureIndex = i;
                auto* id = OSDynamicCast(OSData, root->getObject(i));
                if (!id || id->getLength() != sizeof(uuid) || !id->getBytesNoCopy()) {
                    return fail("DSD_UUID_TYPE_OR_SIZE", kIOReturnUnsupported);
                }
                if (memcmp(id->getBytesNoCopy(), uuid, sizeof(uuid))) {
                    continue;
                }
                if (mProperties) {
                    return fail("DSD_DUPLICATE_UUID", kIOReturnUnsupported);
                }
                mProperties = OSDynamicCast(OSArray, root->getObject(i + 1));
                if (!mProperties || mProperties->getCount() > kMaxProperties) {
                    return fail("DSD_PROPERTIES_TYPE_OR_SIZE", kIOReturnUnsupported);
                }
                const auto keys = checkKeys(mProperties, mFailureIndex);
                if (keys != KeyCheck::Unique) {
                    return fail(keys == KeyCheck::Duplicate ? "DSD_DUPLICATE_KEY" : "DSD_PROPERTY_PAIR_OR_KEY", kIOReturnUnsupported);
                }
            }
            mReason = mProperties ? "DSD_READY" : "DSD_PROPERTIES_UUID_ABSENT";
            return kIOReturnSuccess;
        }
        IOReturn fail(const char* reason, IOReturn result) {
            mReason = reason;
            mProperties = nullptr;
            OSSafeReleaseNULL(mFallback);
            return result;
        }
        OSObject* mObject{nullptr};
        OSArray* mProperties{nullptr};
        OSArray* mFallback{nullptr};
        bool mLoaded{false};
        const char* mReason{"NOT_LOADED"};
        const char* mSource{"_DSD"};
        const char* mNativeObjectType{"NOT_EVALUATED"};
        IOReturn mReferenceReturn{kIOReturnNotReady};
        IOReturn mValidationReturn{kIOReturnNotReady}, mEvaluationReturn{kIOReturnNotReady};
        unsigned mFailureIndex{0};
    };
}
