/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
// Dual-oscillator engine: 6 waveforms, PolyBLEP, Hard Sync, Synced Noise, 2/4-op Dual Sine FM, 6 OscMod modes, Noise3.
#pragma once
#include "Nl3Tables.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace nl3
{

struct OscModInputs
{
    double osc1FreqHz = 261.625565;
    double osc2BaseFreqHz = 261.625565; // Fundamental for Osc2 (either Osc1 pitch or fixed Hz)
    double voiceNote = 60.0;            // Effective voice MIDI note (for DM hidden osc)

    int osc1Wave = 0;
    int osc1Sync = 0;
    double osc1Shape = 0.0;      // 0..127 (active shape when sync=0)
    double osc1SyncTune = 0.0;   // 0..127
    double osc1NoiseSeed = 0.0;  // 0..127
    double osc1FmAmt = 0.0;      // 0..127

    int osc2Wave = 0;
    int osc2Sync = 0;
    int osc2KbtOff = 0;
    int osc2Partial = 0;
    double osc2Coarse = 64.0;
    double osc2Fine = 64.0;
    double osc2Shape = 0.0;
    double osc2SyncTune = 0.0;
    double osc2NoiseSeed = 0.0;
    double osc2FmAmt = 0.0;
    double osc2CarrierPitch = 20.0;
    double osc2ModPitch = 21.0;
    double osc2NoiseType = 64.0;
    double osc2NoiseFreq = 100.0;
    double osc2PitchModRatio = 1.0; // Pitch mod ratio applied specifically to Osc 2

    int oscModType = 3;          // 0=DM, 1=DIST, 2=FILT, 3=FM, 4=DFM, 5=RM
    double oscModAmt = 0.0;      // 0..127
    double oscMix = 0.0;         // 0..127
    int oscMixNoise = 0;         // Noise3 flag
    int filtBypass = 0;          // Osc2Byp / Noise3 only

    bool muteOsc1 = false;
    bool muteOsc2 = false;
    bool muteOscMod = false;
};

struct OscSampleOut
{
    double toFilter = 0.0;
    double bypassFilter = 0.0;
    double filterFmSignal = 0.0; // Linear Hz deviation for Filter 1 & 2 when oscModType == 2
};

class DualOscillator
{
public:
    void prepare(double sampleRate) noexcept
    {
        sr_ = std::max(8000.0, sampleRate);
        invSr_ = 1.0 / sr_;
        syncedNoiseStepInc_ = 16000.0 * invSr_;
        noiseSrScale_ = std::sqrt(sr_ / 44100.0);
        cachedNoise1Shape_ = -1.0;
        cachedNoise2Freq_ = -1.0;
        cachedNoise2Shape_ = -1.0;
        cachedOsc2Coarse_ = -1.0e9;
        cachedDsCarrier_ = -1.0e9;
        cachedSync1Tune_ = -1.0;
        cachedSync2Tune_ = -1.0;
        cachedOsc1ShapeDuty_ = -1.0;
        cachedOsc1ShapeBeta_ = -1.0;
        cachedOsc2ShapeDuty_ = -1.0;
        cachedOsc2ShapeBeta_ = -1.0;
        cachedOscMixVal_ = -1.0;
    }

    void reset(uint32_t seedOffset, bool randomizePhase = false) noexcept
    {
        if (!randomizePhase) {
            osc1Phase_ = 0.0;
            osc1SyncPhase_ = 0.0;
            osc1BPhase_ = 0.0;
            osc2Phase_ = 0.0;
            osc2SyncPhase_ = 0.0;
            osc2BPhase_ = 0.0;
            dmPhase_ = 0.0;
        }
        if (randomizePhase) {
            // Uncorrelated SplitMix64 phases per oscillator eliminate k/N fundamental cancellation on stacked attacks
            uint64_t st = static_cast<uint64_t>(seedOffset) * 0x9E3779B97F4A7C15ULL + 0xA0761D6478BD642FULL;
            osc1Phase_ = nextPhase01(st);
            osc1SyncPhase_ = nextPhase01(st);
            osc1BPhase_ = nextPhase01(st);
            osc2Phase_ = nextPhase01(st);
            osc2SyncPhase_ = nextPhase01(st);
            osc2BPhase_ = nextPhase01(st);
            dmPhase_ = nextPhase01(st);
        }

        osc1SineFb1_ = 0.0;
        osc1SineFb2_ = 0.0;
        osc2SineFb1_ = 0.0;
        osc2SineFb2_ = 0.0;

        osc1NoiseLp1_ = 0.0;
        osc1NoiseLp2_ = 0.0;
        osc2NoiseIc1_ = 0.0;
        osc2NoiseIc2_ = 0.0;

        rng1_ = 0x9E3779B9U ^ (seedOffset * 2654435761U + 1U);
        rng2_ = 0x85EBCA6BU ^ (seedOffset * 2246822519U + 7U);
        rng3_ = 0xC2B2AE35U ^ (seedOffset * 3266489917U + 13U);

        syncNoise1State_ = 1U;
        syncNoise2State_ = 1U;
        syncNoise1Val_ = 0.0;
        syncNoise2Val_ = 0.0;
        syncNoise1Clock_ = 0.0;
        syncNoise2Clock_ = 0.0;
        syncBlep1_ = 0.0;
        syncBlep2_ = 0.0;
        syncSkip1_ = false;
        syncSkip2_ = false;
    }

    OscSampleOut process(const OscModInputs &in) noexcept
    {
        const double f1 = std::clamp(in.osc1FreqHz, 0.5, sr_ * 0.45);
        const double effModAmt = in.muteOscMod ? 0.0 : std::clamp(in.oscModAmt, 0.0, 127.0);
        if (in.oscMix != cachedOscMixVal_) {
            cachedOscMixVal_ = in.oscMix;
            cachedMix01_ = std::clamp(in.oscMix, 0.0, 127.0) * (1.0 / 127.0);
            const double invMix = 1.0 - cachedMix01_;
            cachedMixG1_ = 1.0 - cachedMix01_ * cachedMix01_;
            cachedMixG2_ = 1.0 - invMix * invMix;
        }
        const double mix = cachedMix01_;
        const bool osc2Audible = (mix > 0.0 && in.oscMixNoise == 0)
                              || (in.filtBypass != 0 && in.oscMixNoise == 0);
        const bool osc2Modulates = (effModAmt > 0.0 && in.oscModType >= 2);
        double osc2Out = 0.0;
        if (!in.muteOsc2) {
            if (osc2Audible || osc2Modulates) {
                osc2Out = renderOsc2(in, f1);
            } else if (in.osc2Wave <= 3 && in.osc2Sync == 0 && in.osc2KbtOff == 0) {
                if (in.osc2Coarse != cachedOsc2Coarse_ || in.osc2Fine != cachedOsc2Fine_ || (in.osc2Partial != 0) != cachedOsc2Partial_) {
                    cachedOsc2Coarse_ = in.osc2Coarse;
                    cachedOsc2Fine_ = in.osc2Fine;
                    cachedOsc2Partial_ = (in.osc2Partial != 0);
                    const double fineSemi = (in.osc2Fine - 64.0) * (0.5 / 64.0);
                    cachedOsc2Ratio_ = cachedOsc2Partial_
                        ? tables::partialRatio(static_cast<int>(std::lround(in.osc2Coarse))) * tables::fastExp2(fineSemi / 12.0)
                        : tables::fastExp2(((in.osc2Coarse - 64.0) + fineSemi) / 12.0);
                }
                const double f2 = std::clamp(in.osc2BaseFreqHz * cachedOsc2Ratio_ * in.osc2PitchModRatio, 0.5, sr_ * 0.45);
                osc2Phase_ = wrap01(osc2Phase_ + std::clamp(f2 * invSr_, 0.0, 0.45));
            } else {
                osc2Out = renderOsc2(in, f1);
            }
        }

        // Compute external Osc 2 -> Osc 1 modulation terms (when OscMod is active and not muted)
        double extFreqOffsetHz = 0.0;
        double extPhaseModRad = 0.0;
        if (in.oscModType == 3 && effModAmt > 0.0)
            extFreqOffsetHz = tables::lfmDeviationHz(effModAmt) * osc2Out;
        if (in.oscModType == 4 && effModAmt > 0.0)
            extPhaseModRad = tables::dfmIndexRadians(effModAmt) * osc2Out;

        double osc1Out = 0.0;
        const bool osc1AboveNyquist = (in.osc1FreqHz > 21000.0);
        if (!in.muteOsc1 && !osc1AboveNyquist) {
            if (mix < 1.0 || in.filtBypass != 0 || in.osc1Wave >= 4 || in.osc1Sync != 0) {
                osc1Out = renderOsc1(in, f1, extFreqOffsetHz, extPhaseModRad);
            }
            if (!(mix < 1.0 || in.filtBypass != 0 || in.osc1Wave >= 4 || in.osc1Sync != 0)) {
                const double instDt = std::clamp((f1 + extFreqOffsetHz) * invSr_, -0.45, 0.45);
                osc1Phase_ = wrap01(osc1Phase_ + instDt);
            }
        }

        // Mode 5: Continuous AM (0..64) -> Ring Modulation (64..127)
        if (in.oscModType == 5 && effModAmt > 0.0 && !in.muteOsc1) {
            const double x = effModAmt * (1.0 / 127.0);
            const double rmTaper = 1.0 - 0.14 * std::max(0.0, 2.0 * x - 1.0);
            osc1Out *= ((1.0 - x) + (x * rmTaper) * osc2Out);
        }

        // Mode 2: Audio-rate symmetrical linear Filter FM from raw Osc 2
        OscSampleOut res;
        if (in.oscModType == 2 && effModAmt > 0.0)
            res.filterFmSignal = tables::filterFmDeviationHz(effModAmt) * osc2Out;

        // Osc Mix + Noise3 substitution (Noise3 replaces ONLY Osc 2 in mixer, keeping Osc 2 FM intact)
        const double mixRight = (in.oscMixNoise != 0) ? (nextWhite(rng3_) * noiseSrScale_) : osc2Out;

        // Post-mix OscMod modes (0 = DM, 1 = DIST). Advance hidden DM oscillator strictly once per sample.
        double dmOsc = 0.0;
        const bool dmOn = (in.oscModType == 0 && !in.muteOscMod);
        if (dmOn) {
            const double dmNote = in.voiceNote + (effModAmt - 64.0);
            const double dmHz = std::clamp(tables::midiNoteToHz(dmNote), 1.0, sr_ * 0.45);
            dmPhase_ = wrap01(dmPhase_ + dmHz * invSr_);
            dmOsc = tables::fastSin(tables::TWO_PI * dmPhase_);
        }
        const bool distOn = (in.oscModType == 1 && effModAmt > 0.0);
        double distGain = 0.90;
        if (distOn && effModAmt > 32.0)
            distGain = 0.90 * tables::fastExp2(std::min(6.2, (effModAmt - 32.0) * (1.0 / 15.5)));
        auto applyPostMixMod = [&](double sig) noexcept -> double {
            if (dmOn)
                return tables::fastTanh(9.0 * (sig - 1.08 * dmOsc)) * 1.12;
            if (distOn)
                return std::clamp(sig * distGain, -1.80, 1.80);
            return sig;
        };

        // Hardware parabolic OscMix taper preserves equal power at center (mix = 0.5 -> g1 = g2 = 0.75).
        const double g1 = cachedMixG1_;
        const double g2 = cachedMixG2_;
        if (in.filtBypass == 0) {
            const double mixed = g1 * osc1Out + g2 * mixRight;
            res.toFilter = applyPostMixMod(mixed);
            res.bypassFilter = 0.0;
            return res;
        }
        if (in.oscMixNoise != 0) {
            res.toFilter = applyPostMixMod(g2 * mixRight);
            res.bypassFilter = g1 * osc1Out;
            return res;
        }
        res.toFilter = applyPostMixMod(g1 * osc1Out);
        res.bypassFilter = g2 * osc2Out;
        return res;
    }

private:
    static inline double wrap01(double p) noexcept
    {
        if (p >= 0.0 && p < 1.0) return p;
        p -= tables::fastFloor(p);
        return p < 0.0 ? p + 1.0 : p;
    }

    static inline double nextPhase01(uint64_t &state) noexcept
    {
        state += 0x9E3779B97F4A7C15ULL;
        uint64_t z = state;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        z ^= (z >> 31);
        return static_cast<double>(z >> 11) * (1.0 / 9007199254740992.0);
    }

    static inline double polyBlep(double t, double dt, bool skipPost = false, double maxLook = 1.0) noexcept
    {
        if (dt <= 1e-9)
            return 0.0;
        if (t < dt) {
            if (skipPost)
                return 0.0;
            const double u = t / dt;
            return u + u - u * u - 1.0;
        }
        if (t > 1.0 - dt) {
            const double ahead = (1.0 - t) / dt;
            if (ahead > maxLook)
                return 0.0;
            const double u = -ahead;
            return u * u + u + u + 1.0;
        }
        return 0.0;
    }

    static inline double nextWhite(uint32_t &state) noexcept
    {
        uint32_t x = state;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        state = (x == 0U) ? 1U : x;
        return static_cast<double>(static_cast<int32_t>(state)) * (1.0 / 2147483648.0);
    }

    static inline uint32_t seedForNoiseIndex(double seedVal) noexcept
    {
        const uint32_t idx = static_cast<uint32_t>(std::clamp(static_cast<int>(std::lround(seedVal)), 0, 127));
        // Deterministic well-distributed non-zero seed table for all 128 stepped timbres
        uint32_t h = (idx + 1U) * 0x9E3779B9U;
        h ^= h >> 16;
        h *= 0x85EBCA6BU;
        h ^= h >> 13;
        return (h == 0U) ? 0xA5A5A5A5U : h;
    }

    static inline double evalWaveNaive(int wave, double ph, double shape01) noexcept
    {
        if (wave == 0)
            return 1.0 - 2.0 * ph;
        if (wave == 1) {
            const double duty = std::max(0.00085, 0.50 * (1.0 - std::pow(shape01, 1.40)));
            return ((ph < duty) ? 1.0 : -1.0) - (2.0 * duty - 1.0);
        }
        if (wave == 2) {
            const double tri = 1.0 - 4.0 * std::abs(ph - 0.5);
            const double rail = std::max(0.0, 1.0 - shape01);
            return std::clamp(tri, -rail, rail);
        }
        return tables::fastSin(tables::TWO_PI * ph);
    }

    static inline double evalWaveSimple(int wave, double ph, double dt, double shape01, double pulseDuty,
                                        double dirSign = 1.0, bool skipPostZero = false, double maxLook = 1.0) noexcept
    {
        if (wave == 0) {
            const double raw = 1.0 - 2.0 * ph;
            return raw + dirSign * polyBlep(ph, dt, skipPostZero, maxLook);
        }
        if (wave == 1) {
            double s = (ph < pulseDuty) ? 1.0 : -1.0;
            s += dirSign * polyBlep(ph, dt, skipPostZero, maxLook);
            s -= dirSign * polyBlep(wrap01(ph - pulseDuty), dt, false, maxLook);
            const double dc = 2.0 * pulseDuty - 1.0;
            return s - dc;
        }
        if (wave == 2) {
            // Uncompensated hardware rail clip shrinks peak amplitude linearly to silence at Shape = 127.
            const double tri = 1.0 - 4.0 * std::abs(ph - 0.5);
            const double rail = std::max(0.0, 1.0 - shape01);
            return std::clamp(tri, -rail, rail);
        }
        return tables::fastSin(tables::TWO_PI * ph);
    }

    static inline double preSyncEdgePostBlep(int wave, double prevPh, double slaveDt, double alpha) noexcept
    {
        if (slaveDt <= 1e-9 || (wave != 0 && wave != 1))
            return 0.0;
        const double endPh = prevPh + slaveDt * alpha;
        double corr = 0.0;
        auto addEdge = [&](double edge, double dir) noexcept {
            const double ePos = (edge > prevPh) ? edge : (edge + 1.0);
            if (ePos <= endPh) {
                const double t = (ePos - prevPh) / slaveDt;
                if (t < 1.0)
                    corr -= dir * t * t;
            }
        };
        addEdge(0.0, +1.0);
        if (wave == 1)
            addEdge(0.5, -1.0);
        return corr;
    }

    double renderOsc1(const OscModInputs &in, double f1, double extLfmHz, double extDfmRad) noexcept
    {
        const int wave = in.osc1Wave;
        const bool syncOn = in.osc1Sync != 0;

        // Dual Sine (Additive or 2-Op Dual Sine FM)
        if (wave == 5) {
            const double instF1A = f1 + extLfmHz;
            osc1Phase_ = wrap01(osc1Phase_ + instF1A * invSr_);
            const double f1B = syncOn ? f1 : (2.0 * f1);
            osc1BPhase_ = wrap01(osc1BPhase_ + f1B * invSr_);
            double s1B = 0.0;
            if (f1B <= 21000.0)
                s1B = tables::fastSin(tables::TWO_PI * osc1BPhase_);
            if (syncOn) {
                const double idx1 = 3.2 * tables::dfmIndexRadians(in.osc1FmAmt);
                return tables::fastSin(tables::TWO_PI * osc1Phase_ + idx1 * s1B + extDfmRad);
            }
            const double lvlB = std::clamp(in.osc1Shape, 0.0, 127.0) / 127.0;
            const double s1A = tables::fastSin(tables::TWO_PI * osc1Phase_ + extDfmRad);
            return s1A + (lvlB * lvlB) * s1B;
        }

        // Noise (Normal 12 dB LPF or Synced Noise formant generator)
        if (wave == 4) {
            if (syncOn) {
                const double masterDt = std::clamp(f1 * invSr_, 0.0, 0.45);
                osc1SyncPhase_ += masterDt;
                if (osc1SyncPhase_ >= 1.0) {
                    osc1SyncPhase_ -= std::floor(osc1SyncPhase_);
                    syncNoise1State_ = seedForNoiseIndex(in.osc1NoiseSeed);
                    syncNoise1Clock_ = 1.0;
                }
                syncNoise1Clock_ += syncedNoiseStepInc_;
                while (syncNoise1Clock_ >= 1.0) {
                    syncNoise1Clock_ -= 1.0;
                    syncNoise1Val_ = (nextWhite(syncNoise1State_) >= 0.0) ? 0.68 : -0.68;
                }
                return syncNoise1Val_;
            }
            const double white = nextWhite(rng1_) * noiseSrScale_ * 0.88;
            if (in.osc1Shape != cachedNoise1Shape_) {
                cachedNoise1Shape_ = in.osc1Shape;
                const double fc = std::clamp(0.72 * tables::filterCutoffHz(in.osc1Shape), 20.0, sr_ * 0.46);
                cachedNoise1G_ = std::clamp(1.0 - std::exp(-tables::TWO_PI * fc * invSr_), 0.0005, 0.999);
            }
            const double g = cachedNoise1G_;
            osc1NoiseLp1_ = flushDn(osc1NoiseLp1_ + g * (white - osc1NoiseLp1_));
            osc1NoiseLp2_ = flushDn(osc1NoiseLp2_ + g * (osc1NoiseLp1_ - osc1NoiseLp2_));
            return osc1NoiseLp2_;
        }

        // Hard Sync (Waves 0..3 with hidden Sync OSC 1, 2-point PolyBLEP on slave reset)
        if (syncOn) {
            if (in.osc1SyncTune != cachedSync1Tune_) {
                cachedSync1Tune_ = in.osc1SyncTune;
                cachedSync1Ratio_ = tables::fastExp2(tables::syncDetuneSemitones(in.osc1SyncTune) / 12.0);
            }
            const double slaveRatio = cachedSync1Ratio_;
            const double slaveDt = std::clamp(f1 * slaveRatio * invSr_, 0.0, 0.45);
            const double dfmTurn = extDfmRad * (1.0 / tables::TWO_PI);
            const double evalPh = wrap01(osc1Phase_ + dfmTurn);
            const double masterDt = std::clamp((f1 + extLfmHz) * invSr_, -0.45, 0.45);
            const double nextSync = osc1SyncPhase_ + masterDt;
            const bool resetSlave = (nextSync >= 1.0 || nextSync < 0.0);
            const double d = (nextSync >= 1.0 && masterDt > 1e-12)
                ? std::clamp((nextSync - std::floor(nextSync)) / masterDt, 0.0, 1.0)
                : 0.0;
            const double alpha = 1.0 - d;
            const double maxLook = resetSlave ? alpha : 1.0;
            double out = evalWaveSimple(wave, evalPh, slaveDt, 0.0, 0.50, 1.0, syncSkip1_, maxLook) + syncBlep1_;
            syncBlep1_ = 0.0;
            syncSkip1_ = false;
            osc1SyncPhase_ = nextSync;
            if (resetSlave) {
                const double phBefore = wrap01(osc1Phase_ + slaveDt * alpha);
                const double jump = evalWaveNaive(wave, wrap01(dfmTurn), 0.0) - evalWaveNaive(wave, wrap01(phBefore + dfmTurn), 0.0);
                out += 0.5 * jump * d * d;
                syncBlep1_ = -0.5 * jump * alpha * alpha + preSyncEdgePostBlep(wave, evalPh, slaveDt, alpha);
                syncSkip1_ = (extDfmRad == 0.0);
                osc1SyncPhase_ = wrap01(osc1SyncPhase_);
                osc1Phase_ = wrap01(d * slaveDt);
            } else {
                osc1Phase_ = wrap01(osc1Phase_ + slaveDt);
            }
            return out;
        }

        // Standard Waves 0..3 (Saw, Pulse, Tri, Sine w/ self-feedback)
        const double instDt = std::clamp((f1 + extLfmHz) * invSr_, -0.45, 0.45);
        osc1Phase_ = wrap01(osc1Phase_ + instDt);
        const double shape01 = std::clamp(in.osc1Shape, 0.0, 127.0) * (1.0 / 127.0);
        if (wave == 3) {
            if (in.osc1Shape != cachedOsc1ShapeBeta_) {
                cachedOsc1ShapeBeta_ = in.osc1Shape;
                cachedOsc1Beta_ = 1.15 * std::pow(shape01, 1.35);
            }
            const double fb = 0.5 * (osc1SineFb1_ + osc1SineFb2_);
            const double y = tables::fastSin(tables::TWO_PI * osc1Phase_ + cachedOsc1Beta_ * fb + extDfmRad);
            osc1SineFb2_ = osc1SineFb1_;
            osc1SineFb1_ = y;
            return y;
        }
        if (wave == 1 && in.osc1Shape != cachedOsc1ShapeDuty_) {
            cachedOsc1ShapeDuty_ = in.osc1Shape;
            cachedOsc1Duty_ = std::max(0.00085, 0.50 * (1.0 - std::pow(shape01, 1.40)));
        }
        const double evalPh = wrap01(osc1Phase_ + extDfmRad * (1.0 / tables::TWO_PI));
        const double dirSign = instDt >= 0.0 ? 1.0 : -1.0;
        return evalWaveSimple(wave, evalPh, std::abs(instDt), shape01, cachedOsc1Duty_, dirSign);
    }

    double renderOsc2(const OscModInputs &in, double /*f1*/) noexcept
    {
        const int wave = in.osc2Wave;
        const bool syncOn = in.osc2Sync != 0;
        const bool kbtOff = in.osc2KbtOff != 0;
        const bool partialMode = in.osc2Partial != 0;

        // Dual Sine / Dual Sine FM on Osc 2
        if (wave == 5) {
            if (in.osc2CarrierPitch != cachedDsCarrier_ || in.osc2ModPitch != cachedDsMod_
                || in.osc2Coarse != cachedDsCoarse_ || partialMode != cachedDsPartial_
                || kbtOff != cachedDsKbtOff_) {
                cachedDsCarrier_ = in.osc2CarrierPitch;
                cachedDsMod_ = in.osc2ModPitch;
                cachedDsCoarse_ = in.osc2Coarse;
                cachedDsPartial_ = partialMode;
                cachedDsKbtOff_ = kbtOff;
                const int mVal = static_cast<int>(std::lround(in.osc2ModPitch));
                if (kbtOff) {
                    cachedDsCRatio_ = tables::osc2FixedHz(in.osc2Coarse, 64.0);
                    double mKbtRatio = tables::fastExp2(tables::dualSineModulatorSemitones(mVal) / 12.0);
                    if (partialMode)
                        mKbtRatio = tables::partialRatio(mVal);
                    cachedDsMRatio_ = cachedDsCRatio_ * mKbtRatio;
                }
                if (!kbtOff) {
                    const int cVal = static_cast<int>(std::lround(in.osc2CarrierPitch));
                    double cRat = tables::fastExp2(tables::dualSineCarrierSemitones(cVal) / 12.0);
                    if (partialMode)
                        cRat = tables::dualSineCarrierPartialRatio(cVal);
                    double mRat = tables::fastExp2(tables::dualSineModulatorSemitones(mVal) / 12.0);
                    if (partialMode)
                        mRat = tables::partialRatio(mVal);
                    cachedDsCRatio_ = cRat;
                    cachedDsMRatio_ = mRat;
                }
            }
            const double scale = kbtOff ? in.osc2PitchModRatio : (in.osc2BaseFreqHz * in.osc2PitchModRatio);
            const double rawF2A = scale * cachedDsCRatio_;
            const double rawF2B = scale * cachedDsMRatio_;
            if (rawF2A > 21000.0)
                return 0.0;
            const double f2A = std::clamp(rawF2A, 0.5, sr_ * 0.45);
            const double f2B = std::clamp(rawF2B, 0.5, sr_ * 0.45);
            osc2Phase_ = wrap01(osc2Phase_ + f2A * invSr_);
            osc2BPhase_ = wrap01(osc2BPhase_ + f2B * invSr_);
            double s2B = 0.0;
            if (rawF2B <= 21000.0)
                s2B = tables::fastSin(tables::TWO_PI * osc2BPhase_);
            if (syncOn) {
                const double idx2 = 3.2 * tables::dfmIndexRadians(in.osc2FmAmt);
                return tables::fastSin(tables::TWO_PI * osc2Phase_ + idx2 * s2B);
            }
            const double lvlB = std::clamp(in.osc2Shape, 0.0, 127.0) / 127.0;
            const double s2A = tables::fastSin(tables::TWO_PI * osc2Phase_);
            return s2A + (lvlB * lvlB) * s2B;
        }

        // Compute Osc 2 fundamental frequency (Waves 0..4)
        double f2 = in.osc2BaseFreqHz;
        if (kbtOff) {
            f2 = tables::osc2FixedHz(in.osc2Coarse, in.osc2Fine) * in.osc2PitchModRatio;
        }
        if (!kbtOff) {
            if (in.osc2Coarse != cachedOsc2Coarse_ || in.osc2Fine != cachedOsc2Fine_ || partialMode != cachedOsc2Partial_) {
                cachedOsc2Coarse_ = in.osc2Coarse;
                cachedOsc2Fine_ = in.osc2Fine;
                cachedOsc2Partial_ = partialMode;
                const double fineSemi = (in.osc2Fine - 64.0) * (0.5 / 64.0);
                cachedOsc2Ratio_ = partialMode
                    ? tables::partialRatio(static_cast<int>(std::lround(in.osc2Coarse))) * tables::fastExp2(fineSemi / 12.0)
                    : tables::fastExp2(((in.osc2Coarse - 64.0) + fineSemi) / 12.0);
            }
            f2 = in.osc2BaseFreqHz * cachedOsc2Ratio_ * in.osc2PitchModRatio;
        }
        if (wave != 4 && f2 > 21000.0)
            return 0.0;
        f2 = std::clamp(f2, 0.5, sr_ * 0.45);

        // Noise on Osc 2 (Multimode Resonant SVF when Sync=0; Synced Noise when Sync=1)
        if (wave == 4) {
            if (syncOn) {
                const double masterDt = std::clamp(f2 * invSr_, 0.0, 0.45);
                osc2SyncPhase_ += masterDt;
                if (osc2SyncPhase_ >= 1.0) {
                    osc2SyncPhase_ -= std::floor(osc2SyncPhase_);
                    syncNoise2State_ = seedForNoiseIndex(in.osc2NoiseSeed);
                    syncNoise2Clock_ = 1.0;
                }
                syncNoise2Clock_ += syncedNoiseStepInc_;
                while (syncNoise2Clock_ >= 1.0) {
                    syncNoise2Clock_ -= 1.0;
                    syncNoise2Val_ = (nextWhite(syncNoise2State_) >= 0.0) ? 0.68 : -0.68;
                }
                return syncNoise2Val_;
            }
            const double white = nextWhite(rng2_) * noiseSrScale_ * 0.21;
            bool noise2Dirty = false;
            if (in.osc2NoiseFreq != cachedNoise2Freq_) {
                cachedNoise2Freq_ = in.osc2NoiseFreq;
                // Hardware DSP56362 runs the Osc 2 Noise SVF one octave below Filter 1's 2x table, floored near 115 Hz.
                const double fc = std::clamp(std::max(115.0, 0.5 * tables::filterCutoffHz(in.osc2NoiseFreq)), 20.0, sr_ * 0.45);
                cachedNoise2G_ = std::tan(tables::PI * fc * invSr_);
                noise2Dirty = true;
            }
            if (in.osc2Shape != cachedNoise2Shape_) {
                cachedNoise2Shape_ = in.osc2Shape;
                const double res01 = std::clamp(in.osc2Shape, 0.0, 127.0) * (1.0 / 127.0);
                cachedNoise2K_ = 2.0 - 1.88 * std::pow(res01, 0.65);
                noise2Dirty = true;
            }
            if (noise2Dirty) {
                cachedNoise2A1_ = 1.0 / (1.0 + cachedNoise2G_ * (cachedNoise2G_ + cachedNoise2K_));
                cachedNoise2A2_ = cachedNoise2G_ * cachedNoise2A1_;
                cachedNoise2A3_ = cachedNoise2G_ * cachedNoise2A2_;
            }
            const double k = cachedNoise2K_;
            const double v3 = white - osc2NoiseIc2_;
            const double v1 = cachedNoise2A1_ * osc2NoiseIc1_ + cachedNoise2A2_ * v3;
            const double v2 = osc2NoiseIc2_ + cachedNoise2A2_ * osc2NoiseIc1_ + cachedNoise2A3_ * v3;
            osc2NoiseIc1_ = flushDn(2.0 * v1 - osc2NoiseIc1_);
            osc2NoiseIc2_ = flushDn(2.0 * v2 - osc2NoiseIc2_);
            // Hardware quantizes Fine into 3 discrete SVF taps: 0..42 = LP, 43..85 = BP, 86..127 = HP.
            const int noiseMode = tables::bucketQuantize(static_cast<int>(std::lround(in.osc2NoiseType)), 3, 0);
            if (noiseMode == 0)
                return v2;
            if (noiseMode == 1)
                return v1;
            return white - k * v1 - v2;
        }

        // Hard Sync on Osc 2 (Waves 0..3, 2-point PolyBLEP on slave reset)
        if (syncOn) {
            if (in.osc2SyncTune != cachedSync2Tune_) {
                cachedSync2Tune_ = in.osc2SyncTune;
                cachedSync2Ratio_ = tables::fastExp2(tables::syncDetuneSemitones(in.osc2SyncTune) / 12.0);
            }
            const double slaveRatio = cachedSync2Ratio_;
            const double slaveDt = std::clamp(f2 * slaveRatio * invSr_, 0.0, 0.45);
            const double masterDt = std::clamp(f2 * invSr_, 0.0, 0.45);
            const double nextSync = osc2SyncPhase_ + masterDt;
            const bool resetSlave = (nextSync >= 1.0);
            const double d = (resetSlave && masterDt > 1e-12)
                ? std::clamp((nextSync - std::floor(nextSync)) / masterDt, 0.0, 1.0)
                : 0.0;
            const double alpha = 1.0 - d;
            const double maxLook = resetSlave ? alpha : 1.0;
            double out = evalWaveSimple(wave, osc2Phase_, slaveDt, 0.0, 0.50, 1.0, syncSkip2_, maxLook) + syncBlep2_;
            syncBlep2_ = 0.0;
            syncSkip2_ = false;
            osc2SyncPhase_ = nextSync;
            if (resetSlave) {
                const double phBefore = wrap01(osc2Phase_ + slaveDt * alpha);
                const double jump = evalWaveNaive(wave, 0.0, 0.0) - evalWaveNaive(wave, phBefore, 0.0);
                out += 0.5 * jump * d * d;
                syncBlep2_ = -0.5 * jump * alpha * alpha + preSyncEdgePostBlep(wave, osc2Phase_, slaveDt, alpha);
                syncSkip2_ = true;
                osc2SyncPhase_ -= std::floor(osc2SyncPhase_);
                osc2Phase_ = wrap01(d * slaveDt);
            } else {
                osc2Phase_ = wrap01(osc2Phase_ + slaveDt);
            }
            return out;
        }

        // Standard Waves 0..3 on Osc 2
        const double dt = std::clamp(f2 * invSr_, 0.0, 0.45);
        osc2Phase_ = wrap01(osc2Phase_ + dt);
        const double shape01 = std::clamp(in.osc2Shape, 0.0, 127.0) * (1.0 / 127.0);
        if (wave == 3) {
            if (in.osc2Shape != cachedOsc2ShapeBeta_) {
                cachedOsc2ShapeBeta_ = in.osc2Shape;
                cachedOsc2Beta_ = 1.15 * std::pow(shape01, 1.35);
            }
            const double fb = 0.5 * (osc2SineFb1_ + osc2SineFb2_);
            const double y = tables::fastSin(tables::TWO_PI * osc2Phase_ + cachedOsc2Beta_ * fb);
            osc2SineFb2_ = osc2SineFb1_;
            osc2SineFb1_ = y;
            return y;
        }
        if (wave == 1 && in.osc2Shape != cachedOsc2ShapeDuty_) {
            cachedOsc2ShapeDuty_ = in.osc2Shape;
            cachedOsc2Duty_ = std::max(0.00085, 0.50 * (1.0 - std::pow(shape01, 1.40)));
        }
        return evalWaveSimple(wave, osc2Phase_, dt, shape01, cachedOsc2Duty_);
    }

    static inline double flushDn(double x) noexcept { return std::abs(x) < 1e-30 ? 0.0 : x; }

    double sr_ = 44100.0;
    double invSr_ = 1.0 / 44100.0;
    double syncedNoiseStepInc_ = 1.0;
    double noiseSrScale_ = 1.0;
    double cachedOsc2Coarse_ = -1.0e9;
    double cachedOsc2Fine_ = -1.0e9;
    bool cachedOsc2Partial_ = false;
    double cachedOsc2Ratio_ = 1.0;
    double cachedDsCarrier_ = -1.0e9;
    double cachedDsMod_ = -1.0e9;
    double cachedDsCoarse_ = -1.0e9;
    bool cachedDsPartial_ = false;
    bool cachedDsKbtOff_ = false;
    double cachedDsCRatio_ = 1.0;
    double cachedDsMRatio_ = 1.0;
    double cachedSync1Tune_ = -1.0;
    double cachedSync1Ratio_ = 1.0;
    double cachedSync2Tune_ = -1.0;
    double cachedSync2Ratio_ = 1.0;
    double cachedNoise1Shape_ = -1.0;
    double cachedNoise1G_ = 0.01;
    double cachedNoise2Freq_ = -1.0;
    double cachedNoise2G_ = 0.1;
    double cachedNoise2Shape_ = -1.0;
    double cachedNoise2K_ = 2.0;
    double cachedNoise2A1_ = 0.0;
    double cachedNoise2A2_ = 0.0;
    double cachedNoise2A3_ = 0.0;
    double cachedOsc1ShapeDuty_ = -1.0;
    double cachedOsc1Duty_ = 0.50;
    double cachedOsc1ShapeBeta_ = -1.0;
    double cachedOsc1Beta_ = 0.0;
    double cachedOsc2ShapeDuty_ = -1.0;
    double cachedOsc2Duty_ = 0.50;
    double cachedOsc2ShapeBeta_ = -1.0;
    double cachedOsc2Beta_ = 0.0;
    double cachedOscMixVal_ = -1.0;
    double cachedMix01_ = 0.50;
    double cachedMixG1_ = 0.75;
    double cachedMixG2_ = 0.75;
    double syncBlep1_ = 0.0;
    double syncBlep2_ = 0.0;
    bool syncSkip1_ = false;
    bool syncSkip2_ = false;

    double osc1Phase_ = 0.0;
    double osc1SyncPhase_ = 0.0;
    double osc1BPhase_ = 0.0;
    double osc2Phase_ = 0.0;
    double osc2SyncPhase_ = 0.0;
    double osc2BPhase_ = 0.0;
    double dmPhase_ = 0.0;

    double osc1SineFb1_ = 0.0;
    double osc1SineFb2_ = 0.0;
    double osc2SineFb1_ = 0.0;
    double osc2SineFb2_ = 0.0;

    double osc1NoiseLp1_ = 0.0;
    double osc1NoiseLp2_ = 0.0;
    double osc2NoiseIc1_ = 0.0;
    double osc2NoiseIc2_ = 0.0;

    uint32_t rng1_ = 1U;
    uint32_t rng2_ = 7U;
    uint32_t rng3_ = 13U;
    uint32_t syncNoise1State_ = 1U;
    uint32_t syncNoise2State_ = 1U;
    double syncNoise1Val_ = 0.0;
    double syncNoise2Val_ = 0.0;
    double syncNoise1Clock_ = 0.0;
    double syncNoise2Clock_ = 0.0;
};

} // namespace nl3
