/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
// Complete single NL3 synthesis voice: DualOsc, Filter, Amp/Filt/Mod Envs, LFO 1/2, Morph, Glide, optional HQ 2x oversampling.
#pragma once
#include "AnalogUnison.h"
#include "Nl3Filter.h"
#include "Nl3Mod.h"
#include "Nl3Osc.h"
#include "Nl3Program.h"
#include "Nl3Tables.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace nl3
{

enum SectionMuteBit : uint8_t
{
    MUTE_LFO1 = 1 << 0,
    MUTE_LFO2 = 1 << 1,
    MUTE_MENV = 1 << 2,
    MUTE_OSC1 = 1 << 3,
    MUTE_OSC2 = 1 << 4,
    MUTE_OSCMOD = 1 << 5,
    MUTE_FILTER = 1 << 6
};

struct VoiceRenderContext
{
    double wheel = 0.0;
    double atouch = 0.0;
    double pitchBendSemi = 0.0;
    double masterTuneSemi = 0.0;
    double bpm = 120.0;
    double beatsPerSample = 0.0;
    bool hostPlaying = false;
    bool highQuality2x = true;
    uint8_t muteMask = 0;

    // Pre-resolved active target parameter IDs for mode-multiplexed Morph slots (computed once per block)
    int morphTarget[N_MORPH_SLOTS] = {};
    int s1Target = P_OSC1_SHAPE;
    int s2Target = P_OSC2_SHAPE;
    int c2Target = P_OSC2_COARSE;
    int f2Target = P_OSC2_FINE;
    bool isDistLp = false;
    double glideSemiPerSample = 1.0;
    double vintageDriftCents = 0.0; // Adjustable analog drift scaling (0 = classic default)
    uint32_t activeMorphMask = 0x03FFFFFFu; // Bit s set if any morph group has non-zero depth for slot s
};

class Nl3Voice
{
public:
    static constexpr int CTRL_INTERVAL = 16;

    void prepare(double sampleRate) noexcept
    {
        sr_ = std::max(8000.0, sampleRate);
        invSr_ = 1.0 / sr_;
        osc1x_.prepare(sr_);
        osc2x_.prepare(sr_ * 2.0);
        filt1x_.prepare(sr_);
        filt2x_.prepare(sr_ * 2.0);
        ampEnv_.prepare(sr_);
        filtEnv_.prepare(sr_);
        modEnv_.prepare(sr_);
        lfo1_.prepare(sr_);
        lfo2_.prepare(sr_);
        dcCoeff_ = std::exp(-tables::TWO_PI * 7.0 * invSr_);
        filtCutCoeff_ = 1.0 - std::exp(-1.0 / (0.005 * sr_));
        envCacheValid_ = false;
        cachedPanVal_ = 999.0;
        cachedLfo1PitchAmt_ = -1.0;
        cachedLfo2PitchAmt_ = -1.0;
        cachedMenvPitchAmt_ = -1.0;
    }

    void reset() noexcept
    {
        active_ = false;
        gateHeld_ = false;
        sustainHeld_ = false;
        logicalId_ = -1;
        baseKey_ = 60;
        soundingNote_ = 60;
        targetPitch_ = 60.0;
        currentPitch_ = 60.0;
        velocity01_ = 1.0;
        stackDetuneCents_ = 0.0;
        stackPan_ = 0.0;
        panSteps_ = 0;
        stackGain_ = 1.0;
        body_ = {};
        cutoffTrim_ = 0.0;
        gainTrim_ = targetGainTrim_ = 1.0;
        driftPhase_ = 0.0;
        driftInc_ = 0.0;
        driftDepthCents_ = 0.0;
        cachedDriftCents_ = 0.0;
        voiceNoteOffsetSemi_ = 0.0;
        mpeChannel_ = 0;
        mpePitchBendSemi_ = 0.0;
        mpeSlide01_ = 0.0;
        mpePressure01_ = 0.0;
        polyAftertouch01_ = 0.0;
        age_ = 0;
        ctrlCountdown_ = 0;
        filtSmoothInit_ = false;
        ampEnv_.reset();
        filtEnv_.reset();
        modEnv_.reset();
        filt1x_.reset();
        filt2x_.reset();
        dcPrevX_ = 0.0;
        dcPrevY_ = 0.0;
        osHist_.fill(0.0);
        osHistIdx_ = 0;
    }

    void startNote(int logicalId, int baseKey, int soundingNote, int velocity,
                   double startPitch, double detuneCents, double pan, double gainScale,
                   uint32_t seedOffset, bool randomizePhase, bool legato,
                   const Nl3Voice *legatoDonor, const Program &p, uint64_t age) noexcept
    {
        active_ = true;
        gateHeld_ = true;
        sustainHeld_ = false;
        logicalId_ = logicalId;
        baseKey_ = baseKey;
        soundingNote_ = soundingNote;
        targetPitch_ = static_cast<double>(soundingNote);
        currentPitch_ = startPitch;
        velocity01_ = std::clamp(velocity, 1, 127) / 127.0;
        stackDetuneCents_ = detuneCents;
        stackPan_ = pan;
        panSteps_ = 0;
        stackGain_ = gainScale;
        age_ = age;
        ctrlCountdown_ = 0;
        filtSmoothInit_ = false;

        if (!legato) {
            body_ = {};
            osc1x_.reset(seedOffset, randomizePhase);
            osc2x_.reset(seedOffset, randomizePhase);
            filt1x_.reset();
            filt2x_.reset();
            osHist_.fill(0.0);
            osHistIdx_ = 0;
            dcPrevX_ = 0.0;
            dcPrevY_ = 0.0;
            const bool allowDrift = randomizePhase && (p.core[P_NL2_UNISON] != 0);
            driftDepthCents_ = allowDrift ? 0.45 : 0.0;
            cachedDriftCents_ = 0.0;
            {
                uint32_t h = (seedOffset + 1U) * 2654435761U;
                h ^= h >> 16;
                driftPhase_ = static_cast<double>(h & 0xFFFFU) * (1.0 / 65536.0);
                const double rateHz = 0.17 + 0.30 * (static_cast<double>((h >> 16) & 0xFFFFU) * (1.0 / 65536.0));
                driftInc_ = rateHz * static_cast<double>(CTRL_INTERVAL) * invSr_;
                if (randomizePhase)
                    cachedDriftCents_ = driftDepthCents_ * std::sin(tables::TWO_PI * driftPhase_);
            }
            mpePitchBendSemi_ = 0.0;
            mpeSlide01_ = 0.0;
            mpePressure01_ = 0.0;
            polyAftertouch01_ = 0.0;
            ampEnv_.trigger(false);
            filtEnv_.trigger(false);
            modEnv_.trigger(false);
            if (randomizePhase) {
                lfo1_.randomizeFreePhase(seedOffset, p.core[P_LFO1_ENV_KBS], p.core[P_LFO1_SYNC] != 0);
                lfo2_.randomizeFreePhase(seedOffset ^ 0x5A5A5A5AU, p.core[P_LFO2_ENV_KBS], p.core[P_LFO2_SYNC] != 0);
            }
            lfo1_.triggerOnNote(p.core[P_LFO1_ENV_KBS], p.core[P_LFO1_SYNC] != 0);
            lfo2_.triggerOnNote(p.core[P_LFO2_ENV_KBS], p.core[P_LFO2_SYNC] != 0);
            return;
        }

        if (legatoDonor != nullptr && legatoDonor != this) {
            ampEnv_.copyStateFrom(legatoDonor->ampEnv_);
            filtEnv_.copyStateFrom(legatoDonor->filtEnv_);
            modEnv_.copyStateFrom(legatoDonor->modEnv_);
        }
        ampEnv_.trigger(true);
        filtEnv_.trigger(true);
        modEnv_.trigger(true);
    }

    void updateRetarget(int newBaseKey, int newSoundingNote, double detuneCents,
                        double pan, double gainScale, bool glideActive, bool legato,
                        const Program &p) noexcept
    {
        baseKey_ = newBaseKey;
        soundingNote_ = newSoundingNote;
        targetPitch_ = static_cast<double>(newSoundingNote);
        if (!glideActive)
            currentPitch_ = targetPitch_;
        stackDetuneCents_ = detuneCents;
        stackPan_ = pan;
        gainTrim_ = targetGainTrim_;
        panSteps_ = 0;
        stackGain_ = gainScale;
        active_ = true;
        gateHeld_ = true;
        sustainHeld_ = false;
        ctrlCountdown_ = 0;
        filtSmoothInit_ = false;
        if (!legato || ampEnv_.isIdle()) {
            ampEnv_.trigger(false);
            filtEnv_.trigger(false);
            modEnv_.trigger(false);
            lfo1_.triggerOnNote(p.core[P_LFO1_ENV_KBS], p.core[P_LFO1_SYNC] != 0);
            lfo2_.triggerOnNote(p.core[P_LFO2_ENV_KBS], p.core[P_LFO2_SYNC] != 0);
        }
    }

    void setStackColor(const AnalogUnison &settings, int card, int index, int count) noexcept
    {
        const bool analog = settings.model && count >= 4;
        const double depth = analog ? settings.vintage : 0.0;
        const auto id = static_cast<uint32_t>(card);
        cutoffTrim_ = 0.25 * depth * AnalogUnison::trim(id, 2);
        targetGainTrim_ = 1.0 + 0.046 * depth * AnalogUnison::trim(id, 3);
        if (panSteps_ > 0)
            body_.slew = 125.0 * invSr_;
        else
            gainTrim_ = targetGainTrim_;
        body_.configure(index, count, analog ? settings.body : 0.0);
        ctrlCountdown_ = 0;
    }

    void updateStackParams(double detuneCents, double pan, double gainScale, bool smooth) noexcept
    {
        stackDetuneCents_ = detuneCents;
        stackGain_ = gainScale;
        ctrlCountdown_ = 0;
        if (smooth) {
            targetPan_ = pan;
            panSteps_ = std::max(1, static_cast<int>(0.005 * sr_));
        } else {
            stackPan_ = pan;
            gainTrim_ = targetGainTrim_;
            panSteps_ = 0;
            filtSmoothInit_ = false;
        }
    }

    void releaseNote(bool sustainPedalDown) noexcept
    {
        gateHeld_ = false;
        if (sustainPedalDown) {
            sustainHeld_ = true;
            return;
        }
        sustainHeld_ = false;
        ampEnv_.release();
        filtEnv_.release();
        modEnv_.release();
    }

    void releaseSustain() noexcept
    {
        if (!sustainHeld_)
            return;
        sustainHeld_ = false;
        if (!gateHeld_) {
            ampEnv_.release();
            filtEnv_.release();
            modEnv_.release();
        }
    }

    bool isActive() const noexcept { return active_; }
    bool isGateHeld() const noexcept { return gateHeld_; }
    bool isSustainHeld() const noexcept { return sustainHeld_; }
    int logicalId() const noexcept { return logicalId_; }
    int baseKey() const noexcept { return baseKey_; }
    int soundingNote() const noexcept { return soundingNote_; }
    double currentPitch() const noexcept { return currentPitch_; }
    double ampLevel() const noexcept { return ampEnv_.level(); }
    uint64_t age() const noexcept { return age_; }
    int mpeChannel() const noexcept { return mpeChannel_; }
    void setMpeChannel(int ch) noexcept { mpeChannel_ = ch; }
    void setNoteTuningOffsetSemi(double offsetSemi) noexcept { voiceNoteOffsetSemi_ = offsetSemi; ctrlCountdown_ = 0; }
    void setPolyAftertouch(double val01) noexcept { polyAftertouch01_ = std::clamp(val01, 0.0, 1.0); ctrlCountdown_ = 0; }
    void setMpePitchBendSemi(double semi) noexcept { mpePitchBendSemi_ = semi; ctrlCountdown_ = 0; }
    void setMpeSlide(double val01) noexcept { mpeSlide01_ = std::clamp(val01, 0.0, 1.0); ctrlCountdown_ = 0; }
    void setMpePressure(double val01) noexcept { mpePressure01_ = std::clamp(val01, 0.0, 1.0); ctrlCountdown_ = 0; }

    // Process a cache-hot chunk of samples into sumL/sumR with fixed 16-sample control-rate caching.
    void processChunk(const Program &p, const VoiceRenderContext &ctx,
                      const double *monoLfo1Buf, const double *monoLfo2Buf,
                      const double *vibBuf, double startPpq,
                      double *sumL, double *sumR, int numSamples) noexcept
    {
        if (!active_ || numSamples <= 0)
            return;

        const bool lfo1Mono = (p.core[P_LFO1_MONO] != 0);
        const bool lfo2Mono = (p.core[P_LFO2_MONO] != 0);
        const bool lfo1Sync = (p.core[P_LFO1_SYNC] != 0);
        const bool lfo2Sync = (p.core[P_LFO2_SYNC] != 0);
        const int lfo1Wave = p.core[P_LFO1_WAVE];
        const int lfo2Wave = p.core[P_LFO2_WAVE];
        const int lfo1EnvKbs = p.core[P_LFO1_ENV_KBS];
        const int lfo2EnvKbs = p.core[P_LFO2_ENV_KBS];
        const int lfo1SyncDiv = p.core[P_LFO1_SYNC_DIV];
        const int lfo2SyncDiv = p.core[P_LFO2_SYNC_DIV];
        const int lfo1Dest = p.core[P_LFO1_DEST];
        const int lfo2Dest = p.core[P_LFO2_DEST];
        const bool lfo1Inv = (p.core[P_LFO1_INV] != 0);
        const bool lfo2Inv = (p.core[P_LFO2_INV] != 0);
        const bool lfo1Env = (!lfo1Sync && lfo1EnvKbs == 1);
        const bool lfo2Env = (!lfo2Sync && lfo2EnvKbs == 1);

        const int menvDest = p.core[P_MENV_DEST];
        const bool menvAr = (p.core[P_MENV_MODE] != 0);
        const bool menvInv = (p.core[P_MENV_INV] != 0);
        const bool muteLfo1 = (ctx.muteMask & MUTE_LFO1) != 0;
        const bool muteLfo2 = (ctx.muteMask & MUTE_LFO2) != 0;
        const bool muteMenv = (ctx.muteMask & MUTE_MENV) != 0;
        const bool fEnvInv = (p.core[P_FENV_INV] != 0);
        const bool f2EnvOn = (p.core[P_FILT_MODE] != 0 && p.core[P_FILT2_ENV] != 0);
        const bool kbtOn = (p.core[P_FILT1_KBT] != 0);
        const double octaveShiftSemi = static_cast<double>((p.core[P_OCTAVE_SHIFT] - 2) * 12);

        int idx = 0;
        while (idx < numSamples) {
            if (ctrlCountdown_ <= 0) {
                refreshControlCache(p, ctx);
                ctrlCountdown_ = CTRL_INTERVAL;
            }
            const int step = std::min(numSamples - idx, ctrlCountdown_);
            ctrlCountdown_ -= step;

            const double maxLfo1Amt = (menvDest == 11 && !muteMenv && menvAmtCached_ > 0.0)
                ? (lfo1AmtCached_ + menvAmtCached_)
                : lfo1AmtCached_;
            const bool hasAudioRatePitchMod = (lfo1Dest <= 2 && maxLfo1Amt > 0.0)
                                           || (lfo2Dest <= 2 && lfo2AmtCached_ > 0.0)
                                           || (menvDest <= 2 && menvAmtCached_ > 0.0);
            const bool hasAudioRateFiltMod = (lfo1Dest >= 3 && lfo1Dest <= 5 && maxLfo1Amt > 0.0)
                                          || (lfo2Dest >= 3 && lfo2Dest <= 5 && lfo2AmtCached_ > 0.0)
                                          || (menvDest >= 3 && menvDest <= 5 && menvAmtCached_ > 0.0)
                                          || (fEnvAmtCached_ > 0.0);

            // Static base OscModInputs & FilterInputs for this <=16-sample sub-block
            OscModInputs oi = cachedOscIn_;
            const auto modulatesMix = [](int dest, double amount) {
                return amount > 0.0 && (dest == 9 || dest == 10);
            };
            const bool filterBody = (body_.amount > 0.0 || std::abs(body_.gain) >= 1e-6)
                                 && body_.tune(oi, hasAudioRatePitchMod || modulatesMix(lfo1Dest, maxLfo1Amt)
                                              || modulatesMix(menvDest, menvAmtCached_)
                                              || (lfo2Dest == 9 && lfo2AmtCached_ > 0.0), invSr_);
            FilterInputs fi = cachedFiltIn_;

            bool hasVib = false;
            for (int k = 0; k < step; ++k) {
                if (std::abs(vibBuf[idx + k]) > 1e-9) {
                    hasVib = true;
                    break;
                }
            }
            const bool gliding = std::abs(currentPitch_ - targetPitch_) > 1e-6;
            const bool filtSlewing = (std::abs(filt1Smooth_ - targetF1Param_) > 1e-4)
                                  || (std::abs(filt2Smooth_ - targetF2Param_) > 1e-4);
            const bool needPitchUpdate = gliding || hasAudioRatePitchMod || hasVib;
            const bool needFiltUpdate = hasAudioRateFiltMod || filtSlewing || (gliding && kbtOn);

            double curBaseF1Hz = cachedBaseF1Hz_;
            double curBaseF2Hz = cachedBaseF2Hz_;
            double lastEffF1 = -1.0;
            double lastEffF2 = -1.0;
            const bool needLfo1Wave = !lfo1Mono && (maxLfo1Amt > 0.0 || lfo1Dest == 11);
            const bool needLfo2Wave = !lfo2Mono && (lfo2AmtCached_ > 0.0);
            // A modulation that returns to 0 writes the base value once more.
            bool shape1Dirty = false, shape2Dirty = false, filt2Dirty = false, resDirty = false;
            bool oscModDirty = false, oscMixDirty = false;

            for (int k = 0; k < step; ++k) {
                const int sIdx = idx + k;

                // 1. Constant-rate glide
                if (gliding && std::abs(currentPitch_ - targetPitch_) > 1e-6) {
                    const double diff = targetPitch_ - currentPitch_;
                    if (std::abs(diff) <= ctx.glideSemiPerSample)
                        currentPitch_ = targetPitch_;
                    if (std::abs(diff) > ctx.glideSemiPerSample)
                        currentPitch_ += (diff > 0.0 ? ctx.glideSemiPerSample : -ctx.glideSemiPerSample);
                }

                // 2. Fast zero-transcendental Envelope steps
                const double ampEnvVal = ampEnv_.stepAdsrFast(ampCoeffs_);
                if (ampEnv_.isIdle()) {
                    active_ = false;
                    return;
                }
                const double filtEnvVal = filtEnv_.stepAdsrFast(filtCoeffs_);
                const double modEnvRaw = modEnv_.stepModEnvFast(modCoeffs_, gateHeld_ || sustainHeld_);

                // 3. Fast audio-rate LFO steps (advance phase only when depth is 0 to skip trig)
                const double ppq = startPpq + static_cast<double>(sIdx) * ctx.beatsPerSample;
                const double lfo1Bip = lfo1Mono
                    ? monoLfo1Buf[sIdx]
                    : (needLfo1Wave
                           ? lfo1_.stepFast(lfo1Dt_, lfo1Wave, lfo1EnvKbs, lfo1Sync, lfo1SyncDiv, ppq, ctx.hostPlaying)
                           : lfo1_.advancePhaseOnly(lfo1Dt_, lfo1EnvKbs, lfo1Sync, lfo1SyncDiv, ppq, ctx.hostPlaying));
                const double lfo2Bip = lfo2Mono
                    ? monoLfo2Buf[sIdx]
                    : (needLfo2Wave
                           ? lfo2_.stepFast(lfo2Dt_, lfo2Wave, lfo2EnvKbs, lfo2Sync, lfo2SyncDiv, ppq, ctx.hostPlaying)
                           : lfo2_.advancePhaseOnly(lfo2Dt_, lfo2EnvKbs, lfo2Sync, lfo2SyncDiv, ppq, ctx.hostPlaying));

                const double menvMod = (muteMenv || menvAmtCached_ <= 0.0)
                    ? 0.0
                    : evalModEnvDestinationModFast(modEnvRaw, menvDest, menvAr, menvInv, menvAmtCached_, menvPitchSemiCached_);

                double lfo1Amt = muteLfo1 ? 0.0 : lfo1AmtCached_;
                if (menvDest == 11 && !muteLfo1)
                    lfo1Amt = std::clamp(lfo1Amt + menvMod, 0.0, 127.0);
                const double lfo2Amt = muteLfo2 ? 0.0 : lfo2AmtCached_;

                double lfo1PitchSemi = lfo1PitchSemiCached_;
                if (lfo1Dest <= 2 && lfo1Amt != lfo1AmtCached_)
                    lfo1PitchSemi = tables::pitchModSemitones(lfo1Amt);

                const double lfo1Mod = (lfo1Amt > 0.0 || (lfo1Dest == 11))
                    ? evalLfoDestinationModFast(lfo1Bip, lfo1Dest, true, lfo1Env, lfo1Inv, lfo1Amt, lfo1PitchSemi)
                    : 0.0;
                const double lfo2Mod = (lfo2Amt > 0.0)
                    ? evalLfoDestinationModFast(lfo2Bip, lfo2Dest, false, lfo2Env, lfo2Inv, lfo2Amt, lfo2PitchSemiCached_)
                    : 0.0;

                double osc1PitchSemi = 0.0;
                double osc2PitchSemi = 0.0;
                double filt1Mod = 0.0;
                double filt2Mod = 0.0;
                double shape1Mod = 0.0;
                double shape2Mod = 0.0;
                double oscModOffset = 0.0;
                double oscMixOffset = 0.0;
                double resOffset = 0.0;
                double preAmpGain = 1.0;
                double lfoPan = 0.0;

                if (lfo1Mod != 0.0 || lfo2Mod != 0.0 || menvMod != 0.0 || (lfo1Dest == 11 && !muteLfo1)) {
                    auto routeCommon = [&](int dest, double val) noexcept {
                        if (val == 0.0)
                            return;
                        if (dest == 0 || dest == 2) osc1PitchSemi += val;
                        if (dest == 1 || dest == 2) osc2PitchSemi += val;
                        if (dest == 3 || dest == 5) filt1Mod += val;
                        if (dest == 4 || dest == 5) filt2Mod += val;
                        if (dest == 6 || dest == 8) shape1Mod += val;
                        if (dest == 7 || dest == 8) shape2Mod += val;
                        if (dest == 9) oscModOffset += val;
                    };

                    routeCommon(lfo1Dest, lfo1Mod);
                    if (lfo1Dest == 10) oscMixOffset += lfo1Mod;
                    if (lfo1Dest == 11) preAmpGain = lfo1Mod;

                    routeCommon(lfo2Dest, lfo2Mod);
                    if (lfo2Dest == 10) resOffset += lfo2Mod;
                    if (lfo2Dest == 11) lfoPan = lfo2Mod;

                    routeCommon(menvDest, menvMod);
                    if (menvDest == 10) oscMixOffset += menvMod;
                }

                const double commonNote = currentPitch_ + voiceNoteOffsetSemi_ + octaveShiftSemi
                                        + ctx.pitchBendSemi + mpePitchBendSemi_ + vibBuf[sIdx] + ctx.masterTuneSemi
                                        + ((stackDetuneCents_ + cachedDriftCents_) * 0.01);
                if (needPitchUpdate || osc1PitchSemi != 0.0 || osc2PitchSemi != 0.0) {
                    if (osc1PitchSemi == osc2PitchSemi) {
                        const double sharedHz = (!gliding && !hasVib && osc1PitchSemi == 0.0)
                            ? cachedBaseHz_
                            : tables::midiNoteToHz(commonNote + osc1PitchSemi);
                        oi.osc1FreqHz = sharedHz;
                        oi.osc2BaseFreqHz = sharedHz;
                        oi.osc2PitchModRatio = 1.0;
                    } else {
                        const double baseHz = (!gliding && !hasVib) ? cachedBaseHz_ : tables::midiNoteToHz(commonNote);
                        oi.osc1FreqHz = (osc1PitchSemi == 0.0) ? baseHz : tables::midiNoteToHz(commonNote + osc1PitchSemi);
                        oi.osc2BaseFreqHz = baseHz;
                        oi.osc2PitchModRatio = (osc2PitchSemi == 0.0) ? 1.0 : tables::fastExp2(osc2PitchSemi / 12.0);
                    }
                    oi.voiceNote = commonNote;
                }

                if (shape1Mod != 0.0 || shape1Dirty) {
                    shape1Dirty = (shape1Mod != 0.0);
                    const double effS1 = std::clamp(morphCached_.slotVal[MS_OSC1_SHAPE] + shape1Mod, 0.0, 127.0);
                    if (ctx.s1Target == P_OSC1_SHAPE) oi.osc1Shape = effS1;
                    if (ctx.s1Target == P_OSC1_SYNC_TUNE) oi.osc1SyncTune = effS1;
                    if (ctx.s1Target == P_OSC1_NOISE_SEED) oi.osc1NoiseSeed = effS1;
                    if (ctx.s1Target == P_OSC1_FM_AMT) oi.osc1FmAmt = effS1;
                }
                if (shape2Mod != 0.0 || shape2Dirty) {
                    shape2Dirty = (shape2Mod != 0.0);
                    const double effS2 = std::clamp(morphCached_.slotVal[MS_OSC2_SHAPE] + shape2Mod, 0.0, 127.0);
                    if (ctx.s2Target == P_OSC2_SHAPE) oi.osc2Shape = effS2;
                    if (ctx.s2Target == P_OSC2_SYNC_TUNE) oi.osc2SyncTune = effS2;
                    if (ctx.s2Target == P_OSC2_NOISE_SEED) oi.osc2NoiseSeed = effS2;
                    if (ctx.s2Target == P_OSC2_FM_AMT) oi.osc2FmAmt = effS2;
                }
                if (oscModOffset != 0.0 || oscModDirty) {
                    oscModDirty = (oscModOffset != 0.0);
                    oi.oscModAmt = std::clamp(morphCached_.slotVal[MS_OSCMOD] + oscModOffset, 0.0, 127.0);
                }
                if (oscMixOffset != 0.0 || oscMixDirty) {
                    oscMixDirty = (oscMixOffset != 0.0);
                    oi.oscMix = std::clamp(morphCached_.slotVal[MS_OSCMIX] + oscMixOffset, 0.0, 127.0);
                }

                if (needFiltUpdate || filt1Mod != 0.0 || filt2Mod != 0.0) {
                    if (filtSlewing) {
                        filt1Smooth_ += (targetF1Param_ - filt1Smooth_) * filtCutCoeff_;
                        filt2Smooth_ += (targetF2Param_ - filt2Smooth_) * filtCutCoeff_;
                        if (std::abs(targetF1Param_ - filt1Smooth_) <= 1e-4)
                            filt1Smooth_ = targetF1Param_;
                        if (std::abs(targetF2Param_ - filt2Smooth_) <= 1e-4)
                            filt2Smooth_ = targetF2Param_;
                        const double kbtOff = kbtOn ? (commonNote - 36.0) : 0.0;
                        cachedBaseF1Hz_ = tables::filterCutoffHz(std::clamp(filt1Smooth_ + kbtOff, 0.0, 127.0));
                        cachedBaseF2Hz_ = tables::filterCutoffHz(std::clamp(filt2Smooth_, 0.0, 127.0));
                        curBaseF1Hz = cachedBaseF1Hz_;
                        curBaseF2Hz = cachedBaseF2Hz_;
                        lastEffF1 = -1.0;
                        lastEffF2 = -1.0;
                    }
                    const double fEnvContrib = fEnvInv ? (fEnvAmtCached_ * (1.0 - filtEnvVal)) : (fEnvAmtCached_ * filtEnvVal);
                    const double kbtOffset = kbtOn ? (commonNote - 36.0) : 0.0;
                    const double effF1 = std::clamp(filt1Smooth_ + kbtOffset + fEnvContrib + filt1Mod, 0.0, 127.0);
                    if (effF1 != lastEffF1) {
                        lastEffF1 = effF1;
                        curBaseF1Hz = tables::filterCutoffHz(effF1);
                    }
                    if (f2EnvOn || filt2Mod != 0.0 || filt2Dirty || filtSlewing) {
                        filt2Dirty = (filt2Mod != 0.0);
                        const double effF2 = std::clamp(filt2Smooth_ + (f2EnvOn ? fEnvContrib : 0.0) + filt2Mod, 0.0, 127.0);
                        fi.freq2Param = std::clamp(effF2, 0.0, 127.0);
                        if (effF2 != lastEffF2) {
                            lastEffF2 = effF2;
                            curBaseF2Hz = tables::filterCutoffHz(effF2);
                        }
                    }
                }
                if (resOffset != 0.0 || resDirty) {
                    resDirty = (resOffset != 0.0);
                    fi.res01 = std::clamp(morphCached_.slotVal[MS_FILT_RES] + resOffset, 0.0, 127.0) / 127.0;
                }

                // 4. Audio Core (1x or HQ 2x oversampling)
                double voiceAudio = 0.0;
                if (ctx.highQuality2x) {
                    for (int sub = 0; sub < 2; ++sub) {
                        const OscSampleOut os = osc2x_.process(oi);
                        fi.freq1Hz = curBaseF1Hz + os.filterFmSignal;
                        fi.freq2Hz = curBaseF2Hz + os.filterFmSignal;
                        const double subSig = filt2x_.process(os.toFilter, fi) + os.bypassFilter;
                        pushHalfband(subSig);
                    }
                    voiceAudio = evalHalfband();
                }
                if (!ctx.highQuality2x) {
                    const OscSampleOut os = osc1x_.process(oi);
                    fi.freq1Hz = curBaseF1Hz + os.filterFmSignal;
                    fi.freq2Hz = curBaseF2Hz + os.filterFmSignal;
                    voiceAudio = filt1x_.process(os.toFilter, fi) + os.bypassFilter;
                }

                // 5. VCA + DC Block + Stereo Pan
                if (filterBody)
                    voiceAudio = body_.process(voiceAudio);
                if (panSteps_ > 0) {
                    const double stepSize = 1.0 / panSteps_--;
                    stackPan_ += stepSize * (targetPan_ - stackPan_);
                    gainTrim_ += stepSize * (targetGainTrim_ - gainTrim_);
                    const double angle = (stackPan_ + 1.0) * (tables::PI * 0.25);
                    cachedPanL_ = tables::fastCos(angle);
                    cachedPanR_ = tables::fastSin(angle);
                }
                const double rawOut = voiceAudio * preAmpGain * ampEnvVal * cachedOutGain_ * gainTrim_;
                const double dcClean = rawOut - dcPrevX_ + dcCoeff_ * dcPrevY_;
                dcPrevX_ = rawOut;
                dcPrevY_ = std::abs(dcClean) < 1e-30 ? 0.0 : dcClean;

                if (lfoPan == 0.0) {
                    sumL[sIdx] += dcClean * cachedPanL_;
                    sumR[sIdx] += dcClean * cachedPanR_;
                    continue;
                }
                const double totalPan = std::clamp(stackPan_ + lfoPan, -1.0, 1.0);
                const double angle = (totalPan + 1.0) * (tables::PI * 0.25);
                sumL[sIdx] += dcClean * tables::fastCos(angle);
                sumR[sIdx] += dcClean * tables::fastSin(angle);
            }
            idx += step;
        }
    }

private:
    static constexpr int HB_TAPS = 15;
    static constexpr double HB_COEFFS[HB_TAPS] = {
        -0.004804, 0.0, 0.025210, 0.0, -0.078556, 0.0, 0.308150,
         0.500000,
         0.308150, 0.0, -0.078556, 0.0, 0.025210, 0.0, -0.004804
    };

    void refreshControlCache(const Program &p, const VoiceRenderContext &ctx) noexcept
    {
        // Evaluate all 26 Morph slots using pre-resolved target indices
        const double kbdSrc = tables::keyboardMorphSource(soundingNote_);
        const bool lfo1Sync = (p.core[P_LFO1_SYNC] != 0);
        const bool lfo2Sync = (p.core[P_LFO2_SYNC] != 0);
        const double effWheel = std::max(ctx.wheel, mpeSlide01_);
        const double effAt = std::max({ctx.atouch, mpePressure01_, polyAftertouch01_});

        for (int s = 0; s < N_MORPH_SLOTS; ++s) {
            const int activeParam = ctx.morphTarget[s];
            const double base = (activeParam >= 0 && activeParam < N_CORE_PARAMS)
                ? static_cast<double>(p.core[static_cast<size_t>(activeParam)])
                : 0.0;
            const bool skip = ((ctx.activeMorphMask & (1u << s)) == 0u)
                           || (s == MS_LFO1_RATE && lfo1Sync)
                           || (s == MS_LFO2_RATE && lfo2Sync);
            if (skip) {
                morphCached_.slotVal[static_cast<size_t>(s)] = base;
                continue;
            }
            const double delta = effWheel * static_cast<double>(p.morph[MORPH_WHEEL][static_cast<size_t>(s)])
                               + effAt * static_cast<double>(p.morph[MORPH_ATOUCH][static_cast<size_t>(s)])
                               + velocity01_ * static_cast<double>(p.morph[MORPH_VELOCITY][static_cast<size_t>(s)])
                               + kbdSrc * static_cast<double>(p.morph[MORPH_KEYBOARD][static_cast<size_t>(s)]);
            morphCached_.slotVal[static_cast<size_t>(s)] = std::clamp(base + delta, 0.0, 127.0);
        }

        const double aAtk = morphCached_.slotVal[MS_AENV_ATK];
        const double aDec = morphCached_.slotVal[MS_AENV_DEC];
        const double aSus = morphCached_.slotVal[MS_AENV_SUS];
        const double aRel = morphCached_.slotVal[MS_AENV_REL];
        const bool aExp = (p.core[P_AENV_EXP_ATK] != 0);
        if (!envCacheValid_ || aAtk != cAmpAtk_ || aDec != cAmpDec_ || aSus != cAmpSus_ || aRel != cAmpRel_ || aExp != cAmpExp_) {
            cAmpAtk_ = aAtk; cAmpDec_ = aDec; cAmpSus_ = aSus; cAmpRel_ = aRel; cAmpExp_ = aExp;
            ampCoeffs_ = ampEnv_.computeAdsrCoeffs(aAtk, aDec, aSus, aRel, aExp);
        }

        const double fAtk = morphCached_.slotVal[MS_FENV_ATK];
        const double fDec = morphCached_.slotVal[MS_FENV_DEC];
        const double fSus = morphCached_.slotVal[MS_FENV_SUS];
        const double fRel = morphCached_.slotVal[MS_FENV_REL];
        const bool fExp = (p.core[P_FENV_EXP_ATK] != 0);
        // Filter Env Sustain modulates cutoff linearly in semitones, whereas Amp Env Sustain uses concave gain.
        if (!envCacheValid_ || fAtk != cFiltAtk_ || fDec != cFiltDec_ || fSus != cFiltSus_ || fRel != cFiltRel_ || fExp != cFiltExp_) {
            cFiltAtk_ = fAtk; cFiltDec_ = fDec; cFiltSus_ = fSus; cFiltRel_ = fRel; cFiltExp_ = fExp;
            filtCoeffs_ = filtEnv_.computeAdsrCoeffs(fAtk, fDec, fSus, fRel, fExp, true);
        }

        const double mAtk = morphCached_.slotVal[MS_MENV_ATK];
        const double mDr = morphCached_.slotVal[MS_MENV_DEC_REL];
        const bool mExp = (p.core[P_MENV_EXP_ATK] != 0);
        const bool mAr = (p.core[P_MENV_MODE] != 0);
        const bool mRep = (p.core[P_MENV_REPEAT] != 0);
        if (!envCacheValid_ || mAtk != cModAtk_ || mDr != cModDr_ || mExp != cModExp_ || mAr != cModAr_ || mRep != cModRep_) {
            cModAtk_ = mAtk; cModDr_ = mDr; cModExp_ = mExp; cModAr_ = mAr; cModRep_ = mRep;
            modCoeffs_ = modEnv_.computeModEnvCoeffs(mAtk, mDr, mExp, mAr, mRep);
        }
        envCacheValid_ = true;

        lfo1Dt_ = lfo1_.computeDt(morphCached_.slotVal[MS_LFO1_RATE], lfo1Sync, p.core[P_LFO1_SYNC_DIV], ctx.bpm);
        lfo2Dt_ = lfo2_.computeDt(morphCached_.slotVal[MS_LFO2_RATE], lfo2Sync, p.core[P_LFO2_SYNC_DIV], ctx.bpm);
        lfo1AmtCached_ = morphCached_.slotVal[MS_LFO1_AMT];
        lfo2AmtCached_ = morphCached_.slotVal[MS_LFO2_AMT];
        menvAmtCached_ = morphCached_.slotVal[MS_MENV_AMT];
        double velEnvScale = 1.0;
        if (p.core[P_FENV_VEL] != 0)
            velEnvScale = velocity01_;
        fEnvAmtCached_ = morphCached_.slotVal[MS_FENV_AMT] * velEnvScale;

        if (p.core[P_LFO1_DEST] <= 2 && lfo1AmtCached_ != cachedLfo1PitchAmt_) {
            cachedLfo1PitchAmt_ = lfo1AmtCached_;
            lfo1PitchSemiCached_ = tables::pitchModSemitones(lfo1AmtCached_);
        }
        if (p.core[P_LFO2_DEST] <= 2 && lfo2AmtCached_ != cachedLfo2PitchAmt_) {
            cachedLfo2PitchAmt_ = lfo2AmtCached_;
            lfo2PitchSemiCached_ = tables::pitchModSemitones(lfo2AmtCached_);
        }
        if (p.core[P_MENV_DEST] <= 2 && menvAmtCached_ != cachedMenvPitchAmt_) {
            cachedMenvPitchAmt_ = menvAmtCached_;
            menvPitchSemiCached_ = tables::pitchModSemitones(menvAmtCached_);
        }

        const double effDriftDepth = std::max(driftDepthCents_, ctx.vintageDriftCents);
        if (effDriftDepth > 0.0) {
            driftPhase_ += driftInc_;
            if (driftPhase_ >= 1.0)
                driftPhase_ -= tables::fastFloor(driftPhase_);
            cachedDriftCents_ = effDriftDepth * tables::fastSin(tables::TWO_PI * driftPhase_);
        }

        const double octaveShiftSemi = static_cast<double>((p.core[P_OCTAVE_SHIFT] - 2) * 12);
        const double commonNote = currentPitch_ + voiceNoteOffsetSemi_ + octaveShiftSemi
                                + ctx.pitchBendSemi + mpePitchBendSemi_
                                + ctx.masterTuneSemi + ((stackDetuneCents_ + cachedDriftCents_) * 0.01);
        const double baseHz = tables::midiNoteToHz(commonNote);
        cachedBaseHz_ = baseHz;

        OscModInputs oi;
        oi.osc1FreqHz = baseHz;
        oi.osc2BaseFreqHz = baseHz;
        oi.osc2PitchModRatio = 1.0;
        oi.voiceNote = commonNote;
        oi.osc1Wave = p.core[P_OSC1_WAVE];
        oi.osc1Sync = p.core[P_OSC1_SYNC];
        oi.osc2Wave = p.core[P_OSC2_WAVE];
        oi.osc2Sync = p.core[P_OSC2_SYNC];
        oi.osc2KbtOff = p.core[P_OSC2_KBT_OFF];
        oi.osc2Partial = p.core[P_OSC2_PARTIAL];
        oi.osc1Shape = static_cast<double>(p.core[P_OSC1_SHAPE]);
        oi.osc1SyncTune = static_cast<double>(p.core[P_OSC1_SYNC_TUNE]);
        oi.osc1NoiseSeed = static_cast<double>(p.core[P_OSC1_NOISE_SEED]);
        oi.osc1FmAmt = static_cast<double>(p.core[P_OSC1_FM_AMT]);
        if (ctx.s1Target == P_OSC1_SHAPE) oi.osc1Shape = morphCached_.slotVal[MS_OSC1_SHAPE];
        if (ctx.s1Target == P_OSC1_SYNC_TUNE) oi.osc1SyncTune = morphCached_.slotVal[MS_OSC1_SHAPE];
        if (ctx.s1Target == P_OSC1_NOISE_SEED) oi.osc1NoiseSeed = morphCached_.slotVal[MS_OSC1_SHAPE];
        if (ctx.s1Target == P_OSC1_FM_AMT) oi.osc1FmAmt = morphCached_.slotVal[MS_OSC1_SHAPE];

        oi.osc2Shape = static_cast<double>(p.core[P_OSC2_SHAPE]);
        oi.osc2SyncTune = static_cast<double>(p.core[P_OSC2_SYNC_TUNE]);
        oi.osc2NoiseSeed = static_cast<double>(p.core[P_OSC2_NOISE_SEED]);
        oi.osc2FmAmt = static_cast<double>(p.core[P_OSC2_FM_AMT]);
        if (ctx.s2Target == P_OSC2_SHAPE) oi.osc2Shape = morphCached_.slotVal[MS_OSC2_SHAPE];
        if (ctx.s2Target == P_OSC2_SYNC_TUNE) oi.osc2SyncTune = morphCached_.slotVal[MS_OSC2_SHAPE];
        if (ctx.s2Target == P_OSC2_NOISE_SEED) oi.osc2NoiseSeed = morphCached_.slotVal[MS_OSC2_SHAPE];
        if (ctx.s2Target == P_OSC2_FM_AMT) oi.osc2FmAmt = morphCached_.slotVal[MS_OSC2_SHAPE];

        oi.osc2Coarse = static_cast<double>(p.core[P_OSC2_COARSE]);
        oi.osc2CarrierPitch = static_cast<double>(p.core[P_OSC2_CARRIER_PITCH]);
        oi.osc2NoiseFreq = static_cast<double>(p.core[P_OSC2_NOISE_FREQ]);
        if (ctx.c2Target == P_OSC2_COARSE) oi.osc2Coarse = morphCached_.slotVal[MS_OSC2_COARSE];
        if (ctx.c2Target == P_OSC2_CARRIER_PITCH) oi.osc2CarrierPitch = morphCached_.slotVal[MS_OSC2_COARSE];
        if (ctx.c2Target == P_OSC2_NOISE_FREQ) oi.osc2NoiseFreq = morphCached_.slotVal[MS_OSC2_COARSE];

        oi.osc2Fine = static_cast<double>(p.core[P_OSC2_FINE]);
        oi.osc2ModPitch = static_cast<double>(p.core[P_OSC2_MOD_PITCH]);
        oi.osc2NoiseType = static_cast<double>(p.core[P_OSC2_NOISE_TYPE]);
        if (ctx.f2Target == P_OSC2_FINE) oi.osc2Fine = morphCached_.slotVal[MS_OSC2_FINE];
        if (ctx.f2Target == P_OSC2_MOD_PITCH) oi.osc2ModPitch = morphCached_.slotVal[MS_OSC2_FINE];
        if (ctx.f2Target == P_OSC2_NOISE_TYPE) oi.osc2NoiseType = morphCached_.slotVal[MS_OSC2_FINE];

        oi.oscModType = p.core[P_OSCMOD_TYPE];
        oi.oscModAmt = morphCached_.slotVal[MS_OSCMOD];
        oi.oscMix = morphCached_.slotVal[MS_OSCMIX];
        oi.oscMixNoise = p.core[P_OSCMIX_NOISE];
        oi.filtBypass = p.core[P_FILT_BYPASS];
        oi.muteOsc1 = (ctx.muteMask & MUTE_OSC1) != 0;
        oi.muteOsc2 = (ctx.muteMask & MUTE_OSC2) != 0;
        oi.muteOscMod = (ctx.muteMask & MUTE_OSCMOD) != 0;
        cachedOscIn_ = oi;

        const double kbtOffset = (p.core[P_FILT1_KBT] != 0) ? (commonNote - 36.0) : 0.0;
        targetF1Param_ = std::clamp(morphCached_.slotVal[MS_FILT_FREQ1] + cutoffTrim_, 0.0, 127.0);
        targetF2Param_ = ctx.isDistLp ? static_cast<double>(p.core[P_FILT_FREQ2]) : morphCached_.slotVal[MS_FILT_FREQ2];
        baseF2ParamCached_ = targetF2Param_;
        if (!filtSmoothInit_) {
            filt1Smooth_ = targetF1Param_;
            filt2Smooth_ = targetF2Param_;
            filtSmoothInit_ = true;
        }
        const double effF1 = std::clamp(filt1Smooth_ + kbtOffset, 0.0, 127.0);
        cachedBaseF1Hz_ = tables::filterCutoffHz(effF1);
        cachedBaseF2Hz_ = tables::filterCutoffHz(std::clamp(filt2Smooth_, 0.0, 127.0));

        cachedFiltIn_.filtMode = p.core[P_FILT_MODE];
        cachedFiltIn_.filt1Type = p.core[P_FILT1_TYPE];
        cachedFiltIn_.filt1Slope = p.core[P_FILT1_SLOPE];
        cachedFiltIn_.filt2Type = p.core[P_FILT2_TYPE];
        cachedFiltIn_.freq1Hz = cachedBaseF1Hz_;
        cachedFiltIn_.freq2Hz = cachedBaseF2Hz_;
        cachedFiltIn_.freq2Param = baseF2ParamCached_;
        cachedFiltIn_.res01 = morphCached_.slotVal[MS_FILT_RES] / 127.0;
        cachedFiltIn_.dist01 = (ctx.isDistLp ? morphCached_.slotVal[MS_FILT_FREQ2] : static_cast<double>(p.core[P_FILT_DIST])) / 127.0;
        cachedFiltIn_.muteFilter = (ctx.muteMask & MUTE_FILTER) != 0;

        cachedOutGain_ = tables::outputLevelGain(morphCached_.slotVal[MS_OUTPUT_LVL]) * stackGain_ * 0.22;
        if (stackPan_ != cachedPanVal_) {
            cachedPanVal_ = stackPan_;
            const double panAng = (std::clamp(stackPan_, -1.0, 1.0) + 1.0) * (tables::PI * 0.25);
            cachedPanL_ = std::cos(panAng);
            cachedPanR_ = std::sin(panAng);
        }
    }

    void pushHalfband(double s) noexcept
    {
        osHist_[static_cast<size_t>(osHistIdx_)] = s;
        osHistIdx_ = (osHistIdx_ + 1) & 15;
    }

    double evalHalfband() const noexcept
    {
        const unsigned i = static_cast<unsigned>(osHistIdx_);
        return HB_COEFFS[0] * (osHist_[(i - 15U) & 15U] + osHist_[(i - 1U) & 15U])
             + HB_COEFFS[2] * (osHist_[(i - 13U) & 15U] + osHist_[(i - 3U) & 15U])
             + HB_COEFFS[4] * (osHist_[(i - 11U) & 15U] + osHist_[(i - 5U) & 15U])
             + HB_COEFFS[6] * (osHist_[(i - 9U) & 15U] + osHist_[(i - 7U) & 15U])
             + 0.500000 * osHist_[(i - 8U) & 15U];
    }

    double sr_ = 44100.0;
    double invSr_ = 1.0 / 44100.0;
    double dcCoeff_ = 0.999;

    DualOscillator osc1x_;
    DualOscillator osc2x_;
    Nl3Filter filt1x_;
    Nl3Filter filt2x_;
    Envelope ampEnv_;
    Envelope filtEnv_;
    Envelope modEnv_;
    Nl3Lfo lfo1_;
    Nl3Lfo lfo2_;

    bool active_ = false;
    bool gateHeld_ = false;
    bool sustainHeld_ = false;
    int logicalId_ = -1;
    int baseKey_ = 60;
    int soundingNote_ = 60;
    double targetPitch_ = 60.0;
    double currentPitch_ = 60.0;
    double velocity01_ = 1.0;
    double stackDetuneCents_ = 0.0;
    double stackPan_ = 0.0, targetPan_ = 0.0;
    int panSteps_ = 0;
    double stackGain_ = 1.0;
    StackBody body_;
    double cutoffTrim_ = 0.0, gainTrim_ = 1.0, targetGainTrim_ = 1.0;
    double driftPhase_ = 0.0;
    double driftInc_ = 0.0;
    double driftDepthCents_ = 0.0;
    double cachedDriftCents_ = 0.0;
    double voiceNoteOffsetSemi_ = 0.0;
    int mpeChannel_ = 0;
    double mpePitchBendSemi_ = 0.0;
    double mpeSlide01_ = 0.0;
    double mpePressure01_ = 0.0;
    double polyAftertouch01_ = 0.0;
    uint64_t age_ = 0;

    int ctrlCountdown_ = 0;
    ResolvedMorphValues morphCached_;
    Envelope::AdsrCoeffs ampCoeffs_;
    Envelope::AdsrCoeffs filtCoeffs_;
    Envelope::ModEnvCoeffs modCoeffs_;
    OscModInputs cachedOscIn_;
    FilterInputs cachedFiltIn_;
    double lfo1Dt_ = 0.0;
    double lfo2Dt_ = 0.0;
    double lfo1AmtCached_ = 0.0;
    double lfo2AmtCached_ = 0.0;
    double menvAmtCached_ = 0.0;
    double fEnvAmtCached_ = 0.0;
    double baseF2ParamCached_ = 100.0;
    double targetF1Param_ = 127.0;
    double targetF2Param_ = 100.0;
    double filt1Smooth_ = 127.0;
    double filt2Smooth_ = 100.0;
    double filtCutCoeff_ = 0.0045;
    bool filtSmoothInit_ = false;
    double cachedBaseF1Hz_ = 20000.0;
    double cachedBaseF2Hz_ = 6000.0;
    double cachedOutGain_ = 0.22;
    double cachedPanL_ = 0.70710678;
    double cachedPanR_ = 0.70710678;
    double cachedPanVal_ = 999.0;
    double cachedBaseHz_ = 261.625565;
    double cachedLfo1PitchAmt_ = -1.0;
    double cachedLfo2PitchAmt_ = -1.0;
    double cachedMenvPitchAmt_ = -1.0;
    double lfo1PitchSemiCached_ = 0.0;
    double lfo2PitchSemiCached_ = 0.0;
    double menvPitchSemiCached_ = 0.0;
    bool envCacheValid_ = false;
    double cAmpAtk_ = -1.0, cAmpDec_ = -1.0, cAmpSus_ = -1.0, cAmpRel_ = -1.0;
    bool cAmpExp_ = false;
    double cFiltAtk_ = -1.0, cFiltDec_ = -1.0, cFiltSus_ = -1.0, cFiltRel_ = -1.0;
    bool cFiltExp_ = false;
    double cModAtk_ = -1.0, cModDr_ = -1.0;
    bool cModExp_ = false, cModAr_ = false, cModRep_ = false;

    double dcPrevX_ = 0.0;
    double dcPrevY_ = 0.0;
    std::array<double, 16> osHist_ = {};
    int osHistIdx_ = 0;
};

} // namespace nl3
