// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "Core/AmplifierLifecycle.hpp"
#include "Core/BusEndpoint.hpp"
#include "Core/RegisterMap.hpp"
#include "Firmware/FirmwareBundle.hpp"
#include "Platform/Board/BoardConfiguration.hpp"
#include "Platform/Board/BoardDiscovery.hpp"
#include <string.h>
class IOACPIPlatformDevice;
class IOService;
namespace cirrus::platform {
    class AmplifierHost;
    /* Everything a driver needs to create one amplifier instance
     * @io Register port of the amplifier
     * @endpoint Bus address or chip select of the amplifier
     * @board Board configuration that authorizes the amplifier
     * @actualBoard Identity read from this machine
     * @bindingIndex Index of the amplifier in *board.amplifiers*
     * @firmware Firmware and tuning selected for the amplifier
     * @actualDeviceHid ACPI _HID of the device, may be *nullptr*
     * @platformContext Data for the bridge named by *platformContract*
     * @platformContract Name of a driver-specific bridge, *nullptr* if the driver needs only the fields above
     * @host Diagnostics and platform services of the kext
     * @supply Shared by the drivers of one board, set by *AmplifierManager*
     *
     * The references and pointers are borrowed and must outlive the instance.
     */
    struct AmplifierDriverContext {
        core::RegisterIO& io;
        core::BusEndpoint endpoint;
        const BoardConfiguration& board;
        BoardIdentity actualBoard;
        size_t bindingIndex;
        const firmware::FirmwareBundle& firmware;
        const char* actualDeviceHid{nullptr};
        void* platformContext{nullptr};
        const char* platformContract{nullptr};
        AmplifierHost* host{nullptr};
        core::SharedSupply* supply{nullptr};
    };
    /* Reset pulse sent through the GPIOs listed in an ACPI _DSD property
     * @property Name of the _DSD property
     * @assertedLevel Logical level that holds the amplifier in reset
     * @assertionMs Time the reset stays asserted, in milliseconds
     * @settleMs Wait after the reset is released, in milliseconds
     */
    struct FirmwareResetSequence {
        const char* property;
        bool assertedLevel;
        uint32_t assertionMs, settleMs;
    };
    /* Bits of *AmplifierDriverRegistration::transportMask* */
    inline constexpr uint8_t kTransportI2C = 1U << 0;
    inline constexpr uint8_t kTransportSPI = 1U << 1;
    inline constexpr uint8_t kTransportAll = kTransportI2C | kTransportSPI;

