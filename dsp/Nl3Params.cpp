/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
#include "Nl3Params.h"
#include "Nl3Program.h"
#include "Nl3Tables.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace nl3
{

const ParamInfo CORE_PARAM_INFO[N_CORE_PARAMS] = {
    // Oscillator 1 (6)
    {"osc1_wave",         "Osc 1 Waveform",        "Osc1 Wave",  0, 5,   0, false, false},
    {"osc1_sync",         "Osc 1 Sync / FM",       "Osc1 Sync",  0, 1,   0, true,  false},
    {"osc1_shape",        "Osc 1 Shape",           "Osc1 Shape", 0, 127, 0, false, false},
    {"osc1_sync_tune",    "Osc 1 Sync Detune",     "O1 SyncTn",  0, 127, 0, false, false},
    {"osc1_noise_seed",   "Osc 1 Noise Timbre",    "O1 NseSeed", 0, 127, 0, false, false},
    {"osc1_fm_amt",       "Osc 1 Dual Sine FM",    "O1 FM Amt",  0, 127, 0, false, false},

    // Oscillator 2 (14)
    {"osc2_wave",         "Osc 2 Waveform",        "Osc2 Wave",  0, 5,   0,   false, false},
    {"osc2_sync",         "Osc 2 Sync / FM",       "Osc2 Sync",  0, 1,   0,   true,  false},
    {"osc2_coarse",       "Osc 2 Coarse",          "O2 Coarse",  0, 127, 64,  false, false},
    {"osc2_fine",         "Osc 2 Fine",            "O2 Fine",    0, 127, 64,  false, false},
    {"osc2_kbt_off",      "Osc 2 KBT Off (Hz)",    "O2 KBT Off", 0, 1,   0,   true,  false},
    {"osc2_partial",      "Osc 2 Partial No.",     "O2 Partial", 0, 1,   0,   true,  false},
    {"osc2_shape",        "Osc 2 Shape",           "Osc2 Shape", 0, 127, 0,   false, false},
    {"osc2_sync_tune",    "Osc 2 Sync Detune",     "O2 SyncTn",  0, 127, 0,   false, false},
    {"osc2_noise_seed",   "Osc 2 Noise Timbre",    "O2 NseSeed", 0, 127, 0,   false, false},
    {"osc2_fm_amt",       "Osc 2 Dual Sine FM",    "O2 FM Amt",  0, 127, 0,   false, false},
    {"osc2_carrier",      "Osc 2 Dual Sine Car",   "O2 Carrier", 0, 127, 20,  false, false},
    {"osc2_mod_pitch",    "Osc 2 Dual Sine Mod",   "O2 ModPtch", 0, 127, 21,  false, false},
    {"osc2_noise_type",   "Osc 2 Noise Flt Type",  "O2 NseType", 0, 127, 64,  false, false},
    {"osc2_noise_freq",   "Osc 2 Noise Flt Freq",  "O2 NseFreq", 0, 127, 100, false, false},

    // Osc Mod & Mix (4)
    {"oscmod_type",       "Osc Mod Mode",          "OscMod",     0, 5,   3,   false, false},
    {"oscmod_amt",        "Osc Mod Amount",        "Mod Amt",    0, 127, 0,   false, false},
    {"oscmix",            "Osc Mix",               "Osc Mix",    0, 127, 0,   false, false},
    {"oscmix_noise",      "Osc Mix Noise3",        "Noise3",     0, 1,   0,   true,  false},

    // Filter 1 & 2 (11)
    {"filt_mode",         "Filter Mode",           "Flt Mode",   0, 1,   0,   true,  false},
    {"filt1_type",        "Single Filter Type",    "Flt1 Type",  0, 5,   0,   false, false},
    {"filt1_slope",       "Filter 1 Slope",        "Flt1 Slope", 0, 2,   2,   false, false},
    {"filt_freq1",        "Filter Frequency 1",    "Flt1 Freq",  0, 127, 127, false, false},
    {"filt_res",          "Filter Resonance",      "Resonance",  0, 127, 0,   false, false},
    {"filt1_kbt",         "Filter KB Track",       "Flt KBT",    0, 1,   0,   true,  false},
    {"filt_bypass",       "Osc2Byp / Noise3 Only", "Osc2Byp",    0, 1,   0,   true,  false},
    {"filt_dist",         "Dist LP Drive",         "Flt Dist",   0, 127, 0,   false, false},
    {"filt2_type",        "Multi Filter Type",     "Multi Flt",  0, 5,   0,   false, false},
    {"filt_freq2",        "Filter Frequency 2",    "Flt2 Freq",  0, 127, 100, false, false},
    {"filt2_env",         "Filter 2 Env Ctrl",     "Flt2 Env",   0, 1,   0,   true,  false},

    // Filter Envelope (8)
    {"fenv_atk",          "Filter Env Attack",     "FEnv Atk",   0, 127, 0,   false, false},
    {"fenv_exp_atk",      "Filter Env Exp Atk",    "FEnv Exp",   0, 1,   0,   true,  false},
    {"fenv_dec",          "Filter Env Decay",      "FEnv Dec",   0, 127, 64,  false, false},
    {"fenv_sus",          "Filter Env Sustain",    "FEnv Sus",   0, 127, 127, false, false},
    {"fenv_rel",          "Filter Env Release",    "FEnv Rel",   0, 127, 10,  false, false},
    {"fenv_amt",          "Filter Env Amount",     "FEnv Amt",   0, 127, 0,   false, false},
    {"fenv_vel",          "Filter Env Velocity",   "FEnv Vel",   0, 1,   0,   true,  false},
    {"fenv_inv",          "Filter Env Invert",     "FEnv Inv",   0, 1,   0,   true,  false},

    // Amp Envelope & Output (6)
    {"aenv_atk",          "Amp Env Attack",        "AEnv Atk",   0, 127, 0,   false, false},
    {"aenv_exp_atk",      "Amp Env Exp Atk",       "AEnv Exp",   0, 1,   0,   true,  false},
    {"aenv_dec",          "Amp Env Decay",         "AEnv Dec",   0, 127, 64,  false, false},
    {"aenv_sus",          "Amp Env Sustain",       "AEnv Sus",   0, 127, 127, false, false},
    {"aenv_rel",          "Amp Env Release",       "AEnv Rel",   0, 127, 10,  false, false},
    {"output_lvl",        "Output Level",          "Out Level",  0, 127, 100, false, false},

    // LFO 1 (9)
    {"lfo1_rate",         "LFO 1 Rate",            "LFO1 Rate",  0, 127, 50,  false, false},
    {"lfo1_sync",         "LFO 1 Clock Sync",      "LFO1 Sync",  0, 1,   0,   true,  false},
    {"lfo1_sync_div",     "LFO 1 Sync Divisor",    "LFO1 Div",   0, 127, 69,  false, false},
    {"lfo1_wave",         "LFO 1 Waveform",        "LFO1 Wave",  0, 5,   0,   false, false},
    {"lfo1_dest",         "LFO 1 Destination",     "LFO1 Dest",  0, 11,  6,   false, false},
    {"lfo1_amt",          "LFO 1 Amount",          "LFO1 Amt",   0, 127, 0,   false, false},
    {"lfo1_inv",          "LFO 1 Invert",          "LFO1 Inv",   0, 1,   0,   true,  false},
    {"lfo1_env_kbs",      "LFO 1 Env / KBS",       "LFO1 Trig",  0, 2,   0,   false, false},
    {"lfo1_mono",         "LFO 1 Mono",            "LFO1 Mono",  0, 1,   0,   true,  false},

    // LFO 2 (9)
    {"lfo2_rate",         "LFO 2 Rate",            "LFO2 Rate",  0, 127, 50,  false, false},
    {"lfo2_sync",         "LFO 2 Clock Sync",      "LFO2 Sync",  0, 1,   0,   true,  false},
    {"lfo2_sync_div",     "LFO 2 Sync Divisor",    "LFO2 Div",   0, 127, 69,  false, false},
    {"lfo2_wave",         "LFO 2 Waveform",        "LFO2 Wave",  0, 5,   0,   false, false},
    {"lfo2_dest",         "LFO 2 Destination",     "LFO2 Dest",  0, 11,  7,   false, false},
    {"lfo2_amt",          "LFO 2 Amount",          "LFO2 Amt",   0, 127, 0,   false, false},
    {"lfo2_inv",          "LFO 2 Invert",          "LFO2 Inv",   0, 1,   0,   true,  false},
    {"lfo2_env_kbs",      "LFO 2 Env / KBS",       "LFO2 Trig",  0, 2,   0,   false, false},
    {"lfo2_mono",         "LFO 2 Mono",            "LFO2 Mono",  0, 1,   0,   true,  false},

    // Modulation Envelope (8)
    {"menv_atk",          "Mod Env Attack",        "MEnv Atk",   0, 127, 0,   false, false},
    {"menv_exp_atk",      "Mod Env Exp Atk",       "MEnv Exp",   0, 1,   0,   true,  false},
    {"menv_dec_rel",      "Mod Env Decay/Rel",     "MEnv D/R",   0, 127, 64,  false, false},
    {"menv_mode",         "Mod Env AD / AR",       "MEnv Mode",  0, 1,   0,   true,  false},
    {"menv_dest",         "Mod Env Destination",   "MEnv Dest",  0, 11,  9,   false, false},
    {"menv_amt",          "Mod Env Amount",        "MEnv Amt",   0, 127, 0,   false, false},
    {"menv_inv",          "Mod Env Invert",        "MEnv Inv",   0, 1,   0,   true,  false},
    {"menv_repeat",       "Mod Env Repeat",        "MEnv Rpt",   0, 1,   0,   true,  false},

    // Voice, Glide, Dual Unison, Vibrato & Chord (16)
    {"mono_mode",         "Mono Mode",             "Mono",       0, 1,   0,   true,  false},
    {"mono_alloc",        "Mono Priority",         "Priority",   0, 2,   0,   false, false},
    {"legato_mode",       "Legato Mode",           "Legato",     0, 1,   0,   true,  false},
    {"glide_mode",        "Glide Mode",            "Glide",      0, 2,   0,   false, false},
    {"glide_rate",        "Glide Rate",            "Glide Rate", 0, 127, 64,  false, false},
    {"nl3_unison",        "NL3 Unison",            "NL3 Uni",    0, 1,   0,   true,  false},
    {"nl3_unison_detune", "NL3 Unison Detune",     "NL3 Det",    0, 127, 64,  false, false},
    {"nl2_unison",        "NL2 Unison",            "NL2 Uni",    0, 1,   0,   true,  false},
    {"nl2_stack",         "Unison Stack Voices",   "Stack",      1, 24,  4,   false, false},
    {"nl2_unison_detune", "NL2 Unison Detune",     "NL2 Det",    0, 127, 32,  false, false},
    {"nl2_spread",        "NL2 Stereo Spread",     "Spread",     0, 100, 100, false, false},
    {"vib_source",        "Vibrato Source",        "Vib Src",    0, 2,   0,   false, false},
    {"vib_rate",          "Vibrato Rate",          "Vib Rate",   0, 127, 64,  false, false},
    {"vib_amt",           "Vibrato Amount",        "Vib Amt",    0, 100, 60,  false, false},
    {"octave_shift",      "Octave Shift",          "Octave",     0, 4,   2,   false, false},
    {"chord_mem",         "Chord Memory / Stack",  "ChordMem",   0, 1,   0,   true,  false},

    // Arpeggiator & Sub-Arp (10)
    {"arp_run",           "Arpeggio Run",          "Arp Run",    0, 1,   0,   true,  false},
    {"arp_rate",          "Arpeggio Rate",         "Arp Rate",   0, 127, 64,  false, false},
    {"arp_sync",          "Arpeggio Clock Sync",   "Arp Sync",   0, 1,   0,   true,  false},
    {"arp_sync_div",      "Arpeggio Sync Divisor", "Arp Div",    0, 127, 69,  false, false},
    {"arp_mode",          "Arpeggio Direction",    "Arp Dir",    0, 3,   0,   false, false},
    {"arp_range",         "Arpeggio Range",        "Arp Oct",    0, 3,   0,   false, false},
    {"arp_sub_mode",      "Arpeggio Mode",         "Arp Mode",   0, 3,   0,   false, false},
    {"arp_kbd_sync",      "Arpeggio Kbd Sync",     "Arp KSync",  0, 1,   0,   true,  false},
    {"sub_arp_mode",      "Sub-Arp Direction",     "Sub Dir",    0, 4,   0,   false, false},
    {"sub_arp_range",     "Sub-Arp Range",         "Sub Notes",  0, 7,   1,   false, false},

    // Global / Plugin Settings (15)
    {"master_vol",        "Master Level",          "Master",     0, 127,   100, false, true},
    {"clock_source",      "Clock Source",          "Clock Src",  0, 1,     0,   true,  true},
    {"master_bpm",        "Master BPM",            "BPM",        30, 240,  120, false, true},
    {"clock_key_sync",    "Clock Key Sync",        "Clk KSync",  0, 1,     0,   true,  true},
    {"master_tune_semi",  "Master Tune Semi",      "Tune Semi",  -6, 6,    0,   false, true},
    {"master_tune_cent",  "Master Tune Cent",      "Tune Cent",  -100,100, 0,   false, true},
    {"bend_down",         "Pitch Bend Down",       "Bend Dn",    0, 12,    2,   false, true},
    {"bend_up",           "Pitch Bend Up",         "Bend Up",    0, 12,    2,   false, true},
    {"morph3_src",        "Morph 3 Source",        "Morph3",     0, 2,     0,   false, true},
    {"act_pstick",        "Active Pitch Bend",     "P.Stick",    0, 1,     1,   true,  true},
    {"act_spedal",        "Active Sustain/Hold",   "S.Pedal",    0, 1,     1,   true,  true},
    {"act_wheel",         "Active Mod Wheel",      "Wheel",      0, 1,     1,   true,  true},
    {"polyphony",         "Polyphony Limit",       "Voices",     0, 2,     2,   false, true},
    {"quality",           "Oversampling Quality",  "Quality",    0, 1,     1,   true,  true},
    {"kb_hold",           "Keyboard Hold",         "KB Hold",    0, 1,     0,   true,  true},
};

const char *const MORPH_GROUP_ID[N_MORPH_GROUPS] = {"whl", "at", "vel", "kbd"};
const char *const MORPH_GROUP_NAME[N_MORPH_GROUPS] = {"Wheel", "ATouch", "Velocity", "Keyboard"};

const char *const MORPH_SLOT_ID[N_MORPH_SLOTS] = {
    "lfo1_rate", "lfo1_amt", "lfo2_rate", "lfo2_amt",
    "menv_atk", "menv_dec", "menv_amt",
    "osc2_fine", "osc2_coarse", "oscmod", "oscmix", "osc1_shape", "osc2_shape",
    "aenv_atk", "aenv_dec", "aenv_sus", "aenv_rel",
    "fenv_atk", "fenv_dec", "fenv_sus", "fenv_rel", "fenv_amt",
    "filt_freq1", "filt_freq2", "filt_res", "output_lvl"
};

const char *const MORPH_SLOT_NAME[N_MORPH_SLOTS] = {
    "LFO1 Rate", "LFO1 Amt", "LFO2 Rate", "LFO2 Amt",
    "ModEnv Atk", "ModEnv D/R", "ModEnv Amt",
    "Osc2 Fine", "Osc2 Coarse", "Osc Mod", "Osc Mix", "Osc1 Shape", "Osc2 Shape",
    "Amp Atk", "Amp Dec", "Amp Sus", "Amp Rel",
    "Flt Atk", "Flt Dec", "Flt Sus", "Flt Rel", "Flt EnvAmt",
    "Flt1 Freq", "Flt2/Dist", "Flt Res", "Out Level"
};

const char *const CATEGORY_NAMES[N_CATEGORIES] = {
    "Acoustic", "Arpeggio", "Bass", "Classic", "Drum",
    "Fantasy", "FX", "Lead", "Organ", "Pad",
    "Piano", "Synth", "User1", "User2", "No Cat"
};

const int MORPH_SLOT_DEFAULT_PARAM[N_MORPH_SLOTS] = {
    P_LFO1_RATE, P_LFO1_AMT, P_LFO2_RATE, P_LFO2_AMT,
    P_MENV_ATK, P_MENV_DEC_REL, P_MENV_AMT,
    P_OSC2_FINE, P_OSC2_COARSE, P_OSCMOD_AMT, P_OSCMIX, P_OSC1_SHAPE, P_OSC2_SHAPE,
    P_AENV_ATK, P_AENV_DEC, P_AENV_SUS, P_AENV_REL,
    P_FENV_ATK, P_FENV_DEC, P_FENV_SUS, P_FENV_REL, P_FENV_AMT,
    P_FILT_FREQ1, P_FILT_FREQ2, P_FILT_RES, P_OUTPUT_LVL
};

int resolveActiveMorphTarget(int slot, int osc1Wave, int osc1Sync, int osc2Wave, int osc2Sync,
                             int filtMode, int filt1Type) noexcept
{
    if (slot < 0 || slot >= N_MORPH_SLOTS)
        return -1;
    if (slot == MS_OSC1_SHAPE) {
        if (osc1Sync == 0)
            return P_OSC1_SHAPE;
        if (osc1Wave == 4)
            return P_OSC1_NOISE_SEED;
        if (osc1Wave == 5)
            return P_OSC1_FM_AMT;
        return P_OSC1_SYNC_TUNE;
    }
    if (slot == MS_OSC2_SHAPE) {
        if (osc2Sync == 0)
            return P_OSC2_SHAPE;
        if (osc2Wave == 4)
            return P_OSC2_NOISE_SEED;
        if (osc2Wave == 5)
            return P_OSC2_FM_AMT;
        return P_OSC2_SYNC_TUNE;
    }
    if (slot == MS_OSC2_COARSE) {
        if (osc2Wave == 5)
            return P_OSC2_CARRIER_PITCH;
        if (osc2Wave == 4 && osc2Sync == 0)
            return P_OSC2_NOISE_FREQ;
        return P_OSC2_COARSE;
    }
    if (slot == MS_OSC2_FINE) {
        if (osc2Wave == 5)
            return P_OSC2_MOD_PITCH;
        if (osc2Wave == 4 && osc2Sync == 0)
            return P_OSC2_NOISE_TYPE;
        return P_OSC2_FINE;
    }
    if (slot == MS_FILT_FREQ2) {
        if (filtMode == 0 && filt1Type == 5)
            return P_FILT_DIST;
        return P_FILT_FREQ2;
    }
    return MORPH_SLOT_DEFAULT_PARAM[slot];
}

ParamInfo getParamInfo(int id) noexcept
{
    if (id >= 0 && id < N_CORE_PARAMS)
        return CORE_PARAM_INFO[id];
    return {"morph", "Morph", "Morph", -127, 127, 0, false, false};
}

std::string paramIdString(int id)
{
    if (id >= 0 && id < N_CORE_PARAMS)
        return CORE_PARAM_INFO[id].id;
    if (isMorphParam(id)) {
        const int idx = id - P_MORPH_BASE;
        const int g = idx / N_MORPH_SLOTS;
        const int s = idx % N_MORPH_SLOTS;
        return std::string("m_") + MORPH_GROUP_ID[g] + "_" + MORPH_SLOT_ID[s];
    }
    return "unknown";
}

std::string paramDisplayName(int id)
{
    if (id >= 0 && id < N_CORE_PARAMS)
        return CORE_PARAM_INFO[id].name;
    if (isMorphParam(id)) {
        const int idx = id - P_MORPH_BASE;
        const int g = idx / N_MORPH_SLOTS;
        const int s = idx % N_MORPH_SLOTS;
        return std::string(MORPH_GROUP_NAME[g]) + " -> " + MORPH_SLOT_NAME[s];
    }
    return "Unknown";
}

namespace
{
std::string fmtHz(double hz)
{
    char buf[32];
    if (hz >= 1000.0) {
        std::snprintf(buf, sizeof(buf), "%.2fkHz", hz * 0.001);
        return buf;
    }
    if (hz >= 100.0) {
        std::snprintf(buf, sizeof(buf), "%.1fHz", hz);
        return buf;
    }
    std::snprintf(buf, sizeof(buf), "%.2fHz", hz);
    return buf;
}

std::string fmtTime(double sec, bool allowInf, int rawVal)
{
    if (allowInf && rawVal >= 127)
        return "Inf";
    char buf[32];
    if (sec < 0.01) {
        std::snprintf(buf, sizeof(buf), "%.2fms", sec * 1000.0);
        return buf;
    }
    if (sec < 1.0) {
        std::snprintf(buf, sizeof(buf), "%.1fms", sec * 1000.0);
        return buf;
    }
    std::snprintf(buf, sizeof(buf), "%.2fs", sec);
    return buf;
}
} // namespace

std::string formatParamValue(int id, int val, const Program *prog)
{
    static const char *const OSC_WAVES[6] = {"Saw", "Pulse", "Tri", "Sine", "Noise", "DualSine"};
    static const char *const OSC_MODS[6] = {"DM", "DIST", "FILT", "FM", "DFM", "RM"};
    static const char *const FLT1_TYPES[6] = {"LP", "HP", "BP", "BR", "Classic", "Dist LP"};
    static const char *const FLT2_TYPES[6] = {"LP-BP Par", "LP-HP Par", "HP-LP Ser", "BP-BP Par", "Multi Peak", "Multi Notch"};
    static const char *const SLOPES[3] = {"6 dB", "12 dB", "24 dB"};
    static const char *const LFO_WAVES[6] = {"Tri", "Saw", "Square", "Random", "SmRnd", "Special"};
    static const char *const LFO1_DESTS[12] = {"Osc1", "Osc2", "Osc1+2", "Flt1", "Flt2", "Flt1+2",
                                                "Shape1", "Shape2", "Shape1+2", "OscMod", "OscMix", "Amp"};
    static const char *const LFO2_DESTS[12] = {"Osc1", "Osc2", "Osc1+2", "Flt1", "Flt2", "Flt1+2",
                                                "Shape1", "Shape2", "Shape1+2", "OscMod", "Res", "Pan"};
    static const char *const MENV_DESTS[12] = {"Osc1", "Osc2", "Osc1+2", "Flt1", "Flt2", "Flt1+2",
                                                "Shape1", "Shape2", "Shape1+2", "OscMod", "OscMix", "LFO1"};
    static const char *const ENV_KBS[3] = {"Free", "Env", "KB Sync"};
    static const char *const MONO_PRIO[3] = {"Last", "Low", "High"};
    static const char *const GLIDE_M[3] = {"Off", "On", "Auto"};
    static const char *const VIB_SRC[3] = {"Off", "Wheel", "A.Touch"};
    static const char *const ARP_DIR[4] = {"Up", "Down", "Up&Down", "Random"};
    static const char *const SUB_DIR[5] = {"Up", "Down", "Up&Down", "Random", "Still"};
    static const char *const ARP_SUB[4] = {"Normal", "Sub", "Mask", "Sub+Mask"};
    static const char *const MORPH3[3] = {"Auto", "A.Touch", "CtrlPedal"};
    static const char *const POLY_STR[3] = {"8 Voices", "16 Voices", "24 Voices"};

    char buf[48];
    if (isMorphParam(id)) {
        std::snprintf(buf, sizeof(buf), "%+d", std::clamp(val, -127, 127));
        return buf;
    }

    switch (id) {
    case P_OSC1_WAVE:
    case P_OSC2_WAVE:
        return OSC_WAVES[std::clamp(val, 0, 5)];
    case P_OSCMOD_TYPE:
        return OSC_MODS[std::clamp(val, 0, 5)];
    case P_FILT_MODE:
        return val ? "Multi" : "Single";
    case P_FILT1_TYPE:
        return FLT1_TYPES[std::clamp(val, 0, 5)];
    case P_FILT2_TYPE:
        return FLT2_TYPES[std::clamp(val, 0, 5)];
    case P_FILT1_SLOPE:
        return SLOPES[std::clamp(val, 0, 2)];
    case P_LFO1_WAVE:
    case P_LFO2_WAVE:
        return LFO_WAVES[std::clamp(val, 0, 5)];
    case P_LFO1_DEST:
        return LFO1_DESTS[std::clamp(val, 0, 11)];
    case P_LFO2_DEST:
        return LFO2_DESTS[std::clamp(val, 0, 11)];
    case P_MENV_DEST:
        return MENV_DESTS[std::clamp(val, 0, 11)];
    case P_LFO1_ENV_KBS:
    case P_LFO2_ENV_KBS:
        return ENV_KBS[std::clamp(val, 0, 2)];
    case P_MONO_ALLOC:
        return MONO_PRIO[std::clamp(val, 0, 2)];
    case P_GLIDE_MODE:
        return GLIDE_M[std::clamp(val, 0, 2)];
    case P_VIB_SOURCE:
        return VIB_SRC[std::clamp(val, 0, 2)];
    case P_ARP_MODE:
        return ARP_DIR[std::clamp(val, 0, 3)];
    case P_SUB_ARP_MODE:
        return SUB_DIR[std::clamp(val, 0, 4)];
    case P_ARP_SUB_MODE:
        return ARP_SUB[std::clamp(val, 0, 3)];
    case P_ARP_RANGE:
        std::snprintf(buf, sizeof(buf), "%d Oct", std::clamp(val, 0, 3) + 1);
        return buf;
    case P_SUB_ARP_RANGE:
        std::snprintf(buf, sizeof(buf), "%d Notes", std::clamp(val, 0, 7) + 1);
        return buf;
    case P_OCTAVE_SHIFT:
        std::snprintf(buf, sizeof(buf), "%+d Oct", std::clamp(val, 0, 4) - 2);
        return buf;
    case P_MORPH3_SRC:
        return MORPH3[std::clamp(val, 0, 2)];
    case P_POLYPHONY:
        return POLY_STR[std::clamp(val, 0, 2)];
    case P_QUALITY:
        return val ? "HQ 2x" : "Standard";
    case P_CLOCK_SOURCE:
        return val ? "Internal" : "Host Sync";
    case P_MENV_MODE:
        return val ? "A/R" : "A/D";
    case P_AENV_EXP_ATK:
    case P_FENV_EXP_ATK:
    case P_MENV_EXP_ATK:
        return val ? "Exp" : "Lin";
    case P_FILT_FREQ1:
    case P_FILT_FREQ2:
    case P_OSC2_NOISE_FREQ:
        return fmtHz(tables::filterCutoffHz(val));
    case P_LFO1_RATE:
    case P_LFO2_RATE:
        return fmtTime(1.0 / tables::lfoRateHz(val), false, val);
    case P_AENV_SUS:
    case P_FENV_SUS: {
        const double gain = tables::sustainGain(val);
        if (gain <= 0.0)
            return "-Inf dB";
        std::snprintf(buf, sizeof(buf), "%.1fdB", 20.0 * std::log10(gain));
        return buf;
    }
    case P_LFO1_SYNC_DIV:
    case P_LFO2_SYNC_DIV:
        return tables::LFO_SYNC_LABELS[tables::lfoSyncBin(val)];
    case P_ARP_SYNC_DIV:
        return tables::ARP_SYNC_LABELS[tables::arpSyncBin(val)];
    case P_ARP_RATE:
        std::snprintf(buf, sizeof(buf), "%.0f BPM", tables::arpFreeBpm(val));
        return buf;
    case P_VIB_RATE:
        std::snprintf(buf, sizeof(buf), "%.2fHz", tables::vibratoRateHz(val));
        return buf;
    case P_VIB_AMT:
        std::snprintf(buf, sizeof(buf), "+/-%dc", std::clamp(val, 0, 100));
        return buf;
    case P_AENV_ATK:
    case P_AENV_DEC:
    case P_FENV_ATK:
    case P_FENV_DEC:
    case P_MENV_ATK:
    case P_MENV_DEC_REL:
        return fmtTime(tables::envTimeSeconds(val), false, val);
    case P_AENV_REL:
    case P_FENV_REL:
        return fmtTime(tables::envTimeSeconds(val), true, val);
    case P_OSC2_COARSE: {
        const bool kbtOff = prog != nullptr && prog->core[P_OSC2_KBT_OFF] != 0;
        const bool partial = prog != nullptr && prog->core[P_OSC2_PARTIAL] != 0;
        if (kbtOff)
            return fmtHz(tables::osc2FixedHz(val, prog ? prog->core[P_OSC2_FINE] : 64));
        if (partial) {
            std::snprintf(buf, sizeof(buf), "%.1f", tables::partialDisplayValue(val));
            return buf;
        }
        std::snprintf(buf, sizeof(buf), "%+d st", std::clamp(val, 0, 127) - 64);
        return buf;
    }
    case P_OSC2_FINE: {
        const double cents = (std::clamp(val, 0, 127) - 64) * (50.0 / 64.0);
        std::snprintf(buf, sizeof(buf), "%+.1fc", cents);
        return buf;
    }
    case P_OSC2_CARRIER_PITCH: {
        const bool partial = prog != nullptr && prog->core[P_OSC2_PARTIAL] != 0;
        if (partial) {
            std::snprintf(buf, sizeof(buf), "P %d", tables::dualSineCarrierPartialIndex(val));
            return buf;
        }
        std::snprintf(buf, sizeof(buf), "%+d st", tables::dualSineCarrierSemitones(val));
        return buf;
    }
    case P_OSC2_MOD_PITCH: {
        const bool partial = prog != nullptr && prog->core[P_OSC2_PARTIAL] != 0;
        if (partial) {
            std::snprintf(buf, sizeof(buf), "P %.1f", tables::partialDisplayValue(val));
            return buf;
        }
        std::snprintf(buf, sizeof(buf), "%+d st", tables::dualSineModulatorSemitones(val));
        return buf;
    }
    case P_OSC2_NOISE_TYPE:
        if (val < 32)
            return "LP";
        if (val > 95)
            return "HP";
        return "BP";
    case P_NL2_STACK:
        if (val <= 1)
            return "1 (Off)";
        std::snprintf(buf, sizeof(buf), "%d Voices", std::clamp(val, 1, 24));
        return buf;
    case P_NL2_SPREAD:
        std::snprintf(buf, sizeof(buf), "%d%%", std::clamp(val, 0, 100));
        return buf;
    case P_MASTER_BPM:
        std::snprintf(buf, sizeof(buf), "%d BPM", std::clamp(val, 30, 240));
        return buf;
    case P_MASTER_TUNE_SEMI:
        std::snprintf(buf, sizeof(buf), "%+d st", std::clamp(val, -6, 6));
        return buf;
    case P_MASTER_TUNE_CENT:
        std::snprintf(buf, sizeof(buf), "%+dc", std::clamp(val, -100, 100));
        return buf;
    case P_BEND_DOWN:
    case P_BEND_UP:
        std::snprintf(buf, sizeof(buf), "%d st", std::clamp(val, 0, 12));
        return buf;
    case P_LFO1_AMT:
    case P_LFO2_AMT:
    case P_MENV_AMT:
    case P_FENV_AMT:
    case P_OSCMOD_AMT:
    case P_FILT_RES:
    case P_OSC1_SHAPE:
    case P_OSC2_SHAPE:
    case P_OSCMIX:
    case P_FILT_DIST:
    case P_GLIDE_RATE:
    case P_NL3_UNISON_DETUNE:
    case P_NL2_UNISON_DETUNE:
    case P_MASTER_VOL: {
        // Lead 3 OS v1.20 0.00..9.92 / 10.0 formatting (ROM $10995E): val >= 1 never reads 0.00
        const int v = std::clamp(val, 0, 127);
        if (v >= 127)
            return "10.0";
        const int scaled = (v * 1000) / 127;
        std::snprintf(buf, sizeof(buf), "%d.%02d", scaled / 100, scaled % 100);
        return buf;
    }
    default:
        break;
    }

    if (id >= 0 && id < N_CORE_PARAMS && CORE_PARAM_INFO[id].isBool)
        return val ? "On" : "Off";

    std::snprintf(buf, sizeof(buf), "%d", val);
    return buf;
}

} // namespace nl3
