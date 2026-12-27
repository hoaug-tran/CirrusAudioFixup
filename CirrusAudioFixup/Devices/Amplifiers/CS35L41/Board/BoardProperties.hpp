// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2023 Cirrus Logic, Inc.
//
// Board data from sound/hda/codecs/side-codecs/cs35l41_hda_property.c in Linux.
#pragma once
#include <stdint.h>
namespace cirrus::devices::amplifiers::cs35l41 {
    // Values of the cirrus,boost-type property.
    inline constexpr uint32_t kBoostInternal = 0;
    inline constexpr uint32_t kBoostExternalWithSwitch = 1;
    inline constexpr uint32_t kBoostExternalWithoutSwitch = 2;
    // Values of cirrus,gpio1-func and cirrus,gpio2-func.
    inline constexpr uint32_t kGPIO1HighImpedance = 0;
    inline constexpr uint32_t kGPIO1BoostSwitch = 1;
    inline constexpr uint32_t kGPIO2Interrupt = 2;

    /* Amplifier wiring of one machine
     * @subsystem Subsystem ID, vendor in the high and device in the low 16 bits
     * @count Number of amplifiers. The driver supports boards with two.
     * @internalBoost *true* if the amplifier uses its own boost converter
     * @channels Channel of each amplifier, *0* is left and *1* is right
     * @resetResource Index of the reset GPIO in the _CRS, *-1* if there is none
     * @speakerResource Index of the speaker ID GPIO in the _CRS, *-1* if there is none
     * @csResource Index of the chip select GPIO in the _CRS, *-1* if there is none
     * @inductor Boost inductor in nH, *0* for an external boost converter
     * @peak Boost peak current in mA, *0* for an external boost converter
     * @capacitor Boost capacitor in uF, *0* for an external boost converter
     * @secondSpeakerResource Speaker ID GPIO of the second amplifier, *-1* if both use *speakerResource*
     */
    struct BoardProperties {
        uint32_t subsystem;
        uint8_t count;
        bool internalBoost;
        uint8_t channels[4];
        int8_t resetResource, speakerResource, csResource;
        uint32_t inductor, peak, capacitor;
        int8_t secondSpeakerResource{-1};
        constexpr uint32_t boostType() const { return internalBoost ? kBoostInternal : kBoostExternalWithSwitch; }
        constexpr uint32_t gpio1Function() const { return internalBoost ? kGPIO1HighImpedance : kGPIO1BoostSwitch; }
    };

