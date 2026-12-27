// SPDX-License-Identifier: GPL-2.0-only
#pragma once

namespace cirrus::support {

    // Version of the diagnostic properties, published as Cirrus_Diagnostic_Schema.
    // Change it when properties are renamed, removed or change their meaning.
    inline constexpr const char* kDiagnosticSchema = "spi-boot-3";

#if defined(DEBUG) && DEBUG
    inline constexpr bool kDefaultVerboseLogging = true;
    inline constexpr const char* kBuildConfiguration = "Debug";
#else
    inline constexpr bool kDefaultVerboseLogging = false;
    inline constexpr const char* kBuildConfiguration = "Release";
#endif

}
