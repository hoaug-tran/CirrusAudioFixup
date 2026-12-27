// SPDX-License-Identifier: GPL-2.0-only
// Rules that decide when the speaker amplifiers may play.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace cirrus::platform::hda {

    // Control and terminal types from IOAudioTypes.h.
    inline constexpr uint32_t kSelectorType = 0x736C6374;    // 'slct'
    inline constexpr uint32_t kOutputControl = 0x6F757470;   // 'outp'
    inline constexpr uint32_t kInternalSpeaker = 0x6973706B; // 'ispk'
    inline constexpr uint32_t kExternalSpeaker = 0x6573706B; // 'espk', used by VoodooHDA for the built-in speaker
    inline constexpr uint32_t kHeadphones = 0x6864706E;      // 'hdpn'
    // Values of the IOAudioEngineState and IOAudioStreamDirection properties.
    inline constexpr uint32_t kEngineRunning = 1;
    inline constexpr uint32_t kStreamDirectionOutput = 0;
    inline constexpr uint32_t kStreamDirectionInput = 1;

    // Driver that owns the HDA controller. GenericIOAudio is any other third-party IOAudio driver.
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

    /* @return *true* for a known driver other than AppleHDA. Playback with those is opt-in. */
    inline bool isAlternateAudioHost(AudioHostDriver driver) {
        return driver != AudioHostDriver::Unknown && driver != AudioHostDriver::AppleHDA;
    }

    /* Combines two driver observations. AppleHDA always wins and a named driver replaces GenericIOAudio. */
    inline AudioHostDriver mergeHostDriver(AudioHostDriver current, AudioHostDriver detected) {
        if (detected == AudioHostDriver::Unknown) {
            return current;
        }
        if (current == AudioHostDriver::AppleHDA || detected == AudioHostDriver::AppleHDA) {
            return AudioHostDriver::AppleHDA;
        }
        if (current == AudioHostDriver::Unknown || current == AudioHostDriver::GenericIOAudio) {
            return detected;
        }
        return current;
    }

    /* Decodes the value of an output selector
     * @driver Driver that published the selector
     * @value Terminal type held by the selector
     * @isSpeaker Set to *true* for the built-in speaker and *false* for headphones
     *
     * @return *true* if the value is one of these two outputs. *isSpeaker* is unchanged otherwise.
     */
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

    /* Tells whether an NMXAudio engine drives the built-in speaker
     * @description IOAudioEngineDescription of the engine
     * @globalUniqueId IOAudioEngineGlobalUniqueID of the engine, may be empty
     *
     * NMXAudio has one engine per pin and no output selector. The speaker engine is
     * named like "Realtek (0x0287) (Internal Analog)" and its ID ends with ":out".
     * The engine of a 3.5 mm jack is named like "Right Analog".
     *
     * @return *true* only for an output engine whose name cannot mean another pin
     */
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

    /* Output route and engine state seen by the event source
     * @routeKnown *true* once an output selector or a dedicated speaker engine was found
     * @speakers *true* if the route is the built-in speaker, valid if *routeKnown* is set
     * @engineKnown *true* once the engine state was read
     * @engineRunning *true* if the engine runs, valid if *engineKnown* is set
     * @generation Incremented on every change
     * @driver Driver that owns the HDA controller
     * @ambiguous *true* if more than one engine claims the speaker
     * @requiresRegistryPoll *true* if the driver does not trigger the IOAudioFamily hooks
     */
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

    /* @return *true* if both states describe the same route. The generation is not compared. */
    inline bool sameObservation(const AudioEventState& a, const AudioEventState& b) {
        return a.routeKnown == b.routeKnown && a.speakers == b.speakers && a.engineKnown == b.engineKnown &&
               a.engineRunning == b.engineRunning && a.driver == b.driver && a.ambiguous == b.ambiguous &&
               a.requiresRegistryPoll == b.requiresRegistryPoll;
    }

    struct AudioRouteDecision {
        bool permitsPlayback{false};
        const char* policy{"UNKNOWN_OUTPUT_ROUTE"};
    };

    /* Decides whether the amplifiers may play
     * @allowAlternateHost *true* if the user enabled drivers other than AppleHDA
     *
     * Playback is permitted only if a running engine is known to feed the built-in
     * speaker. Any unknown denies it.
     *
     * @return The decision and the name published in Cirrus_Playback_Route_Policy
     */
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

    /* @return How route changes are observed, as published in the I/O Registry */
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