    inline constexpr BoardProperties kBoardProperties[] = {
        {0x10251826, 2, false, {0, 1, 0, 0}, 0, -1, -1, 0, 0, 0},         {0x1025182c, 2, false, {0, 1, 0, 0}, 0, -1, -1, 0, 0, 0},
        {0x10251844, 2, false, {0, 1, 0, 0}, 0, -1, -1, 0, 0, 0},         {0x10280b27, 2, true, {0, 1, 0, 0}, 1, 2, 0, 1000, 4500, 24},
        {0x10280b28, 2, true, {0, 1, 0, 0}, 1, 2, 0, 1000, 4500, 24},     {0x10280beb, 2, false, {0, 1, 0, 0}, 1, -1, 0, 0, 0, 0},
        {0x10280c4d, 4, true, {0, 1, 0, 1}, 0, 1, -1, 1000, 4500, 24},    {0x103c89c6, 2, true, {1, 0, 0, 0}, 1, -1, 0, 1000, 4500, 24},
        {0x103c8a28, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},    {0x103c8a29, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},
        {0x103c8a2a, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},    {0x103c8a2b, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},
        {0x103c8a2c, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},    {0x103c8a2d, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},
        {0x103c8a2e, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},    {0x103c8a30, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},
        {0x103c8a31, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},    {0x103c8a6e, 4, false, {0, 0, 1, 1}, 0, -1, -1, 0, 0, 0},
        {0x103c8b3a, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},    {0x103c8b63, 4, false, {1, 0, 1, 0}, -1, -1, -1, 0, 0, 0},
        {0x103c8bb3, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},    {0x103c8bb4, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},
        {0x103c8bdd, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},    {0x103c8bde, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},
        {0x103c8bdf, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},    {0x103c8be0, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},
        {0x103c8be1, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},    {0x103c8be2, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},
        {0x103c8be3, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},    {0x103c8be5, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},
        {0x103c8be6, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},    {0x103c8be7, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},
        {0x103c8be8, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},    {0x103c8be9, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},
        {0x103c8c15, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4000, 24},    {0x103c8c16, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4000, 24},
        {0x103c8c17, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4000, 24},    {0x103c8c4d, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},
        {0x103c8c4e, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},    {0x103c8c4f, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},
        {0x103c8c50, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},    {0x103c8c51, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24},
        {0x103c8c66, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24, 2}, {0x103c8c67, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24, 2},
        {0x103c8c68, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24, 2}, {0x103c8c6a, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4100, 24, 2},
        {0x103c8cdd, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4000, 24},    {0x103c8cde, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4000, 24},
        {0x103c8e11, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4000, 24},    {0x103c8e12, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4000, 24},
        {0x103c8e13, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4000, 24},    {0x103c8e3a, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4000, 24},
        {0x103c8e3b, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4000, 24},    {0x103c8e60, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 3500, 24},
        {0x103c8e61, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4000, 24},    {0x103c8e62, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4000, 24},
        {0x103c8e75, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4000, 24},    {0x103c8f07, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4000, 24},
        {0x103c8f57, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4000, 24},    {0x104312af, 2, true, {0, 1, 0, 0}, 1, 2, 0, 1000, 4500, 24},
        {0x10431433, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4500, 24},    {0x10431463, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4500, 24},
        {0x10431473, 2, true, {0, 1, 0, 0}, 1, -1, 0, 1000, 4500, 24},    {0x10431483, 2, true, {0, 1, 0, 0}, 1, -1, 0, 1000, 4500, 24},
        {0x10431493, 2, true, {0, 1, 0, 0}, 1, 2, 0, 1000, 4500, 24},     {0x104314d3, 2, true, {0, 1, 0, 0}, 1, 2, 0, 1000, 4500, 24},
        {0x104314e3, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4500, 24},    {0x10431503, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4500, 24},
        {0x10431533, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4500, 24},    {0x10431573, 2, true, {0, 1, 0, 0}, 1, 2, 0, 1000, 4500, 24},
        {0x10431663, 2, true, {0, 1, 0, 0}, 1, -1, 0, 1000, 4500, 24},    {0x10431683, 2, false, {0, 1, 0, 0}, 0, 1, -1, 0, 0, 0},
        {0x104316a3, 2, false, {0, 1, 0, 0}, 1, 2, 0, 0, 0, 0},           {0x104316d3, 2, false, {0, 1, 0, 0}, 1, 2, 0, 0, 0, 0},
        {0x104316f3, 2, false, {0, 1, 0, 0}, 1, 2, 0, 0, 0, 0},           {0x104317f3, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4500, 24},
        {0x10431863, 2, true, {0, 1, 0, 0}, 1, 2, 0, 1000, 4500, 24},     {0x104318d3, 2, false, {0, 1, 0, 0}, 0, 1, -1, 0, 0, 0},
        {0x10431a83, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4500, 24},    {0x10431b93, 2, true, {0, 1, 0, 0}, 1, 2, 0, 1000, 4500, 24},
        {0x10431c9f, 2, true, {0, 1, 0, 0}, 1, 2, 0, 1000, 4500, 24},     {0x10431caf, 2, true, {0, 1, 0, 0}, 1, 2, 0, 1000, 4500, 24},
        {0x10431ccf, 2, true, {0, 1, 0, 0}, 1, 2, 0, 1000, 4500, 24},     {0x10431cdf, 2, true, {0, 1, 0, 0}, 1, 2, 0, 1000, 4500, 24},
        {0x10431cef, 2, true, {0, 1, 0, 0}, 1, 2, 0, 1000, 4500, 24},     {0x10431d1f, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4500, 24},
        {0x10431da2, 2, false, {0, 1, 0, 0}, 1, 2, 0, 0, 0, 0},           {0x10431e02, 2, false, {0, 1, 0, 0}, 1, 2, 0, 0, 0, 0},
        {0x10431e12, 2, false, {0, 1, 0, 0}, 0, 1, -1, 0, 0, 0},          {0x10431ee2, 2, false, {0, 1, 0, 0}, 0, -1, -1, 0, 0, 0},
        {0x10431f12, 2, true, {0, 1, 0, 0}, 0, 1, -1, 1000, 4500, 24},    {0x10431f1f, 2, false, {0, 1, 0, 0}, 1, -1, 0, 0, 0, 0},
        {0x10431f62, 2, false, {0, 1, 0, 0}, 1, 2, 0, 0, 0, 0},           {0x10433a20, 2, true, {0, 1, 0, 0}, 1, 2, 0, 1000, 4500, 24},
        {0x10433a30, 2, true, {0, 1, 0, 0}, 1, 2, 0, 1000, 4500, 24},     {0x10433a40, 2, true, {0, 1, 0, 0}, 1, 2, 0, 1000, 4500, 24},
        {0x10433a50, 2, true, {0, 1, 0, 0}, 1, 2, 0, 1000, 4500, 24},     {0x10433a60, 2, true, {0, 1, 0, 0}, 1, 2, 0, 1000, 4500, 24},
        {0x17aa3845, 2, false, {0, 1, 0, 0}, 0, -1, -1, 0, 0, 0},         {0x17aa3846, 2, false, {0, 1, 0, 0}, 0, -1, -1, 0, 0, 0},
        {0x17aa3865, 2, false, {0, 1, 0, 0}, 0, -1, -1, 0, 0, 0},         {0x17aa3866, 2, false, {0, 1, 0, 0}, 0, -1, -1, 0, 0, 0},
        {0x17aa386e, 2, false, {0, 1, 0, 0}, 0, 2, -1, 0, 0, 0},          {0x17aa386f, 2, false, {0, 1, 0, 0}, 0, -1, -1, 0, 0, 0},
        {0x17aa3874, 2, false, {0, 1, 0, 0}, 0, -1, -1, 0, 0, 0},         {0x17aa3877, 2, false, {0, 1, 0, 0}, 0, -1, -1, 0, 0, 0},
        {0x17aa3878, 2, false, {0, 1, 0, 0}, 0, -1, -1, 0, 0, 0},         {0x17aa38a9, 2, false, {0, 1, 0, 0}, 0, 2, -1, 0, 0, 0},
        {0x17aa38ab, 2, false, {0, 1, 0, 0}, 0, 2, -1, 0, 0, 0},          {0x17aa38b4, 2, false, {0, 1, 0, 0}, 0, 1, -1, 0, 0, 0},
        {0x17aa38b5, 2, false, {0, 1, 0, 0}, 0, 1, -1, 0, 0, 0},          {0x17aa38b6, 2, false, {0, 1, 0, 0}, 0, 1, -1, 0, 0, 0},
        {0x17aa38b7, 2, false, {0, 1, 0, 0}, 0, 1, -1, 0, 0, 0},          {0x17aa38c7, 4, true, {1, 0, 1, 0}, 0, 2, -1, 1000, 4500, 24},
        {0x17aa38c8, 4, true, {1, 0, 1, 0}, 0, 2, -1, 1000, 4500, 24},    {0x17aa38f9, 2, false, {1, 0, 0, 0}, 0, 2, -1, 0, 0, 0},
        {0x17aa38fa, 2, false, {1, 0, 0, 0}, 0, 2, -1, 0, 0, 0},          {0x17aa3929, 4, true, {1, 0, 1, 0}, 0, 2, -1, 1000, 4500, 24},
        {0x17aa392b, 4, true, {1, 0, 1, 0}, 0, 2, -1, 1000, 4500, 24},
    };

    // ASUS UX3405MA. Its _DSD is complete except for the speaker ID GPIO.
    inline constexpr uint32_t kMissingSpeakerGPIOSubsystem = 0x10431a63;
    inline constexpr uint16_t kMissingSpeakerGPIOResource = 2;

    /* @return Wiring of a machine, *nullptr* if it is not in the table */
    inline const BoardProperties* boardProperties(uint16_t vendor, uint16_t device) {
        const uint32_t subsystem = uint32_t(vendor) << 16 | device;
        for (const auto& properties : kBoardProperties) {
            if (properties.subsystem == subsystem) {
                return &properties;
            }
        }
        return nullptr;
    }
}
