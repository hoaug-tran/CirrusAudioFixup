// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2017-2021 Cirrus Logic, Inc.
//
// Register patches for one silicon revision, from cs35l41-lib.c in Linux.
// They must be written in this order while the test registers are unlocked.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace cirrus::devices::amplifiers::cs35l41 {

    struct ErrataPatch {
        uint32_t reg;
        uint32_t value;
    };

    struct ErrataTable {
        uint8_t revid;
        const ErrataPatch* patches;
        size_t numPatches;
    };

    static const ErrataPatch kCs35l41RevB2ErrataPatch[] = {
        {0x00004100, 0x00000000}, {0x00004310, 0x00000000}, {0x00004400, 0x00000000}, {0x0000381C, 0x00000051}, {0x02BC20E0, 0x00000000},
        {0x02BC2020, 0x00000000}, {0x00002018, 0x00000000}, {0x00006C04, 0x00000000}, {0x00004C28, 0x00000000}, {0x00004C2C, 0x00000000},
    };

}
