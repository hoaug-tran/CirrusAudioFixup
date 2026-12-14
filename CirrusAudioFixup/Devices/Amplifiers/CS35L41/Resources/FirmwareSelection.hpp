// Deterministic board/speaker selection. Names describe provenance; they never
// authorize a board or cause one OEM's coefficients to be reused for another.
#pragma once
#include "Firmware/FirmwareCatalog.hpp"
namespace cirrus::devices::amplifiers::cs35l41 {
    using cirrus::firmware::selectChannelCoefficients;
    using cirrus::firmware::selectFirmwareResource;
}
