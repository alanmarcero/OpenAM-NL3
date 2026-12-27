/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
// Pure lookup tables and hardware-verified quantization math for the Lead 3 v1.20 engine.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace nl3::tables
{

inline constexpr double PI = 3.14159265358979323846;
inline constexpr double TWO_PI = 6.28318530717958647692;
inline constexpr double LN2 = 0.69314718055994530942;
inline constexpr double INV_TWO_PI = 1.0 / TWO_PI;
inline constexpr double LOG2E = 1.44269504088896340736;

// Exact SSE2-friendly floor without CRT call (IEEE-754 doubles with |v| >= 2^52 are already integers).
inline double fastFloor(double v) noexcept
{
    if (std::abs(v) < 4503599627370496.0) {
        const double t = static_cast<double>(static_cast<int64_t>(v));
        return (t > v) ? (t - 1.0) : t;
    }
    return v;
}

// IEEE-754 double 2^x (~2.7e-10 max relative error on [-100, 100], exact at integers).
inline double fastExp2(double x) noexcept
{
    x = std::clamp(x, -100.0, 100.0);
    const double nD = fastFloor(x + 0.5);
    const double u = (x - nD) * LN2;
    const double poly = 1.0 + u * (1.0 + u * (0.5 + u * (1.0 / 6.0 + u * (1.0 / 24.0
        + u * (1.0 / 120.0 + u * (1.0 / 720.0 + u * (1.0 / 5040.0 + u * (1.0 / 40320.0))))))));
    const uint64_t bits = static_cast<uint64_t>(static_cast<int64_t>(nD) + 1023LL) << 52;
    double scale = 1.0;
    std::memcpy(&scale, &bits, sizeof(scale));
    return poly * scale;
}

// High-accuracy sine/cosine (< 7e-10 max abs error on [-100, 100], -183 dB) using order-13 Taylor on [-pi/2, pi/2].
inline double fastSin(double rad) noexcept
{
    const double t = rad * INV_TWO_PI;
    double x = (t - fastFloor(t + 0.5)) * TWO_PI;
    constexpr double HALF_PI = PI * 0.5;
    if (x > HALF_PI) x = PI - x;
    else if (x < -HALF_PI) x = -PI - x;
    const double x2 = x * x;
    return x * (1.0 + x2 * (-1.0 / 6.0 + x2 * (1.0 / 120.0 + x2 * (-1.0 / 5040.0
        + x2 * (1.0 / 362880.0 + x2 * (-1.0 / 39916800.0 + x2 * (1.0 / 6227020800.0)))))));
}

inline double fastCos(double rad) noexcept { return fastSin(rad + PI * 0.5); }

// High-accuracy tanh (< 1.5e-7 max abs error everywhere, < 3e-9 on [-2.5, 2.5]).
inline double fastTanh(double x) noexcept
{
    const double a = std::abs(x);
    if (a <= 2.5) {
        const double x2 = x * x;
        return x * (135135.0 + x2 * (17325.0 + x2 * (378.0 + x2)))
                 / (135135.0 + x2 * (62370.0 + x2 * (3150.0 + 28.0 * x2)));
    }
    if (a >= 19.0) return x > 0.0 ? 1.0 : -1.0;
    const double e = fastExp2((-2.0 * LOG2E) * a);
    const double r = (1.0 - e) / (1.0 + e);
    return x > 0.0 ? r : -r;
}

inline double midiNoteToHz(double midiNote) noexcept
{
    return 440.0 * fastExp2((midiNote - 69.0) / 12.0);
}

// Hardware fixed-point bucket formula: ((v * N) >> 7) + minVal (verified to single-step boundaries).
inline int bucketQuantize(int v, int numSteps, int minVal) noexcept
{
    const int clamped = std::clamp(v, 0, 127);
    return ((clamped * numSteps) >> 7) + minVal;
}

// Osc 2 Dual Sine Carrier in Semitone mode: -1..+9 semitones (N=11).
inline int dualSineCarrierSemitones(int v) noexcept { return bucketQuantize(v, 11, -1); }

// Osc 2 Dual Sine Carrier in Partial mode: 0..9 partials (N=10), where 0 = -1 octave (0.5x).
inline int dualSineCarrierPartialIndex(int v) noexcept { return bucketQuantize(v, 10, 0); }

inline double dualSineCarrierPartialRatio(int v) noexcept
{
    const int p = dualSineCarrierPartialIndex(v);
    return p == 0 ? 0.5 : static_cast<double>(p);
}

// Osc 2 Dual Sine Modulator in Semitone mode: -19..+99 semitones (N=119).
inline int dualSineModulatorSemitones(int v) noexcept { return bucketQuantize(v, 119, -19); }

// Standard Osc 2 Coarse and Dual Sine Modulator Partial ratio (OS v1.20 piecewise dyadic subharmonics).
// Subharmonics step by +1/256 (v=2..5), +1/128 (6..11), +1/64 (12..19), +1/16 (20..23), +1/4 (24..25);
// index 25 = 1.0 unison, 0.5 steps in [1.0, 9.5], index 43 = 10.0, index 127 = 94.0.
inline double partialRatio(int v) noexcept
{
    const int c = std::clamp(v, 0, 127);
    if (c <= 1)
        return 1.0 / 16.0;
    if (c <= 5)
        return static_cast<double>(16 + (c - 1)) / 256.0;
    if (c <= 11)
        return static_cast<double>(10 + (c - 5)) / 128.0;
    if (c <= 19)
        return static_cast<double>(8 + (c - 11)) / 64.0;
    if (c <= 23)
        return static_cast<double>(4 + (c - 19)) / 16.0;
    if (c <= 25)
        return static_cast<double>(2 + (c - 23)) / 4.0;
    if (c <= 42)
        return 1.0 + 0.5 * static_cast<double>(c - 25);
    return 10.0 + static_cast<double>(c - 43);
}

inline double partialDisplayValue(int v) noexcept
{
    const int c = std::clamp(v, 0, 127);
    const double r = partialRatio(c);
    return (c < 25) ? (-1.0 / r) : r;
}

// Osc 2 KBT Off fixed frequency: MIDI notes 1..127 (8.662 Hz to 12543.85 Hz).
inline double osc2FixedHz(double coarseVal, double fineVal) noexcept
{
    const double note = std::max(1.0, std::clamp(coarseVal, 0.0, 127.0));
    const double fineSt = (std::clamp(fineVal, 0.0, 127.0) - 64.0) * (0.5 / 64.0);
    return midiNoteToHz(note + fineSt);
}

// Filter cutoff: OS v1.20 exact 1.0 semitone/step exponential law over MIDI 8..135 (~12.98 Hz to 19.91 kHz).
inline double filterCutoffHz(double v) noexcept
{
    return 439.92 * fastExp2((std::clamp(v, 0.0, 127.0) - 61.0) / 12.0);
}

// LFO 1 & 2 exact exponential rate: 9.0 steps/octave from 33.82 s/cyc (v=0) to 523.25 Hz (v=127).
inline double lfoRateHz(double v) noexcept
{
    const double c = std::clamp(v, 0.0, 127.0);
    return 523.25113 * fastExp2((c - 127.0) / 9.0);
}

// LFO 1 & 2 Clock Sync periods (15 equal bins across 0..127, cycles per quarter note).
inline constexpr const char *LFO_SYNC_LABELS[15] = {
    "32/1", "16/1", "8/1", "4/1", "2/1", "1/1", "1/2", "1/2T",
    "1/4",  "1/4T", "1/8", "1/8T", "1/16", "1/16T", "1/32"
};

inline constexpr double LFO_SYNC_BEATS_PER_CYCLE[15] = {
    128.0, 64.0, 32.0, 16.0, 8.0, 4.0, 2.0, 4.0 / 3.0,
    1.0,   2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125
};

inline int lfoSyncBin(int raw) noexcept { return (std::clamp(raw, 0, 127) * 15) >> 7; }

// Arpeggiator Clock Sync periods (10 equal bins across 0..127, beats per arp step).
inline constexpr const char *ARP_SYNC_LABELS[10] = {
    "1/1", "1/2", "1/2T", "1/4", "1/4T", "1/8", "1/8T", "1/16", "1/16T", "1/32"
};

inline constexpr double ARP_SYNC_BEATS_PER_STEP[10] = {
    4.0, 2.0, 4.0 / 3.0, 1.0, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125
};

inline int arpSyncBin(int raw) noexcept { return (std::clamp(raw, 0, 127) * 10) >> 7; }

// Free-running Arpeggio rate: hardware exponential rate calibrated to 480 ms (raw=24) .. 42.4 ms (raw=108).
inline double arpFreeBpm(int raw) noexcept
{
    return 62.55 * fastExp2((static_cast<double>(std::clamp(raw, 0, 127)) - 24.0) / 24.0);
}

// Global Vibrato rate, OS v1.20 table: 4 + 4 * v / 127 Hz (v=64 -> 6.02 Hz, v=127 -> 8.00 Hz).
inline double vibratoRateHz(int raw) noexcept { return 4.0 + (std::clamp(raw, 0, 127) / 127.0) * 4.0; }

// Envelope time curve: exact OS v1.20 degree-8 shifted power law from 0.5 ms (v=0) to 45 s (v=127).
inline double envTimeSeconds(double v) noexcept
{
    constexpr double R_MINUS_1 = 3.1617914502878168; // 90000^(1/8) - 1
    const double u = 1.0 + R_MINUS_1 * (std::clamp(v, 0.0, 127.0) * (1.0 / 127.0));
    const double u2 = u * u;
    const double u4 = u2 * u2;
    return 0.0005 * u4 * u4;
}

// LFO and Mod Env pitch depth in semitones: exact OS v1.20 ROM ($128882) cubic law (amt^3 / 16384).
inline double pitchModSemitones(double amt) noexcept
{
    const double c = std::clamp(amt, 0.0, 127.0);
    return (c * c * c) * (1.0 / 16384.0);
}

// Glide constant rate in seconds per octave (hardware exponential fit: 26 ms/oct at 12 .. 547 ms/oct at 108).
inline double glideSecondsPerOctave(int raw) noexcept
{
    if (raw <= 0)
        return 0.0005;
    return 0.0177 * fastExp2(static_cast<double>(std::clamp(raw, 0, 127)) / 21.8);
}

// Special LFO triple-peak wave (odd-symmetric Fourier fit of Manual p. 45 vector artwork).
// estimate: exact hardware wavetable unpublished; bounded strictly in [-1, +1].
inline double lfoSpecialWave(double phase01) noexcept
{
    const double a = TWO_PI * phase01;
    return (std::sin(a) + 0.5 * std::sin(2.0 * a) + std::sin(3.0 * a)) / 2.0160;
}

// Continuous Sustain level from 0..127 (-inf to 0 dB, concave taper).
// estimate: exact dB taper unpublished.
inline double sustainGain(double v) noexcept
{
    const double x = std::clamp(v, 0.0, 127.0) / 127.0;
    return x * x;
}

// Output Level (0..127): hardware quadratic taper with Init default 100 -> 1.0 unity (+4.15 dB at 127).
inline double outputLevelGain(double v) noexcept
{
    const double x = std::clamp(v, 0.0, 127.0) * 0.01;
    return x * x;
}

// Keyboard Morph normalized source: (midiNote - 36) / 48.0, unclamped outside [C2, C6].
inline double keyboardMorphSource(int midiNote) noexcept
{
    return static_cast<double>(midiNote - 36) / 48.0;
}

// Dual Sine FM and DFM phase-modulation index in radians (fine low-index control, ~4*PI peak at 127).
// estimate: hardware Bessel index curve unpublished.
inline double dfmIndexRadians(double v) noexcept
{
    const double x = std::clamp(v, 0.0, 127.0) / 127.0;
    return 12.5663706 * x * x;
}

// Linear FM peak frequency deviation in Hz (hardware calibrated ~15.5 kHz peak deviation at 127).
inline double lfmDeviationHz(double v) noexcept
{
    const double x = std::clamp(v, 0.0, 127.0) / 127.0;
    return 15500.0 * x * x;
}

// Filter FM linear symmetrical peak Hz deviation (hardware calibrated ~18 kHz peak deviation at 127).
inline double filterFmDeviationHz(double v) noexcept
{
    const double x = std::clamp(v, 0.0, 127.0) / 127.0;
    return 18000.0 * x * x;
}

// Hard Sync slave pitch offset in semitones above master (hardware piecewise curve up to +63.5 st at 127).
inline double syncDetuneSemitones(double v) noexcept
{
    const double c = std::clamp(v, 0.0, 127.0);
    if (c <= 16.0)
        return c * 0.75;
    if (c <= 32.0)
        return 12.0 + (c - 16.0) * (7.0 / 16.0);
    if (c <= 48.0)
        return 19.0 + (c - 32.0) * (5.0 / 16.0);
    return 0.5 * c;
}

// OS v1.20 ROM ($12F7F2 / $114CFA / $11355C) Stack Detune in cents for duplicate Chord Memory voices.
inline double hwStackDetuneCents(int dupIdx, double detune0127) noexcept
{
    static constexpr int kRomStackBase[24] = {
        0, 2, -2, 4, -4, 3, -3, 6, -6, 5, -5, 7,
        -7, 8, -8, 9, -9, 10, -10, 12, -12, 14, -14, 16
    };
    const int idx = std::clamp(dupIdx, 0, 23);
    const int det = std::clamp(static_cast<int>(std::lround(detune0127)), 0, 127);
    const int scaledUnits = (kRomStackBase[idx] * (det + 5)) / 5;
    return static_cast<double>(scaledUnits) * (100.0 / 256.0);
}

// OS v1.20 ROM ($127546) per-voice Stack Gain for Chord_count 1..24: exact N^(-0.4) power law.
inline double hwStackVoiceGain(int chordCount) noexcept
{
    const int n = std::clamp(chordCount, 1, 24);
    return std::pow(static_cast<double>(n), -0.4);
}

// Unison Stack detune in cents: center-clustered supersaw curve with irrational asymmetric spacing to prevent phaser beating.
// estimate: supersaw center-clustering curve with per-voice irrational dispersion.
inline double stackDetuneCents(int voiceIndex, int totalVoices, double detune0127) noexcept
{
    if (totalVoices <= 1)
        return 0.0;
    const double x = std::clamp(detune0127, 0.0, 127.0) / 127.0;
    if (x <= 1e-6)
        return 0.0;
    const double maxCents = 72.0 * std::pow(x, 1.12);
    if (totalVoices == 2)
        return ((voiceIndex == 0) ? -0.55 : 0.61) * maxCents;

    const double u = (2.0 * static_cast<double>(voiceIndex) / static_cast<double>(totalVoices - 1)) - 1.0;
    const double absU = std::abs(u);
    if (absU < 1e-9)
        return 0.0;

    const double curve = 0.42 * absU + 0.58 * std::pow(absU, 1.85);
    const double hash = std::sin(static_cast<double>(voiceIndex + 1) * 12.9898
                               + static_cast<double>(totalVoices) * 78.233) * 43758.5453;
    const double jitter = (hash - std::floor(hash)) * 2.0 - 1.0;
    const double sign = (u < 0.0) ? -1.0 : 1.0;
    const double asym = (u < 0.0) ? 0.975 : 1.025;
    return sign * curve * asym * (1.0 + 0.085 * jitter) * maxCents;
}

// Center-anchored supersaw voice weight (1.00 at center pitch anchor tapering to 0.76 at outermost detuned wings).
inline double stackVoiceRawWeight(int voiceIndex, int totalVoices) noexcept
{
    if (totalVoices <= 1)
        return 1.0;
    const double u = (2.0 * static_cast<double>(voiceIndex) / static_cast<double>(totalVoices - 1)) - 1.0;
    return 1.0 - 0.24 * (u * u);
}

// Pitch-balanced stereo pan [-1, +1] for stacked voice i of N: concave wide distribution with alternating L/R polarity.
inline double stackPanPosition(int voiceIndex, int totalVoices, double spreadPct) noexcept
{
    if (totalVoices <= 1)
        return 0.0;
    const double spread = std::clamp(spreadPct, 0.0, 100.0) * 0.01;
    if (totalVoices == 2)
        return std::clamp((voiceIndex == 0 ? -0.70710678 : 0.70710678) * spread, -1.0, 1.0);
    const int mirror = totalVoices - 1 - voiceIndex;
    if (voiceIndex == mirror)
        return 0.0;
    const int numPairs = totalVoices / 2;
    const int pairIdx = std::min(voiceIndex, mirror);
    const double linMag = static_cast<double>(numPairs - pairIdx) / static_cast<double>(numPairs);
    const double mag = std::pow(linMag, 0.42);
    const bool isHighHalf = voiceIndex > mirror;
    const bool flipSign = (pairIdx & 1) != 0;
    const double sign = (isHighHalf != flipSign) ? 1.0 : -1.0;
    return std::clamp(sign * mag * spread, -1.0, 1.0);
}

} // namespace nl3::tables
