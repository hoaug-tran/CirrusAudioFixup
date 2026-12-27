// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include "Diagnostics/DiagnosticTypes.hpp"
#include "Platform/HDA/HDAStreamState.hpp"
#include <stddef.h>
class IOService;
class OSObject;

namespace cirrus::platform {

    /* Services the kext offers to an amplifier driver
     *
     * The host owns board authorization and diagnostics. It knows nothing about
     * registers or silicon state. Calls are serialized and the host outlives the
     * drivers. The default implementations do nothing and report no support.
     */
    class AmplifierHost {
      public:
        virtual ~AmplifierHost() = default;
        /* @return *true* if this board is allowed to drive the amplifier hardware */
        virtual bool authorized() const = 0;
        /* @return Short amplifier name used in logs */
        virtual const char* name() const = 0;
        virtual void setDiagnosticStage(diagnostics::DriverStage) = 0;
        virtual void markDiagnosticSuccess(diagnostics::DriverStage) = 0;
        /* Records a failure in the diagnostic state and publishes it
         * @reg Register involved, *0* if none
         * @expected Expected register value
         * @actual Value read from the register
         * @result IOReturn code of the failed transfer, *kIOReturnSuccess* if the transfer itself succeeded
         * @captureSnapshot *true* to also capture the registers when debug logging is on
         */
        virtual void recordDiagnosticFailure(diagnostics::DiagnosticFailure, uint32_t reg = 0, uint32_t expected = 0, uint32_t actual = 0,
                                             IOReturn result = kIOReturnSuccess, bool captureSnapshot = true) = 0;
        virtual const diagnostics::DiagnosticState& diagnostics() const {
            static const diagnostics::DiagnosticState empty{};
            return empty;
        }
        virtual bool supportsResources() const { return false; }
        /* @return Index of the amplifier in the ACPI resource list */
        virtual uint8_t endpointIndex() const { return 0; }
        virtual bool bootArgEnabled(const char*) const { return false; }
        virtual bool bootArgStrEquals(const char*, const char*) const { return false; }
        virtual bool parseBootArgument(const char*, void*, size_t) const { return false; }
        /* Stops the bring-up if the user asked to halt after the given stage
         *
         * @return *true* if the driver must stop now
         */
        virtual bool stopAfterDebugStage(const char*) { return false; }
        virtual bool debugHalted() const { return false; }
        virtual void publish(const char*, const char*) {}
        virtual void publish(const char*, uint64_t, unsigned) {}
        virtual void publish(const char*, OSObject*) {}
        virtual void remove(const char*) {}
        virtual void publishVerdict() {}
        /* @return The HDA controller, retained for the caller, *nullptr* if it was not found */
        virtual IOService* audioController() { return nullptr; }
        virtual hda::HDAStreamState streamObservation() const { return {}; }
        /* @return *true* if the kext is subscribed to route events of the HDA driver */
        virtual bool hasRouteEvents() const { return false; }
        /* @return *true* if the output route is still the one with the given generation number */
        virtual bool routeUnchanged(uint32_t) const { return false; }
        /* Reads the HDA stream registers again
         *
         * @return *true* if exactly one output stream runs in a format the amplifiers support
         */
        virtual bool synchronizeRoute() { return false; }
        /* Keeps failed register reads out of the diagnostic state until *endDiagnosticCapture* is called */
        virtual void beginDiagnosticCapture() {}
        virtual void endDiagnosticCapture() {}
    };

}
