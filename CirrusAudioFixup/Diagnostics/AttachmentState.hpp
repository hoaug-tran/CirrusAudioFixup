// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <stdint.h>
#include <string.h>
namespace cirrus::diagnostics {
    /* One failure while the kext attaches to a device
     * @stage Attach step that failed
     * @reason Failure code
     * @result IOReturn code
     * @index Index of the failed item
     * @indexKind What *index* counts, such as ENDPOINT or CONTROLLER_SLOT
     *
     * The strings are literals and are not copied.
     */
    struct AttachmentFailure {
        const char* stage{"NONE"};
        const char* reason{"NONE"};
        int32_t result{0};
        uint32_t index{0};
        const char* indexKind{"ENDPOINT"};
    };
    /* Attach status of the service. Failures of a running amplifier are kept in *DiagnosticState*. */
    struct AttachmentState {
        // An unchanged failure is reported again once per this many repeats.
        static constexpr uint32_t kRepeatInterval = 32;

        const char* communication{"NOT_PROBED"};
        const char* amplifier{"NOT_PROBED"};
        AttachmentFailure first{}, latest{};
        uint32_t failureCount{0};
        /* Stores a failure. The first one is kept until the service is destroyed.
         *
         * @return *true* if the failure should be logged, *false* if it only repeats the previous one
         */
        bool record(const char* stage, const char* reason, int32_t result, uint32_t index, const char* indexKind = "ENDPOINT") {
            if (!stage) {
                stage = "UNKNOWN";
            }
            if (!reason) {
                reason = "UNSPECIFIED_FAILURE";
            }
            if (!indexKind) {
                indexKind = "UNKNOWN";
            }
            const bool changed = strcmp(latest.stage, stage) || strcmp(latest.reason, reason) || latest.result != result ||
                                 latest.index != index || strcmp(latest.indexKind, indexKind);
            latest = {stage, reason, result, index, indexKind};
            if (!failureCount) {
                first = latest;
            }
            if (failureCount != UINT32_MAX) {
                ++failureCount;
            }
            return changed || failureCount == 1 || !(failureCount % kRepeatInterval);
        }
    };
}
