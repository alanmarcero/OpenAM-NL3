/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
#include "Nl3Engine.h"
#include <algorithm>
#include <cmath>

namespace nl3
{

namespace
{

inline double readDelayHermiteWeighted(const std::array<double, 8192> &bufL,
                                       const std::array<double, 8192> &bufR,
                                       int writePos, double delaySamples,
                                       double wL, double wR) noexcept
{
    // writePos in [0, 8191], delaySamples in [2.0, 8100.0] -> shifted >= 92.0 (always positive).
    const double shifted = static_cast<double>(writePos + 8192) - delaySamples;
    const int i0 = static_cast<int>(shifted);
    const double f = shifted - static_cast<double>(i0);
    const int base = i0 & 8191;
    if (base >= 1 && base <= 8189) {
        const double *pL = bufL.data() + (base - 1);
        const double *pR = bufR.data() + (base - 1);
        const double xm1 = wL * pL[0] + wR * pR[0];
        const double x0  = wL * pL[1] + wR * pR[1];
        const double x1  = wL * pL[2] + wR * pR[2];
        const double x2  = wL * pL[3] + wR * pR[3];
        const double c1 = 0.5 * (x1 - xm1);
        const double c2 = xm1 - 2.5 * x0 + 2.0 * x1 - 0.5 * x2;
        const double c3 = 0.5 * (x2 - xm1) + 1.5 * (x0 - x1);
        return ((c3 * f + c2) * f + c1) * f + x0;
    }
    const size_t im1 = static_cast<size_t>((i0 - 1) & 8191);
    const size_t idx0 = static_cast<size_t>(base);
    const size_t ip1 = static_cast<size_t>((i0 + 1) & 8191);
    const size_t ip2 = static_cast<size_t>((i0 + 2) & 8191);
    const double xm1 = wL * bufL[im1]  + wR * bufR[im1];
    const double x0  = wL * bufL[idx0] + wR * bufR[idx0];
    const double x1  = wL * bufL[ip1]  + wR * bufR[ip1];
    const double x2  = wL * bufL[ip2]  + wR * bufR[ip2];
    const double c1 = 0.5 * (x1 - xm1);
    const double c2 = xm1 - 2.5 * x0 + 2.0 * x1 - 0.5 * x2;
    const double c3 = 0.5 * (x2 - xm1) + 1.5 * (x0 - x1);
    return ((c3 * f + c2) * f + c1) * f + x0;
}

} // namespace

void Nl3Engine::Nl3EnsembleStage::prepare(double sampleRate) noexcept
{
    sr = std::max(8000.0, sampleRate);
    cachedDetune = -1;
    reset();
}

void Nl3Engine::Nl3EnsembleStage::reset() noexcept
{
    bufL.fill(0.0);
    bufR.fill(0.0);
    for (double &s : apState)
        s = 0.0;
    writePos = 0;
    phase[0] = 0.0;
    phase[1] = 0.27;
    phase[2] = 0.53;
    phase[3] = 0.81;
}

void Nl3Engine::Nl3EnsembleStage::processSample(double inL, double inR, int detune0127,
                                                double &outL, double &outR) noexcept
{
    bufL[static_cast<size_t>(writePos)] = inL;
    bufR[static_cast<size_t>(writePos)] = inR;

    // 5-virtual-voice NL3 Stereo Ensemble: dry anchor + 4 true-stereo allpass-diffused chorus taps.
    // Longer prime delays + allpass dispersion avoid short-delay comb metallic phasing while keeping stack stereo intact.
    // estimate: rates, base delays, and modulation depth curve for smooth chorus-like NL3 stereo ensemble.
    static constexpr double BASE_DELAY_MS[4] = {11.3, 17.9, 14.1, 22.7};
    static constexpr double LFO_RATES_HZ[4] = {0.29, 0.47, 0.37, 0.61};
    static constexpr double TAP_PAN[4] = {-1.0, -0.55, 0.55, 1.0};
    static constexpr double TAP_L_MIX[4] = {0.85, 0.75, 0.25, 0.15};
    static constexpr double AP_COEFF = 0.52;

    const int detClamped = std::clamp(detune0127, 0, 127);
    if (detClamped != cachedDetune) {
        cachedDetune = detClamped;
        const double x = detClamped / 127.0;
        const double rateScale = 0.65 + 1.45 * x;
        const double depthMs = 0.45 + 2.85 * (0.35 * x + 0.65 * x * x);
        const double width = 0.45 + 0.55 * std::pow(x, 0.65);
        const double msToSamples = sr * 0.001;
        const double invSr = 1.0 / sr;
        depthSamp = depthMs * msToSamples;
        for (int t = 0; t < 4; ++t) {
            phaseInc[t] = (LFO_RATES_HZ[t] * rateScale) * invSr;
            baseDelaySamp[t] = BASE_DELAY_MS[t] * msToSamples;
            const double ang = (TAP_PAN[t] * width + 1.0) * (tables::PI * 0.25);
            // Constant-RMS normalization (0.64^2 + 2 * 0.52^2 ~= 0.95 -> unity loudness match to dry)
            gainL[t] = 0.52 * std::cos(ang);
            gainR[t] = 0.52 * std::sin(ang);
        }
    }

    double sumL = inL * 0.64;
    double sumR = inR * 0.64;

    for (int t = 0; t < 4; ++t) {
        phase[t] += phaseInc[t];
        if (phase[t] >= 1.0)
            phase[t] -= 1.0;
        const double lfo = tables::fastSin(tables::TWO_PI * phase[t]);
        const double dSamp = std::clamp(baseDelaySamp[t] + depthSamp * lfo, 2.0, 8100.0);
        const double tap = readDelayHermiteWeighted(bufL, bufR, writePos, dSamp, TAP_L_MIX[t], 1.0 - TAP_L_MIX[t]);
        const double diffused = -AP_COEFF * tap + apState[t];
        const double nextAp = tap + AP_COEFF * diffused;
        apState[t] = (std::abs(nextAp) < 1e-24) ? 0.0 : nextAp;

        sumL += diffused * gainL[t];
        sumR += diffused * gainR[t];
    }

    writePos = (writePos + 1) & BUF_MASK;
    outL = sumL;
    outR = sumR;
}

Nl3Engine::Nl3Engine()
{
    prog_ = Program::soundInit();
    prepare(44100.0);
}

void Nl3Engine::prepare(double sampleRate) noexcept
{
    sr_ = std::max(8000.0, sampleRate);
    invSr_ = 1.0 / sr_;
    gainSmoothCoeff_ = 1.0 - std::exp(-1.0 / (0.005 * sr_));
    for (auto &v : pool_)
        v.prepare(sr_);
    arp_.prepare(sr_);
    nl3Ensemble_.prepare(sr_);
    monoLfo1_.prepare(sr_);
    monoLfo2_.prepare(sr_);
    reset();
}

void Nl3Engine::reset() noexcept
{
    for (auto &ln : logical_) {
        ln.active = false;
        ln.gateHeld = false;
        ln.holdLatched = false;
        ln.voiceCount = 0;
    }
    for (auto &v : pool_)
        v.reset();
    voiceInActiveList_.fill(0);
    activeVoiceCount_ = 0;
    ensembleTailSamples_ = 0;
    heldNotesLo_ = 0;
    heldNotesHi_ = 0;
    arp_.reset();
    nl3Ensemble_.reset();
    monoLfo1_.reset(0x11112222U);
    monoLfo2_.reset(0x33334444U);
    monoKeyCount_ = 0;
    prevChordCount_ = 0;
    prevChordCursor_ = 0;
    currentChordCount_ = 0;
    polyChordAgeSamples_ = 0;
    heldPhysicalKeys_ = 0;
    physicalKeyDown_.fill(false);
    vibratoPhase_ = 0.0;
    sustainDown_ = false;
    chordLearnActive_ = false;
    stackLearnActive_ = false;
    learnCount_ = 0;
    learnRefKey_ = -1;
    internalPpq_ = 0.0;
    peakL_ = 0.0f;
    peakR_ = 0.0f;
    arpOutCount_ = 0;
    currentNoteChannel_ = 0;
}

void Nl3Engine::loadProgram(const Program &prog, bool preserveGlobals) noexcept
{
    std::array<int, N_CORE_PARAMS> savedGlobals = prog_.core;
    prog_ = prog;
    if (preserveGlobals) {
        for (int id = P_GLOBAL_FIRST; id < N_CORE_PARAMS; ++id)
            prog_.core[static_cast<size_t>(id)] = savedGlobals[static_cast<size_t>(id)];
    }
    panic();
}

void Nl3Engine::setParam(int id, int val) noexcept
{
    const int prevArpRun = prog_.core[P_ARP_RUN];
    const int prevKbHold = prog_.core[P_KB_HOLD];
    const int prevMonoMode = prog_.core[P_MONO_MODE];
    const int prevChordMem = prog_.core[P_CHORD_MEM];
    const int prevActSpedal = prog_.core[P_ACT_SPEDAL];
    const int prevLegato = prog_.core[P_LEGATO_MODE];
    prog_.setParam(id, val);

    // Switching Mono <-> Poly releases sounding notes and clears mono/legato tracking so no ghost keys persist
    if (id == P_MONO_MODE && prog_.core[P_MONO_MODE] != prevMonoMode) {
        releaseAllLogicalNotes(false);
        monoKeyCount_ = 0;
        prevChordCount_ = 0;
        prevChordCursor_ = 0;
    }

    if (id == P_LEGATO_MODE && prevLegato != 0 && prog_.core[P_LEGATO_MODE] == 0) {
        prevChordCount_ = 0;
        prevChordCursor_ = 0;
    }

    // Disabling Sustain/Hold immediately releases sustained voices and KB-held notes
    if (id == P_ACT_SPEDAL && prevActSpedal != 0 && prog_.core[P_ACT_SPEDAL] == 0) {
        for (auto &v : pool_) {
            if (v.isActive())
                v.releaseSustain();
        }
        releaseKbHeldNotes();
        if (prog_.core[P_ARP_RUN] != 0 && heldPhysicalKeys_ == 0)
            arp_.clearHeldNotes();
    }

    // Turning KB Hold off releases all latched notes
    if (id == P_KB_HOLD && prevKbHold != 0 && prog_.core[P_KB_HOLD] == 0) {
        releaseKbHeldNotes();
        if (prog_.core[P_ARP_RUN] != 0 && heldPhysicalKeys_ == 0)
            arp_.clearHeldNotes();
    }

    // Turning Arp Run ON releases direct notes and seeds Arp from physically held keys
    if (id == P_ARP_RUN && prevArpRun == 0 && prog_.core[P_ARP_RUN] != 0) {
        releaseAllLogicalNotes(false);
        monoKeyCount_ = 0;
        prevChordCount_ = 0;
        prevChordCursor_ = 0;
        rebuildArpHeldFromPhysical();
    }

    // Turning Arp Run off while KB Hold is active converts held arp notes into sustained chord (Manual p. 104)
    if (id == P_ARP_RUN && prevArpRun != 0 && prog_.core[P_ARP_RUN] == 0) {
        const int activeArpNote = arp_.activeNote();
        if (activeArpNote >= 0)
            releaseNoteInternal(activeArpNote, true);
        if (prog_.core[P_KB_HOLD] != 0 && prog_.core[P_ACT_SPEDAL] != 0 && arp_.hasHeldNotes()) {
            int notes[Nl3Arpeggiator::MAX_HELD];
            int vels[Nl3Arpeggiator::MAX_HELD];
            const int n = arp_.getHeldNotes(notes, vels, Nl3Arpeggiator::MAX_HELD);
            arp_.clearHeldNotes();
            monoKeyCount_ = 0;
            for (int i = 0; i < n; ++i) {
                triggerNoteInternal(notes[i], vels[i], false);
                for (auto &ln : logical_) {
                    if (ln.active && ln.key == notes[i]) {
                        ln.gateHeld = false;
                        ln.holdLatched = true;
                    }
                }
            }
            monoKeyCount_ = 0;
            return;
        }
        arp_.clearHeldNotes();
        releaseAllLogicalNotes(false);
        monoKeyCount_ = 0;
        prevChordCount_ = 0;
        prevChordCursor_ = 0;
    }

    // Keep Arp held-note set in sync when Chord Memory toggles while keys are physically held
    if (id == P_CHORD_MEM && prog_.core[P_CHORD_MEM] != prevChordMem
        && prog_.core[P_ARP_RUN] != 0 && heldPhysicalKeys_ > 0) {
        rebuildArpHeldFromPhysical();
    }

    // Hardware Stack Detune without NL2 Unison latches CC 53 at Note-On only (Manual p. 114).
    const bool liveNl3Stack = (id == P_NL3_UNISON_DETUNE && prog_.core[P_NL2_UNISON] != 0);
    if (liveNl3Stack || id == P_NL2_UNISON_DETUNE || id == P_NL2_SPREAD)
        updateHeldStackTuning();
}

void Nl3Engine::setArpMask(uint16_t mask, int len) noexcept
{
    prog_.arpMask = mask;
    prog_.arpMaskLen = static_cast<uint8_t>(std::clamp(len, 1, 16));
}

void Nl3Engine::setChordMemory(int count, const int8_t positions[MAX_CHORD_NOTES]) noexcept
{
    const int n = std::clamp(count, 0, MAX_CHORD_NOTES);
    prog_.chordCount = static_cast<uint8_t>(n);
    prog_.chordPositions.fill(0);
    for (int i = 0; i < n; ++i)
        prog_.chordPositions[static_cast<size_t>(i)] = positions[i];
    std::sort(prog_.chordPositions.begin(), prog_.chordPositions.begin() + n);
    if (prog_.core[P_ARP_RUN] != 0 && prog_.core[P_CHORD_MEM] != 0 && heldPhysicalKeys_ > 0)
        rebuildArpHeldFromPhysical();
}

void Nl3Engine::beginChordLearn() noexcept
{
    stackLearnActive_ = false;
    chordLearnActive_ = true;
    learnCount_ = 0;
    learnRefKey_ = -1;
}

bool Nl3Engine::commitChordLearn() noexcept
{
    if (!chordLearnActive_)
        return false;
    chordLearnActive_ = false;

    std::array<int, MAX_CHORD_NOTES> held = {};
    int count = 0;
    for (int k = 0; k < 128 && count < MAX_CHORD_NOTES; ++k) {
        if (physicalKeyDown_[static_cast<size_t>(k)])
            held[static_cast<size_t>(count++)] = k;
    }
    if (count < 2)
        return false;

    // Relative to lowest held key = 0 (Manual pp. 112-113)
    const int lowest = held[0];
    prog_.chordCount = static_cast<uint8_t>(count);
    prog_.chordPositions.fill(0);
    for (int i = 0; i < count; ++i)
        prog_.chordPositions[static_cast<size_t>(i)] = static_cast<int8_t>(std::clamp(held[static_cast<size_t>(i)] - lowest, -127, 127));
    prog_.core[P_CHORD_MEM] = 1;
    return true;
}

void Nl3Engine::beginStackLearn() noexcept
{
    chordLearnActive_ = false;
    stackLearnActive_ = true;
    learnCount_ = 0;
    learnRefKey_ = -1;
}

bool Nl3Engine::commitStackLearn() noexcept
{
    if (!stackLearnActive_)
        return false;
    stackLearnActive_ = false;
    if (learnCount_ < 1)
        return false;

    // Relative to FIRST pressed key = 0, sorted ascending (Manual pp. 113-114)
    prog_.chordCount = static_cast<uint8_t>(learnCount_);
    prog_.chordPositions.fill(0);
    for (int i = 0; i < learnCount_; ++i)
        prog_.chordPositions[static_cast<size_t>(i)] = static_cast<int8_t>(std::clamp(learnBuffer_[static_cast<size_t>(i)] - learnRefKey_, -127, 127));
    std::sort(prog_.chordPositions.begin(), prog_.chordPositions.begin() + learnCount_);
    prog_.core[P_CHORD_MEM] = 1;
    return true;
}

void Nl3Engine::releaseAllNotes(bool clearSustain) noexcept
{
    for (auto &ln : logical_) {
        ln.active = false;
        ln.gateHeld = false;
        ln.holdLatched = false;
        ln.voiceCount = 0;
    }
    for (auto &v : pool_) {
        if (v.isActive())
            v.releaseNote(false);
    }
    arp_.reset();
    monoKeyCount_ = 0;
    prevChordCount_ = 0;
    prevChordCursor_ = 0;
    currentChordCount_ = 0;
    polyChordAgeSamples_ = 0;
    heldPhysicalKeys_ = 0;
    physicalKeyDown_.fill(false);
    heldNotesLo_ = 0;
    heldNotesHi_ = 0;
    if (clearSustain)
        sustainDown_ = false;
}

void Nl3Engine::resetControllers() noexcept
{
    setSustain(false);
    wheel_ = 0.0;
    aftertouch_ = 0.0;
    expression_ = 0.0;
    pitchBend_ = 0.0;
    ccVolume_ = 1.0;
    ccPan_ = 0.0;
}

void Nl3Engine::panic() noexcept
{
    for (auto &ln : logical_) {
        ln.active = false;
        ln.gateHeld = false;
        ln.holdLatched = false;
        ln.voiceCount = 0;
    }
    for (auto &v : pool_)
        v.reset();
    voiceInActiveList_.fill(0);
    activeVoiceCount_ = 0;
    ensembleTailSamples_ = 0;
    arp_.reset();
    nl3Ensemble_.reset();
    monoKeyCount_ = 0;
    prevChordCount_ = 0;
    prevChordCursor_ = 0;
    currentChordCount_ = 0;
    polyChordAgeSamples_ = 0;
    heldPhysicalKeys_ = 0;
    physicalKeyDown_.fill(false);
    heldNotesLo_ = 0;
    heldNotesHi_ = 0;
    sustainDown_ = false;
}

void Nl3Engine::setModWheel(double val01) noexcept { wheel_ = std::clamp(val01, 0.0, 1.0); }

void Nl3Engine::setAftertouch(double val01) noexcept
{
    aftertouch_ = std::clamp(val01, 0.0, 1.0);
    morph3LastWasExpr_ = false;
}

void Nl3Engine::setExpression(double val01) noexcept
{
    expression_ = std::clamp(val01, 0.0, 1.0);
    morph3LastWasExpr_ = true;
}

void Nl3Engine::setSustain(bool down) noexcept
{
    sustainDown_ = down;
    if (down)
        return;
    for (auto &v : pool_) {
        if (v.isActive())
            v.releaseSustain();
    }
}

void Nl3Engine::setPitchBend(double bipolarNeg1To1) noexcept { pitchBend_ = std::clamp(bipolarNeg1To1, -1.0, 1.0); }
void Nl3Engine::setCcVolume(double val01) noexcept { ccVolume_ = std::clamp(val01, 0.0, 1.0); }
void Nl3Engine::setCcPan(double bipolarNeg1To1) noexcept { ccPan_ = std::clamp(bipolarNeg1To1, -1.0, 1.0); }

void Nl3Engine::setHostClock(double bpm, double ppq, bool playing) noexcept
{
    hostBpm_ = std::clamp(bpm, 30.0, 240.0);
    hostPpq_ = ppq;
    hostPlaying_ = playing;
}

void Nl3Engine::noteOn(int midiNote, int velocity) noexcept
{
    if (midiNote < 0 || midiNote > 127)
        return;
    if (velocity <= 0) {
        noteOff(midiNote);
        return;
    }

    const bool wasNoKeysHeld = (heldPhysicalKeys_ == 0);
    if (!physicalKeyDown_[static_cast<size_t>(midiNote)]) {
        physicalKeyDown_[static_cast<size_t>(midiNote)] = true;
        if (midiNote < 64) heldNotesLo_ |= (1ULL << midiNote);
        else heldNotesHi_ |= (1ULL << (midiNote - 64));
        ++heldPhysicalKeys_;
    }

    // Stack Learn captures sequential key presses (same key N times -> N unison stack!)
    if (stackLearnActive_) {
        if (learnCount_ < MAX_CHORD_NOTES) {
            if (learnCount_ == 0)
                learnRefKey_ = midiNote;
            learnBuffer_[static_cast<size_t>(learnCount_++)] = midiNote;
        }
    }

    lastPlayedNote_ = midiNote;
    lastVelocity01_ = std::clamp(velocity, 1, 127) / 127.0;
    lastKbdMorph_ = tables::keyboardMorphSource(midiNote);

    // Master Clock Key Sync restarts internal clock when starting from 0 keys
    if (wasNoKeysHeld && prog_.core[P_CLOCK_KEY_SYNC] != 0)
        internalPpq_ = 0.0;

    // KB Hold: pressing a fresh key after releasing all keys replaces previous latched chord
    const bool holdEnabled = (prog_.core[P_KB_HOLD] != 0 && prog_.core[P_ACT_SPEDAL] != 0);
    if (wasNoKeysHeld && holdEnabled) {
        if (prog_.core[P_ARP_RUN] != 0)
            arp_.clearHeldNotes();
        if (prog_.core[P_ARP_RUN] == 0 && !(prog_.core[P_MONO_MODE] == 0 && prog_.core[P_LEGATO_MODE] != 0))
            releaseKbHeldNotes();
    }

    // If Arpeggiator is ON, route keys (and Chord Memory intervals if active, Manual p. 97) to Arp
    if (prog_.core[P_ARP_RUN] != 0) {
        const bool clkKeySync = (prog_.core[P_CLOCK_KEY_SYNC] != 0);
        if (prog_.core[P_CHORD_MEM] != 0 && prog_.chordCount > 0) {
            for (int i = 0; i < prog_.chordCount; ++i) {
                const int cn = midiNote + static_cast<int>(prog_.chordPositions[static_cast<size_t>(i)]);
                if (cn >= 0 && cn <= 127)
                    arp_.addHeldNote(cn, velocity, clkKeySync);
            }
            return;
        }
        arp_.addHeldNote(midiNote, velocity, clkKeySync);
        return;
    }

    if (wasNoKeysHeld)
        triggerMonoLfosIfFirstNote();

    triggerNoteInternal(midiNote, velocity, false);
}

void Nl3Engine::noteOff(int midiNote) noexcept
{
    if (midiNote < 0 || midiNote > 127)
        return;
    if (physicalKeyDown_[static_cast<size_t>(midiNote)]) {
        physicalKeyDown_[static_cast<size_t>(midiNote)] = false;
        if (midiNote < 64) heldNotesLo_ &= ~(1ULL << midiNote);
        else heldNotesHi_ &= ~(1ULL << (midiNote - 64));
        heldPhysicalKeys_ = std::max(0, heldPhysicalKeys_ - 1);
    }

    const bool holdEnabled = (prog_.core[P_KB_HOLD] != 0 && prog_.core[P_ACT_SPEDAL] != 0);
    if (prog_.core[P_ARP_RUN] != 0) {
        if (holdEnabled)
            return; // KB Hold latches Arp notes until next chord (Manual p. 104)
        if (heldPhysicalKeys_ == 0) {
            arp_.clearHeldNotes();
            return;
        }
        if (prog_.core[P_CHORD_MEM] != 0 && prog_.chordCount > 0) {
            for (int i = 0; i < prog_.chordCount; ++i) {
                const int cn = midiNote + static_cast<int>(prog_.chordPositions[static_cast<size_t>(i)]);
                if (cn >= 0 && cn <= 127)
                    arp_.removeHeldNote(cn);
            }
            return;
        }
        arp_.removeHeldNote(midiNote);
        return;
    }

    if (holdEnabled) {
        // Latch sounding logical notes instead of releasing them, and remove from physical mono key stack
        removeMonoKey(midiNote);
        for (auto &ln : logical_) {
            if (ln.active && ln.key == midiNote && ln.gateHeld) {
                ln.gateHeld = false;
                ln.holdLatched = true;
            }
        }
        return;
    }

    releaseNoteInternal(midiNote, false);

    // Safety invariant: once all physical keys are up (and KB Hold is off), no gateHeld note or mono key may linger
    if (heldPhysicalKeys_ == 0) {
        const bool honorSustain = (sustainDown_ && prog_.core[P_ACT_SPEDAL] != 0);
        monoKeyCount_ = 0;
        currentChordCount_ = 0;
        polyChordAgeSamples_ = 0;
        for (auto &ln : logical_) {
            if (ln.active && ln.gateHeld)
                releaseLogicalNote(ln, honorSustain);
        }
    }
}

void Nl3Engine::noteOnChannel(int midiNote, int velocity, int midiChannel1To16) noexcept
{
    currentNoteChannel_ = std::clamp(midiChannel1To16, 0, 16);
    noteOn(midiNote, velocity);
    currentNoteChannel_ = 0;
}

void Nl3Engine::noteOffChannel(int midiNote, int midiChannel1To16) noexcept
{
    if (midiChannel1To16 <= 0) {
        noteOff(midiNote);
        return;
    }
    // Skip noteOff only for a voice whose note another channel's same key replaced.
    bool matchedChannel = false;
    const bool honorSustain = (sustainDown_ && prog_.core[P_ACT_SPEDAL] != 0);
    for (int vi = 0; vi < VOICE_POOL_SIZE; ++vi) {
        auto &v = pool_[static_cast<size_t>(vi)];
        if (!v.isActive() || v.mpeChannel() != midiChannel1To16 || v.baseKey() != midiNote)
            continue;
        const auto &owner = logical_[static_cast<size_t>(v.logicalId())];
        if (owner.gateHeld && voiceOwnedBy(vi, v.logicalId(), owner.age)) {
            noteOff(midiNote);
            return;
        }
        v.releaseNote(honorSustain);
        matchedChannel = true;
    }
    if (!matchedChannel)
        noteOff(midiNote);
}

void Nl3Engine::setPolyAftertouch(int midiNote, double val01) noexcept
{
    const double v = std::clamp(val01, 0.0, 1.0);
    for (auto &voice : pool_) {
        if (voice.isActive() && voice.baseKey() == midiNote)
            voice.setPolyAftertouch(v);
    }
}

void Nl3Engine::setMpeChannelBend(int midiChannel1To16, double bendSemi) noexcept
{
    if (midiChannel1To16 <= 0)
        return;
    for (auto &voice : pool_) {
        if (voice.isActive() && voice.mpeChannel() == midiChannel1To16)
            voice.setMpePitchBendSemi(bendSemi);
    }
}

void Nl3Engine::setMpeChannelSlide(int midiChannel1To16, double slide01) noexcept
{
    if (midiChannel1To16 <= 0)
        return;
    for (auto &voice : pool_) {
        if (voice.isActive() && voice.mpeChannel() == midiChannel1To16)
            voice.setMpeSlide(slide01);
    }
}

void Nl3Engine::setMpeChannelPressure(int midiChannel1To16, double pressure01) noexcept
{
    if (midiChannel1To16 <= 0)
        return;
    for (auto &voice : pool_) {
        if (voice.isActive() && voice.mpeChannel() == midiChannel1To16)
            voice.setMpePressure(pressure01);
    }
}

int Nl3Engine::drainArpMidiOut(ArpMidiOutEvent *dest, int maxEvents) noexcept
{
    const int n = std::min(arpOutCount_, std::max(0, maxEvents));
    for (int i = 0; i < n; ++i)
        dest[i] = arpOutBuf_[static_cast<size_t>(i)];
    arpOutCount_ = 0;
    return n;
}

void Nl3Engine::triggerNoteInternal(int midiNote, int velocity, bool fromArp) noexcept
{
    if (fromArp) {
        triggerMonoLfosIfFirstNote();
    }
    if (prog_.core[P_MONO_MODE] != 0) {
        triggerMonoNote(midiNote, velocity);
        return;
    }
    triggerPolyNote(midiNote, velocity);
}

void Nl3Engine::releaseNoteInternal(int midiNote, bool fromArp) noexcept
{
    (void)fromArp;
    if (prog_.core[P_MONO_MODE] != 0) {
        releaseMonoNote(midiNote);
        return;
    }
    releasePolyNote(midiNote);
}

int Nl3Engine::pickWinningMonoKey(int &outVel) const noexcept
{
    if (monoKeyCount_ <= 0)
        return -1;
    const int prio = (extCfg_.notePriorityOverride >= 0)
        ? extCfg_.notePriorityOverride
        : prog_.core[P_MONO_ALLOC]; // Hardware verified: 0=Last, 1=Lo, 2=Hi
    if (prio == 1) {
        int best = 0;
        for (int i = 1; i < monoKeyCount_; ++i) {
            if (monoKeys_[static_cast<size_t>(i)] < monoKeys_[static_cast<size_t>(best)])
                best = i;
        }
        outVel = monoVels_[static_cast<size_t>(best)];
        return monoKeys_[static_cast<size_t>(best)];
    }
    if (prio == 2) {
        int best = 0;
        for (int i = 1; i < monoKeyCount_; ++i) {
            if (monoKeys_[static_cast<size_t>(i)] > monoKeys_[static_cast<size_t>(best)])
                best = i;
        }
        outVel = monoVels_[static_cast<size_t>(best)];
        return monoKeys_[static_cast<size_t>(best)];
    }
    outVel = monoVels_[static_cast<size_t>(monoKeyCount_ - 1)];
    return monoKeys_[static_cast<size_t>(monoKeyCount_ - 1)];
}

void Nl3Engine::triggerMonoNote(int midiNote, int velocity) noexcept
{
    const bool hadHeldKeys = (monoKeyCount_ > 0);
    // Update existing or push onto mono key stack
    bool found = false;
    for (int i = 0; i < monoKeyCount_; ++i) {
        if (monoKeys_[static_cast<size_t>(i)] == midiNote) {
            for (int j = i + 1; j < monoKeyCount_; ++j) {
                monoKeys_[static_cast<size_t>(j - 1)] = monoKeys_[static_cast<size_t>(j)];
                monoVels_[static_cast<size_t>(j - 1)] = monoVels_[static_cast<size_t>(j)];
            }
            monoKeys_[static_cast<size_t>(monoKeyCount_ - 1)] = midiNote;
            monoVels_[static_cast<size_t>(monoKeyCount_ - 1)] = velocity;
            found = true;
            break;
        }
    }
    if (!found && monoKeyCount_ < 32) {
        monoKeys_[static_cast<size_t>(monoKeyCount_)] = midiNote;
        monoVels_[static_cast<size_t>(monoKeyCount_)] = velocity;
        ++monoKeyCount_;
    }

    int winVel = velocity;
    const int winner = pickWinningMonoKey(winVel);
    if (winner < 0)
        return;

    // In Mono Lo/Hi, pressing a non-winning key does nothing even if the previous winner already released.
    LogicalNote &ln = logical_[0];
    if (hadHeldKeys && (winner != midiNote || (ln.active && ln.gateHeld && winner == ln.key)))
        return;

    const int glideMode = prog_.core[P_GLIDE_MODE]; // 0=Off, 1=On, 2=Auto
    const bool legatoOverlap = (hadHeldKeys && ln.active && ln.gateHeld);
    const bool glideActive = (glideMode == 1) || (glideMode == 2 && legatoOverlap);
    const bool legatoNoRetrig = (prog_.core[P_LEGATO_MODE] != 0 && legatoOverlap);

    // If logical slot 0 is already sounding with the same expanded voice structure, retarget in place!
    if (ln.active && ln.voiceCount > 0 && legatoOverlap) {
        retargetExpandedVoices(ln, winner, glideActive, legatoNoRetrig);
        lastMonoPitch_ = static_cast<double>(winner);
        return;
    }

    // Release any stale mono voices before spawning fresh Mono-before-Chord/Stack expansion
    if (ln.active)
        releaseLogicalNote(ln, false);

    const double startPitch = glideActive ? lastMonoPitch_ : static_cast<double>(winner);
    const bool allowChord = (prog_.core[P_ARP_RUN] == 0);
    spawnExpandedVoices(ln, winner, winVel, startPitch, glideActive, false, nullptr, allowChord);
    lastMonoPitch_ = static_cast<double>(winner);
}

void Nl3Engine::releaseMonoNote(int midiNote) noexcept
{
    removeMonoKey(midiNote);

    LogicalNote &ln = logical_[0];
    if (!ln.active)
        return;

    if (monoKeyCount_ > 0) {
        int prio = prog_.core[P_MONO_ALLOC];
        if (extCfg_.notePriorityOverride >= 0)
            prio = extCfg_.notePriorityOverride;
        // Verified on OS v1.20 hardware: Lo/Hi priority releases the active note without retriggering lower/higher held keys.
        if (prio != 0) {
            if (midiNote == ln.key) {
                const bool honorSustain = (sustainDown_ && prog_.core[P_ACT_SPEDAL] != 0);
                releaseLogicalNote(ln, honorSustain);
            }
            return;
        }
        int winVel = 100;
        const int winner = pickWinningMonoKey(winVel);
        if (winner >= 0 && winner != ln.key) {
            const int glideMode = prog_.core[P_GLIDE_MODE];
            const bool glideActive = (glideMode != 0);
            const bool legatoNoRetrig = (prog_.core[P_LEGATO_MODE] != 0);
            retargetExpandedVoices(ln, winner, glideActive, legatoNoRetrig);
            lastMonoPitch_ = static_cast<double>(winner);
        }
        return;
    }

    const bool honorSustain = (sustainDown_ && prog_.core[P_ACT_SPEDAL] != 0);
    releaseLogicalNote(ln, honorSustain);
}

void Nl3Engine::triggerPolyNote(int midiNote, int velocity) noexcept
{
    const bool polyLegato = (prog_.core[P_LEGATO_MODE] != 0);
    const int glideMode = prog_.core[P_GLIDE_MODE];
    const bool allowChord = (prog_.core[P_ARP_RUN] == 0);

    // Prevent duplicate/overlapping same-pitch NoteOn from leaking a second active logical slot
    for (auto &existing : logical_) {
        if (existing.active && existing.gateHeld && existing.key == midiNote)
            releaseLogicalNote(existing, false);
    }

    // Polyphonic Legato (Manual pp. 108-109): 1-to-1 parallel replacement of held or latched previous chords.
    if (polyLegato) {
        if (currentChordCount_ > 0 && polyChordAgeSamples_ >= static_cast<int>(0.05 * sr_)) {
            prevChordSlots_ = currentChordSlots_;
            prevChordCount_ = currentChordCount_;
            prevChordCursor_ = 0;
            currentChordCount_ = 0;
            polyChordAgeSamples_ = 0;
        }
        while (prevChordCursor_ < prevChordCount_) {
            const int targetSlot = prevChordSlots_[static_cast<size_t>(prevChordCursor_++)];
            if (targetSlot < 0 || targetSlot >= MAX_LOGICAL_NOTES)
                continue;
            LogicalNote &ln = logical_[static_cast<size_t>(targetSlot)];
            const bool replaceable = ln.active
                && (ln.gateHeld || ln.holdLatched || logicalHasSustainedVoice(ln, targetSlot));
            if (!replaceable)
                continue;

            const int donorSlot = prevChordSlots_[0];
            const Nl3Voice *donor = nullptr;
            if (donorSlot >= 0 && donorSlot < MAX_LOGICAL_NOTES && logical_[static_cast<size_t>(donorSlot)].voiceCount > 0) {
                const int vi = logical_[static_cast<size_t>(donorSlot)].slots[0].voiceIdx;
                if (voiceOwnedBy(vi, donorSlot, logical_[static_cast<size_t>(donorSlot)].age))
                    donor = &pool_[static_cast<size_t>(vi)];
            }
            if (currentChordCount_ == 0)
                polyChordAgeSamples_ = 0;
            if (currentChordCount_ < MAX_LOGICAL_NOTES)
                currentChordSlots_[static_cast<size_t>(currentChordCount_++)] = targetSlot;
            const bool glideActive = (glideMode != 0);
            if (ln.voiceCount > 0) {
                retargetExpandedVoices(ln, midiNote, glideActive, true);
                ln.holdLatched = false;
                lastPolyPitch_ = static_cast<double>(midiNote);
                return;
            }
            spawnExpandedVoices(ln, midiNote, velocity, lastPolyPitch_, glideActive, true, donor, allowChord);
            lastPolyPitch_ = static_cast<double>(midiNote);
            return;
        }
    }

    // Standard polyphonic logical slot allocation (never reduced by stacking!)
    const int slotIdx = allocateLogicalSlot();
    LogicalNote &ln = logical_[static_cast<size_t>(slotIdx)];
    if (polyLegato) {
        if (currentChordCount_ == 0)
            polyChordAgeSamples_ = 0;
        if (currentChordCount_ < MAX_LOGICAL_NOTES)
            currentChordSlots_[static_cast<size_t>(currentChordCount_++)] = slotIdx;
    }

    // Count other currently held logical notes for Auto-Glide detection
    int otherHeld = 0;
    for (int i = 0; i < MAX_LOGICAL_NOTES; ++i) {
        if (i != slotIdx && logical_[static_cast<size_t>(i)].active && logical_[static_cast<size_t>(i)].gateHeld)
            ++otherHeld;
    }

    const bool glideActive = (glideMode == 1) || (glideMode == 2 && otherHeld > 0);
    const double startPitch = glideActive ? lastPolyPitch_ : static_cast<double>(midiNote);

    if (ln.active)
        releaseLogicalNote(ln, false);

    spawnExpandedVoices(ln, midiNote, velocity, startPitch, glideActive, false, nullptr, allowChord);
    lastPolyPitch_ = static_cast<double>(midiNote);
}

void Nl3Engine::releasePolyNote(int midiNote) noexcept
{
    const bool honorSustain = (sustainDown_ && prog_.core[P_ACT_SPEDAL] != 0);
    for (auto &ln : logical_) {
        if (ln.active && ln.gateHeld && ln.key == midiNote)
            releaseLogicalNote(ln, honorSustain);
    }

    // Rebuild Poly Legato replacement slots from latched / sustained chord when all physical keys lift (Manual p. 109)
    if (prog_.core[P_LEGATO_MODE] != 0) {
        if (heldPhysicalKeys_ == 0) {
            prevChordCount_ = 0;
            prevChordCursor_ = 0;
            for (int i = 0; i < MAX_LOGICAL_NOTES; ++i) {
                const auto &ln = logical_[static_cast<size_t>(i)];
                if (ln.active && !ln.gateHeld && (ln.holdLatched || logicalHasSustainedVoice(ln, i)))
                    prevChordSlots_[static_cast<size_t>(prevChordCount_++)] = i;
            }
        }
    }
}

void Nl3Engine::spawnExpandedVoices(LogicalNote &ln, int baseKey, int velocity, double startPitch,
                                    bool glideActive, bool legato, const Nl3Voice *legatoDonor,
                                    bool allowChordExpand) noexcept
{
    // Build chord offsets list (1 entry [0] if Chord Memory off; chordCount entries if on)
    std::array<int, MAX_CHORD_NOTES> offsets = {};
    int chordN = 1;
    offsets[0] = 0;
    if (allowChordExpand && prog_.core[P_CHORD_MEM] != 0 && prog_.chordCount > 0) {
        chordN = std::clamp<int>(prog_.chordCount, 1, MAX_CHORD_NOTES);
        for (int i = 0; i < chordN; ++i)
            offsets[static_cast<size_t>(i)] = static_cast<int>(prog_.chordPositions[static_cast<size_t>(i)]);
    }

    // Count duplicate groups inside chord offsets (for authentic NL3 Stack Detune, Manual p. 114)
    std::array<int, MAX_CHORD_NOTES> dupIdx = {};
    std::array<int, MAX_CHORD_NOTES> dupCount = {};
    for (int i = 0; i < chordN; ++i) {
        int cnt = 0;
        int idx = 0;
        for (int j = 0; j < chordN; ++j) {
            if (offsets[static_cast<size_t>(j)] == offsets[static_cast<size_t>(i)]) {
                if (j < i)
                    ++idx;
                ++cnt;
            }
        }
        dupIdx[static_cast<size_t>(i)] = idx;
        dupCount[static_cast<size_t>(i)] = cnt;
    }

    // NL2 Unison true-voice stack factor (1..24, capped at min(M * K, 24) per logical note)
    const bool nl2On = (prog_.core[P_NL2_UNISON] != 0);
    const int kReq = nl2On ? std::clamp(prog_.core[P_NL2_STACK], 1, MAX_STACK_PER_NOTE) : 1;
    const int totalVoices = std::min(chordN * kReq, MAX_STACK_PER_NOTE);

    // Precompute center-weighted RMS-normalized voice gains so total power equals 1.0 across Stack 1..24
    std::array<double, MAX_STACK_PER_NOTE> rawWeights = {};
    double weightSumSq = 0.0;
    {
        int idx = 0;
        for (int c = 0; c < chordN && idx < totalVoices; ++c) {
            const int kForNote = std::min(kReq, totalVoices - idx);
            const double dupW = tables::stackVoiceRawWeight(dupIdx[static_cast<size_t>(c)], dupCount[static_cast<size_t>(c)]);
            for (int k = 0; k < kForNote; ++k) {
                const double w = dupW * tables::stackVoiceRawWeight(k, kForNote);
                rawWeights[static_cast<size_t>(idx++)] = w;
                weightSumSq += w * w;
            }
        }
    }
    const double invWeightNorm = 1.0 / std::sqrt(std::max(1.0, weightSumSq));

    const double nl3Detune = static_cast<double>(prog_.core[P_NL3_UNISON_DETUNE]);
    const double nl2Detune = static_cast<double>(prog_.core[P_NL2_UNISON_DETUNE]);
    const double nl2Spread = static_cast<double>(prog_.core[P_NL2_SPREAD]);

    ln.active = true;
    ln.gateHeld = true;
    ln.holdLatched = false;
    ln.key = baseKey;
    ln.velocity = velocity;
    ln.age = ++ageCounter_;
    ln.voiceCount = 0;

    const int logicalIdx = static_cast<int>(&ln - logical_.data());
    // DSP56362 oscillators are free-running across the 24 voice slots (uncorrelated onset phases on stacks).
    const bool randomizePhase = (totalVoices > 1);
    const double hwChordGain = tables::hwStackVoiceGain(chordN);
    int vSerial = 0;
    for (int c = 0; c < chordN && ln.voiceCount < totalVoices; ++c) {
        const int remaining = totalVoices - ln.voiceCount;
        const int kForNote = std::min(kReq, remaining);
        for (int k = 0; k < kForNote; ++k) {
            const int poolIdx = allocatePoolVoice();
            const int sounding = std::clamp(baseKey + offsets[static_cast<size_t>(c)], 0, 127);

            auto &slot = ln.slots[static_cast<size_t>(ln.voiceCount++)];
            slot.voiceIdx = poolIdx;
            slot.chordOffset = offsets[static_cast<size_t>(c)];
            slot.dupIdx = dupIdx[static_cast<size_t>(c)];
            slot.dupCount = dupCount[static_cast<size_t>(c)];
            slot.nl2Idx = k;
            slot.nl2Count = kForNote;

            double detuneCents = 0.0, pan = 0.0;
            resolveSlotDetunePan(slot, nl2On, nl3Detune, nl2Detune, nl2Spread, detuneCents, pan, logicalIdx);

            double voiceGain = hwChordGain;
            if (nl2On)
                voiceGain = rawWeights[static_cast<size_t>(vSerial)] * invWeightNorm;
            const double voiceStartPitch = glideActive
                ? (startPitch + static_cast<double>(offsets[static_cast<size_t>(c)]))
                : static_cast<double>(sounding);

            auto &voice = pool_[static_cast<size_t>(poolIdx)];
            voice.startNote(
                logicalIdx, baseKey, sounding, velocity, voiceStartPitch,
                detuneCents, pan, voiceGain, ++voiceSeedCounter_, randomizePhase,
                legato, legatoDonor, prog_, ln.age);
            voice.setStackColor(extCfg_.unison, poolIdx, k, kForNote);
            voice.setMpeChannel(currentNoteChannel_);
            voice.setNoteTuningOffsetSemi(extCfg_.noteOffsetSemi[static_cast<size_t>(sounding)]);
            markVoiceActive(poolIdx);

            ++vSerial;
        }
    }
}

double Nl3Engine::computeLogicalWeightNorm(const LogicalNote &ln) const noexcept
{
    double sumSq = 0.0;
    for (int i = 0; i < ln.voiceCount; ++i) {
        const auto &slot = ln.slots[static_cast<size_t>(i)];
        const double w = tables::stackVoiceRawWeight(slot.dupIdx, slot.dupCount)
                       * tables::stackVoiceRawWeight(slot.nl2Idx, slot.nl2Count);
        sumSq += w * w;
    }
    return 1.0 / std::sqrt(std::max(1.0, sumSq));
}

void Nl3Engine::setExtendedConfig(const ExtendedVoiceConfig &cfg) noexcept
{
    const auto &next = cfg.unison;
    const auto &prev = extCfg_.unison;
    const bool update = next.model != prev.model || (next.model && (std::abs(next.body - prev.body) > 1e-7
                         || std::abs(next.vintage - prev.vintage) > 1e-7
                         || std::abs(cfg.voiceSpread - extCfg_.voiceSpread) > 1e-7));
    extCfg_ = cfg;
    if (update)
        updateHeldStackTuning(true);
}

void Nl3Engine::resolveSlotDetunePan(const VoiceExpansionSlot &slot, bool nl2On,
                                     double nl3Detune, double nl2Detune, double nl2Spread,
                                     double &detuneCents, double &pan, int logicalIdx) const noexcept
{
    detuneCents = 0.0;
    pan = 0.0;
    if (!nl2On && slot.dupCount > 1)
        detuneCents += tables::hwStackDetuneCents(slot.dupIdx, nl3Detune);
    if (nl2On && slot.dupCount > 1)
        detuneCents += tables::stackDetuneCents(slot.dupIdx, slot.dupCount, nl3Detune);
    if (nl2On && extCfg_.unison.model && slot.nl2Count >= 4) {
        const auto &model = extCfg_.unison;
        detuneCents += model.cents(slot.nl2Idx, slot.nl2Count, nl2Detune)
                     + 1.2 * model.vintage * AnalogUnison::trim(static_cast<uint32_t>(slot.voiceIdx), 1);
        // Leave the center and its mirror at zero pan, including even stacks.
        const int center = AnalogUnison::center(slot.nl2Count);
        if (slot.nl2Idx != center && slot.nl2Count - 1 - slot.nl2Idx != center)
            pan = tables::stackPanPosition(slot.nl2Idx, slot.nl2Count, nl2Spread + 100.0 * extCfg_.voiceSpread);
    } else if (nl2On && slot.nl2Count > 1) {
        detuneCents += tables::stackDetuneCents(slot.nl2Idx, slot.nl2Count, nl2Detune);
        pan = tables::stackPanPosition(slot.nl2Idx, slot.nl2Count, nl2Spread);
    }
    if (logicalIdx >= 0 && extCfg_.voiceSpread > 0.001 && !(extCfg_.unison.model && slot.nl2Count >= 4)) {
        const double spreadDir = ((logicalIdx & 1) == 0 ? -1.0 : 1.0)
                               * (0.35 + 0.65 * static_cast<double>((logicalIdx / 2) % 4) / 3.0);
        pan = std::clamp(pan + spreadDir * extCfg_.voiceSpread, -1.0, 1.0);
    }
}

void Nl3Engine::retargetExpandedVoices(LogicalNote &ln, int newBaseKey, bool glideActive, bool legato) noexcept
{
    ln.key = newBaseKey;
    ln.gateHeld = true;
    ln.holdLatched = false;

    const int logicalIdx = static_cast<int>(&ln - logical_.data());
    const bool nl2On = (prog_.core[P_NL2_UNISON] != 0);
    const double nl3Detune = static_cast<double>(prog_.core[P_NL3_UNISON_DETUNE]);
    const double nl2Detune = static_cast<double>(prog_.core[P_NL2_UNISON_DETUNE]);
    const double nl2Spread = static_cast<double>(prog_.core[P_NL2_SPREAD]);
    const double invWeightNorm = computeLogicalWeightNorm(ln);

    for (int i = 0; i < ln.voiceCount; ++i) {
        const auto &slot = ln.slots[static_cast<size_t>(i)];
        if (!voiceOwnedBy(slot.voiceIdx, logicalIdx, ln.age))
            continue;
        const int sounding = std::clamp(newBaseKey + slot.chordOffset, 0, 127);
        double detuneCents = 0.0;
        double pan = 0.0;
        resolveSlotDetunePan(slot, nl2On, nl3Detune, nl2Detune, nl2Spread, detuneCents, pan);
        double voiceGain = tables::hwStackVoiceGain(ln.voiceCount);
        if (nl2On) {
            voiceGain = tables::stackVoiceRawWeight(slot.dupIdx, slot.dupCount)
                      * tables::stackVoiceRawWeight(slot.nl2Idx, slot.nl2Count) * invWeightNorm;
        }
        pool_[static_cast<size_t>(slot.voiceIdx)].updateRetarget(
            newBaseKey, sounding, detuneCents, pan, voiceGain, glideActive, legato, prog_);
        pool_[static_cast<size_t>(slot.voiceIdx)].setMpeChannel(currentNoteChannel_);
        markVoiceActive(slot.voiceIdx);
    }
}

void Nl3Engine::updateHeldStackTuning(bool modelChange) noexcept
{
    const bool nl2On = (prog_.core[P_NL2_UNISON] != 0);
    const double nl3Detune = static_cast<double>(prog_.core[P_NL3_UNISON_DETUNE]);
    const double nl2Detune = static_cast<double>(prog_.core[P_NL2_UNISON_DETUNE]);
    const double nl2Spread = static_cast<double>(prog_.core[P_NL2_SPREAD]);

    for (int li = 0; li < MAX_LOGICAL_NOTES; ++li) {
        const auto &ln = logical_[static_cast<size_t>(li)];
        if (!ln.active)
            continue;
        const double invWeightNorm = computeLogicalWeightNorm(ln);
        for (int i = 0; i < ln.voiceCount; ++i) {
            const auto &slot = ln.slots[static_cast<size_t>(i)];
            if (modelChange && slot.nl2Count < 4)
                continue;
            if (!voiceOwnedBy(slot.voiceIdx, li, ln.age))
                continue;
            double detuneCents = 0.0;
            double pan = 0.0;
            resolveSlotDetunePan(slot, nl2On, nl3Detune, nl2Detune, nl2Spread, detuneCents, pan, modelChange ? li : -1);
            const double voiceGain = tables::stackVoiceRawWeight(slot.dupIdx, slot.dupCount)
                                   * tables::stackVoiceRawWeight(slot.nl2Idx, slot.nl2Count) * invWeightNorm;
            auto &voice = pool_[static_cast<size_t>(slot.voiceIdx)];
            const bool smooth = modelChange || (extCfg_.unison.model && slot.nl2Count >= 4);
            voice.updateStackParams(detuneCents, pan, voiceGain, smooth);
            if (modelChange)
                voice.setStackColor(extCfg_.unison, slot.voiceIdx, slot.nl2Idx, nl2On ? slot.nl2Count : 1);
        }
    }
}

bool Nl3Engine::voiceOwnedBy(int voiceIdx, int logicalIdx, uint64_t age) const noexcept
{
    if (voiceIdx < 0 || voiceIdx >= VOICE_POOL_SIZE)
        return false;
    const auto &v = pool_[static_cast<size_t>(voiceIdx)];
    return v.logicalId() == logicalIdx && v.age() == age;
}

bool Nl3Engine::logicalHasSustainedVoice(const LogicalNote &ln, int logicalIdx) const noexcept
{
    for (int i = 0; i < ln.voiceCount; ++i) {
        const int vi = ln.slots[static_cast<size_t>(i)].voiceIdx;
        if (voiceOwnedBy(vi, logicalIdx, ln.age)
            && pool_[static_cast<size_t>(vi)].isActive()
            && pool_[static_cast<size_t>(vi)].isSustainHeld()) {
            return true;
        }
    }
    return false;
}

void Nl3Engine::removeMonoKey(int midiNote) noexcept
{
    for (int i = 0; i < monoKeyCount_; ++i) {
        if (monoKeys_[static_cast<size_t>(i)] != midiNote)
            continue;
        for (int j = i + 1; j < monoKeyCount_; ++j) {
            monoKeys_[static_cast<size_t>(j - 1)] = monoKeys_[static_cast<size_t>(j)];
            monoVels_[static_cast<size_t>(j - 1)] = monoVels_[static_cast<size_t>(j)];
        }
        --monoKeyCount_;
        return;
    }
}

void Nl3Engine::releaseLogicalNote(LogicalNote &ln, bool honorSustain) noexcept
{
    const int logicalIdx = static_cast<int>(&ln - logical_.data());
    ln.gateHeld = false;
    ln.holdLatched = false;
    for (int i = 0; i < ln.voiceCount; ++i) {
        const int vi = ln.slots[static_cast<size_t>(i)].voiceIdx;
        if (voiceOwnedBy(vi, logicalIdx, ln.age))
            pool_[static_cast<size_t>(vi)].releaseNote(honorSustain);
    }
    if (!honorSustain)
        ln.active = false;
}

void Nl3Engine::releaseAllLogicalNotes(bool honorSustain) noexcept
{
    for (auto &ln : logical_) {
        if (ln.active)
            releaseLogicalNote(ln, honorSustain);
    }
}

void Nl3Engine::rebuildArpHeldFromPhysical() noexcept
{
    const int activeArpNote = arp_.activeNote();
    if (activeArpNote >= 0)
        releaseNoteInternal(activeArpNote, true);
    arp_.clearHeldNotes();
    const bool clkKeySync = (prog_.core[P_CLOCK_KEY_SYNC] != 0);
    const int vel = std::clamp(static_cast<int>(std::lround(lastVelocity01_ * 127.0)), 1, 127);
    for (int k = 0; k < 128; ++k) {
        if (!physicalKeyDown_[static_cast<size_t>(k)])
            continue;
        if (prog_.core[P_CHORD_MEM] != 0 && prog_.chordCount > 0) {
            for (int i = 0; i < prog_.chordCount; ++i) {
                const int cn = k + static_cast<int>(prog_.chordPositions[static_cast<size_t>(i)]);
                if (cn >= 0 && cn <= 127)
                    arp_.addHeldNote(cn, vel, clkKeySync);
            }
            continue;
        }
        arp_.addHeldNote(k, vel, clkKeySync);
    }
}

void Nl3Engine::releaseKbHeldNotes() noexcept
{
    const bool honorSustain = (sustainDown_ && prog_.core[P_ACT_SPEDAL] != 0);
    for (auto &ln : logical_) {
        if (ln.active && ln.holdLatched)
            releaseLogicalNote(ln, honorSustain);
    }
}

int Nl3Engine::polyphonyLimit() const noexcept
{
    if (extCfg_.polyphonyOverride > 0)
        return std::clamp(extCfg_.polyphonyOverride, 1, MAX_LOGICAL_NOTES);
    const int p = prog_.core[P_POLYPHONY];
    if (p == 0)
        return 8;
    if (p == 1)
        return 16;
    return MAX_LOGICAL_NOTES;
}

int Nl3Engine::allocateLogicalSlot() noexcept
{
    const int limit = polyphonyLimit();
    for (int i = 0; i < limit; ++i) {
        if (!logical_[static_cast<size_t>(i)].active)
            return i;
    }

    auto logicalAmp = [this](int li) noexcept -> double {
        const auto &ln = logical_[static_cast<size_t>(li)];
        double peak = 0.0;
        for (int k = 0; k < ln.voiceCount; ++k) {
            const int vi = ln.slots[static_cast<size_t>(k)].voiceIdx;
            if (voiceOwnedBy(vi, li, ln.age))
                peak = std::max(peak, pool_[static_cast<size_t>(vi)].ampLevel());
        }
        return peak;
    };

    const int mode = extCfg_.voiceStealMode; // 0=Oldest, 1=Quietest, 2=Lowest, 3=Highest
    int bestReleased = -1;
    double bestRelMetric = 1e18;
    int bestAny = 0;
    double bestAnyMetric = 1e18;

    for (int i = 0; i < limit; ++i) {
        const auto &ln = logical_[static_cast<size_t>(i)];
        double metric = static_cast<double>(ln.age);
        if (mode == 1)
            metric = logicalAmp(i);
        else if (mode == 2)
            metric = static_cast<double>(ln.key);
        else if (mode == 3)
            metric = -static_cast<double>(ln.key);

        if (!ln.gateHeld && !ln.holdLatched && metric < bestRelMetric) {
            bestRelMetric = metric;
            bestReleased = i;
        }
        if (metric < bestAnyMetric) {
            bestAnyMetric = metric;
            bestAny = i;
        }
    }
    return bestReleased >= 0 ? bestReleased : bestAny;
}

int Nl3Engine::allocatePoolVoice() noexcept
{
    for (int i = 0; i < VOICE_POOL_SIZE; ++i) {
        if (voiceInActiveList_[static_cast<size_t>(i)] == 0 || !pool_[static_cast<size_t>(i)].isActive())
            return i;
    }
    int bestIdx = 0;
    double bestLevel = 1e9;
    for (int i = 0; i < VOICE_POOL_SIZE; ++i) {
        const auto &v = pool_[static_cast<size_t>(i)];
        const double score = v.ampLevel() + (v.isGateHeld() ? 10.0 : 0.0);
        if (score < bestLevel) {
            bestLevel = score;
            bestIdx = i;
        }
    }
    return bestIdx;
}

void Nl3Engine::markVoiceActive(int poolIdx) noexcept
{
    if (poolIdx < 0 || poolIdx >= VOICE_POOL_SIZE)
        return;
    if (voiceInActiveList_[static_cast<size_t>(poolIdx)] != 0)
        return;
    voiceInActiveList_[static_cast<size_t>(poolIdx)] = 1;
    // Keep ascending pool index order so floating-point voice summation stays bit-identical.
    int pos = activeVoiceCount_++;
    while (pos > 0 && activeVoiceList_[static_cast<size_t>(pos - 1)] > poolIdx) {
        activeVoiceList_[static_cast<size_t>(pos)] = activeVoiceList_[static_cast<size_t>(pos - 1)];
        --pos;
    }
    activeVoiceList_[static_cast<size_t>(pos)] = poolIdx;
}

double Nl3Engine::effectiveMorph3Source() const noexcept
{
    const int mode = prog_.core[P_MORPH3_SRC]; // 0=Auto, 1=A.Touch, 2=CtrlPedal
    if (mode == 1)
        return aftertouch_;
    if (mode == 2)
        return expression_;
    return morph3LastWasExpr_ ? expression_ : aftertouch_;
}

void Nl3Engine::triggerMonoLfosIfFirstNote() noexcept
{
    // Mono LFO Env/KB Sync triggers only on transition from 0 held keys (Manual pp. 46-47)
    if (prog_.core[P_LFO1_MONO] != 0)
        monoLfo1_.triggerOnNote(prog_.core[P_LFO1_ENV_KBS], prog_.core[P_LFO1_SYNC] != 0);
    if (prog_.core[P_LFO2_MONO] != 0)
        monoLfo2_.triggerOnNote(prog_.core[P_LFO2_ENV_KBS], prog_.core[P_LFO2_SYNC] != 0);
}

void Nl3Engine::process(float *outL, float *outR, int numSamples, int blockOffset) noexcept
{
    if (numSamples <= 0)
        return;

    const bool useInternalClk = (prog_.core[P_CLOCK_SOURCE] != 0) || !hostPlaying_;
    const double effBpm = useInternalClk ? static_cast<double>(prog_.core[P_MASTER_BPM]) : hostBpm_;
    const double beatsPerSample = (std::clamp(effBpm, 30.0, 240.0) / 60.0) * invSr_;

    const double effWheel = (prog_.core[P_ACT_WHEEL] != 0) ? wheel_ : 0.0;
    const double effMorph3 = effectiveMorph3Source();

    double pitchBendSemi = 0.0;
    if (prog_.core[P_ACT_PSTICK] != 0) {
        const double range = (extCfg_.pitchBendRangeOverride > 0)
            ? static_cast<double>(extCfg_.pitchBendRangeOverride)
            : ((pitchBend_ >= 0.0)
                   ? static_cast<double>(prog_.core[P_BEND_UP])
                   : static_cast<double>(prog_.core[P_BEND_DOWN]));
        pitchBendSemi = pitchBend_ * range;
    }

    const double masterTuneSemi = static_cast<double>(prog_.core[P_MASTER_TUNE_SEMI])
                                + static_cast<double>(prog_.core[P_MASTER_TUNE_CENT]) * 0.01
                                + extCfg_.extraMasterTuneSemi;
    const double masterVol = std::clamp(prog_.core[P_MASTER_VOL], 0, 127) / 100.0;
    const double slotGain = masterVol * ccVolume_;
    // Hardware CC 10 uses linear +6.02 dB pan law (unity 1.0 at center, 2.0 hard left/right, 0.0 opposite).
    const double panClamped = std::clamp(ccPan_, -1.0, 1.0);
    const double panGainL = 1.0 - panClamped;
    const double panGainR = 1.0 + panClamped;
    if (outGainL_ < 0.0) {
        outGainL_ = slotGain * panGainL;
        outGainR_ = slotGain * panGainR;
    }

    const bool nl3UnisonOn = (prog_.core[P_NL3_UNISON] != 0);
    const int nl3Detune = prog_.core[P_NL3_UNISON_DETUNE];
    const bool hq2x = (extCfg_.qualityOverride >= 0) ? (extCfg_.qualityOverride != 0) : (prog_.core[P_QUALITY] != 0);
    const bool arpRunning = (prog_.core[P_ARP_RUN] != 0);

    // Pre-compute Mono LFO morphed rates using latest played note (Manual pp. 46-47)
    MorphSources monoSrc{effWheel, effMorph3, lastVelocity01_, lastKbdMorph_};
    ResolvedMorphValues monoMorph;
    monoMorph.evaluate(prog_, monoSrc);

    const double vibHz = tables::vibratoRateHz(prog_.core[P_VIB_RATE]);
    const int vibSrc = prog_.core[P_VIB_SOURCE]; // 0=Off, 1=Wheel, 2=Aftertouch (NOT Control Pedal per Manual p. 105)
    double vibCtrl = 0.0;
    if (vibSrc == 1)
        vibCtrl = effWheel;
    if (vibSrc == 2)
        vibCtrl = aftertouch_;
    const double vibDepthSemi = (static_cast<double>(prog_.core[P_VIB_AMT]) * 0.01) * vibCtrl;

    VoiceRenderContext ctx;
    ctx.wheel = effWheel;
    ctx.atouch = effMorph3;
    ctx.pitchBendSemi = pitchBendSemi;
    ctx.masterTuneSemi = masterTuneSemi;
    ctx.bpm = effBpm;
    ctx.beatsPerSample = beatsPerSample;
    ctx.hostPlaying = !useInternalClk;
    ctx.highQuality2x = hq2x;
    ctx.muteMask = muteMask_;

    const int o1w = prog_.core[P_OSC1_WAVE];
    const int o1s = prog_.core[P_OSC1_SYNC];
    const int o2w = prog_.core[P_OSC2_WAVE];
    const int o2s = prog_.core[P_OSC2_SYNC];
    const int fm = prog_.core[P_FILT_MODE];
    const int ft1 = prog_.core[P_FILT1_TYPE];
    for (int s = 0; s < N_MORPH_SLOTS; ++s)
        ctx.morphTarget[s] = resolveActiveMorphTarget(s, o1w, o1s, o2w, o2s, fm, ft1);
    ctx.s1Target = ctx.morphTarget[MS_OSC1_SHAPE];
    ctx.s2Target = ctx.morphTarget[MS_OSC2_SHAPE];
    ctx.c2Target = ctx.morphTarget[MS_OSC2_COARSE];
    ctx.f2Target = ctx.morphTarget[MS_OSC2_FINE];
    ctx.isDistLp = (fm == 0 && ft1 == 5);
    ctx.glideSemiPerSample = (12.0 / std::max(0.0005, tables::glideSecondsPerOctave(prog_.core[P_GLIDE_RATE]))) * invSr_;
    ctx.vintageDriftCents = std::clamp(extCfg_.vintageDrift, 0.0, 1.0) * 6.0;
    uint32_t morphMask = 0u;
    for (int s = 0; s < N_MORPH_SLOTS; ++s) {
        const size_t si = static_cast<size_t>(s);
        if (prog_.morph[0][si] != 0 || prog_.morph[1][si] != 0
            || prog_.morph[2][si] != 0 || prog_.morph[3][si] != 0) {
            morphMask |= (1u << s);
        }
    }
    ctx.activeMorphMask = morphMask;

    const bool lfo1MonoOn = (prog_.core[P_LFO1_MONO] != 0);
    const bool lfo2MonoOn = (prog_.core[P_LFO2_MONO] != 0);
    const double monoLfo1Dt = lfo1MonoOn
        ? monoLfo1_.computeDt(monoMorph.slotVal[MS_LFO1_RATE], prog_.core[P_LFO1_SYNC] != 0,
                              prog_.core[P_LFO1_SYNC_DIV], effBpm)
        : 0.0;
    const double monoLfo2Dt = lfo2MonoOn
        ? monoLfo2_.computeDt(monoMorph.slotVal[MS_LFO2_RATE], prog_.core[P_LFO2_SYNC] != 0,
                              prog_.core[P_LFO2_SYNC_DIV], effBpm)
        : 0.0;

    auto safeLimit = [](double s) noexcept -> float {
        if (!std::isfinite(s))
            return 0.0f;
        const double a = std::abs(s);
        if (a <= 0.75)
            return static_cast<float>(s);
        const double excess = (a - 0.75) / 0.23;
        const double limited = 0.75 + 0.23 * std::tanh(excess);
        return static_cast<float>(s < 0.0 ? -limited : limited);
    };

    float blockPeakL = 0.0f;
    float blockPeakR = 0.0f;

    static constexpr int CHUNK_MAX = 64;
    double sumL[CHUNK_MAX];
    double sumR[CHUNK_MAX];
    double mono1Buf[CHUNK_MAX];
    double mono2Buf[CHUNK_MAX];
    double vibBuf[CHUNK_MAX];

    ArpStepEvent ev;
    int offset = 0;
    while (offset < numSamples) {
        const int maxChunk = std::min(CHUNK_MAX, numSamples - offset);
        int chunk = maxChunk;
        // MIDI messages can split one host block into multiple calls to process().
        const int sample = blockOffset + offset;
        const double startPpq = useInternalClk ? internalPpq_ : hostPpq_ + sample * beatsPerSample;

        if (arpRunning) {
            // An event found mid-chunk starts the next chunk. Keep it for that
            // iteration so the arp clock advances exactly once per sample.
            for (chunk = 0; chunk < maxChunk; ++chunk) {
                if (!ev.noteOn && !ev.noteOff) {
                    const double ppq = useInternalClk ? internalPpq_ + chunk * beatsPerSample
                                                      : hostPpq_ + (sample + chunk) * beatsPerSample;
                    ev = arp_.stepSample(prog_, effBpm, ppq, !useInternalClk);
                }
                if (!ev.noteOn && !ev.noteOff)
                    continue;
                if (chunk != 0)
                    break;
                if (ev.noteOff && ev.offNote >= 0) {
                    releaseNoteInternal(ev.offNote, true);
                    if (arpOutCount_ < static_cast<int>(arpOutBuf_.size()))
                        arpOutBuf_[static_cast<size_t>(arpOutCount_++)] = {sample, static_cast<uint8_t>(ev.offNote), 0};
                }
                if (ev.noteOn && ev.onNote >= 0) {
                    triggerNoteInternal(ev.onNote, ev.velocity, true);
                    if (arpOutCount_ < static_cast<int>(arpOutBuf_.size()))
                        arpOutBuf_[static_cast<size_t>(arpOutCount_++)] = {
                            sample, static_cast<uint8_t>(ev.onNote), static_cast<uint8_t>(std::clamp(ev.velocity, 1, 127))};
                }
                ev = {};
            }
        }

        for (int i = 0; i < chunk; ++i) {
            sumL[i] = 0.0;
            sumR[i] = 0.0;
            const double curPpq = startPpq + static_cast<double>(i) * beatsPerSample;
            vibratoPhase_ += vibHz * invSr_;
            if (vibratoPhase_ >= 1.0)
                vibratoPhase_ -= std::floor(vibratoPhase_);
            const double vibWave = (vibratoPhase_ < 0.25) ? (4.0 * vibratoPhase_)
                                 : (vibratoPhase_ < 0.75) ? (2.0 - 4.0 * vibratoPhase_)
                                                          : (4.0 * vibratoPhase_ - 4.0);
            vibBuf[i] = vibWave * vibDepthSemi;

            mono1Buf[i] = lfo1MonoOn
                ? monoLfo1_.stepFast(monoLfo1Dt, prog_.core[P_LFO1_WAVE], prog_.core[P_LFO1_ENV_KBS],
                                     prog_.core[P_LFO1_SYNC] != 0, prog_.core[P_LFO1_SYNC_DIV],
                                     curPpq, !useInternalClk)
                : 0.0;
            mono2Buf[i] = lfo2MonoOn
                ? monoLfo2_.stepFast(monoLfo2Dt, prog_.core[P_LFO2_WAVE], prog_.core[P_LFO2_ENV_KBS],
                                     prog_.core[P_LFO2_SYNC] != 0, prog_.core[P_LFO2_SYNC_DIV],
                                     curPpq, !useInternalClk)
                : 0.0;
        }
        internalPpq_ += static_cast<double>(chunk) * beatsPerSample;
        if (currentChordCount_ > 0 && polyChordAgeSamples_ < static_cast<int>(sr_))
            polyChordAgeSamples_ += chunk;

        // Render only active voices (in ascending pool index order) and compact out finished voices.
        int writeIdx = 0;
        for (int i = 0; i < activeVoiceCount_; ++i) {
            const int vi = activeVoiceList_[static_cast<size_t>(i)];
            auto &v = pool_[static_cast<size_t>(vi)];
            if (v.isActive())
                v.processChunk(prog_, ctx, mono1Buf, mono2Buf, vibBuf, startPpq, sumL, sumR, chunk);
            if (v.isActive()) {
                activeVoiceList_[static_cast<size_t>(writeIdx++)] = vi;
            } else {
                voiceInActiveList_[static_cast<size_t>(vi)] = 0;
            }
        }
        activeVoiceCount_ = writeIdx;

        if (activeVoiceCount_ > 0 && nl3UnisonOn)
            ensembleTailSamples_ = static_cast<int>(sr_ * 0.15);

        const bool runEnsemble = nl3UnisonOn && (activeVoiceCount_ > 0 || ensembleTailSamples_ > 0);
        if (runEnsemble && activeVoiceCount_ == 0)
            ensembleTailSamples_ = std::max(0, ensembleTailSamples_ - chunk);

        if (activeVoiceCount_ == 0 && !runEnsemble) {
            std::fill_n(outL + offset, chunk, 0.0f);
            std::fill_n(outR + offset, chunk, 0.0f);
        } else {
            for (int i = 0; i < chunk; ++i) {
                double busL = sumL[i];
                double busR = sumR[i];
                if (runEnsemble)
                    nl3Ensemble_.processSample(sumL[i], sumR[i], nl3Detune, busL, busR);

                // Level and pan changes ramp in with a 5 ms time constant.
                outGainL_ += (slotGain * panGainL - outGainL_) * gainSmoothCoeff_;
                outGainR_ += (slotGain * panGainR - outGainR_) * gainSmoothCoeff_;
                busL *= outGainL_;
                busR *= outGainR_;

                const float fL = safeLimit(busL);
                const float fR = safeLimit(busR);
                outL[offset + i] = fL;
                outR[offset + i] = fR;
                blockPeakL = std::max(blockPeakL, std::abs(fL));
                blockPeakR = std::max(blockPeakR, std::abs(fR));
            }
        }

        offset += chunk;
    }

    // Reclaim logical slots whose owned voices have all gone idle
    for (int li = 0; li < MAX_LOGICAL_NOTES; ++li) {
        auto &ln = logical_[static_cast<size_t>(li)];
        if (!ln.active || ln.gateHeld || ln.holdLatched)
            continue;
        bool anyAlive = false;
        for (int i = 0; i < ln.voiceCount; ++i) {
            const int vi = ln.slots[static_cast<size_t>(i)].voiceIdx;
            if (voiceOwnedBy(vi, li, ln.age) && pool_[static_cast<size_t>(vi)].isActive()) {
                anyAlive = true;
                break;
            }
        }
        if (!anyAlive)
            ln.active = false;
    }

    peakL_ = blockPeakL;
    peakR_ = blockPeakR;
}

EngineTelemetry Nl3Engine::getTelemetry() const noexcept
{
    EngineTelemetry t;
    for (const auto &ln : logical_) {
        if (ln.active)
            ++t.activeLogicalNotes;
    }
    t.activeVoices = activeVoiceCount_;
    t.peakL = peakL_;
    t.peakR = peakR_;
    t.morphWheel = static_cast<float>((prog_.core[P_ACT_WHEEL] != 0) ? wheel_ : 0.0);
    t.morphAtouch = static_cast<float>(effectiveMorph3Source());
    t.morphVelocity = static_cast<float>(lastVelocity01_);
    t.morphKeyboard = static_cast<float>(lastKbdMorph_);
    t.rawModWheel = static_cast<float>(wheel_);
    t.rawPitchBend = static_cast<float>(pitchBend_);
    t.heldNotesLo = heldNotesLo_;
    t.heldNotesHi = heldNotesHi_;
    t.arpMaskStep = arp_.currentMaskStep();
    t.lastPlayedNote = lastPlayedNote_;
    t.chordLearning = chordLearnActive_;
    t.stackLearning = stackLearnActive_;
    return t;
}

} // namespace nl3
