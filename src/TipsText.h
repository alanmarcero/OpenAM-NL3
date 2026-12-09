/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
// Clean trademark-free hardware tooltips for FRONT and EDIT controls.
#pragma once
#include "Nl3Params.h"
#include <juce_core/juce_core.h>

namespace nl3ui
{

inline juce::String tooltipForParam(int id)
{
    if (nl3::isMorphParam(id)) {
        const int idx = id - nl3::P_MORPH_BASE;
        const int g = idx / nl3::N_MORPH_SLOTS;
        const int s = idx % nl3::N_MORPH_SLOTS;
        return juce::String(nl3::MORPH_GROUP_NAME[g]) + " Morph -> " + nl3::MORPH_SLOT_NAME[s]
             + " (drag vertical, double-click 0, right-click for Lock/CC/Value)";
    }

    switch (id) {
    case nl3::P_MASTER_VOL: return "Master Output Level (global, preserved across program changes)";
    case nl3::P_VIB_SOURCE: return "Global Vibrato Control Source: Off, Mod Wheel, or Aftertouch (Shift: edit Vibrato)";
    case nl3::P_ARP_RATE:   return "Arpeggiator Rate (30-240 BPM) or Clock Sync division when Clock is lit (Shift+drag: sync)";
    case nl3::P_ARP_RUN:    return "Arpeggiator Run On/Off (Shift: edit Arp / Sub-Arp / Mask)";
    case nl3::P_CHORD_MEM:  return "Chord Memory / Stack On/Off (Hold + play keys to learn chord; Shift+click: Stack Learn)";
    case nl3::P_KB_HOLD:    return "Keyboard Hold / Arp Hold latch (Shift+click: Panic All Notes Off)";
    case nl3::P_GLIDE_RATE: return "Constant-rate Portamento / Glide speed";
    case nl3::P_GLIDE_MODE: return "Glide Mode: Off, On (always), or Auto (legato only)";
    case nl3::P_MONO_MODE:  return "Voice Mode: Poly or Mono (Shift+click: cycle Last / Lo / Hi note priority)";
    case nl3::P_LEGATO_MODE:return "Legato Mode On/Off (works in both Mono and Polyphonic Legato / Parallel Glide)";
    case nl3::P_NL3_UNISON: return "NL3 UNISON: classic 5-virtual-voice stereo ensemble (zero polyphony reduction)";
    case nl3::P_NL3_UNISON_DETUNE: return "Unison Detune (classic stereo ensemble depth and duplicate-note Stack Detune)";
    case nl3::P_NL2_UNISON: return "UNISON STACK (NL2): enable true 1-24 voice stacked stereo unison (zero polyphony loss)";
    case nl3::P_NL2_STACK:  return "Unison Stack Voice Count (1-24 voices per note; turning above 1 enables Unison Stack)";
    case nl3::P_NL2_UNISON_DETUNE: return "Unison Stack Detune spread across stacked voices";
    case nl3::P_NL2_SPREAD: return "Unison Stack Stereo Spread across stacked voices (0-100%)";
    case nl3::P_OCTAVE_SHIFT: return "Program Octave Shift (-2 to +2 octaves)";
    case nl3::P_LFO1_RATE:  return "LFO 1 Rate (33.8s to 523 Hz audio-rate, or Clock Sync divisor; Shift+drag toggles Sync)";
    case nl3::P_LFO1_WAVE:  return "LFO 1 Waveform (Tri, Down-Saw, Square, Random, Smooth Rand, Special; Shift: Free/Env/KBS)";
    case nl3::P_LFO1_DEST:  return "LFO 1 Destination (Shift: Mono LFO toggle; Monitor+click: temporary mute)";
    case nl3::P_LFO1_AMT:   return "LFO 1 Amount (Shift+click: Invert polarity)";
    case nl3::P_LFO2_RATE:  return "LFO 2 Rate (33.8s to 523 Hz audio-rate, or Clock Sync divisor; Shift+drag toggles Sync)";
    case nl3::P_LFO2_WAVE:  return "LFO 2 Waveform (Shift: Free/Env/KBS)";
    case nl3::P_LFO2_DEST:  return "LFO 2 Destination (includes Resonance and Pan; Shift: Mono toggle)";
    case nl3::P_LFO2_AMT:   return "LFO 2 Amount (Shift+click: Invert polarity)";
    case nl3::P_MENV_ATK:   return "Mod Env Attack (0.5 ms to 45 s; Shift+click: Linear / Concave-Up Exponential)";
    case nl3::P_MENV_DEC_REL: return "Mod Env Decay or Release time (Shift+click: A/D vs A/R mode)";
    case nl3::P_MENV_DEST:  return "Mod Env Destination (Shift+click: Repeat loop in A/D mode)";
    case nl3::P_MENV_AMT:   return "Mod Env Amount (Shift+click: Invert polarity)";
    case nl3::P_OSC1_WAVE:  return "Osc 1 Waveform (Shift+click: Hard Sync / Synced Noise / Dual Sine FM)";
    case nl3::P_OSC1_SHAPE: return "Osc 1 Shape: PW / Tri Clip / Sine FB / Noise LPF / Dual Sine Mix / Sync Tune / FM Amt";
    case nl3::P_OSC2_WAVE:  return "Osc 2 Waveform (Shift+click: Hard Sync / Synced Noise / Dual Sine FM)";
    case nl3::P_OSC2_PARTIAL: return "Osc 2 Partial No. mode: Semitones vs Harmonics/Subharmonics (Shift: KBT Off fixed Hz)";
    case nl3::P_OSC2_COARSE: return "Osc 2 Coarse Pitch (Semitones, Partials, Dual Sine Carrier, Noise Freq, or fixed Hz)";
    case nl3::P_OSC2_FINE:  return "Osc 2 Fine Pitch (+/-50 cents, Dual Sine Modulator pitch, or Noise Filter LP/BP/HP)";
    case nl3::P_OSC2_SHAPE: return "Osc 2 Shape: PW / Tri Clip / Sine FB / Noise Res / Dual Sine Mix / Sync Tune / FM Amt";
    case nl3::P_OSCMOD_TYPE: return "Osc Modulation Mode: DM, DIST, FILT (Filter FM), FM (Linear), DFM (Phase Mod), RM (AM->RM)";
    case nl3::P_OSCMOD_AMT: return "Osc Modulation Depth (or DM hidden oscillator semitone pitch)";
    case nl3::P_OSCMIX:     return "Oscillator Mixer balance: Osc 1 (left) to Osc 2 or Noise3 (right; Shift+click: Noise3)";
    case nl3::P_AENV_ATK:   return "Amp Env Attack (0.5 ms to 45 s; Shift+click: Linear / Exponential)";
    case nl3::P_AENV_DEC:   return "Amp Env Decay (0.5 ms to 45 s)";
    case nl3::P_AENV_SUS:   return "Amp Env Sustain (-inf to 0 dB)";
    case nl3::P_AENV_REL:   return "Amp Env Release (0.5 ms to 45 s, max = Hold)";
    case nl3::P_OUTPUT_LVL: return "Program Output Level (morphable)";
    case nl3::P_FENV_ATK:   return "Filter Env Attack (0.5 ms to 45 s; Shift+click: Linear / Exponential)";
    case nl3::P_FENV_DEC:   return "Filter Env Decay (0.5 ms to 45 s)";
    case nl3::P_FENV_SUS:   return "Filter Env Sustain";
    case nl3::P_FENV_REL:   return "Filter Env Release (0.5 ms to 45 s, max = Hold)";
    case nl3::P_FENV_VEL:   return "Filter Env Velocity sensitivity On/Off";
    case nl3::P_FENV_AMT:   return "Filter Env Amount (Shift+click: Unipolar Invert)";
    case nl3::P_FILT_FREQ1: return "Filter 1 Cutoff / Center Frequency (12 Hz to 20 kHz)";
    case nl3::P_FILT1_SLOPE: return "Single Filter Slope: 6 dB (BP = Peak EQ), 12 dB, or 24 dB/oct";
    case nl3::P_FILT1_TYPE: return "Single Filter Type: LP, HP, BP, BR, Classic Ladder, or Dist LP";
    case nl3::P_FILT_RES:   return "Filter Resonance (shared across both filters in Multi mode)";
    case nl3::P_FILT1_KBT:  return "Filter 1 Keyboard Tracking 1:1 from C2 (Shift+click: Osc2 Bypass / Noise3 Only)";
    case nl3::P_FILT_FREQ2: return "Filter 2 Cutoff / Peak-Notch Spread (Multi mode) or Dist LP Overdrive (Single Dist LP)";
    case nl3::P_FILT2_TYPE: return "Multi Filter Type: LP-BP Par, LP-HP Par, HP-LP Ser, BP-BP Par, Multi Peak, Multi Notch (Shift: Filt2 Env)";
    default:
        break;
    }
    return juce::String(nl3::paramDisplayName(id)) + " (right-click for Lock Param / CC Assignment / Value)";
}

} // namespace nl3ui