    /* Definition of one silicon driver, linked statically into the kext
     * @name Unique driver name
     * @acpiHid ACPI _HID the driver binds to
     * @siliconId Value of the identity register after *identityMask* is applied
     * @transportMask Supported buses, a combination of *kTransportI2C* and *kTransportSPI*
     * @i2cFormat Register framing on I2C, required if the I2C bit is set
     * @spiFormat Register framing on SPI, required if the SPI bit is set
     * @create Creates an instance without touching the hardware, returns *nullptr* if the context is rejected
     * @destroy Destroys an instance returned by *create*
     * @supportsDeferredFirmware *true* if the driver finds its firmware after creation
     * @identityRegister Register that holds the silicon ID
     * @identityMask Bits of the identity register to compare
     * @model Model tag used in diagnostics
     * @platformContract Bridge the driver requires, *nullptr* if it needs none
     * @inspect Publishes read-only evidence for a device that may not be driven
     * @validDebugPhase Tells whether the driver knows the given debug stage name
     * @discoverBoard Builds a board from ACPI data, returns *nullptr* and sets *reason* if it cannot
     * @firmwareReset GPIO reset pulse, *nullptr* if the driver needs none
     * @prepareBoardMetadata Adds verified board data that the ACPI tables of a machine lack
     * @diagnosticOnly *true* if the silicon can be identified but not driven
     * @prepareIdentity Prepares the device for the identity read
     *
     * Callbacks that default to *nullptr* are optional.
     */
    struct AmplifierDriverRegistration {
        const char* name;
        const char* acpiHid;
        uint32_t siliconId;
        uint8_t transportMask;
        core::RegisterMapConfig i2cFormat;
        core::RegisterMapConfig spiFormat;
        core::AmplifierLifecycleHooks* (*create)(const AmplifierDriverContext&);
        void (*destroy)(core::AmplifierLifecycleHooks*);
        bool supportsDeferredFirmware{false};
        uint32_t identityRegister{0}, identityMask{0xffffffffU};
        core::AmplifierModel model{core::AmplifierModel::Unknown};
        const char* platformContract{nullptr};
        void (*inspect)(const AmplifierDriverContext&){nullptr};
        bool (*validDebugPhase)(const char*){nullptr};
        DiscoveredBoard* (*discoverBoard)(const BoardDiscoveryContext&, const char*& reason){nullptr};
        const FirmwareResetSequence* firmwareReset{nullptr};
        bool (*prepareBoardMetadata)(const BoardIdentity&, IOACPIPlatformDevice*, IOService*){nullptr};
        bool diagnosticOnly{false};
        IOReturn (*prepareIdentity)(core::RegisterIO&){nullptr};
        /* @return Register framing for *bus*, *nullptr* if the driver does not support that bus */
        const core::RegisterMapConfig* format(core::BusTransportType bus) const {
            if (bus == core::BusTransportType::I2C && (transportMask & kTransportI2C)) {
                return &i2cFormat;
            }
            if (bus == core::BusTransportType::SPI && (transportMask & kTransportSPI)) {
                return &spiFormat;
            }
            return nullptr;
        }
    };
    /* List of the silicon drivers linked into the kext
     *
     * Definitions are borrowed and must outlive the registry and every instance
     * created from it.
     */
    class AmplifierDriverRegistry {
      public:
        static constexpr size_t kCapacity = 32;
        size_t count() const { return mCount; }
        const AmplifierDriverRegistration* at(size_t i) const { return i < mCount ? mDefinitions[i] : nullptr; }
        /* Lets the driver for this device add board data that its ACPI tables lack
         *
         * @return *true* on success or if no driver needs it, *false* if the driver
         *         failed or two drivers supply different callbacks for the device
         */
        bool prepareBoardMetadata(const BoardIdentity& identity, IOACPIPlatformDevice* device, IOService* owner,
                                  core::BusTransportType bus) const {
            decltype(AmplifierDriverRegistration::prepareBoardMetadata) callback = nullptr;
            for (size_t i = 0; i < mCount; ++i) {
                const auto& definition = *mDefinitions[i];
                if (!identity.acpiHid || strcmp(definition.acpiHid, identity.acpiHid) || !definition.format(bus) ||
                    !definition.prepareBoardMetadata) {
                    continue;
                }
                if (callback && callback != definition.prepareBoardMetadata) {
                    return false;
                }
                callback = definition.prepareBoardMetadata;
            }
            return !callback || callback(identity, device, owner);
        }
        /* Adds a driver definition
         *
         * @return *true* on success, *false* if the registry is full, the definition is
         *         incomplete, or its name or its HID, silicon ID and bus are already taken
         */
        bool add(const AmplifierDriverRegistration& definition) {
            if (mCount == kCapacity || !isValid(definition)) {
                return false;
            }
            for (size_t i = 0; i < mCount; ++i) {
                const auto& old = *mDefinitions[i];
                if (!strcmp(old.name, definition.name) ||
                    (old.siliconId == definition.siliconId && !strcmp(old.acpiHid, definition.acpiHid) &&
                     (old.transportMask & definition.transportMask))) {
                    return false;
                }
            }
            mDefinitions[mCount++] = &definition;
            return true;
        }
        /* Finds the driver for a device
         * @hid ACPI _HID of the device
         * @siliconId Masked value of the identity register
         * @bus Bus the device is on
         *
         * @return The definition, *nullptr* if there is none
         */
        const AmplifierDriverRegistration* find(const char* hid, uint32_t siliconId, core::BusTransportType bus) const {
            if (!hid) {
                return nullptr;
            }
            for (size_t i = 0; i < mCount; ++i) {
                const auto& d = *mDefinitions[i];
                if (d.siliconId == siliconId && !strcmp(d.acpiHid, hid) && d.format(bus)) {
                    return &d;
                }
            }
            return nullptr;
        }
        /* Finds the driver of a model that shares its HID with other silicon
         *
         * @return The definition, *nullptr* if there is none or more than one
         */
        const AmplifierDriverRegistration* findModel(const char* hid, core::AmplifierModel model, core::BusTransportType bus) const {
            const AmplifierDriverRegistration* found = nullptr;
            for (size_t i = 0; i < mCount; ++i) {
                const auto* d = mDefinitions[i];
                if (hid && !strcmp(d->acpiHid, hid) && d->model == model && d->format(bus)) {
                    if (found) {
                        return nullptr;
                    }
                    found = d;
                }
            }
            return found;
        }
        /* @return *true* if a driver for *hid* knows the debug stage name *phase* */
        bool acceptsDebugPhase(const char* hid, const char* phase) const {
            if (!hid || !phase || !*phase) {
                return false;
            }
            for (size_t i = 0; i < mCount; ++i) {
                const auto* d = mDefinitions[i];
                if (!strcmp(d->acpiHid, hid) && d->validDebugPhase && d->validDebugPhase(phase)) {
                    return true;
                }
            }
            return false;
        }
        /* Creates the driver instance for one amplifier
         * @context Data for the instance
         * @selected Set to the matching definition on success, unchanged otherwise
         *
         * The board, endpoint, firmware target and HID must all agree. The lifecycle
         * still calls *identify* and *authorizeBoard* before the driver writes anything.
         *
         * @return The instance, to be released with *selected->destroy*, *nullptr* if the context is rejected
         */
        core::AmplifierLifecycleHooks* create(const AmplifierDriverContext& context, const AmplifierDriverRegistration*& selected) const {
            if (!context.board.permits(context.actualBoard) || context.bindingIndex >= context.board.count ||
                !context.endpoint.sameDevice(context.board.amplifiers[context.bindingIndex].endpoint)) {
                return nullptr;
            }
            const auto& binding = context.board.amplifiers[context.bindingIndex];
            if (context.endpoint.transport == core::BusTransportType::SPI &&
                (context.endpoint.spiMode != binding.endpoint.spiMode || context.endpoint.spiClockHz > binding.endpoint.spiClockHz)) {
                return nullptr;
            }
            firmware::FirmwareTarget expected{binding.siliconId,
                                              context.actualBoard.subsystemVendor,
                                              context.actualBoard.subsystemDevice,
                                              binding.speakerId,
                                              binding.channelIndex,
                                              binding.tuningResource};
            if (!context.firmware.matches(expected)) {
                return nullptr;
            }
            const char* deviceHid = binding.acpiHid ? binding.acpiHid : context.actualBoard.acpiHid;
            if (binding.acpiHid && (!context.actualDeviceHid || strcmp(deviceHid, context.actualDeviceHid))) {
                return nullptr;
            }
            if (context.actualDeviceHid && strcmp(deviceHid, context.actualDeviceHid)) {
                return nullptr;
            }
            const auto* definition = find(deviceHid, binding.siliconId, context.endpoint.transport);
            if (definition && definition->platformContract &&
                (!context.platformContext || !context.platformContract || strcmp(definition->platformContract, context.platformContract))) {
                return nullptr;
            }
            if (!definition || definition->diagnosticOnly ||
                (context.firmware.format == firmware::FirmwareFormat::Deferred && !definition->supportsDeferredFirmware)) {
                return nullptr;
            }
            auto* instance = definition->create(context);
            if (instance) {
                selected = definition;
            }
            return instance;
        }

      private:
        static bool isUsableFormat(const core::RegisterMapConfig& format) {
            return core::RegisterMap::isValidConfig(format) && format.readable && format.writable;
        }
        static bool isValid(const AmplifierDriverRegistration& definition) {
            if (!definition.name || !*definition.name || !definition.acpiHid || !*definition.acpiHid || !definition.siliconId ||
                !definition.identityMask) {
                return false;
            }
            if (!definition.transportMask || (definition.transportMask & ~kTransportAll)) {
                return false;
            }
            if (definition.platformContract && !*definition.platformContract) {
                return false;
            }
            if (!definition.diagnosticOnly && (!definition.create || !definition.destroy)) {
                return false;
            }
            return (!(definition.transportMask & kTransportI2C) || isUsableFormat(definition.i2cFormat)) &&
                   (!(definition.transportMask & kTransportSPI) || isUsableFormat(definition.spiFormat));
        }

        const AmplifierDriverRegistration* mDefinitions[kCapacity]{};
        size_t mCount{0};
    };
}
