/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
// Complete Nord Lead 3 v1.20 Program model (native fields, lossless round-trip spares, and NL2 Unison extensions).
#pragma once
#include "Nl3Params.h"
#include <array>
#include <cstdint>
#include <string>

namespace nl3
{

inline constexpr int NAME_MAX_LEN = 16;
inline constexpr int MAX_CHORD_NOTES = 24;

struct Program
{
    char name[NAME_MAX_LEN + 1] = {};
    uint8_t category = 14;         // 0..14 (14 = No Cat)
    uint8_t categoryPayload = 14;  // payload bits 1506..1513 (kept separate for lossless round-trip)
    uint16_t version = 120;        // 118 (v1.18) or 120 (v1.20)

    std::array<int, N_CORE_PARAMS> core = {};
    std::array<std::array<int8_t, N_MORPH_SLOTS>, N_MORPH_GROUPS> morph = {};

    uint16_t arpMask = 0xFFFF;     // Bit 15 = step 1 .. bit 0 = step 16
    uint8_t arpMaskLen = 16;       // 1..16 steps (stored as len-1 in 4-bit SysEx field)

    uint8_t chordCount = 2;        // 0..24 in .oamnl3, 0..15 in 4-bit SysEx field
    std::array<int8_t, MAX_CHORD_NOTES> chordPositions = {};

    // Lossless SysEx envelope and spare/unknown bit preservation
    uint8_t syxDeviceId = 0x7F;
    uint8_t syxMsgType = 0x21;
    uint8_t syxBank = 0;
    uint8_t syxLocation = 0;
    uint8_t transpose = 48;        // Constant 48 across all 1,916 verified patches
    uint8_t spare1 = 0;
    uint8_t spare2 = 0;
    uint8_t spare3 = 0;            // 2 bits
    uint8_t spare4 = 0;            // 1 bit
    uint8_t lfo1Spare1 = 0;        // bit 392
    uint8_t spare5 = 0;            // bit 394
    uint8_t spare6 = 0;            // bit 405
    uint8_t lfo2Spare2 = 0;        // bit 407
    uint8_t spare7 = 0;            // bit 409
    uint8_t spare8 = 0;            // bit 444 (1 in 7 factory patches)
    uint8_t spare9Hi = 0;          // bit 457
    uint8_t spare9Lo = 1;          // bit 458 (1 in v1.18+/v1.20 Sound Init & Alan banks)
    uint8_t trailing6 = 0;         // bits 1514..1519
    std::array<uint8_t, 15> headerSpares = {};

    static Program soundInit();
    static Program fmInit();

    int getParam(int id) const noexcept;
    void setParam(int id, int value) noexcept;
    void setName(const std::string &newName) noexcept;
    void setCategory(uint8_t cat) noexcept;
    bool hasExtendedFeatures() const noexcept;
    std::string describeExtendedFeatures() const;
};

} // namespace nl3
