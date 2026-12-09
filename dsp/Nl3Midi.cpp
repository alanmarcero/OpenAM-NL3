/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
#include "Nl3Midi.h"
#include <algorithm>

namespace nl3
{

namespace
{

struct DirectCcEntry
{
    int cc;
    int paramId;
    int numStates; // 0 = continuous 0..127 (or clamped to info.maxVal), >0 = discrete N-state selector
};

// Exact 88 direct Program parameter CCs from NL3 Manual pp. 143-146 (plus 6 channel CCs + CC 44 = 95 total).
constexpr DirectCcEntry DIRECT_CCS[] = {
    // Play control & Voice mode & Vibrato
    {5,   P_GLIDE_RATE,         0},
    {15,  P_MONO_MODE,          2},
    {16,  P_NL3_UNISON,         2},
    {17,  P_OCTAVE_SHIFT,       5},
    {53,  P_NL3_UNISON_DETUNE,  0},
    {54,  P_VIB_RATE,           0},
    {55,  P_VIB_AMT,            0}, // Clamped to 0..100 cents
    {56,  P_VIB_SOURCE,         3},
    {65,  P_GLIDE_MODE,         3},
    {94,  P_MONO_ALLOC,         3}, // 0=Last, 1=Lo, 2=Hi
    {111, P_LEGATO_MODE,        2},
    {112, P_CHORD_MEM,          2},

    // Arpeggiator
    {47,  P_ARP_RUN,            2},
    {50,  P_ARP_RATE,           0},
    {52,  P_ARP_SYNC,           2},
    {98,  P_ARP_SYNC_DIV,       0},

    // LFO 1
    {19,  P_LFO1_RATE,          0},
    {20,  P_LFO1_WAVE,          6},
    {21,  P_LFO1_DEST,          12},
    {22,  P_LFO1_AMT,           0},
    {81,  P_LFO1_SYNC,          2},
    {82,  P_LFO1_ENV_KBS,       3},
    {83,  P_LFO1_MONO,          2},
    {84,  P_LFO1_INV,           2},
    {99,  P_LFO1_SYNC_DIV,      0},

    // LFO 2
    {23,  P_LFO2_RATE,          0},
    {24,  P_LFO2_DEST,          12},
    {25,  P_LFO2_AMT,           0},
    {85,  P_LFO2_WAVE,          6},
    {86,  P_LFO2_SYNC,          2},
    {87,  P_LFO2_ENV_KBS,       3},
    {88,  P_LFO2_MONO,          2},
    {89,  P_LFO2_INV,           2},
    {100, P_LFO2_SYNC_DIV,      0},

    // Modulation Envelope
    {26,  P_MENV_ATK,           0},
    {27,  P_MENV_DEC_REL,       0},
    {28,  P_MENV_DEST,          12},
    {29,  P_MENV_AMT,           0},
    {101, P_MENV_EXP_ATK,       2},
    {108, P_MENV_INV,           2},
    {109, P_MENV_MODE,          2},
    {110, P_MENV_REPEAT,        2},

    // Oscillator 1
    {30,  P_OSC1_WAVE,          6},
    {35,  P_OSC1_SYNC,          2},
    {79,  P_OSC1_SHAPE,         0},
    {115, P_OSC1_SYNC_TUNE,     0},
    {117, P_OSC1_NOISE_SEED,    0},
    {119, P_OSC1_FM_AMT,        0},

    // Oscillator 2
    {31,  P_OSC2_WAVE,          6},
    {33,  P_OSC2_FINE,          0},
    {34,  P_OSC2_KBT_OFF,       2},
    {78,  P_OSC2_COARSE,        0},
    {90,  P_OSC2_NOISE_TYPE,    0},
    {93,  P_OSC2_FM_AMT,        0},
    {95,  P_OSC2_CARRIER_PITCH, 0},
    {96,  P_OSC2_MOD_PITCH,     0},
    {97,  P_OSC2_NOISE_FREQ,    0},
    {102, P_OSC2_SHAPE,         0},
    {103, P_OSC2_SYNC,          2},
    {104, P_OSC2_PARTIAL,       2},
    {116, P_OSC2_SYNC_TUNE,     0},
    {118, P_OSC2_NOISE_SEED,    0},

    // Oscillator Mod & Mix
    {8,   P_OSCMIX,             0},
    {70,  P_OSCMOD_AMT,         0},
    {105, P_OSCMOD_TYPE,        6},
    {106, P_OSCMIX_NOISE,       2},

    // Amplifier & Output
    {36,  P_AENV_DEC,           0},
    {37,  P_AENV_SUS,           0},
    {71,  P_OUTPUT_LVL,         0},
    {72,  P_AENV_REL,           0},
    {73,  P_AENV_ATK,           0},
    {107, P_AENV_EXP_ATK,       2},

    // Filter & Filter Envelope (CC 44 handled separately)
    {38,  P_FENV_ATK,           0},
    {39,  P_FENV_DEC,           0},
    {40,  P_FENV_SUS,           0},
    {41,  P_FENV_REL,           0},
    {42,  P_FILT_RES,           0},
    {43,  P_FENV_AMT,           0},
    {45,  P_FENV_VEL,           2},
    {46,  P_FILT1_KBT,          2},
    {58,  P_FILT1_SLOPE,        3},
    {59,  P_FILT_FREQ2,         0},
    {60,  P_FILT_BYPASS,        2},
    {61,  P_FILT2_ENV,          2},
    {62,  P_FENV_INV,           2},
    {63,  P_FENV_EXP_ATK,       2},
    {74,  P_FILT_FREQ1,         0},
    {114, P_FILT_DIST,          0},
};

} // namespace

int quantizeCcChoice(int ccVal, int numStates) noexcept
{
    if (numStates <= 1)
        return 0;
    const int clamped = std::clamp(ccVal, 0, 127);
    return std::min(numStates - 1, (clamped * numStates) >> 7);
}

void filterTypeFromCc44(int ccVal, int &outFiltMode, int &outType) noexcept
{
    const int idx = quantizeCcChoice(ccVal, 12);
    if (idx < 6) {
        outFiltMode = 0;
        outType = idx;
        return;
    }
    outFiltMode = 1;
    outType = idx - 6;
}

MidiCcAction mapHardwareMidiCc(int cc, int val) noexcept
{
    MidiCcAction act;
    const int v = std::clamp(val, 0, 127);

    if (cc == 1)  { act.kind = MidiCcKind::ModWheel;      act.value = v; return act; }
    if (cc == 7)  { act.kind = MidiCcKind::ChannelVolume; act.value = v; return act; }
    if (cc == 10) { act.kind = MidiCcKind::Pan;           act.value = v; return act; }
    if (cc == 11) { act.kind = MidiCcKind::Expression;    act.value = v; return act; }
    if (cc == 32) { act.kind = MidiCcKind::BankSelectLsb; act.value = v; return act; }
    if (cc == 64) { act.kind = MidiCcKind::SustainPedal;  act.value = v >= 64 ? 1 : 0; return act; }

    if (cc == 44) {
        int mode = 0;
        int type = 0;
        filterTypeFromCc44(v, mode, type);
        act.kind = MidiCcKind::FilterType12;
        act.paramId = P_FILT_MODE;
        act.value = mode;
        act.paramId2 = (mode == 0) ? P_FILT1_TYPE : P_FILT2_TYPE;
        act.value2 = type;
        return act;
    }

    for (const auto &entry : DIRECT_CCS) {
        if (entry.cc != cc)
            continue;
        act.kind = MidiCcKind::DirectParam;
        act.paramId = entry.paramId;
        if (entry.numStates > 0) {
            act.value = quantizeCcChoice(v, entry.numStates);
            return act;
        }
        const auto &info = CORE_PARAM_INFO[entry.paramId];
        if (info.maxVal < 127) {
            // Vibrato Amount maps 0..127 CC smoothly into 0..100 cents
            act.value = (v * info.maxVal + 63) / 127;
            return act;
        }
        act.value = std::clamp(v, info.minVal, info.maxVal);
        return act;
    }
    return act;
}

int hardwareCcForParam(int paramId) noexcept
{
    for (const auto &entry : DIRECT_CCS) {
        if (entry.paramId == paramId)
            return entry.cc;
    }
    if (paramId == P_FILT1_TYPE || paramId == P_FILT2_TYPE || paramId == P_FILT_MODE)
        return 44;
    return -1;
}

int countRecognizedHardwareCcs() noexcept
{
    int count = 0;
    for (int cc = 0; cc < 128; ++cc) {
        if (mapHardwareMidiCc(cc, 64).kind != MidiCcKind::Unmapped)
            ++count;
    }
    return count;
}

} // namespace nl3
