/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
// Complete 95-CC Nord Lead 3 v1.20 MIDI controller mapping (Manual pp. 143-146).
#pragma once
#include "Nl3Params.h"
#include <cstdint>

namespace nl3
{

enum class MidiCcKind : uint8_t
{
    Unmapped = 0,
    ModWheel,       // CC 1
    ChannelVolume,  // CC 7 (Rx background volume)
    Pan,            // CC 10 (Rx stereo pan)
    Expression,     // CC 11 (Morph Group 3 / Control Pedal)
    BankSelectLsb,  // CC 32 (Bank 0..7)
    SustainPedal,   // CC 64
    FilterType12,   // CC 44 (12 states: 0..5 Single, 6..11 Multi)
    DirectParam     // 88 direct Program parameter CCs
};

struct MidiCcAction
{
    MidiCcKind kind = MidiCcKind::Unmapped;
    int paramId = -1;
    int value = 0;
    // Secondary write used by CC 44 (Filter Type sets both P_FILT_MODE and P_FILT1_TYPE/P_FILT2_TYPE)
    int paramId2 = -1;
    int value2 = 0;
};

// Equal-segment discrete quantization per Manual p. 143: 0..127 divided into N equal zones.
int quantizeCcChoice(int ccVal, int numStates) noexcept;

// Decode CC 44 (12 states: 0..5 Single LP/HP/BP/BR/Classic/DistLP, 6..11 Multi 1..6).
void filterTypeFromCc44(int ccVal, int &outFiltMode, int &outType) noexcept;

// Map any incoming hardware MIDI CC (0..127) and value (0..127) to its NL3 action.
MidiCcAction mapHardwareMidiCc(int cc, int val) noexcept;

// Return the hardware MIDI CC number (0..127) for a Program ParamId, or -1 if SysEx-only.
int hardwareCcForParam(int paramId) noexcept;

// Count of unique hardware CCs recognized by mapHardwareMidiCc (verified == 95).
int countRecognizedHardwareCcs() noexcept;

} // namespace nl3
