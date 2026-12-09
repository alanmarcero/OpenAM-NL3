/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
// Complete parameter IDs, metadata, categories, morph slot map, and LCD value formatters for OpenAM-NL3.
#pragma once
#include <cstdint>
#include <string>

namespace nl3
{

struct Program;

enum MorphGroup : int
{
    MORPH_WHEEL = 0,
    MORPH_ATOUCH = 1,
    MORPH_VELOCITY = 2,
    MORPH_KEYBOARD = 3,
    N_MORPH_GROUPS = 4
};

// Exact 26-slot SysEx order inside each Morph group (Manual p. 158, verified across 2,926 payloads).
enum MorphSlot : int
{
    MS_LFO1_RATE = 0,
    MS_LFO1_AMT,
    MS_LFO2_RATE,
    MS_LFO2_AMT,
    MS_MENV_ATK,
    MS_MENV_DEC_REL,
    MS_MENV_AMT,
    MS_OSC2_FINE,
    MS_OSC2_COARSE,
    MS_OSCMOD,
    MS_OSCMIX,
    MS_OSC1_SHAPE,
    MS_OSC2_SHAPE,
    MS_AENV_ATK,
    MS_AENV_DEC,
    MS_AENV_SUS,
    MS_AENV_REL,
    MS_FENV_ATK,
    MS_FENV_DEC,
    MS_FENV_SUS,
    MS_FENV_REL,
    MS_FENV_AMT,
    MS_FILT_FREQ1,
    MS_FILT_FREQ2,
    MS_FILT_RES,
    MS_OUTPUT_LVL,
    N_MORPH_SLOTS = 26
};

enum ParamId : int
{
    // Oscillator 1 (6)
    P_OSC1_WAVE = 0,
    P_OSC1_SYNC,
    P_OSC1_SHAPE,
    P_OSC1_SYNC_TUNE,
    P_OSC1_NOISE_SEED,
    P_OSC1_FM_AMT,

    // Oscillator 2 (14)
    P_OSC2_WAVE,
    P_OSC2_SYNC,
    P_OSC2_COARSE,
    P_OSC2_FINE,
    P_OSC2_KBT_OFF,
    P_OSC2_PARTIAL,
    P_OSC2_SHAPE,
    P_OSC2_SYNC_TUNE,
    P_OSC2_NOISE_SEED,
    P_OSC2_FM_AMT,
    P_OSC2_CARRIER_PITCH,
    P_OSC2_MOD_PITCH,
    P_OSC2_NOISE_TYPE,
    P_OSC2_NOISE_FREQ,

    // Oscillator Mod & Mix (4)
    P_OSCMOD_TYPE,
    P_OSCMOD_AMT,
    P_OSCMIX,
    P_OSCMIX_NOISE,

    // Filter 1 & 2 (11)
    P_FILT_MODE,
    P_FILT1_TYPE,
    P_FILT1_SLOPE,
    P_FILT_FREQ1,
    P_FILT_RES,
    P_FILT1_KBT,
    P_FILT_BYPASS,
    P_FILT_DIST,
    P_FILT2_TYPE,
    P_FILT_FREQ2,
    P_FILT2_ENV,

    // Filter Envelope (8)
    P_FENV_ATK,
    P_FENV_EXP_ATK,
    P_FENV_DEC,
    P_FENV_SUS,
    P_FENV_REL,
    P_FENV_AMT,
    P_FENV_VEL,
    P_FENV_INV,

    // Amp Envelope & Output (6)
    P_AENV_ATK,
    P_AENV_EXP_ATK,
    P_AENV_DEC,
    P_AENV_SUS,
    P_AENV_REL,
    P_OUTPUT_LVL,

    // LFO 1 (9)
    P_LFO1_RATE,
    P_LFO1_SYNC,
    P_LFO1_SYNC_DIV,
    P_LFO1_WAVE,
    P_LFO1_DEST,
    P_LFO1_AMT,
    P_LFO1_INV,
    P_LFO1_ENV_KBS,
    P_LFO1_MONO,

    // LFO 2 (9)
    P_LFO2_RATE,
    P_LFO2_SYNC,
    P_LFO2_SYNC_DIV,
    P_LFO2_WAVE,
    P_LFO2_DEST,
    P_LFO2_AMT,
    P_LFO2_INV,
    P_LFO2_ENV_KBS,
    P_LFO2_MONO,

    // Modulation Envelope (8)
    P_MENV_ATK,
    P_MENV_EXP_ATK,
    P_MENV_DEC_REL,
    P_MENV_MODE,
    P_MENV_DEST,
    P_MENV_AMT,
    P_MENV_INV,
    P_MENV_REPEAT,

