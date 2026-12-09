/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
#include "Nl3Program.h"
#include <algorithm>
#include <cstring>

namespace nl3
{

Program Program::soundInit()
{
    Program p;
    for (int i = 0; i < N_CORE_PARAMS; ++i)
        p.core[static_cast<size_t>(i)] = CORE_PARAM_INFO[i].defVal;
    p.setName("Init sound");
    p.setCategory(14);
    p.version = 120;
    p.arpMask = 0xFFFF;
    p.arpMaskLen = 16;
    p.chordCount = 2;
    p.chordPositions.fill(0);
    p.chordPositions[0] = 0;
    p.chordPositions[1] = 7;
    p.transpose = 48;
    p.spare9Lo = 1;
    return p;
}

Program Program::fmInit()
{
    Program p = soundInit();
    p.setName("Init FM sound");
    p.core[P_OSC1_WAVE] = 5;
    p.core[P_OSC1_SYNC] = 1;
    p.core[P_OSC2_WAVE] = 5;
    p.core[P_OSC2_SYNC] = 1;
    p.core[P_OSC2_PARTIAL] = 1;
    p.core[P_OSC2_CARRIER_PITCH] = 26;
    p.core[P_OSC2_MOD_PITCH] = 40;
    p.core[P_OSCMOD_TYPE] = 4; // DFM
    p.core[P_LFO1_WAVE] = 1;   // Saw
    p.core[P_LFO1_ENV_KBS] = 1;
    p.core[P_LFO2_WAVE] = 1;   // Saw
    p.core[P_LFO2_ENV_KBS] = 1;
    p.core[P_FILT1_SLOPE] = 1; // 12 dB
    p.core[P_FENV_REL] = 0;
    p.core[P_NL3_UNISON_DETUNE] = 0;
    return p;
}

int Program::getParam(int id) const noexcept
{
    if (id >= 0 && id < N_CORE_PARAMS)
        return core[static_cast<size_t>(id)];
    if (isMorphParam(id)) {
        const int idx = id - P_MORPH_BASE;
        return static_cast<int>(morph[static_cast<size_t>(idx / N_MORPH_SLOTS)]
                                     [static_cast<size_t>(idx % N_MORPH_SLOTS)]);
    }
    return 0;
}

void Program::setParam(int id, int value) noexcept
{
    if (id >= 0 && id < N_CORE_PARAMS) {
        const auto &info = CORE_PARAM_INFO[id];
        core[static_cast<size_t>(id)] = std::clamp(value, info.minVal, info.maxVal);
        return;
    }
    if (isMorphParam(id)) {
        const int idx = id - P_MORPH_BASE;
        morph[static_cast<size_t>(idx / N_MORPH_SLOTS)][static_cast<size_t>(idx % N_MORPH_SLOTS)] =
            static_cast<int8_t>(std::clamp(value, -127, 127));
    }
}

void Program::setName(const std::string &newName) noexcept
{
    std::memset(name, 0, sizeof(name));
    const size_t n = std::min(newName.size(), static_cast<size_t>(NAME_MAX_LEN));
    for (size_t i = 0; i < n; ++i) {
        const unsigned char ch = static_cast<unsigned char>(newName[i]);
        name[i] = (ch >= 0x20 && ch <= 0x7E) ? static_cast<char>(ch) : '-';
    }
}

void Program::setCategory(uint8_t cat) noexcept
{
    const uint8_t clamped = std::min<uint8_t>(cat, static_cast<uint8_t>(N_CATEGORIES - 1));
    category = clamped;
    categoryPayload = clamped;
}

bool Program::hasExtendedFeatures() const noexcept
{
    return core[P_NL2_UNISON] != 0 || chordCount > 15;
}

std::string Program::describeExtendedFeatures() const
{
    std::string out;
    if (core[P_NL2_UNISON] != 0) {
        out += "- NL2 Unison (Stack=" + std::to_string(core[P_NL2_STACK])
            + ", Detune=" + std::to_string(core[P_NL2_UNISON_DETUNE])
            + ", Spread=" + std::to_string(core[P_NL2_SPREAD]) + "%)\n";
    }
    if (chordCount > 15) {
        out += "- Chord Memory count (" + std::to_string(chordCount) + ") exceeds 4-bit SysEx limit (15)\n";
    }
    return out;
}

} // namespace nl3
