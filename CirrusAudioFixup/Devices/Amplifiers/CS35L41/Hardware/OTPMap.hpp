// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2017-2021 Cirrus Logic, Inc.
//
// Factory trim values in the OTP memory and the registers they belong to, from
// cs35l41-lib.c in Linux.
#pragma once

#include "Support/BitUtils.hpp"

#include <stdint.h>

namespace cirrus::devices::amplifiers::cs35l41 {

    constexpr int kOtpWordCount = 80;

    /* One trim field. The fields follow each other in the OTP memory without gaps.
     * @reg   Destination register, or 0 to skip the field
     * @shift Lowest bit in the destination register
     * @size  Width in bits
     */
    struct OtpPackedElement {
        uint32_t reg;
        uint8_t shift;
        uint8_t size;
    };

    static const OtpPackedElement kOtpMap1[] = {
        {0x00002030, 0, 4},   {0x00002030, 7, 1},   {0x0000208c, 24, 6},  {0x00002090, 14, 4},  {0x00002090, 10, 4},  {0x0000300C, 11, 4},
        {0x0000394C, 23, 2},  {0x00003950, 0, 7},   {0x00003950, 8, 7},   {0x00003950, 16, 8},  {0x00003950, 24, 8},  {0x00003954, 0, 7},
        {0x00003954, 8, 7},   {0x00003954, 16, 8},  {0x00003954, 24, 8},  {0x00003958, 0, 7},   {0x00003958, 8, 7},   {0x00003958, 16, 8},
        {0x00003958, 24, 8},  {0x0000395C, 0, 7},   {0x0000395C, 8, 7},   {0x0000395C, 16, 8},  {0x0000395C, 24, 8},  {0x0000416C, 0, 8},
        {0x00004160, 0, 7},   {0x0000416C, 8, 8},   {0x00004160, 16, 10}, {0x0000416C, 16, 12}, {0x0000416C, 28, 1},  {0x00004170, 0, 6},
        {0x00004170, 6, 1},   {0x00004170, 8, 6},   {0x00004170, 14, 1},  {0x00004170, 16, 9},  {0x00004360, 0, 5},   {0x00004360, 6, 9},
        {0x00004448, 0, 8},   {0x00004448, 8, 8},   {0x00004448, 16, 8},  {0x00004448, 24, 8},  {0x0000444C, 0, 3},   {0x00006E30, 0, 5},
        {0x00006E30, 8, 5},   {0x00006E30, 16, 5},  {0x00006E30, 24, 5},  {0x00006E34, 0, 5},   {0x00006E34, 8, 5},   {0x00006E34, 16, 5},
        {0x00006E34, 24, 5},  {0x00006E38, 0, 5},   {0x00006E38, 8, 5},   {0x00006E38, 16, 5},  {0x00006E38, 24, 5},  {0x00006E3C, 0, 5},
        {0x00006E3C, 8, 5},   {0x00006E3C, 16, 5},  {0x00006E3C, 24, 5},  {0x00006E40, 0, 5},   {0x00006E40, 8, 5},   {0x00006E40, 16, 5},
        {0x00006E40, 24, 5},  {0x00006E44, 0, 5},   {0x00006E48, 0, 10},  {0x00006E48, 10, 10}, {0x00006E48, 20, 10}, {0x00006E4C, 0, 10},
        {0x00006E4C, 10, 10}, {0x00006E4C, 20, 10}, {0x00006E50, 0, 10},  {0x00006E50, 10, 10}, {0x00006E50, 20, 10}, {0x00006E54, 0, 10},
        {0x00006E54, 10, 10}, {0x00006E54, 20, 10}, {0x00006E58, 0, 10},  {0x00006E58, 10, 10}, {0x00006E58, 20, 10}, {0x00006E5C, 0, 10},
        {0x00006E5C, 10, 10}, {0x00006E5C, 20, 10}, {0x00006E60, 0, 10},  {0x00006E60, 10, 10}, {0x00006E60, 20, 10}, {0x00006E64, 0, 10},
        {0x00007418, 7, 5},   {0x0000741C, 0, 5},   {0x0000741C, 11, 4},  {0x0000741C, 19, 4},  {0x00007434, 17, 1},  {0x00007434, 18, 7},
        {0x00007068, 0, 9},   {0x0000410C, 7, 1},   {0x0000400C, 0, 7},   {0x00000000, 0, 1},   {0x00017040, 0, 8},   {0x00017040, 8, 8},
        {0x00017040, 16, 8},  {0x00017040, 24, 8},  {0x00017044, 0, 24},
    };