    // Voice, Glide, Dual Unison, Vibrato & Chord (16)
    P_MONO_MODE,
    P_MONO_ALLOC,
    P_LEGATO_MODE,
    P_GLIDE_MODE,
    P_GLIDE_RATE,
    P_NL3_UNISON,
    P_NL3_UNISON_DETUNE,
    P_NL2_UNISON,
    P_NL2_STACK,
    P_NL2_UNISON_DETUNE,
    P_NL2_SPREAD,
    P_VIB_SOURCE,
    P_VIB_RATE,
    P_VIB_AMT,
    P_OCTAVE_SHIFT,
    P_CHORD_MEM,

    // Arpeggiator & Sub-Arp (10)
    P_ARP_RUN,
    P_ARP_RATE,
    P_ARP_SYNC,
    P_ARP_SYNC_DIV,
    P_ARP_MODE,
    P_ARP_RANGE,
    P_ARP_SUB_MODE,
    P_ARP_KBD_SYNC,
    P_SUB_ARP_MODE,
    P_SUB_ARP_RANGE,

    // Global / Plugin Settings (15) — preserved across Program Changes
    P_GLOBAL_FIRST,
    P_MASTER_VOL = P_GLOBAL_FIRST,
    P_CLOCK_SOURCE,
    P_MASTER_BPM,
    P_CLOCK_KEY_SYNC,
    P_MASTER_TUNE_SEMI,
    P_MASTER_TUNE_CENT,
    P_BEND_DOWN,
    P_BEND_UP,
    P_MORPH3_SRC,
    P_ACT_PSTICK,
    P_ACT_SPEDAL,
    P_ACT_WHEEL,
    P_POLYPHONY,
    P_QUALITY,
    P_KB_HOLD,

    N_CORE_PARAMS,

    // 4 x 26 = 104 Morph parameters (P_MORPH_BASE + group * 26 + slot)
    P_MORPH_BASE = N_CORE_PARAMS,
    N_MORPH_PARAMS = static_cast<int>(N_MORPH_GROUPS) * static_cast<int>(N_MORPH_SLOTS),
    N_TOTAL_PARAMS = N_CORE_PARAMS + N_MORPH_PARAMS
};

inline constexpr int morphParamId(int group, int slot) noexcept
{
    return P_MORPH_BASE + group * N_MORPH_SLOTS + slot;
}

inline constexpr bool isMorphParam(int id) noexcept
{
    return id >= P_MORPH_BASE && id < N_TOTAL_PARAMS;
}

inline constexpr bool isGlobalParam(int id) noexcept
{
    return id >= P_GLOBAL_FIRST && id < N_CORE_PARAMS;
}

inline constexpr bool isExtendedProgramParam(int id) noexcept
{
    return id == P_NL2_UNISON || id == P_NL2_STACK || id == P_NL2_UNISON_DETUNE || id == P_NL2_SPREAD;
}

struct ParamInfo
{
    const char *id;
    const char *name;
    const char *shortName;
    int minVal;
    int maxVal;
    int defVal;
    bool isBool;
    bool isGlobal;
};

extern const ParamInfo CORE_PARAM_INFO[N_CORE_PARAMS];
extern const char *const MORPH_GROUP_ID[N_MORPH_GROUPS];
extern const char *const MORPH_GROUP_NAME[N_MORPH_GROUPS];
extern const char *const MORPH_SLOT_ID[N_MORPH_SLOTS];
extern const char *const MORPH_SLOT_NAME[N_MORPH_SLOTS];

inline constexpr int N_CATEGORIES = 15;
extern const char *const CATEGORY_NAMES[N_CATEGORIES];

// Standard (default-mode) base parameter ID for each of the 26 Morph slots.
extern const int MORPH_SLOT_DEFAULT_PARAM[N_MORPH_SLOTS];

// Resolve the active mode-dependent base parameter ID for a Morph slot or multiplexed FRONT encoder.
int resolveActiveMorphTarget(int slot, int osc1Wave, int osc1Sync, int osc2Wave, int osc2Sync,
                             int filtMode, int filt1Type) noexcept;

// Metadata lookup valid for all 0..N_TOTAL_PARAMS-1 (returns static metadata for core or dynamic for morph).
ParamInfo getParamInfo(int id) noexcept;
std::string paramIdString(int id);
std::string paramDisplayName(int id);

// Format a parameter's value for LCD and EDIT readouts (matches hardware units).
std::string formatParamValue(int id, int val, const Program *prog = nullptr);

} // namespace nl3
