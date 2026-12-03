// Host HDA audio driver classification and fail-closed speaker route policy.
// Pure policy only: no IOKit locking, kext hooks or amplifier register access.
// See LICENSE for distribution terms.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace cirrus::platform::hda {

    // IOAudioTypes.h ABI FourCC constants.
    inline constexpr uint32_t kSelectorType = 0x736C6374;
    inline constexpr uint32_t kOutputControl = 0x6F757470;
    inline constexpr uint32_t kInternalSpeaker = 0x6973706B;
    // VoodooHDA maps HDA_CONFIG_DEFAULTCONF_DEVICE_SPEAKER to 'espk'.
    inline constexpr uint32_t kExternalSpeaker = 0x6573706B;
    inline constexpr uint32_t kHeadphones = 0x6864706E;
    inline constexpr uint32_t kEngineRunning = 1;
    inline constexpr uint32_t kStreamDirectionOutput = 0;
    inline constexpr uint32_t kStreamDirectionInput = 1;

    enum class AudioHostDriver : uint8_t {
        Unknown = 0,
        AppleHDA,
        HDAUniversal,
        VoodooHDA,
        NMXAudio,
        GenericIOAudio,
    };

    inline const char* audioHostDriverName(AudioHostDriver driver) {
        switch (driver) {
        case AudioHostDriver::AppleHDA:
            return "APPLE_HDA";
        case AudioHostDriver::HDAUniversal:
            return "HDA_UNIVERSAL";
        case AudioHostDriver::VoodooHDA:
            return "VOODOO_HDA";
        case AudioHostDriver::NMXAudio:
            return "NMX_AUDIO";
        case AudioHostDriver::GenericIOAudio:
            return "GENERIC_IOAUDIO";
        case AudioHostDriver::Unknown:
        default:
            return "UNKNOWN";
        }
    }

    inline bool isAlternateAudioHost(AudioHostDriver driver) {
        return driver != AudioHostDriver::Unknown && driver != AudioHostDriver::AppleHDA;
    }

    inline AudioHostDriver mergeHostDriver(AudioHostDriver current, AudioHostDriver detected) {
        if (detected == AudioHostDriver::Unknown) {
            return current;
        }
        // Native AppleHDA (including SimpleHDA restoration) always takes precedence.
        if (current == AudioHostDriver::AppleHDA || detected == AudioHostDriver::AppleHDA) {
            return AudioHostDriver::AppleHDA;
        }
        if (current == AudioHostDriver::Unknown || current == AudioHostDriver::GenericIOAudio) {
            return detected;
        }
        return current;
    }

    inline bool selectorMatchesOutputRoute(AudioHostDriver driver, uint32_t value, bool& isSpeaker) {
        if (value == kInternalSpeaker) {
            isSpeaker = true;
            return true;
        }
        if (driver == AudioHostDriver::VoodooHDA && value == kExternalSpeaker) {
            isSpeaker = true;
            return true;
        }
        if (value == kHeadphones) {
            isSpeaker = false;
            return true;
        }
        return false;
    }

    inline bool containsCaseInsensitive(const char* haystack, const char* needle) {
        if (!haystack || !needle || !needle[0]) {
            return false;
        }
        const size_t haystackLen = strlen(haystack);
        const size_t needleLen = strlen(needle);
        if (needleLen > haystackLen) {
            return false;
        }
        for (size_t i = 0; i <= haystackLen - needleLen; ++i) {
            bool matched = true;
            for (size_t j = 0; j < needleLen; ++j) {
                char a = haystack[i + j];
                char b = needle[j];
                if (a >= 'A' && a <= 'Z') {
                    a = char(a + ('a' - 'A'));
                }
                if (b >= 'A' && b <= 'Z') {
                    b = char(b + ('a' - 'A'));
                }
                if (a != b) {
                    matched = false;
                    break;
                }
            }
            if (matched) {
                return true;
            }
        }
        return false;
    }

    inline bool endsWithCaseInsensitive(const char* text, const char* suffix) {
        if (!text || !suffix) {
            return false;
        }
        const size_t textLen = strlen(text);
        const size_t suffixLen = strlen(suffix);
        if (suffixLen > textLen) {
            return false;
        }
        return containsCaseInsensitive(text + (textLen - suffixLen), suffix);
    }

    // NMXAudio publishes dedicated output/input engines per pin without
    // IOAudioSelectorControl (e.g. "Realtek (0x0287) (Internal Analog)" with
    // ":out" vs "Right Analog" for the 3.5mm jack). Require an unambiguous
    // internal analog output stream and reject external/digital endpoints.
    inline bool isNMXInternalSpeakerOutput(const char* description, const char* globalUniqueId, bool hasOutputStream, bool hasInputStream) {
        if (!hasOutputStream || hasInputStream || !description || !description[0]) {
            return false;
        }
        if (globalUniqueId && globalUniqueId[0] && !endsWithCaseInsensitive(globalUniqueId, ":out")) {
            return false;
        }
        if (!containsCaseInsensitive(description, "Internal Analog") && !containsCaseInsensitive(description, "Internal Speaker")) {
            return false;
        }
        static constexpr const char* kDisallowedTokens[] = {
            "HDMI", "/DP", " DP", "DisplayPort", "SPDIF", "Digital", "Headphone", "Right", "Left", "Front", "Rear", "Line", "Mic",
        };
        for (const char* token : kDisallowedTokens) {
            if (containsCaseInsensitive(description, token)) {
                return false;
            }
        }
        return true;
    }

    struct AudioEventState {
        bool routeKnown{false};
        bool speakers{false};
        bool engineKnown{false};
        bool engineRunning{false};
        uint32_t generation{0};
        AudioHostDriver driver{AudioHostDriver::Unknown};
        bool ambiguous{false};
        bool requiresRegistryPoll{false};
    };

    struct AudioRouteDecision {
        bool permitsPlayback{false};
        const char* policy{"UNKNOWN_OUTPUT_ROUTE"};
    };

    inline AudioRouteDecision evaluateAudioRoutePolicy(const AudioEventState& state, bool allowAlternateHost) {
        if (state.ambiguous) {
            return {false, "AMBIGUOUS_SPEAKER_ENGINE"};
        }
        if (isAlternateAudioHost(state.driver) && !allowAlternateHost) {
            return {false, "ALT_AUDIO_DRIVER_OPT_IN_REQUIRED"};
        }
        if (!state.routeKnown) {
            return {false, "UNKNOWN_OUTPUT_ROUTE"};
        }
        if (!state.speakers) {
            return {false, "NON_SPEAKER_OUTPUT"};
        }
        if (!state.engineKnown) {
            return {false, "UNKNOWN_OUTPUT_ENGINE"};
        }
        if (!state.engineRunning) {
            return {false, "OUTPUT_ENGINE_STOPPED"};
        }
        return {true, "SPEAKER_OUTPUT_SELECTED"};
    }

    inline const char* audioEventModeName(const AudioEventState& state, bool allowAlternateHost, bool hooksReady) {
        if (isAlternateAudioHost(state.driver) && !allowAlternateHost) {
            return "ALT_AUDIO_DRIVER_OPT_IN_REQUIRED";
        }
        if (state.ambiguous) {
            return "AMBIGUOUS_SPEAKER_ENGINE";
        }
        if (state.routeKnown) {
            return state.requiresRegistryPoll ? "IOAUDIO_REGISTRY_SYNC" : "IOAUDIO_FAMILY_EVENTS";
        }
        return hooksReady ? "IOAUDIO_HOOKS_WAITING_FOR_OUTPUT" : "IOAUDIO_REGISTRY_WAITING_FOR_OUTPUT";
    }

}