    static const OtpPackedElement kOtpMap2[] = {
        {0x00002030, 0, 4},   {0x00002030, 7, 1},   {0x0000208c, 24, 6},  {0x00002090, 14, 4},  {0x00002090, 10, 4},  {0x0000300C, 11, 4},
        {0x0000394C, 23, 2},  {0x00003950, 0, 7},   {0x00003950, 8, 7},   {0x00003950, 16, 8},  {0x00003950, 24, 8},  {0x00003954, 0, 7},
        {0x00003954, 8, 7},   {0x00003954, 16, 8},  {0x00003954, 24, 8},  {0x00003958, 0, 7},   {0x00003958, 8, 7},   {0x00003958, 16, 8},
        {0x00003958, 24, 8},  {0x0000395C, 0, 7},   {0x0000395C, 8, 7},   {0x0000395C, 16, 8},  {0x0000395C, 24, 8},  {0x0000416C, 0, 8},
        {0x00004160, 0, 7},   {0x0000416C, 8, 8},   {0x00004160, 16, 10}, {0x0000416C, 16, 12}, {0x0000416C, 28, 1},  {0x00004170, 0, 6},
        {0x00004170, 6, 1},   {0x00004170, 8, 6},   {0x00004170, 14, 1},  {0x00004170, 16, 9},  {0x00004360, 0, 5},   {0x00004360, 6, 9},
        {0x00004448, 0, 8},   {0x00004448, 8, 8},   {0x00004448, 16, 8},  {0x00004448, 24, 8},  {0x0000444C, 0, 3},   {0x00006E30, 0, 5},
        {0x00006E30, 8, 5},   {0x00006E30, 16, 5},  {0x00006E30, 24, 5},  {0x00006E34, 0, 5},   {0x00006E34, 8, 5},   {0x00006E34, 16, 5},
        {0x00006E34, 24, 5},  {0x00006E38, 0, 5},   {0x00006E38, 8, 5},   {0x00006E38, 16, 5},  {0x00006E38, 24, 5},  {0x00006E3C, 0, 5},
        {0x00006E3C, 8, 5},   {0x00006E3C, 16, 5},  {0x00006E3C, 24, 5},  {0x00006E40, 0, 5},   {0x00006E40, 8, 5},   {0x00006E40, 16, 5},
        {0x00006E40, 24, 5},  {0x00006E44, 0, 5},   {0x00006E48, 0, 10},  {0x00006E48, 10, 10}, {0x00006E48, 20, 10}, {0x00006E4C, 0, 10},
        {0x00006E4C, 10, 10}, {0x00006E4C, 20, 10}, {0x00006E50, 0, 10},  {0x00006E50, 10, 10}, {0x00006E50, 20, 10}, {0x00006E54, 0, 10},
        {0x00006E54, 10, 10}, {0x00006E54, 20, 10}, {0x00006E58, 0, 10},  {0x00006E58, 10, 10}, {0x00006E58, 20, 10}, {0x00006E5C, 0, 10},
        {0x00006E5C, 10, 10}, {0x00006E5C, 20, 10}, {0x00006E60, 0, 10},  {0x00006E60, 10, 10}, {0x00006E60, 20, 10}, {0x00006E64, 0, 10},
        {0x00007418, 7, 5},   {0x0000741C, 0, 5},   {0x0000741C, 11, 4},  {0x0000741C, 19, 4},  {0x00007434, 17, 1},  {0x00007434, 18, 7},
        {0x00007068, 0, 9},   {0x0000410C, 7, 1},   {0x0000400C, 0, 7},   {0x00004000, 11, 1},  {0x00017040, 0, 8},   {0x00017040, 8, 8},
        {0x00017040, 16, 8},  {0x00017040, 24, 8},  {0x00017044, 0, 24},
    };

    /* Layout of the OTP memory
     * @id           Value of the OTP ID register that selects this layout
     * @map          Trim fields in storage order
     * @elementCount Number of entries in *map*
     * @bitOffset    First bit of the first field
     * @wordOffset   32-bit word that contains the first field
     */
    struct OtpMapElement {
        uint32_t id;
        const OtpPackedElement* map;
        uint32_t elementCount;
        uint8_t bitOffset;
        uint8_t wordOffset;
    };

    static const OtpMapElement kCs35l41OtpMapEntries[] = {
        {
            .id = 0x01,
            .map = kOtpMap1,
            .elementCount = support::arraySize(kOtpMap1),
            .bitOffset = 16,
            .wordOffset = 2,
        },
        {
            .id = 0x02,
            .map = kOtpMap2,
            .elementCount = support::arraySize(kOtpMap2),
            .bitOffset = 16,
            .wordOffset = 2,
        },
        {
            .id = 0x03,
            .map = kOtpMap2,
            .elementCount = support::arraySize(kOtpMap2),
            .bitOffset = 16,
            .wordOffset = 2,
        },
        {
            .id = 0x06,
            .map = kOtpMap2,
            .elementCount = support::arraySize(kOtpMap2),
            .bitOffset = 16,
            .wordOffset = 2,
        },
        {
            .id = 0x08,
            .map = kOtpMap1,
            .elementCount = support::arraySize(kOtpMap1),
            .bitOffset = 16,
            .wordOffset = 2,
        },
    };

}
