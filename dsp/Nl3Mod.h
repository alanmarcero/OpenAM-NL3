/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
// Envelopes (Lin/Concave-Up Exp Attack), LFO 1/2 (Manual p.48 polarities), ModEnv (p.52), Vibrato, 4x26 Morph engine.
#pragma once
#include "Nl3Params.h"
#include "Nl3Program.h"
#include "Nl3Tables.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace nl3
{

class Envelope
{
public:
    enum Stage : int { IDLE = 0, ATTACK, DECAY, SUSTAIN, RELEASE };

    void prepare(double sampleRate) noexcept { sr_ = std::max(8000.0, sampleRate); }

    void reset() noexcept
    {
        stage_ = IDLE;
        level_ = 0.0;
        atkPhase_ = 0.0;
        atkStart_ = 0.0;
    }

    void trigger(bool legato) noexcept
    {
        if (legato && stage_ != IDLE && stage_ != RELEASE)
            return;
        stage_ = ATTACK;
        atkStart_ = level_;
        atkPhase_ = 0.0;
    }

    void copyStateFrom(const Envelope &other) noexcept
    {
        stage_ = other.stage_;
        level_ = other.level_;
        atkPhase_ = other.atkPhase_;
        atkStart_ = other.atkStart_;
    }

    void release() noexcept
    {
        if (stage_ == IDLE)
            return;
        stage_ = RELEASE;
    }

    bool isIdle() const noexcept { return stage_ == IDLE; }
    double level() const noexcept { return level_; }

    struct AdsrCoeffs
    {
        double atkInc = 0.01;
        double decCoeff = 0.999;
        double susGain = 1.0;
        double relCoeff = 0.999;
        bool relInf = false;
        bool expAtk = false;
    };

    AdsrCoeffs computeAdsrCoeffs(double atkRaw, double decRaw, double susRaw, double relRaw,
                                 bool expAtk, bool linearSustain = false) const noexcept
    {
        AdsrCoeffs c;
        c.atkInc = 1.0 / std::max(1.0, 0.90 * tables::envTimeSeconds(atkRaw) * sr_);
        // Hardware decay/release reaches -40 dB (ln(100) = 4.605170) at envTimeSeconds(raw).
        c.decCoeff = std::exp(-4.605170 / std::max(1.0, tables::envTimeSeconds(decRaw) * sr_));
        c.susGain = tables::sustainGain(susRaw);
        if (linearSustain)
            c.susGain = std::clamp(susRaw, 0.0, 127.0) / 127.0;
        c.relInf = (relRaw >= 126.5);
        c.relCoeff = 1.0;
        if (!c.relInf)
            c.relCoeff = std::exp(-4.605170 / std::max(1.0, tables::envTimeSeconds(relRaw) * sr_));
        c.expAtk = expAtk;
        return c;
    }

    double stepAdsrFast(const AdsrCoeffs &c) noexcept
    {
        if (stage_ == IDLE)
            return 0.0;
        if (stage_ == ATTACK) {
            atkPhase_ += c.atkInc;
            if (atkPhase_ >= 1.0) {
                atkPhase_ = 1.0;
                level_ = 1.0;
                stage_ = DECAY;
                return level_;
            }
            // Concave-upward exponential attack (Manual p. 79 diagram)
            // Fast smooth approximation of (exp(4*x)-1)/(exp(4)-1) using x^3.2 / quartic polynomial
            const double p2 = atkPhase_ * atkPhase_;
            const double shaped = c.expAtk ? (0.12 * atkPhase_ + 0.18 * p2 + 0.70 * p2 * p2) : atkPhase_;
            level_ = atkStart_ + (1.0 - atkStart_) * shaped;
            return level_;
        }
        if (stage_ == DECAY) {
            level_ = c.susGain + (level_ - c.susGain) * c.decCoeff;
            if (std::abs(level_ - c.susGain) < 1e-5) {
                level_ = c.susGain;
                stage_ = SUSTAIN;
            }
            return level_;
        }
        if (stage_ == SUSTAIN) {
            level_ = c.susGain;
            return level_;
        }
        if (c.relInf)
            return level_;
        level_ *= c.relCoeff;
        if (level_ < 1.5e-5)
            level_ = std::max(0.0, level_ - 1.5e-5 * (1.0 - c.relCoeff));
        if (level_ <= 0.0) {
            level_ = 0.0;
            stage_ = IDLE;
        }
        return level_;
    }

    // ADSR step (used by Amp Env and Filter Env). When relRaw >= 127, Release holds infinitely (Manual pp. 80, 83).
    double stepAdsr(double atkRaw, double decRaw, double susRaw, double relRaw, bool expAtk) noexcept
    {
        return stepAdsrFast(computeAdsrCoeffs(atkRaw, decRaw, susRaw, relRaw, expAtk));
    }

    struct ModEnvCoeffs
    {
        double atkInc = 1.0;
        double drCoeff = 0.999;
        bool instantAtk = false;
        bool expAtk = false;
        bool isArMode = false;
        bool repeat = false;
    };

    ModEnvCoeffs computeModEnvCoeffs(double atkRaw, double drRaw, bool expAtk, bool isArMode, bool repeat) const noexcept
    {
        ModEnvCoeffs c;
        c.instantAtk = (atkRaw <= 0.5);
        c.atkInc = 1.0 / std::max(1.0, 0.90 * tables::envTimeSeconds(atkRaw) * sr_);
        c.drCoeff = std::exp(-4.605170 / std::max(1.0, tables::envTimeSeconds(drRaw) * sr_));
        c.expAtk = expAtk;
        c.isArMode = isArMode;
        c.repeat = repeat;
        return c;
    }

    double stepModEnvFast(const ModEnvCoeffs &c, bool gateHeld) noexcept
    {
        if (stage_ == IDLE)
            return 0.0;
        if (stage_ == ATTACK) {
            if (c.instantAtk) {
                level_ = 1.0;
                stage_ = c.isArMode ? SUSTAIN : DECAY;
                return level_;
            }
            atkPhase_ += c.atkInc;
            if (atkPhase_ >= 1.0) {
                atkPhase_ = 1.0;
                level_ = 1.0;
                stage_ = c.isArMode ? SUSTAIN : DECAY;
                return level_;
            }
            const double p2 = atkPhase_ * atkPhase_;
            const double shaped = c.expAtk ? (0.12 * atkPhase_ + 0.18 * p2 + 0.70 * p2 * p2) : atkPhase_;
            level_ = atkStart_ + (1.0 - atkStart_) * shaped;
            return level_;
        }
        if (stage_ == SUSTAIN) {
            level_ = 1.0;
            if (!c.isArMode)
                stage_ = DECAY;
            return level_;
        }
        level_ *= c.drCoeff;
        if (level_ < 1e-4) {
            const bool canRepeat = !c.isArMode && c.repeat && gateHeld;
            if (!canRepeat) {
                if (level_ < 1.5e-5)
                    level_ = std::max(0.0, level_ - 1.5e-5 * (1.0 - c.drCoeff));
                if (level_ > 0.0)
                    return level_;
            }
            level_ = 0.0;
            if (canRepeat) {
                stage_ = ATTACK;
                atkStart_ = 0.0;
                atkPhase_ = 0.0;
                return 0.0;
            }
            stage_ = IDLE;
        }
        return level_;
    }

    // Mod Env step (A/D with optional Repeat, or A/R where A/R takes precedence over Repeat per Manual p. 52).
    double stepModEnv(double atkRaw, double drRaw, bool expAtk, bool isArMode, bool repeat, bool gateHeld) noexcept
    {
        return stepModEnvFast(computeModEnvCoeffs(atkRaw, drRaw, expAtk, isArMode, repeat), gateHeld);
    }

private:
    double sr_ = 44100.0;
    Stage stage_ = IDLE;
    double level_ = 0.0;
    double atkPhase_ = 0.0;
    double atkStart_ = 0.0;
};

class Nl3Lfo
{
public:
    void prepare(double sampleRate) noexcept
    {
        sr_ = std::max(8000.0, sampleRate);
        invSr_ = 1.0 / sr_;
    }

    void reset(uint32_t seed = 1U) noexcept
    {
        phase_ = 0.0;
        envFinished_ = false;
        rng_ = (seed == 0U) ? 0x12345678U : seed;
        prevRnd_ = nextRand();
        currRnd_ = nextRand();
    }

    void triggerOnNote(int envKbs, bool clockSync) noexcept
    {
        // Clock Sync overrides Env and KB Sync modes at runtime (Manual p. 46)
        if (clockSync)
            return;
        if (envKbs == 1 || envKbs == 2) {
            phase_ = 0.0;
            envFinished_ = false;
            prevRnd_ = currRnd_;
            currRnd_ = nextRand();
        }
    }

    void randomizeFreePhase(uint32_t seed, int envKbs, bool clockSync) noexcept
    {
        if (clockSync || envKbs != 0)
            return;
        uint32_t h = (seed + 1U) * 0x9E3779B9U;
        h ^= h >> 16;
        h *= 0x85EBCA6BU;
        h ^= h >> 13;
        rng_ = (h == 0U) ? 0x12345678U : h;
        phase_ = static_cast<double>(h & 0x00FFFFFFU) * (1.0 / 16777216.0);
        prevRnd_ = nextRand();
        currRnd_ = nextRand();
    }

    double computeDt(double rateRaw, bool clockSync, int syncDivRaw, double bpm) const noexcept
    {
        if (clockSync) {
            const int bin = tables::lfoSyncBin(syncDivRaw);
            const double beatsPerCycle = tables::LFO_SYNC_BEATS_PER_CYCLE[bin];
            return ((std::clamp(bpm, 30.0, 240.0) / 60.0) / beatsPerCycle) * invSr_;
        }
        return tables::lfoRateHz(rateRaw) * invSr_;
    }

    double stepFast(double dt, int wave, int envKbs, bool clockSync,
                    int syncDivRaw, double hostPpq, bool hostPlaying) noexcept
    {
        if (clockSync && hostPlaying) {
            const int bin = tables::lfoSyncBin(syncDivRaw);
            const double beatsPerCycle = tables::LFO_SYNC_BEATS_PER_CYCLE[bin];
            const double cyc = hostPpq / beatsPerCycle;
            const double lockedPhase = cyc - std::floor(cyc);
            if (lockedPhase < phase_ - 0.5) {
                prevRnd_ = currRnd_;
                currRnd_ = nextRand();
            }
            phase_ = lockedPhase;
            return evalWave(wave, phase_);
        }

        const bool isEnv = (!clockSync && envKbs == 1);
        if (isEnv && envFinished_)
            return evalWave(wave, 1.0);

        const double out = evalWave(wave, phase_);
        phase_ += dt;
        if (phase_ >= 1.0) {
            if (isEnv) {
                phase_ = 1.0;
                envFinished_ = true;
                return out;
            }
            phase_ -= std::floor(phase_);
            prevRnd_ = currRnd_;
            currRnd_ = nextRand();
        }
        return out;
    }

    double advancePhaseOnly(double dt, int envKbs, bool clockSync,
                            int syncDivRaw, double hostPpq, bool hostPlaying) noexcept
    {
        if (clockSync && hostPlaying) {
            const int bin = tables::lfoSyncBin(syncDivRaw);
            const double beatsPerCycle = tables::LFO_SYNC_BEATS_PER_CYCLE[bin];
            const double cyc = hostPpq / beatsPerCycle;
            const double lockedPhase = cyc - std::floor(cyc);
            if (lockedPhase < phase_ - 0.5) {
                prevRnd_ = currRnd_;
                currRnd_ = nextRand();
            }
            phase_ = lockedPhase;
            return 0.0;
        }
        const bool isEnv = (!clockSync && envKbs == 1);
        if (isEnv && envFinished_)
            return 0.0;
        phase_ += dt;
        if (phase_ >= 1.0) {
            if (isEnv) {
                phase_ = 1.0;
                envFinished_ = true;
                return 0.0;
            }
            phase_ -= tables::fastFloor(phase_);
            prevRnd_ = currRnd_;
            currRnd_ = nextRand();
        }
        return 0.0;
    }

    // Advance LFO and return raw bipolar sample in [-1, +1].
    double step(double rateRaw, int wave, int envKbs, bool clockSync,
                int syncDivRaw, double bpm, double hostPpq, bool hostPlaying) noexcept
    {
        const double dt = computeDt(rateRaw, clockSync, syncDivRaw, bpm);
        return stepFast(dt, wave, envKbs, clockSync, syncDivRaw, hostPpq, hostPlaying);
    }

    double currentValue(int wave) const noexcept { return evalWave(wave, envFinished_ ? 1.0 : phase_); }

private:
    double nextRand() noexcept
    {
        uint32_t x = rng_;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        rng_ = (x == 0U) ? 1U : x;
        return static_cast<double>(static_cast<int32_t>(rng_)) * (1.0 / 2147483648.0);
    }

    double evalWave(int wave, double ph) const noexcept
    {
        const double p = std::clamp(ph, 0.0, 1.0);
        if (wave == 0) {
            // Triangle: 0 -> +1 at 0.25 -> 0 at 0.5 -> -1 at 0.75 -> 0 at 1.0
            if (p < 0.25)
                return 4.0 * p;
            if (p < 0.75)
                return 2.0 - 4.0 * p;
            return 4.0 * p - 4.0;
        }
        if (wave == 1) {
            // Downward Sawtooth: +1 at 0 -> -1 at 1 (Manual pp. 44, 48)
            return 1.0 - 2.0 * p;
        }
        if (wave == 2)
            return p < 0.5 ? 1.0 : -1.0;
        if (wave == 3)
            return currRnd_;
        if (wave == 4) {
            // Smooth Random: cosine S-curve between plateaus (Manual p. 45)
            const double t = 0.5 - 0.5 * std::cos(tables::PI * p);
            return prevRnd_ + (currRnd_ - prevRnd_) * t;
        }
        return tables::lfoSpecialWave(p);
    }

    double sr_ = 44100.0;
    double invSr_ = 1.0 / 44100.0;
    double phase_ = 0.0;
    bool envFinished_ = false;
    uint32_t rng_ = 0x12345678U;
    double prevRnd_ = 0.0;
    double currRnd_ = 0.0;
};

// Fast overload taking precomputed pitch depth in semitones (avoids per-sample std::pow).
inline double evalLfoDestinationModFast(double rawBipolar, int dest, bool isLfo1,
                                        bool isEnvMode, bool isInverted, double amtRaw,
                                        double pitchSemiDepth) noexcept
{
    const double a01 = std::clamp(amtRaw, 0.0, 127.0) * (1.0 / 127.0);
    const double u = 0.5 * (rawBipolar + 1.0); // [0, 1], downward saw: 1 -> 0

    // Pitch (0, 1, 2): bipolar in LFO, unipolar + (Normal) / - (Invert) in Env
    if (dest <= 2) {
        if (isEnvMode)
            return isInverted ? (-pitchSemiDepth * u) : (pitchSemiDepth * u);
        return isInverted ? (-pitchSemiDepth * rawBipolar) : (pitchSemiDepth * rawBipolar);
    }

    // LFO 1 Dest 10 = OscMix (bipolar in LFO, unipolar +/- in Env)
    if (isLfo1 && dest == 10) {
        if (isEnvMode)
            return isInverted ? (-amtRaw * u) : (amtRaw * u);
        return isInverted ? (-amtRaw * rawBipolar) : (amtRaw * rawBipolar);
    }

    // LFO 1 Dest 11 = AMP (pivots down from +1.0 into -1.0 ring-mod, Manual p. 48)
    if (isLfo1 && dest == 11) {
        if (isInverted)
            return 1.0 - (2.0 * a01) * u;
        return 1.0 - (2.0 * a01) * (1.0 - u);
    }

    // LFO 2 Dest 11 = PAN (ALWAYS bipolar even in Env mode, Manual p. 48)
    if (!isLfo1 && dest == 11)
        return isInverted ? (-a01 * rawBipolar) : (a01 * rawBipolar);

    // FILTER (3,4,5), SHAPE (6,7,8), OSCMOD (9), LFO2 RES (10): STRICTLY UNIPOLAR POSITIVE [0, +A]
    const double uni = isInverted ? (1.0 - u) : u;
    return amtRaw * uni;
}

// Exact Manual p. 48 LFO Modulation Table evaluator.
// Returns modulation offset in knob units (or pitch semitones for dest 0..2, linear gain for LFO1 AMP, pan [-1,1] for LFO2 PAN).
inline double evalLfoDestinationMod(double rawBipolar, int dest, bool isLfo1,
                                    bool isEnvMode, bool isInverted, double amtRaw) noexcept
{
    const double semiDepth = (dest <= 2) ? tables::pitchModSemitones(amtRaw) : 0.0;
    return evalLfoDestinationModFast(rawBipolar, dest, isLfo1, isEnvMode, isInverted, amtRaw, semiDepth);
}

// Fast overload taking precomputed pitch depth in semitones.
inline double evalModEnvDestinationModFast(double env01, int dest, bool isArMode,
                                           bool isInverted, double amtRaw,
                                           double pitchSemiDepth) noexcept
{
    // Pitch (0, 1, 2): A/R starts at -A (Normal) or +A (Invert) and attacks TO 0!
    if (dest <= 2) {
        if (isArMode)
            return isInverted ? (pitchSemiDepth * (1.0 - env01)) : (-pitchSemiDepth * (1.0 - env01));
        return isInverted ? (-pitchSemiDepth * env01) : (pitchSemiDepth * env01);
    }

    // OscMix (10): Bipolar +/- A * e(t)
    if (dest == 10)
        return isInverted ? (-amtRaw * env01) : (amtRaw * env01);

    // FILTER (3..5), SHAPE (6..8), OSCMOD (9), LFO1 Amt (11): Unipolar + [0, +A]
    const double uni = isInverted ? (1.0 - env01) : env01;
    return amtRaw * uni;
}

// Exact Manual p. 52 Modulation Envelope Table evaluator.
inline double evalModEnvDestinationMod(double env01, int dest, bool isArMode,
                                       bool isInverted, double amtRaw) noexcept
{
    const double semiDepth = (dest <= 2) ? tables::pitchModSemitones(amtRaw) : 0.0;
    return evalModEnvDestinationModFast(env01, dest, isArMode, isInverted, amtRaw, semiDepth);
}

struct MorphSources
{
    double wheel = 0.0;    // 0..1 (gated by act_wheel)
    double atouch = 0.0;   // 0..1 (Channel AT or CC11 per morph3_src)
    double velocity = 0.0; // 0..1 (per-voice latched)
    double keyboard = 0.0; // (midiNote - 36) / 48.0, UNCLAMPED
};

struct ResolvedMorphValues
{
    std::array<double, N_MORPH_SLOTS> slotVal = {};

    // Evaluate all 26 Morph slots using sum-before-clamp and mode-dependent target resolution.
    void evaluate(const Program &p, const MorphSources &src) noexcept
    {
        const int o1w = p.core[P_OSC1_WAVE];
        const int o1s = p.core[P_OSC1_SYNC];
        const int o2w = p.core[P_OSC2_WAVE];
        const int o2s = p.core[P_OSC2_SYNC];
        const int fm = p.core[P_FILT_MODE];
        const int ft1 = p.core[P_FILT1_TYPE];

        for (int s = 0; s < N_MORPH_SLOTS; ++s) {
            const int activeParam = resolveActiveMorphTarget(s, o1w, o1s, o2w, o2s, fm, ft1);
            const double base = (activeParam >= 0 && activeParam < N_CORE_PARAMS)
                ? static_cast<double>(p.core[static_cast<size_t>(activeParam)])
                : 0.0;

            // Morphing a clock-synced LFO rate has no effect (Manual p. 31)
            const bool skipMorph = (s == MS_LFO1_RATE && p.core[P_LFO1_SYNC] != 0)
                                || (s == MS_LFO2_RATE && p.core[P_LFO2_SYNC] != 0);
            if (skipMorph) {
                slotVal[static_cast<size_t>(s)] = base;
                continue;
            }

            const double delta = src.wheel * static_cast<double>(p.morph[MORPH_WHEEL][static_cast<size_t>(s)])
                               + src.atouch * static_cast<double>(p.morph[MORPH_ATOUCH][static_cast<size_t>(s)])
                               + src.velocity * static_cast<double>(p.morph[MORPH_VELOCITY][static_cast<size_t>(s)])
                               + src.keyboard * static_cast<double>(p.morph[MORPH_KEYBOARD][static_cast<size_t>(s)]);
            slotVal[static_cast<size_t>(s)] = std::clamp(base + delta, 0.0, 127.0);
        }
    }
};

} // namespace nl3
