/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
// Comprehensive clean-room NL3 DSP verification suite: FM, Filters, Mod/Morph, Dual Unison, Chord/Stack, Arp, 256-patch sweep, RTF.
#include "Nl3Arp.h"
#include "Nl3Engine.h"
#include "UnisonAudio.h"
#include "Nl3Filter.h"
#include "Nl3Mod.h"
#include "Nl3Osc.h"
#include "Nl3Params.h"
#include "Nl3Program.h"
#include "Nl3Syx.h"
#include "Nl3Tables.h"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{

int gFailures = 0;

void fail(const char *file, int line, const std::string &msg)
{
    std::fprintf(stderr, "FAIL %s:%d: %s\n", file, line, msg.c_str());
    ++gFailures;
}

#define CHECK(cond, msg) do { if (!(cond)) fail(__FILE__, __LINE__, (msg)); } while (false)

double computeDftMag(const std::vector<double> &x, double sr, double targetHz)
{
    const size_t n = x.size();
    double re = 0.0;
    double im = 0.0;
    const double w = nl3::tables::TWO_PI * targetHz / sr;
    for (size_t i = 0; i < n; ++i) {
        const double win = 0.5 - 0.5 * std::cos(nl3::tables::TWO_PI * static_cast<double>(i) / static_cast<double>(n));
        const double s = x[i] * win;
        re += s * std::cos(w * static_cast<double>(i));
        im -= s * std::sin(w * static_cast<double>(i));
    }
    return 2.0 * std::hypot(re, im) / (0.5 * static_cast<double>(n));
}

double computeRms(const std::vector<float> &buf)
{
    double sum = 0.0;
    for (float s : buf)
        sum += static_cast<double>(s) * static_cast<double>(s);
    return buf.empty() ? 0.0 : std::sqrt(sum / static_cast<double>(buf.size()));
}

bool readFileBytes(const fs::path &path, std::vector<uint8_t> &out)
{
    std::ifstream f(path, std::ios::binary);
    if (!f)
        return false;
    out.assign((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    return !out.empty();
}

void testOscillatorsAndFm()
{
    constexpr double SR = 48000.0;
    constexpr int N = 4096;

    // 1. All 6 waveforms + Sync + Dual Sine FM produce finite, distinct, non-zero audio
    for (int w = 0; w < 6; ++w) {
        for (int sync = 0; sync <= 1; ++sync) {
            nl3::DualOscillator osc;
            osc.prepare(SR);
            osc.reset(42);
            nl3::OscModInputs in;
            in.osc1Wave = w;
            in.osc1Sync = sync;
            in.osc1Shape = 80;
            in.osc1SyncTune = 50;
            in.osc1NoiseSeed = 37;
            in.osc1FmAmt = 70;
            in.oscMix = 0;
            double energy = 0.0;
            for (int i = 0; i < N; ++i) {
                const auto o = osc.process(in);
                CHECK(std::isfinite(o.toFilter), "Osc1 non-finite");
                energy += o.toFilter * o.toFilter;
            }
            CHECK(energy > 10.0, "Osc1 wave=" + std::to_string(w) + " sync=" + std::to_string(sync) + " silent");
        }
    }

    // 2. Dual Sine additive (2:1) vs Dual Sine FM (1:1) check
    {
        nl3::DualOscillator oscAdd;
        oscAdd.prepare(SR);
        oscAdd.reset(1);
        nl3::OscModInputs in;
        in.osc1Wave = 5;
        in.osc1Sync = 0;
        in.osc1Shape = 127;
        in.osc1FreqHz = 440.0;
        std::vector<double> buf(N);
        for (int i = 0; i < N; ++i)
            buf[static_cast<size_t>(i)] = oscAdd.process(in).toFilter;
        const double h1 = computeDftMag(buf, SR, 440.0);
        const double h2 = computeDftMag(buf, SR, 880.0);
        const double h3 = computeDftMag(buf, SR, 1320.0);
        CHECK(h1 > 0.3 && h2 > 0.3 && h3 < 0.02, "Dual Sine additive must be pure 1f + 2f");

        // Switch to Dual Sine FM (1:1): generates rich harmonic series 1f, 2f, 3f...
        nl3::DualOscillator oscFm;
        oscFm.prepare(SR);
        oscFm.reset(1);
        in.osc1Sync = 1;
        in.osc1FmAmt = 64;
        for (int i = 0; i < N; ++i)
            buf[static_cast<size_t>(i)] = oscFm.process(in).toFilter;
        const double fm3 = computeDftMag(buf, SR, 1320.0);
        CHECK(fm3 > 0.08, "Dual Sine FM (1:1) must generate 3rd harmonic sidebands");
    }

    // 3. Sine self-feedback (shape=127 resembles sawtooth with rich harmonics, shape=0 pure sine)
    {
        nl3::DualOscillator osc0, osc127;
        osc0.prepare(SR); osc0.reset(1);
        osc127.prepare(SR); osc127.reset(1);
        nl3::OscModInputs in;
        in.osc1Wave = 3;
        in.osc1FreqHz = 300.0;
        std::vector<double> b0(N), b127(N);
        for (int i = 0; i < N; ++i) {
            in.osc1Shape = 0;
            b0[static_cast<size_t>(i)] = osc0.process(in).toFilter;
            in.osc1Shape = 127;
            b127[static_cast<size_t>(i)] = osc127.process(in).toFilter;
        }
        CHECK(computeDftMag(b0, SR, 600.0) < 0.01, "Pure sine must have no 2nd harmonic");
        CHECK(computeDftMag(b127, SR, 600.0) > 0.25 && computeDftMag(b127, SR, 900.0) > 0.12,
              "Sine self-feedback at 127 must produce sawtooth-like harmonics");
    }

    // 4. LFM (mode 3) shrinks sideband index at higher octaves, whereas DFM (mode 4) is octave-invariant!
    {
        auto sidebandRatio = [&](int modType, double amt, double f0) {
            nl3::DualOscillator osc;
            osc.prepare(SR);
            osc.reset(1);
            nl3::OscModInputs in;
            in.osc1Wave = 3;
            in.osc2Wave = 3;
            in.osc1FreqHz = f0;
            in.osc2BaseFreqHz = f0;
            in.osc2Coarse = 64; // 1:1
            in.oscModType = modType;
            in.oscModAmt = amt;
            in.oscMix = 0;
            std::vector<double> buf(N);
            for (int i = 0; i < N; ++i)
                buf[static_cast<size_t>(i)] = osc.process(in).toFilter;
            const double m1 = computeDftMag(buf, SR, f0);
            const double m2 = computeDftMag(buf, SR, 2.0 * f0);
            const double m3 = computeDftMag(buf, SR, 3.0 * f0);
            return (m2 + m3) / std::max(1e-6, m1);
        };
        // LFM amt=24 -> df=286 Hz: at 220 Hz beta=1.30 (rich sidebands), at 880 Hz beta=0.32 (narrower!)
        const double lfmLow = sidebandRatio(3, 24.0, 220.0);
        const double lfmHigh = sidebandRatio(3, 24.0, 880.0);
        CHECK(lfmLow > lfmHigh * 2.5, "Linear FM sideband index must shrink significantly at higher octaves");

        const double dfmLow = sidebandRatio(4, 45.0, 220.0);
        const double dfmHigh = sidebandRatio(4, 45.0, 880.0);
        CHECK(std::abs(dfmLow - dfmHigh) / std::max(0.01, dfmLow) < 0.08,
              "DFM (Phase Mod) spectrum must stay pitch-invariant across octaves");
    }

    // 5. Continuous AM (x=0.5) -> RM (x=1.0) spectral proof (Manual p. 76)
    {
        auto testAmRm = [&](double amt, double &carrier, double &sideband) {
            nl3::DualOscillator osc;
            osc.prepare(SR);
            osc.reset(1);
            nl3::OscModInputs in;
            in.osc1Wave = 3;
            in.osc2Wave = 3;
            in.osc1FreqHz = 1000.0;
            in.osc2BaseFreqHz = 250.0;
            in.osc2Coarse = 64;
            in.oscModType = 5;
            in.oscModAmt = amt;
            in.oscMix = 0;
            std::vector<double> buf(N);
            for (int i = 0; i < N; ++i)
                buf[static_cast<size_t>(i)] = osc.process(in).toFilter;
            carrier = computeDftMag(buf, SR, 1000.0);
            sideband = computeDftMag(buf, SR, 1250.0);
        };
        double cAm = 0.0, sAm = 0.0;
        testAmRm(63.5, cAm, sAm);
        CHECK(std::abs((cAm / std::max(1e-6, sAm)) - 2.0) < 0.1,
              "Max AM (5.0) must have exact 2:1 carrier-to-sideband ratio");

        double cRm = 0.0, sRm = 0.0;
        testAmRm(127.0, cRm, sRm);
        CHECK(cRm < 0.02 && std::abs(sRm - cAm) < 0.08,
              "Max RM (10.0) must suppress carrier and match AM carrier height on sidebands");
    }

    // 6. Noise3 preserves Osc 2 DFM into Osc 1 AND Osc2Byp+Noise3 routes ONLY Noise3 to Filter!
    {
        nl3::DualOscillator osc;
        osc.prepare(SR);
        osc.reset(1);
        nl3::OscModInputs in;
        in.osc1Wave = 5; in.osc1Sync = 1; in.osc1FmAmt = 40;
        in.osc2Wave = 5; in.osc2Sync = 1; in.osc2FmAmt = 50;
        in.oscModType = 4; in.oscModAmt = 45;
        in.oscMix = 64;
        in.oscMixNoise = 1;
        in.filtBypass = 1; // Noise3 only -> Filter; Osc1 4-op FM -> Bypass!
        double filtEnergy = 0.0;
        double bypEnergy = 0.0;
        for (int i = 0; i < 1024; ++i) {
            const auto o = osc.process(in);
            filtEnergy += o.toFilter * o.toFilter;
            bypEnergy += o.bypassFilter * o.bypassFilter;
        }
        CHECK(filtEnergy > 5.0 && bypEnergy > 5.0, "Noise3+FiltBypass must feed Noise3 to Filter and Osc1 to Bypass");
    }

    // 7. Filter FM (mode 2) outputs linear symmetrical Hz deviation from raw Osc 2 even when OscMix=0
    {
        nl3::DualOscillator osc;
        osc.prepare(SR);
        osc.reset(1);
        nl3::OscModInputs in;
        in.osc1Wave = 0;
        in.osc2Wave = 3;
        in.oscModType = 2;
        in.oscModAmt = 64;
        in.oscMix = 0;
        double minFm = 1e9, maxFm = -1e9;
        for (int i = 0; i < 1024; ++i) {
            const auto o = osc.process(in);
            minFm = std::min(minFm, o.filterFmSignal);
            maxFm = std::max(maxFm, o.filterFmSignal);
        }
        CHECK(maxFm > 500.0 && minFm < -500.0 && std::abs(maxFm + minFm) < 50.0,
              "Filter FM must produce symmetrical +/- Hz deviation");
    }
}

void testFilters()
{
    constexpr double SR = 48000.0;
    constexpr int N = 4096;

    // 1. Single BP 6 dB acts as Parametric Peak EQ (passes low frequencies AND boosts around cutoff!)
    {
        nl3::Nl3Filter f;
        f.prepare(SR);
        nl3::FilterInputs in;
        in.filtMode = 0;
        in.filt1Type = 2;  // BP
        in.filt1Slope = 0; // 6 dB -> Parametric Peak EQ
        in.freq1Hz = 2000.0;
        in.res01 = 0.7;

        double passLow = 0.0;
        double peakMid = 0.0;
        for (int i = 0; i < N; ++i) {
            const double low = 0.25 * std::sin(nl3::tables::TWO_PI * 150.0 * static_cast<double>(i) / SR);
            const double y = f.process(low, in);
            if (i > 1000) passLow += y * y;
        }
        f.reset();
        for (int i = 0; i < N; ++i) {
            const double mid = 0.25 * std::sin(nl3::tables::TWO_PI * 2000.0 * static_cast<double>(i) / SR);
            const double y = f.process(mid, in);
            if (i > 1000) peakMid += y * y;
        }
        CHECK(passLow > 40.0, "BP 6 dB Parametric Peak EQ must pass 150 Hz without attenuating like a bandpass");
        CHECK(peakMid > passLow * 2.0, "BP 6 dB Parametric Peak EQ must boost around cutoff");
    }

    // 2. Multi HP-LP Series silences when F1 > F2 (Manual p. 93)
    {
        nl3::Nl3Filter f;
        f.prepare(SR);
        nl3::FilterInputs in;
        in.filtMode = 1;
        in.filt2Type = 2; // HP-LP Series
        in.freq1Hz = 5000.0;
        in.freq2Hz = 300.0;
        in.res01 = 0.2;
        double eSilent = 0.0;
        for (int i = 0; i < N; ++i) {
            const double s = std::sin(nl3::tables::TWO_PI * 1200.0 * static_cast<double>(i) / SR);
            const double y = f.process(s, in);
            if (i > 500) eSilent += y * y;
        }
        CHECK(eSilent < 1.0, "HP-LP Series with F1(5kHz) > F2(300Hz) must strongly attenuate 1.2 kHz");
    }

    // 3. DIST LP generates harmonics above cutoff (Manual p. 89)
    {
        nl3::Nl3Filter fClean, fDist;
        fClean.prepare(SR);
        fDist.prepare(SR);
        nl3::FilterInputs in;
        in.filtMode = 0;
        in.filt1Type = 5; // DIST LP
        in.freq1Hz = 600.0;
        in.res01 = 0.3;
        std::vector<double> clean(N), dist(N);
        for (int i = 0; i < N; ++i) {
            const double s = 0.7 * std::sin(nl3::tables::TWO_PI * 400.0 * static_cast<double>(i) / SR);
            in.dist01 = 0.0;
            clean[static_cast<size_t>(i)] = fClean.process(s, in);
            in.dist01 = 0.95;
            dist[static_cast<size_t>(i)] = fDist.process(s, in);
        }
        const double h3Clean = computeDftMag(clean, SR, 1200.0);
        const double h3Dist = computeDftMag(dist, SR, 1200.0);
        CHECK(h3Dist > h3Clean + 0.03, "DIST LP must add harmonic overtones above cutoff");
    }

    // 4. All 6 Single x 3 Slopes and all 6 Multi modes remain strictly finite at extreme resonance
    for (int mode = 0; mode <= 1; ++mode) {
        for (int type = 0; type < 6; ++type) {
            nl3::Nl3Filter f;
            f.prepare(SR);
            nl3::FilterInputs in;
            in.filtMode = mode;
            in.filt1Type = type;
            in.filt2Type = type;
            in.filt1Slope = 2;
            in.freq1Hz = 1200.0;
            in.freq2Hz = 3200.0;
            in.freq2Param = 70.0;
            in.res01 = 1.0;
            in.dist01 = 1.0;
            for (int i = 0; i < 1024; ++i) {
                const double s = (i % 64 < 32) ? 0.6 : -0.6;
                const double y = f.process(s, in);
                CHECK(std::isfinite(y) && std::abs(y) < 10.0,
                      "Filter unstable mode=" + std::to_string(mode) + " type=" + std::to_string(type));
            }
        }
    }
}

void testModulationAndMorphPolarities()
{
    // 1. LFO p. 48 polarity table
    // FILTER / SHAPE / OSCMOD / RES are strictly unipolar positive [0, +A] even when inverted
    CHECK(nl3::evalLfoDestinationMod(-1.0, 3, true, false, false, 100.0) == 0.0, "LFO Filter min must be 0");
    CHECK(nl3::evalLfoDestinationMod(-1.0, 3, true, false, true, 100.0) == 100.0, "LFO Filter inverted at -1 must be +A");
    CHECK(nl3::evalLfoDestinationMod(+1.0, 6, true, true, true, 100.0) == 0.0, "LFO Env Shape inverted at +1 must be 0");
    // LFO 1 AMP pivots down from +1.0 into -1.0 ring-mod
    CHECK(std::abs(nl3::evalLfoDestinationMod(+1.0, 11, true, false, false, 127.0) - 1.0) < 1e-9, "LFO1 AMP max must be +1");
    CHECK(std::abs(nl3::evalLfoDestinationMod(-1.0, 11, true, false, false, 127.0) - (-1.0)) < 1e-9,
          "LFO1 AMP min at amt=127 must reach -1 ring mod");
    // LFO 2 PAN stays bipolar in Env mode
    CHECK(nl3::evalLfoDestinationMod(-1.0, 11, false, true, false, 127.0) < -0.99, "LFO2 PAN Env must stay bipolar");

    // 2. ModEnv p. 52 polarity table: OSC + A/R starts at -A (Normal) / +A (Invert) and attacks TO 0!
    CHECK(std::abs(nl3::evalModEnvDestinationMod(0.0, 0, true, false, 58.0) - (-12.03)) < 0.2,
          "ModEnv OSC A/R Normal at e=0 must start at -12 st for amt=58");
    CHECK(std::abs(nl3::evalModEnvDestinationMod(1.0, 0, true, false, 58.0)) < 1e-9,
          "ModEnv OSC A/R Normal at e=1 (hold) must be exact 0 st");
    CHECK(std::abs(nl3::evalModEnvDestinationMod(0.0, 0, true, true, 58.0) - 12.03) < 0.2,
          "ModEnv OSC A/R Invert at e=0 must start at +12 st for amt=58");

    // 3. Concave-upward Exponential Attack check (at midpoint t=0.5, exp level < linear 0.5!)
    nl3::Envelope linEnv, expEnv;
    linEnv.prepare(8000.0);
    expEnv.prepare(8000.0);
    linEnv.trigger(false);
    expEnv.trigger(false);
    double linMid = 0.0, expMid = 0.0;
    for (int i = 0; i < 1825; ++i) {
        linMid = linEnv.stepAdsr(54, 64, 127, 20, false); // ~456.25 ms attack -> halfway (~228.12 ms = 1825 @ 8 kHz)
        expMid = expEnv.stepAdsr(54, 64, 127, 20, true);
    }
    CHECK(linMid > 0.45 && expMid < linMid * 0.55,
          "Exponential Attack must be concave-upward (slower initial rise than linear)");

    // 4. 4-Group Morph sum-before-clamp & unclamped Keyboard Morph
    nl3::Program p = nl3::Program::soundInit();
    p.core[nl3::P_FILT_FREQ1] = 100;
    p.morph[nl3::MORPH_WHEEL][nl3::MS_FILT_FREQ1] = 50;
    p.morph[nl3::MORPH_ATOUCH][nl3::MS_FILT_FREQ1] = -40;
    nl3::MorphSources src{1.0, 1.0, 0.0, 0.0};
    nl3::ResolvedMorphValues rm;
    rm.evaluate(p, src);
    // Sum before clamp: 100 + 50 - 40 = 110 (naive clamp-after-each would give clamp(150,127)-40 = 87!)
    CHECK(std::abs(rm.slotVal[nl3::MS_FILT_FREQ1] - 110.0) < 1e-6,
          "4-Group Morph must sum all groups before clamping");

    // Unclamped Keyboard Morph extrapolates above C6 (MIDI 84 -> 1.0, MIDI 96 -> 1.25)
    CHECK(std::abs(nl3::tables::keyboardMorphSource(96) - 1.25) < 1e-9, "Keyboard Morph must extrapolate above C6");
    CHECK(std::abs(nl3::tables::keyboardMorphSource(24) - (-0.25)) < 1e-9, "Keyboard Morph must extrapolate below C2");

    // OS v1.20 vibrato rate table: 4 + 4 * raw / 127 Hz
    CHECK(nl3::tables::vibratoRateHz(127) == 8.0, "Vibrato rate 127 must be 8.00 Hz");
    CHECK(std::abs(nl3::tables::vibratoRateHz(64) - 6.01575) < 1e-4, "Vibrato rate 64 must be 6.01575 Hz");

    // The LCD shows the LFO rate as a period (manual p. 43)
    CHECK(nl3::formatParamValue(nl3::P_LFO1_RATE, 85) == "48.5ms" && nl3::formatParamValue(nl3::P_LFO2_RATE, 127) == "1.91ms",
          "LFO rate 85 must read 48.5ms, got " + nl3::formatParamValue(nl3::P_LFO1_RATE, 85));

    // The LCD shows the env sustain in dB (manual pp. 80, 83)
    CHECK(nl3::formatParamValue(nl3::P_AENV_SUS, 0) == "-Inf dB" && nl3::formatParamValue(nl3::P_AENV_SUS, 64) == "-11.9dB"
              && nl3::formatParamValue(nl3::P_FENV_SUS, 127) == "0.0dB",
          "Env sustain 64 must read -11.9dB, got " + nl3::formatParamValue(nl3::P_AENV_SUS, 64));
}

void testDualUnisonChordMonoAndArp()
{
    constexpr double SR = 48000.0;

    // 1. NL3 UNISON: non-zero stereo floor at detune=0, constant RMS, zero polyphony loss
    {
        nl3::Nl3Engine eng;
        eng.prepare(SR);
        nl3::Program p = nl3::Program::soundInit();
        p.core[nl3::P_NL3_UNISON] = 1;
        p.core[nl3::P_NL3_UNISON_DETUNE] = 0;
        eng.loadProgram(p);
        eng.noteOn(60, 100);
        std::vector<float> L(4096), R(4096);
        eng.process(L.data(), R.data(), 4096);
        double diffEnergy = 0.0;
        for (int i = 512; i < 4096; ++i) {
            const double d = static_cast<double>(L[static_cast<size_t>(i)] - R[static_cast<size_t>(i)]);
            diffEnergy += d * d;
        }
        CHECK(diffEnergy > 1e-4, "NL3 UNISON at detune=0 must still produce subtle stereo width (L != R)");

        // Play all 24 notes simultaneously with NL3 UNISON on
        for (int k = 0; k < 24; ++k)
            eng.noteOn(36 + k, 100);
        eng.process(L.data(), R.data(), 256);
        CHECK(eng.getTelemetry().activeLogicalNotes == 24, "NL3 UNISON must preserve full 24-note polyphony");
    }

    // 2. NL2 UNISON STACK 24 + 24 simultaneous notes = 576 active pooled voices, zero polyphony loss, < 0 dBFS!
    {
        nl3::Nl3Engine eng;
        eng.prepare(SR);
        nl3::Program p = nl3::Program::soundInit();
        p.core[nl3::P_NL2_UNISON] = 1;
        p.core[nl3::P_NL2_STACK] = 24;
        p.core[nl3::P_NL2_UNISON_DETUNE] = 48;
        p.core[nl3::P_NL2_SPREAD] = 100;
        p.core[nl3::P_QUALITY] = 0;
        eng.loadProgram(p);
        for (int k = 0; k < 24; ++k)
            eng.noteOn(36 + k, 100);
        std::vector<float> L(512), R(512);
        eng.process(L.data(), R.data(), 512);
        const auto tel = eng.getTelemetry();
        CHECK(tel.activeLogicalNotes == 24, "NL2 UNISON 24-stack must keep full 24 logical notes");
        CHECK(tel.activeVoices == 576, "24 notes x 24 stack must activate 576 voices without overflow");
        CHECK(tel.peakL < 1.0f && tel.peakR < 1.0f, "576-voice peak must stay strictly < 0 dBFS");

        // Chord Memory (4 notes) x NL2 Stack (10) capped cleanly at min(M*K, 24) per logical note
        eng.panic();
        p.core[nl3::P_CHORD_MEM] = 1;
        p.chordCount = 4;
        p.chordPositions = {0, 4, 7, 12};
        p.core[nl3::P_NL2_STACK] = 10;
        eng.loadProgram(p);
        eng.noteOn(60, 100);
        eng.process(L.data(), R.data(), 128);
        CHECK(eng.getTelemetry().activeVoices == 24, "Chord(4) x NL2 Stack(10) must cap cleanly at 24 voices/note");
    }

    // 3. Stack Learn (press same key 3x -> 3 unison stack) & Mono-before-Chord/Stack
    {
        nl3::Nl3Engine eng;
        eng.prepare(SR);
        nl3::Program p = nl3::Program::soundInit();
        p.core[nl3::P_MONO_MODE] = 1;
        p.core[nl3::P_MONO_ALLOC] = 0; // Last
        p.core[nl3::P_GLIDE_MODE] = 1;
        p.core[nl3::P_GLIDE_RATE] = 40;
        p.core[nl3::P_AENV_REL] = 5;
        eng.loadProgram(p);

        eng.beginStackLearn();
        eng.noteOn(60, 100); eng.noteOff(60);
        eng.noteOn(60, 100); eng.noteOff(60);
        eng.noteOn(60, 100); eng.noteOff(60);
        CHECK(eng.commitStackLearn(), "Stack Learn commit failed");
        CHECK(eng.program().chordCount == 3 && eng.program().chordPositions[0] == 0
              && eng.program().chordPositions[2] == 0, "Pressing same key 3x must create 3-voice unison [0,0,0]");

        // Play overlapping Mono notes with 3-voice Stack active -> must stay 1 logical note, 3 voices, zero hung notes
        eng.noteOn(48, 100);
        eng.noteOn(60, 100);
        std::vector<float> L(512), R(512);
        eng.process(L.data(), R.data(), 512);
        CHECK(eng.getTelemetry().activeLogicalNotes == 1 && eng.getTelemetry().activeVoices == 3,
              "Mono + 3-voice Stack must expand 1 logical note into 3 voices");
        eng.noteOff(60);
        eng.noteOff(48);
        for (int b = 0; b < 40; ++b)
            eng.process(L.data(), R.data(), 512);
        CHECK(eng.getTelemetry().activeVoices == 0, "Mono + Stack must release cleanly with zero hung voices");
    }

    // 4. Sliding-Window Sub-Arp (Manual p. 100 example: C-E-G-A, W=3 -> C E G E G A) + Polymetric Mask cursor advance!
    {
        nl3::Nl3Arpeggiator arp;
        arp.prepare(1000.0);
        nl3::Program p = nl3::Program::soundInit();
        p.core[nl3::P_ARP_RUN] = 1;
        p.core[nl3::P_ARP_SYNC] = 1;
        p.core[nl3::P_ARP_SYNC_DIV] = 69; // 1/8 = 0.5 beat
        p.core[nl3::P_ARP_MODE] = 0;      // Up
        p.core[nl3::P_ARP_RANGE] = 0;     // 1 Oct
        p.core[nl3::P_ARP_SUB_MODE] = 1;  // Sub
        p.core[nl3::P_SUB_ARP_MODE] = 0;  // Up
        p.core[nl3::P_SUB_ARP_RANGE] = 2; // W = 3 notes
        arp.addHeldNote(60, 100, true);
        arp.addHeldNote(64, 100, true);
        arp.addHeldNote(67, 100, true);
        arp.addHeldNote(69, 100, true);

        std::vector<int> seq;
        for (int s = 0; s < 3000 && seq.size() < 6; ++s) {
            const auto ev = arp.stepSample(p, 120.0, static_cast<double>(s) / 500.0, true);
            if (ev.noteOn)
                seq.push_back(ev.onNote);
        }
        const std::vector<int> expected = {60, 64, 67, 64, 67, 69};
        CHECK(seq == expected, "Sliding-Window Sub-Arp failed Manual p. 100 C-E-G-A W=3 sequence");

        // Polymetric Mask: 1,1,0,1 (len=4) over C-E-G-A -> plays C, E, (skip G), A!
        arp.reset();
        p.core[nl3::P_ARP_SUB_MODE] = 2; // Mask only
        p.arpMask = 0xD000;              // 1101 ...
        p.arpMaskLen = 4;
        arp.addHeldNote(60, 100, true);
        arp.addHeldNote(64, 100, true);
        arp.addHeldNote(67, 100, true);
        arp.addHeldNote(69, 100, true);
        seq.clear();
        for (int s = 0; s < 3000 && seq.size() < 4; ++s) {
            const auto ev = arp.stepSample(p, 120.0, static_cast<double>(s) / 500.0, true);
            if (ev.noteOn)
                seq.push_back(ev.onNote);
        }
        const std::vector<int> expectedMask = {60, 64, 69, 60};
        CHECK(seq == expectedMask, "Arp Mask muted step must STILL advance note cursor (C, E, [skip G], A, C)");
    }
}

void testHostArpTiming()
{
    nl3::Nl3Engine eng;
    eng.prepare(48000.0);
    auto p = nl3::Program::soundInit();
    p.core[nl3::P_ARP_RUN] = 1;
    p.core[nl3::P_ARP_SYNC] = 1;
    p.core[nl3::P_ARP_SYNC_DIV] = 96; // 1/16, 6000 samples at 120 BPM
    p.core[nl3::P_CLOCK_SOURCE] = 0;
    std::vector<float> left(13200), right(13200);
    nl3::ArpMidiOutEvent events[16];
    for (double ppq : {0.0, 0.19}) {
        eng.loadProgram(p, false);
        eng.setHostClock(120.0, ppq, true);
        eng.noteOn(60, 100);
        // A controller message splits a single host block into two render calls.
        const int secondChunk = (ppq == 0.0) ? 8800 : 10000;
        eng.process(left.data(), right.data(), 3200);
        eng.process(left.data() + 3200, right.data() + 3200, secondChunk, 3200);
        const int count = eng.drainArpMidiOut(events, 16);
        const int next = ppq == 0.0 ? 6000 : 7440;
        CHECK(count == 4 && events[0].velocity && events[0].sampleOffset == 0 &&
                  events[2].velocity && std::abs(events[2].sampleOffset - next) <= 1,
              "Host arp must start once on key-down and keep the next full step across MIDI splits");
        CHECK(count == 4 && !events[1].velocity && events[1].sampleOffset == 5400 &&
                  !events[3].velocity && events[3].sampleOffset - events[2].sampleOffset == 5400,
              "Both arp gates must last 90% of a step regardless of render boundaries");
    }
}

void testNoHangingNotes()
{
    constexpr double SR = 44100.0;
    std::vector<float> L(512), R(512);

    auto assertSilent = [&](nl3::Nl3Engine &eng, const char *label) {
        for (int b = 0; b < 120; ++b)
            eng.process(L.data(), R.data(), 512);
        const auto tel = eng.getTelemetry();
        CHECK(tel.activeLogicalNotes == 0 && tel.activeVoices == 0 && computeRms(L) < 1e-4,
              std::string("Hanging note detected in scenario: ") + label);
    };

    // 1. Mono -> Poly -> Mono while key held (ghost key in monoKeys_)
    {
        nl3::Nl3Engine eng;
        eng.prepare(SR);
        nl3::Program p = nl3::Program::soundInit();
        p.core[nl3::P_MONO_MODE] = 1;
        p.core[nl3::P_AENV_REL] = 12;
        eng.loadProgram(p, false);
        eng.noteOn(48, 100);
        eng.process(L.data(), R.data(), 512);
        eng.setParam(nl3::P_MONO_MODE, 0);
        eng.noteOff(48);
        eng.process(L.data(), R.data(), 512);
        eng.setParam(nl3::P_MONO_MODE, 1);
        eng.noteOn(60, 100);
        eng.process(L.data(), R.data(), 512);
        eng.noteOff(60);
        assertSilent(eng, "Mono->Poly->Mono ghost key");
    }

    // 2. Poly -> Mono while chord held (orphaned logical_[1..23])
    {
        nl3::Nl3Engine eng;
        eng.prepare(SR);
        nl3::Program p = nl3::Program::soundInit();
        p.core[nl3::P_MONO_MODE] = 0;
        p.core[nl3::P_AENV_REL] = 12;
        eng.loadProgram(p, false);
        eng.noteOn(60, 100);
        eng.noteOn(64, 100);
        eng.noteOn(67, 100);
        eng.process(L.data(), R.data(), 512);
        eng.setParam(nl3::P_MONO_MODE, 1);
        eng.noteOff(60);
        eng.noteOff(64);
        eng.noteOff(67);
        assertSilent(eng, "Poly->Mono orphaned slots");
    }

    // 3. Duplicate / overlapping same-pitch NoteOn followed by single NoteOff
    {
        nl3::Nl3Engine eng;
        eng.prepare(SR);
        nl3::Program p = nl3::Program::soundInit();
        p.core[nl3::P_AENV_REL] = 12;
        eng.loadProgram(p, false);
        eng.noteOn(60, 100);
        eng.process(L.data(), R.data(), 512);
        eng.noteOn(60, 100);
        eng.process(L.data(), R.data(), 512);
        eng.noteOff(60);
        assertSilent(eng, "Duplicate NoteOn + single NoteOff");
    }

    // 4. Arp Host Sync PPQ jump (simultaneous offNote + onNote must release old note!)
    {
        nl3::Nl3Engine eng;
        eng.prepare(SR);
        nl3::Program p = nl3::Program::soundInit();
        p.core[nl3::P_ARP_RUN] = 1;
        p.core[nl3::P_ARP_SYNC] = 1;
        p.core[nl3::P_ARP_SYNC_DIV] = 120;
        p.core[nl3::P_AENV_REL] = 12;
        eng.loadProgram(p, false);
        eng.setHostClock(120.0, 0.0, true);
        eng.noteOn(60, 100);
        eng.noteOn(64, 100);
        eng.noteOn(67, 100);
        eng.process(L.data(), R.data(), 128);
        eng.setHostClock(120.0, 1.0, true);
        eng.process(L.data(), R.data(), 128);
        eng.noteOff(60);
        eng.noteOff(64);
        eng.noteOff(67);
        assertSilent(eng, "Arp Host Sync PPQ jump");
    }

    // 5. Hold note -> Arp ON -> release
    {
        nl3::Nl3Engine eng;
        eng.prepare(SR);
        nl3::Program p = nl3::Program::soundInit();
        p.core[nl3::P_AENV_REL] = 12;
        eng.loadProgram(p, false);
        eng.noteOn(60, 100);
        eng.process(L.data(), R.data(), 512);
        eng.setParam(nl3::P_ARP_RUN, 1);
        eng.process(L.data(), R.data(), 512);
        eng.noteOff(60);
        assertSilent(eng, "Hold note -> Arp ON -> release");
    }

    // 6. Arp + ChordMem ON -> ChordMem OFF -> release
    {
        nl3::Nl3Engine eng;
        eng.prepare(SR);
        nl3::Program p = nl3::Program::soundInit();
        p.core[nl3::P_ARP_RUN] = 1;
        p.core[nl3::P_CHORD_MEM] = 1;
        p.core[nl3::P_AENV_REL] = 12;
        eng.loadProgram(p, false);
        eng.noteOn(60, 100);
        eng.process(L.data(), R.data(), 512);
        eng.setParam(nl3::P_CHORD_MEM, 0);
        eng.noteOff(60);
        assertSilent(eng, "Arp+ChordMem toggle while held");
    }

    // 7. Mono + KB Hold -> release -> KB Hold OFF -> play & release new note
    {
        nl3::Nl3Engine eng;
        eng.prepare(SR);
        nl3::Program p = nl3::Program::soundInit();
        p.core[nl3::P_MONO_MODE] = 1;
        p.core[nl3::P_KB_HOLD] = 1;
        p.core[nl3::P_AENV_REL] = 12;
        eng.loadProgram(p, false);
        eng.noteOn(48, 100);
        eng.process(L.data(), R.data(), 512);
        eng.noteOff(48);
        eng.process(L.data(), R.data(), 512);
        eng.setParam(nl3::P_KB_HOLD, 0);
        eng.noteOn(60, 100);
        eng.process(L.data(), R.data(), 512);
        eng.noteOff(60);
        assertSilent(eng, "Mono + KB Hold ghost key");
    }

    // 8. Sustain held -> ACT_SPEDAL turned OFF + Reset All Controllers (CC 121)
    {
        nl3::Nl3Engine eng;
        eng.prepare(SR);
        nl3::Program p = nl3::Program::soundInit();
        p.core[nl3::P_AENV_REL] = 12;
        eng.loadProgram(p, false);
        eng.setSustain(true);
        eng.noteOn(60, 100);
        eng.process(L.data(), R.data(), 512);
        eng.noteOff(60);
        eng.process(L.data(), R.data(), 512);
        eng.setParam(nl3::P_ACT_SPEDAL, 0);
        assertSilent(eng, "Sustain held -> ACT_SPEDAL OFF");

        eng.setParam(nl3::P_ACT_SPEDAL, 1);
        eng.setSustain(true);
        eng.noteOn(64, 100);
        eng.process(L.data(), R.data(), 512);
        eng.noteOff(64);
        eng.process(L.data(), R.data(), 512);
        eng.resetControllers();
        assertSilent(eng, "Sustain held -> CC 121 Reset All Controllers");
    }

    // 9. Poly Legato preserves finger-held chords (never hijacks held note) and releases cleanly
    {
        nl3::Nl3Engine eng;
        eng.prepare(SR);
        nl3::Program p = nl3::Program::soundInit();
        p.core[nl3::P_MONO_MODE] = 0;
        p.core[nl3::P_LEGATO_MODE] = 1;
        p.core[nl3::P_AENV_REL] = 12;
        eng.loadProgram(p, false);
        eng.noteOn(60, 100);
        eng.noteOn(64, 100);
        eng.noteOn(67, 100);
        eng.process(L.data(), R.data(), 256);
        CHECK(eng.getTelemetry().activeLogicalNotes == 3, "Poly Legato must allow 3-note finger-held chord without hijacking");
        eng.noteOff(60);
        eng.noteOff(64);
        eng.noteOff(67);
        assertSilent(eng, "Poly Legato 3-note chord release");
    }

    // 10. Live multi-mode switching stress test (deterministic PRNG)
    {
        nl3::Nl3Engine eng;
        eng.prepare(SR);
        nl3::Program p = nl3::Program::soundInit();
        p.core[nl3::P_AENV_REL] = 12;
        eng.loadProgram(p, false);
        uint32_t s = 0x13579BDFU;
        auto nextU = [&]() noexcept {
            s ^= s << 13; s ^= s >> 17; s ^= s << 5;
            return s;
        };
        bool down[128] = {};
        bool sus = false;
        for (int step = 0; step < 300; ++step) {
            const uint32_t r = nextU() % 100U;
            if (r < 8U) {
                sus = !sus;
                eng.setSustain(sus);
            }
            if (r >= 8U && r < 18U) {
                const uint32_t w = nextU() % 4U;
                if (w == 0U) eng.setParam(nl3::P_MONO_MODE, static_cast<int>(nextU() & 1U));
                if (w == 1U) eng.setParam(nl3::P_LEGATO_MODE, static_cast<int>(nextU() & 1U));
                if (w == 2U) eng.setParam(nl3::P_ARP_RUN, static_cast<int>(nextU() & 1U));
                if (w == 3U) eng.setParam(nl3::P_CHORD_MEM, static_cast<int>(nextU() & 1U));
            }
            if (r >= 18U && r < 60U) {
                const int n = 48 + static_cast<int>(nextU() % 24U);
                eng.noteOn(n, 100);
                down[n] = true;
            }
            if (r >= 60U) {
                const int n = 48 + static_cast<int>(nextU() % 24U);
                if (down[n]) {
                    eng.noteOff(n);
                    down[n] = false;
                }
            }
            eng.process(L.data(), R.data(), 256);
        }
        eng.setSustain(false);
        for (int n = 0; n < 128; ++n) {
            if (down[n])
                eng.noteOff(n);
        }
        assertSilent(eng, "300-step multi-mode switching stress");
    }

    // 11. Mono MPE notes released on their own channels
    {
        nl3::Nl3Engine eng;
        eng.prepare(SR);
        nl3::Program p = nl3::Program::soundInit();
        p.core[nl3::P_MONO_MODE] = 1;
        p.core[nl3::P_AENV_REL] = 12;
        eng.loadProgram(p, false);
        eng.noteOnChannel(60, 100, 2);
        eng.process(L.data(), R.data(), 512);
        eng.noteOffChannel(60, 2);
        eng.noteOnChannel(64, 100, 3);
        eng.process(L.data(), R.data(), 512);
        eng.noteOffChannel(64, 3);
        assertSilent(eng, "Mono MPE note-offs on channels 2 and 3");
        CHECK(eng.getTelemetry().heldNotesLo == 0, "MPE note-offs must clear the held keys");
    }

    // 12. A mono retarget moves the voice to the new note's MPE channel
    {
        nl3::Nl3Engine eng;
        eng.prepare(SR);
        nl3::Program p = nl3::Program::soundInit();
        p.core[nl3::P_MONO_MODE] = 1;
        eng.loadProgram(p, false);
        eng.noteOnChannel(60, 100, 2);
        eng.noteOnChannel(64, 100, 3);
        eng.setMpeChannelBend(3, 7.0);
        for (int b = 0; b < 8; ++b)
            eng.process(L.data(), R.data(), 512);
        std::vector<double> x;
        for (int b = 0; b < 16; ++b) {
            eng.process(L.data(), R.data(), 512);
            x.insert(x.end(), L.begin(), L.end());
        }
        CHECK(computeDftMag(x, SR, 493.88) > 4.0 * computeDftMag(x, SR, 329.63),
              "Channel 3 bend must move the retargeted voice from E4 to B4");
    }
}

void testAll256AlanPatchesAndBlockSize(const fs::path &presetsDir)
{
    const fs::path banks[2] = {presetsDir / "Alan_M_NL3_rev3.syx", presetsDir / "Alan_M_NL2_for_NL3.syx"};
    int totalTested = 0;
    double maxPeakAll = 0.0;

    for (const double sr : {44100.0, 96000.0}) {
        nl3::Nl3Engine eng;
        eng.prepare(sr);
        const int block = (sr > 50000.0) ? 1024 : 512;
        std::vector<float> L(static_cast<size_t>(block)), R(static_cast<size_t>(block));

        for (int b = 0; b < 2; ++b) {
            std::vector<uint8_t> bytes;
            CHECK(readFileBytes(banks[b], bytes), "Read bank failed");
            std::vector<nl3::BankEntry> entries;
            CHECK(nl3::loadSyxOrMidBank(bytes.data(), bytes.size(), entries), "Load bank failed");

            for (const auto &entry : entries) {
                eng.loadProgram(entry.program);
                eng.setParam(nl3::P_QUALITY, 1); // HQ 2x
                eng.noteOn(48, 105);
                eng.noteOn(60, 110);
                eng.noteOn(67, 100);
                double patchPeak = 0.0;
                for (int blk = 0; blk < 6; ++blk) {
                    eng.process(L.data(), R.data(), block);
                    for (int i = 0; i < block; ++i) {
                        const float sL = L[static_cast<size_t>(i)];
                        const float sR = R[static_cast<size_t>(i)];
                        CHECK(std::isfinite(sL) && std::isfinite(sR),
                              "Non-finite audio on patch " + std::string(entry.program.name));
                        patchPeak = std::max(patchPeak, static_cast<double>(std::max(std::abs(sL), std::abs(sR))));
                    }
                }
                CHECK(patchPeak < 1.0, "Patch exceeded 0 dBFS: " + std::string(entry.program.name));
                maxPeakAll = std::max(maxPeakAll, patchPeak);
                eng.noteOff(48);
                eng.noteOff(60);
                eng.noteOff(67);
                eng.process(L.data(), R.data(), block);
                ++totalTested;
            }
        }
    }

    // Block-size independence check (64 vs 512 must match closely)
    {
        nl3::Nl3Engine e64, e512;
        e64.prepare(48000.0);
        e512.prepare(48000.0);
        nl3::Program p = nl3::Program::fmInit();
        p.core[nl3::P_OSCMOD_AMT] = 48;
        p.core[nl3::P_OSC1_FM_AMT] = 35;
        p.core[nl3::P_NL3_UNISON] = 1;
        e64.loadProgram(p);
        e512.loadProgram(p);
        e64.noteOn(60, 100);
        e512.noteOn(60, 100);
        std::vector<float> L64(2048), R64(2048), L512(2048), R512(2048);
        for (int off = 0; off < 2048; off += 64)
            e64.process(L64.data() + off, R64.data() + off, 64);
        for (int off = 0; off < 2048; off += 512)
            e512.process(L512.data() + off, R512.data() + off, 512);
        double maxDiff = 0.0;
        for (int i = 0; i < 2048; ++i) {
            maxDiff = std::max(maxDiff, static_cast<double>(std::abs(L64[static_cast<size_t>(i)] - L512[static_cast<size_t>(i)])));
            maxDiff = std::max(maxDiff, static_cast<double>(std::abs(R64[static_cast<size_t>(i)] - R512[static_cast<size_t>(i)])));
        }
        CHECK(maxDiff < 1e-5, "Block-size 64 vs 512 mismatch: " + std::to_string(maxDiff));
    }

    // A Square LFO back at 0 must restore the base value at once, so 8-sample blocks match 512-sample blocks
    {
        auto blockGridDiff = [](const nl3::Program &p) {
            auto e8 = std::make_unique<nl3::Nl3Engine>();
            auto e512 = std::make_unique<nl3::Nl3Engine>();
            e8->prepare(48000.0);
            e512->prepare(48000.0);
            e8->loadProgram(p);
            e512->loadProgram(p);
            e8->noteOn(60, 100);
            e512->noteOn(60, 100);
            std::vector<float> L8(4096), R8(4096), L512(4096), R512(4096);
            for (int off = 0; off < 4096; off += 8)
                e8->process(L8.data() + off, R8.data() + off, 8);
            for (int off = 0; off < 4096; off += 512)
                e512->process(L512.data() + off, R512.data() + off, 512);
            double maxDiff = 0.0;
            for (size_t i = 0; i < L8.size(); ++i)
                maxDiff = std::max({maxDiff, std::abs(static_cast<double>(L8[i]) - L512[i]),
                                    std::abs(static_cast<double>(R8[i]) - R512[i])});
            return maxDiff;
        };
        nl3::Program shapes = nl3::Program::soundInit();
        shapes.core[nl3::P_OSC1_WAVE] = 1;
        shapes.core[nl3::P_LFO1_WAVE] = 2;
        shapes.core[nl3::P_LFO1_RATE] = 120;
        shapes.core[nl3::P_LFO1_DEST] = 8;
        shapes.core[nl3::P_LFO1_AMT] = 100;
        const double shapeDiff = blockGridDiff(shapes);
        CHECK(shapeDiff < 1e-5, "Square LFO to Shape1+2 depends on the block size: " + std::to_string(shapeDiff));

        nl3::Program filter2 = nl3::Program::soundInit();
        filter2.core[nl3::P_FILT_MODE] = 1;
        filter2.core[nl3::P_FILT_FREQ1] = 64;
        filter2.core[nl3::P_LFO1_WAVE] = 2;
        filter2.core[nl3::P_LFO1_RATE] = 120;
        filter2.core[nl3::P_LFO1_DEST] = 4;
        filter2.core[nl3::P_LFO1_AMT] = 100;
        filter2.core[nl3::P_LFO2_WAVE] = 2;
        filter2.core[nl3::P_LFO2_RATE] = 117;
        filter2.core[nl3::P_LFO2_DEST] = 10;
        filter2.core[nl3::P_LFO2_AMT] = 100;
        const double filterDiff = blockGridDiff(filter2);
        CHECK(filterDiff < 1e-5, "Square LFO to Filter 2 and Res depends on the block size: " + std::to_string(filterDiff));
    }

    // A CC7 step from half to full volume at a block boundary ramps the gain
    {
        auto stepped = std::make_unique<nl3::Nl3Engine>();
        auto held = std::make_unique<nl3::Nl3Engine>();
        std::vector<float> sL(4096), sR(4096), hL(4096), hR(4096);
        for (auto *e : {stepped.get(), held.get()}) {
            e->prepare(48000.0);
            e->loadProgram(nl3::Program::soundInit());
            e->setCcVolume(0.5);
            e->noteOn(60, 100);
        }
        for (int off = 0; off < 4096; off += 256) {
            if (off == 2048)
                stepped->setCcVolume(1.0);
            stepped->process(sL.data() + off, sR.data() + off, 256);
            held->process(hL.data() + off, hR.data() + off, 256);
        }
        double steppedSum = 0.0, heldSum = 0.0;
        for (int i = 2048; i < 2056; ++i) {
            steppedSum += std::abs(sL[static_cast<size_t>(i)]);
            heldSum += std::abs(hL[static_cast<size_t>(i)]);
        }
        const double jump = steppedSum / std::max(heldSum, 1e-12);
        CHECK(heldSum > 1e-4 && jump < 1.1, "CC7 step jumps the output gain by " + std::to_string(jump) + "x in 8 samples");
    }

    // Program 1:001 (DIST LP) plays at the same level at 44.1, 48, 96 and 192 kHz
    {
        std::vector<uint8_t> bytes;
        std::vector<nl3::BankEntry> entries;
        CHECK(readFileBytes(banks[0], bytes) && nl3::loadSyxOrMidBank(bytes.data(), bytes.size(), entries) && !entries.empty(),
              "Load bank 1 failed");
        double lo = 1e9, hi = -1e9;
        std::string levels;
        for (const double sr : {44100.0, 48000.0, 96000.0, 192000.0}) {
            auto e = std::make_unique<nl3::Nl3Engine>();
            e->prepare(sr);
            e->loadProgram(entries.front().program);
            for (const int note : {48, 60, 64})
                e->noteOn(note, 100);
            const int n = static_cast<int>(sr);
            std::vector<float> L(static_cast<size_t>(n)), R(static_cast<size_t>(n));
            for (int off = 0; off < n; off += 256)
                e->process(L.data() + off, R.data() + off, std::min(256, n - off));
            double sum = 0.0;
            for (int i = n / 4; i < n; ++i)
                sum += 0.5 * (static_cast<double>(L[static_cast<size_t>(i)]) * L[static_cast<size_t>(i)]
                              + static_cast<double>(R[static_cast<size_t>(i)]) * R[static_cast<size_t>(i)]);
            const double db = 10.0 * std::log10(sum / (n - n / 4) + 1e-30);
            lo = std::min(lo, db);
            hi = std::max(hi, db);
            levels += " " + std::to_string(db);
        }
        std::printf("  Program 1:001 level at 44.1/48/96/192 kHz (dB):%s\n", levels.c_str());
        CHECK(hi - lo < 0.3, "Program 1:001 level depends on the sample rate (44.1/48/96/192 kHz dB):" + levels);
    }

    std::printf("  256-patch sweep (44.1k + 96k): %d renders finite, maxPeak=%.4f (< 1.0)\n", totalTested, maxPeakAll);
}

void testAnalogStack()
{
    CHECK(nl3::AnalogUnison{}.model == 1, "AnalogUnison default model must be 1 (Analog 60%)");
    const double p2L = nl3::tables::stackPanPosition(0, 2, 100.0);
    const double p2R = nl3::tables::stackPanPosition(1, 2, 100.0);
    const double meanPan2 = 0.5 * (p2L * p2L + p2R * p2R);
    CHECK(std::abs(p2L + 0.70710678) < 1e-6 && std::abs(p2R - 0.70710678) < 1e-6
              && std::abs(meanPan2 - 0.5) < 1e-5,
          "2-voice stack pan must be +-0.70710678 with mean(pan^2) = 0.500");

    auto render = [](int count, int model, double body, bool fm) {
        auto engine = std::make_unique<nl3::Nl3Engine>();
        engine->prepare(48000.0);
        auto p = fm ? nl3::Program::fmInit() : nl3::Program::soundInit();
        p.core[nl3::P_NL3_UNISON] = count == 1;
        p.core[nl3::P_NL2_UNISON] = count > 1;
        p.core[nl3::P_NL2_STACK] = count;
        p.core[nl3::P_NL2_UNISON_DETUNE] = 22;
        p.core[nl3::P_NL2_SPREAD] = 0;
        p.core[nl3::P_AENV_ATK] = 0;
        p.core[nl3::P_AENV_SUS] = 127;
        p.core[nl3::P_QUALITY] = 0;
        engine->loadProgram(p, false);
        nl3::ExtendedVoiceConfig cfg;
        cfg.unison = {model, 1.0, body};
        engine->setExtendedConfig(cfg);
        engine->noteOn(60, 100);
        std::vector<float> l(96000), r(96000);
        engine->process(l.data(), r.data(), 96000);
        return l;
    };
    const double classic = unison_test::dipDb(render(8, 0, 1.0, false));
    const double analog = unison_test::dipDb(render(8, 1, 1.0, false));
    CHECK(analog > -7.0 && analog > classic, "Analog stack dip " + std::to_string(analog));
    CHECK(render(1, 1, 1.0, false) == render(1, 0, 1.0, false), "Preserve the separate NL3 ensemble");
    CHECK(render(4, 1, 1.0, true) == render(4, 1, 0.0, true), "Preserve FM spectra with Body enabled");
}

void testUnisonStackAudioQuality()
{
    constexpr double SR = 44100.0;

    // 1. Irrational asymmetric center-clustered detune spacing (strictly monotonic, no exact mirror lockstep)
    {
        double prev = -1e9;
        for (int i = 0; i < 8; ++i) {
            const double d = nl3::tables::stackDetuneCents(i, 8, 48.0);
            CHECK(d > prev, "stackDetuneCents must be strictly monotonic across stack voices");
            prev = d;
        }
        const double d0 = nl3::tables::stackDetuneCents(0, 8, 48.0);
        const double d7 = nl3::tables::stackDetuneCents(7, 8, 48.0);
        CHECK(std::abs(d0 + d7) > 0.1, "Outer stack detune pairs must be asymmetric to prevent lockstep phasing");
        CHECK(std::abs(nl3::tables::stackDetuneCents(3, 7, 48.0)) < 1e-9,
              "Odd stack center voice must stay anchored at 0 cents");
    }

    // 2. Attack fundamental preservation: random uncorrelated phases must NOT cancel fundamental at note onset
    auto avgOnsetFund = [&](int stackCount) {
        nl3::Nl3Engine eng;
        eng.prepare(SR);
        nl3::Program p = nl3::Program::soundInit();
        p.core[nl3::P_NL2_UNISON] = (stackCount > 1) ? 1 : 0;
        p.core[nl3::P_NL2_STACK] = stackCount;
        p.core[nl3::P_NL2_UNISON_DETUNE] = 32;
        p.core[nl3::P_NL2_SPREAD] = 100;
        p.core[nl3::P_AENV_ATK] = 0;
        p.core[nl3::P_AENV_REL] = 5;
        p.core[nl3::P_FILT_FREQ1] = 127;
        p.core[nl3::P_QUALITY] = 0;
        eng.loadProgram(p, false);

        constexpr int ONSET_N = 1024;
        std::vector<float> L(ONSET_N), R(ONSET_N);
        std::vector<double> dL(ONSET_N), dR(ONSET_N);
        double sumMag = 0.0;
        constexpr int TRIALS = 6;
        for (int t = 0; t < TRIALS; ++t) {
            eng.panic();
            eng.noteOn(60, 100);
            eng.process(L.data(), R.data(), ONSET_N);
            for (int i = 0; i < ONSET_N; ++i) {
                dL[static_cast<size_t>(i)] = static_cast<double>(L[static_cast<size_t>(i)]);
                dR[static_cast<size_t>(i)] = static_cast<double>(R[static_cast<size_t>(i)]);
            }
            sumMag += 0.5 * (computeDftMag(dL, SR, 261.625565) + computeDftMag(dR, SR, 261.625565));
        }
        return sumMag / static_cast<double>(TRIALS);
    };

    const double fund1 = avgOnsetFund(1);
    const double fund4 = avgOnsetFund(4);
    const double fund8 = avgOnsetFund(8);
    const double fund24 = avgOnsetFund(24);
    CHECK(fund4 > fund1 * 0.45 && fund8 > fund1 * 0.45 && fund24 > fund1 * 0.45,
          "Unison stack attack fundamental must not suffer k/N phase cancellation");

    // 3. Sustained RMS stability, loudness parity, stereo width & mono compatibility (Classic & default Analog 60%)
    auto measureStack = [&](int stackCount, bool nl3UnisonOn, int unisonModel = 0) {
        nl3::Nl3Engine eng;
        eng.prepare(SR);
        nl3::ExtendedVoiceConfig cfg;
        cfg.unison.model = unisonModel;
        eng.setExtendedConfig(cfg);
        nl3::Program p = nl3::Program::soundInit();
        p.core[nl3::P_NL3_UNISON] = nl3UnisonOn ? 1 : 0;
        p.core[nl3::P_NL3_UNISON_DETUNE] = 36;
        p.core[nl3::P_NL2_UNISON] = (stackCount > 1) ? 1 : 0;
        p.core[nl3::P_NL2_STACK] = stackCount;
        p.core[nl3::P_NL2_UNISON_DETUNE] = 36;
        p.core[nl3::P_NL2_SPREAD] = 100;
        p.core[nl3::P_AENV_ATK] = 0;
        p.core[nl3::P_FILT_FREQ1] = 127;
        p.core[nl3::P_QUALITY] = 0;
        eng.loadProgram(p, false);
        eng.noteOn(60, 100);

        constexpr int TOTAL = 65536;
        constexpr int FRAME = 2048;
        std::vector<float> L(TOTAL), R(TOTAL);
        for (int off = 0; off < TOTAL; off += 512)
            eng.process(L.data() + off, R.data() + off, 512);

        double sumL2 = 0.0, sumM2 = 0.0, sumS2 = 0.0;
        double minFrameRms = 1e9, sumFrameRms = 0.0;
        int nFrames = 0;
        for (int off = 4096; off + FRAME <= TOTAL; off += FRAME) {
            double fE = 0.0;
            for (int i = 0; i < FRAME; ++i) {
                const double l = static_cast<double>(L[static_cast<size_t>(off + i)]);
                const double r = static_cast<double>(R[static_cast<size_t>(off + i)]);
                const double m = 0.5 * (l + r);
                const double s = 0.5 * (l - r);
                sumL2 += l * l;
                sumM2 += m * m;
                sumS2 += s * s;
                fE += 0.5 * (l * l + r * r);
            }
            const double fr = std::sqrt(fE / static_cast<double>(FRAME));
            minFrameRms = std::min(minFrameRms, fr);
            sumFrameRms += fr;
            ++nFrames;
        }
        const double meanFrameRms = sumFrameRms / static_cast<double>(std::max(1, nFrames));
        const double nSamp = static_cast<double>(nFrames * FRAME);
        struct Stats { double rmsL; double minToMean; double sideRatio; double monoRatio; };
        return Stats{
            std::sqrt(sumL2 / nSamp),
            minFrameRms / std::max(1e-9, meanFrameRms),
            std::sqrt(sumS2 / std::max(1e-12, sumL2)),
            std::sqrt(sumM2 / std::max(1e-12, sumL2))
        };
    };

    const auto s1 = measureStack(1, false);
    const auto s8 = measureStack(8, false);
    const auto s24 = measureStack(24, false);
    const auto s8Both = measureStack(8, true);

    std::printf("  Unison quality: fund1=%.4f fund4=%.4f fund8=%.4f fund24=%.4f | "
                "s1(rms=%.4f min=%.3f) s8(rms=%.4f min=%.3f side=%.3f mono=%.3f) "
                "s24(rms=%.4f min=%.3f side=%.3f mono=%.3f) both(side=%.3f)\n",
                fund1, fund4, fund8, fund24,
                s1.rmsL, s1.minToMean,
                s8.rmsL, s8.minToMean, s8.sideRatio, s8.monoRatio,
                s24.rmsL, s24.minToMean, s24.sideRatio, s24.monoRatio,
                s8Both.sideRatio);

    CHECK(s8.rmsL > s1.rmsL * 0.70 && s8.rmsL < s1.rmsL * 1.30, "8-voice stack loudness must stay matched to 1-voice");
    CHECK(s24.rmsL > s1.rmsL * 0.70 && s24.rmsL < s1.rmsL * 1.30, "24-voice stack loudness must stay matched to 1-voice");
    CHECK(s8.minToMean > 0.60 && s24.minToMean > 0.65, "Sustained unison stack must stay free of deep phaser dropout valleys");
    CHECK(s8.sideRatio > 0.45 && s24.sideRatio > 0.45, "Unison stack with 100% Spread must deliver wide stereo image");
    CHECK(s8.monoRatio > 0.50 && s24.monoRatio > 0.50, "Unison stack must retain solid mono compatibility");
    CHECK(s8Both.sideRatio > 0.45, "Layering classic NL3 UNISON over Unison Stack must preserve wide stereo separation");

    const auto s8Analog = measureStack(8, false, nl3::AnalogUnison{}.model);
    CHECK(s8Analog.minToMean > 0.78 && s8Analog.sideRatio > 0.28 && s8Analog.monoRatio > 0.85,
          "Default Analog 60% stack must steady fundamental while keeping stereo width");
}

void benchmarkCpuRtf()
{
    constexpr double SR = 48000.0;
    constexpr int BLOCK = 512;
    constexpr int BLOCKS = 40; // ~0.427 s of audio
    const double audioSec = static_cast<double>(BLOCK * BLOCKS) / SR;

    auto bench = [&](const char *label, int voices, int stack, int quality) {
        nl3::Nl3Engine eng;
        eng.prepare(SR);
        nl3::Program p = nl3::Program::fmInit();
        p.core[nl3::P_OSCMOD_AMT] = 42;
        p.core[nl3::P_OSC1_FM_AMT] = 35;
        p.core[nl3::P_OSC2_FM_AMT] = 40;
        p.core[nl3::P_NL3_UNISON] = 1;
        p.core[nl3::P_NL2_UNISON] = (stack > 1) ? 1 : 0;
        p.core[nl3::P_NL2_STACK] = stack;
        eng.loadProgram(p);
        eng.setParam(nl3::P_QUALITY, quality);
        for (int i = 0; i < voices; ++i)
            eng.noteOn(36 + i, 100);
        std::vector<float> L(BLOCK), R(BLOCK);
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < BLOCKS; ++b)
            eng.process(L.data(), R.data(), BLOCK);
        const auto t1 = std::chrono::steady_clock::now();
        const double elapsed = std::chrono::duration<double>(t1 - t0).count();
        const double rtf = elapsed / audioSec;
        std::printf("  CPU RTF [%s]: %.4f (%.1f%% of 1 core, RMS=%.4f)\n",
                    label, rtf, rtf * 100.0, computeRms(L));
        const double maxRtf = (voices * stack > 24) ? 2.5 : 1.0;
        CHECK(rtf < maxRtf, std::string("CPU RTF too high for ") + label);
    };

    bench("24 voices Standard 1x", 24, 1, 0);
    bench("24 voices HQ 2x",       24, 1, 1);
    bench("1 note x 24-stack HQ",   1, 24, 1);
    bench("4 notes x 24-stack 1x",  4, 24, 0);
}

} // namespace

int main(int argc, char **argv)
{
    fs::path presetsDir = fs::path(argv[0]).parent_path().parent_path() / "presets";
    if (!fs::exists(presetsDir))
        presetsDir = fs::current_path() / "presets";
    if (argc >= 3 && std::string(argv[1]) == "--presets")
        presetsDir = argv[2];

    testOscillatorsAndFm();
    testFilters();
    testModulationAndMorphPolarities();
    testDualUnisonChordMonoAndArp();
    testHostArpTiming();
    testNoHangingNotes();
    testUnisonStackAudioQuality();
    testAnalogStack();
    testAll256AlanPatchesAndBlockSize(presetsDir);
    {
        using namespace nl3;
        // Regression: Classic 4-pole ladder must not clamp warped g1/g4 at 0.92 (~10.4 kHz @ 44.1 kHz)
        Nl3Filter flt;
        flt.prepare(44100.0);
        FilterInputs fi;
        fi.filtMode = 0; fi.filt1Type = 4; fi.filt1Slope = 2; fi.freq1Hz = 18000.0; fi.res01 = 0.0;
        double e = 0.0;
        int cnt = 0;
        for (int i = 0; i < 4096; ++i) {
            const double y = flt.process(0.1 * std::sin(tables::TWO_PI * 15000.0 * i / 44100.0), fi);
            if (i > 1024) { e += y * y; ++cnt; }
        }
        const double gainDb = 20.0 * std::log10(std::sqrt(2.0 * e / cnt) / 0.1 + 1e-12);
        CHECK(gainDb > -10.0, "Classic ladder fc=18kHz overly attenuated 15kHz at 44.1kHz");

        // Regression: DM oscillator must advance once per sample even when filtBypass=1
        auto dmFreq = [](int bypass) {
            DualOscillator osc;
            osc.prepare(44100.0);
            osc.reset(1, false);
            OscModInputs oi;
            oi.osc1FreqHz = 0.5; oi.osc1Wave = 1; oi.osc1Shape = 0.0; oi.muteOsc2 = true;
            oi.oscModType = 0; oi.oscModAmt = 64.0; oi.voiceNote = 60.0; oi.oscMix = 0.0; oi.filtBypass = bypass;
            std::vector<double> sig(8192);
            for (int i = 0; i < 8192; ++i) {
                const auto o = osc.process(oi);
                sig[i] = o.toFilter + o.bypassFilter;
            }
            std::vector<double> zc;
            for (int i = 100; i < 8192; ++i)
                if (sig[i - 1] <= 0.0 && sig[i] > 0.0)
                    zc.push_back((i - 1) - sig[i - 1] / (sig[i] - sig[i - 1]));
            return zc.size() >= 4 ? 44100.0 * (zc.size() - 1) / (zc.back() - zc.front()) : 0.0;
        };
        const double f0 = dmFreq(0), f1 = dmFreq(1);
        CHECK(f0 > 200.0 && std::abs(f1 - f0) < 1.0, "DM oscillator pitch doubled under filtBypass=1");

        // Regression: fastExp2 accuracy across [-20, 20]
        double maxExpRel = 0.0;
        for (int i = -2000; i <= 2000; ++i) {
            const double x = i * 0.01;
            const double ref = std::exp2(x);
            maxExpRel = std::max(maxExpRel, std::abs(tables::fastExp2(x) - ref) / ref);
        }
        CHECK(maxExpRel < 1e-8, "tables::fastExp2 relative error exceeded 1e-8");

        // Regression: Noise3 spectral density stays sample-rate invariant (44.1 vs 96 kHz, 6 kHz LP)
        auto noise3LpRms = [](double sr) {
            DualOscillator osc;
            osc.prepare(sr);
            osc.reset(42, false);
            OscModInputs oi;
            oi.muteOsc1 = true; oi.muteOsc2 = true; oi.oscMix = 127.0; oi.oscMixNoise = 1;
            const double g = 1.0 - std::exp(-tables::TWO_PI * 6000.0 / sr);
            double lp = 0.0, acc = 0.0;
            const int n = static_cast<int>(sr * 0.5);
            for (int i = 0; i < n; ++i) {
                lp += g * (osc.process(oi).toFilter - lp);
                if (i >= n / 4) acc += lp * lp;
            }
            return std::sqrt(acc / (n - n / 4));
        };
        const double n44 = noise3LpRms(44100.0), n96 = noise3LpRms(96000.0);
        const double nDiffDb = std::abs(20.0 * std::log10((n96 + 1e-12) / (n44 + 1e-12)));
        CHECK(nDiffDb < 0.6, "Noise3 band-limited RMS drifted across sample rates");

        // Regression: Filter envelope modulation must take effect on the very first block after reset()
        auto firstBlockFiltDiff = [](int fenvAmt) {
            auto eng = std::make_unique<Nl3Engine>();
            eng->prepare(44100.0);
            eng->reset();
            Program prg = Program::soundInit();
            prg.core[P_OSC1_WAVE] = 0; prg.core[P_OSCMIX] = 0;
            prg.core[P_FILT_FREQ1] = 10; prg.core[P_FENV_AMT] = fenvAmt;
            prg.core[P_FENV_ATK] = 0; prg.core[P_FENV_DEC] = 60; prg.core[P_FENV_SUS] = 127;
            prg.core[P_AENV_ATK] = 0; prg.core[P_AENV_SUS] = 127;
            eng->loadProgram(prg);
            eng->noteOn(60, 127);
            std::array<float, 64> l{}, r{};
            eng->process(l.data(), r.data(), 64);
            return l;
        };
        const auto fb0 = firstBlockFiltDiff(0);
        const auto fb1 = firstBlockFiltDiff(127);
        double maxFb16 = 0.0, maxFb64 = 0.0;
        for (int i = 0; i < 16; ++i) maxFb16 = std::max(maxFb16, std::abs(double(fb1[i]) - double(fb0[i])));
        for (int i = 0; i < 64; ++i) maxFb64 = std::max(maxFb64, std::abs(double(fb1[i]) - double(fb0[i])));
        CHECK(maxFb16 > 1e-4 && maxFb64 > 0.05, "Filter env modulation ignored on first block of new note");

        // Regression: hard sync suppresses dangling pre-BLEP / missing pre-reset post-BLEP at r=3.00
        auto syncAsrDb = [](int wave) {
            constexpr int kN = 16384;
            constexpr double sr = 48000.0;
            DualOscillator osc; osc.prepare(sr); osc.reset(1, false);
            OscModInputs oi;
            oi.osc1FreqHz = 880.0; oi.osc1Wave = wave; oi.osc1Sync = 1;
            oi.osc1SyncTune = (12.0 * std::log2(3.0)) * (127.0 / 48.0);
            oi.muteOsc2 = true;
            for (int i = 0; i < 2048; ++i) osc.process(oi);
            std::vector<double> re(kN), im(kN, 0.0);
            for (int i = 0; i < kN; ++i)
                re[i] = osc.process(oi).toFilter * 0.5 * (1.0 - std::cos(tables::TWO_PI * i / (kN - 1)));
            for (int i = 1, j = 0; i < kN; ++i) {
                int bit = kN >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit;
                if (i < j) std::swap(re[i], re[j]);
            }
            for (int len = 2; len <= kN; len <<= 1) {
                const double ang = -tables::TWO_PI / len, wr = std::cos(ang), wi = std::sin(ang);
                for (int i = 0; i < kN; i += len) {
                    double ur = 1.0, ui = 0.0;
                    for (int j = 0; j < len / 2; ++j) {
                        const double vr = re[i + j + len / 2] * ur - im[i + j + len / 2] * ui;
                        const double vi = re[i + j + len / 2] * ui + im[i + j + len / 2] * ur;
                        re[i + j + len / 2] = re[i + j] - vr; im[i + j + len / 2] = im[i + j] - vi;
                        re[i + j] += vr; im[i + j] += vi;
                        const double nr = ur * wr - ui * wi; ui = ur * wi + ui * wr; ur = nr;
                    }
                }
            }
            double sigP = 0.0, alP = 0.0;
            for (int k = 1; k < kN / 2; ++k) {
                const double f = k * sr / kN;
                if (f < 200.0 || f > 20000.0) continue;
                const double pwr = re[k] * re[k] + im[k] * im[k];
                const double near = std::round(f / 880.0) * 880.0;
                if (near >= 880.0 && std::abs(f - near) < 25.0) sigP += pwr; else alP += pwr;
            }
            return 10.0 * std::log10(alP / std::max(sigP, 1e-18));
        };
        CHECK(syncAsrDb(0) < -29.0 && syncAsrDb(1) < -30.0, "Hard-sync r=3.00 aliasing spike detected");

        // Regression: fastFloor / fastSin / fastCos / fastTanh double accuracy
        double maxSinErr = 0.0, maxTanhErr = 0.0;
        for (int i = -1000; i <= 1000; ++i) {
            const double x = i * 0.037;
            maxSinErr = std::max(maxSinErr, std::abs(tables::fastSin(x) - std::sin(x)));
            maxTanhErr = std::max(maxTanhErr, std::abs(tables::fastTanh(x * 0.6) - std::tanh(x * 0.6)));
        }
        CHECK(maxSinErr < 1e-9 && maxTanhErr < 2e-7, "fastSin/fastTanh accuracy drifted");
        CHECK(tables::fastFloor(-2.1) == -3.0 && tables::fastFloor(-2.0) == -2.0 && tables::fastFloor(2.9) == 2.0,
              "fastFloor rounding mismatch");

        // Regression: Nl3EnsembleStage invalidates cached detune/SR coefficients across prepare()
        Nl3Engine eSw, eFr;
        auto pr = Program::soundInit();
        eSw.prepare(44100.0); eSw.loadProgram(pr); eSw.setParam(P_NL3_UNISON, 1); eSw.setParam(P_NL3_UNISON_DETUNE, 73);
        eSw.noteOn(60, 100);
        std::vector<float> aL(512), aR(512), bL(512), bR(512);
        for (int i = 0; i < 4; ++i) eSw.process(aL.data(), aR.data(), 512);
        eSw.prepare(96000.0); eSw.noteOn(60, 100);
        eFr.prepare(96000.0); eFr.loadProgram(pr); eFr.setParam(P_NL3_UNISON, 1); eFr.setParam(P_NL3_UNISON_DETUNE, 73);
        eFr.noteOn(60, 100);
        float maxSrDiff = 0.0f;
        for (int i = 0; i < 4; ++i) {
            eSw.process(aL.data(), aR.data(), 512);
            eFr.process(bL.data(), bR.data(), 512);
            for (int k = 0; k < 512; ++k) {
                maxSrDiff = std::max(maxSrDiff, std::abs(aL[k] - bL[k]));
                maxSrDiff = std::max(maxSrDiff, std::abs(aR[k] - bR[k]));
            }
        }
        CHECK(maxSrDiff == 0.0f, "Nl3EnsembleStage cache mismatch across sample-rate switch");

        // NL3-001: OS v1.20 piecewise dyadic partialRatio() knots, midpoints, and Dual Sine FM modulator ratio
        struct PartialExpect { int idx; double ratio; };
        const PartialExpect partialChecks[] = {
            {0, 1.0 / 16.0}, {1, 1.0 / 16.0}, {2, 17.0 / 256.0}, {5, 20.0 / 256.0},
            {7, 12.0 / 128.0}, {11, 16.0 / 128.0}, {15, 12.0 / 64.0}, {19, 16.0 / 64.0},
            {21, 6.0 / 16.0}, {23, 8.0 / 16.0}, {24, 3.0 / 4.0}, {25, 1.0},
            {43, 10.0}, {127, 94.0}
        };
        for (const auto &pc : partialChecks) {
            const double r = tables::partialRatio(pc.idx);
            CHECK(std::abs(r - pc.ratio) < 1e-12, "partialRatio mismatch at index " + std::to_string(pc.idx));
            const double disp = tables::partialDisplayValue(pc.idx);
            const double expDisp = (pc.idx < 25) ? (-1.0 / pc.ratio) : pc.ratio;
            CHECK(std::abs(disp - expDisp) < 1e-12, "partialDisplayValue mismatch at index " + std::to_string(pc.idx));
        }
        auto checkOsc2DsModRatio = [](int modVal, double expectedRatio) {
            constexpr double sr = 48000.0;
            constexpr int n = 8192;
            DualOscillator osc;
            osc.prepare(sr);
            osc.reset(1, false);
            OscModInputs oi;
            oi.muteOsc1 = true;
            oi.oscMix = 127.0;
            oi.osc2Wave = 5;       // Dual Sine
            oi.osc2Sync = 0;       // Additive: carrier + modulator
            oi.osc2Shape = 127.0;  // Modulator audible at full level
            oi.osc2Partial = 1;
            oi.osc2BaseFreqHz = 800.0;
            oi.osc2CarrierPitch = 26.0; // bucketQuantize(26, 10, 0) = 2 -> 2.0x = 1600 Hz
            oi.osc2ModPitch = static_cast<double>(modVal);
            std::vector<double> buf(n);
            for (int i = 0; i < n; ++i)
                buf[static_cast<size_t>(i)] = osc.process(oi).toFilter;
            const double expectedModHz = 800.0 * expectedRatio;
            const double magAtMod = computeDftMag(buf, sr, expectedModHz);
            const double magAtOld = computeDftMag(buf, sr, 800.0 * (expectedRatio == 0.1875 ? (1.0 / 6.0) : (2.0 / 3.0)));
            CHECK(magAtMod > 0.3 && magAtMod > magAtOld * 3.0,
                  "Osc 2 Dual Sine FM modulator ratio mismatch at v=" + std::to_string(modVal));
        };
        checkOsc2DsModRatio(15, 0.1875);
        checkOsc2DsModRatio(24, 0.75);

        // NL3-002: OS v1.20 exact degree-8 envelope time law
        struct EnvExpect { double v; double sec; };
        const EnvExpect envChecks[] = {
            {0.0, 0.0005}, {18.0, 0.009670}, {27.0, 0.030567}, {36.0, 0.083588},
            {54.0, 0.456247}, {64.0, 1.022941}, {96.0, 8.721347}, {127.0, 45.0}
        };
        for (const auto &ec : envChecks) {
            CHECK(std::abs(tables::envTimeSeconds(ec.v) - ec.sec) < 2e-6,
                  "envTimeSeconds mismatch at v=" + std::to_string(static_cast<int>(ec.v)));
        }

        // NL3-003: OS v1.20 filterCutoffHz() 1 semitone/step (MIDI 8..135) and exact 1:1 KBT across 4 octaves
        CHECK(std::abs(tables::filterCutoffHz(0.0) - 12.976) < 0.02, "filterCutoffHz(0) mismatch");
        CHECK(std::abs(tables::filterCutoffHz(64.0) - 523.156) < 0.05, "filterCutoffHz(64) mismatch");
        CHECK(std::abs(tables::filterCutoffHz(127.0) - 19908.5) < 1.0, "filterCutoffHz(127) mismatch");
        for (int v = 0; v <= 115; v += 12) {
            const double ratio = tables::filterCutoffHz(static_cast<double>(v + 12)) / tables::filterCutoffHz(static_cast<double>(v));
            CHECK(std::abs(ratio - 2.0) < 1e-6, "filterCutoffHz octave ratio drifted from 2.0");
        }
        {
            // Verify 1:1 KBT tracking in Nl3Voice across 4 octaves (MIDI 36 -> 60 -> 84) via deterministic sine probe
            auto voiceGainAtNote = [](int midiNote, int filtFreq1, int probeMidi) {
                constexpr double sr = 48000.0;
                constexpr int n = 4096;
                Program vp = Program::soundInit();
                vp.core[P_OSC2_WAVE] = 3; // Pure sine
                vp.core[P_OSC2_KBT_OFF] = 1;
                vp.core[P_OSC2_COARSE] = probeMidi;
                vp.core[P_OSCMIX] = 127;
                vp.core[P_FILT_MODE] = 0;
                vp.core[P_FILT1_TYPE] = 0;
                vp.core[P_FILT1_SLOPE] = 1; // 12 dB LP
                vp.core[P_FILT_FREQ1] = filtFreq1;
                vp.core[P_FILT_RES] = 120;
                vp.core[P_FILT1_KBT] = 1;
                vp.core[P_AENV_ATK] = 0;
                vp.core[P_AENV_SUS] = 127;
                VoiceRenderContext ctx;
                ctx.highQuality2x = false;
                for (int s = 0; s < N_MORPH_SLOTS; ++s)
                    ctx.morphTarget[s] = resolveActiveMorphTarget(s, 0, 0, 3, 0, 0, 0);
                std::vector<double> zeros(n, 0.0), sumL(n, 0.0), sumR(n, 0.0);
                Nl3Voice voice;
                voice.prepare(sr);
                voice.startNote(0, midiNote, midiNote, 127, static_cast<double>(midiNote), 0.0, 0.0, 1.0, 7U, false, false, nullptr, vp, 1ULL);
                voice.processChunk(vp, ctx, zeros.data(), zeros.data(), zeros.data(), 0.0, sumL.data(), sumR.data(), n);
                double e = 0.0;
                for (int i = n / 2; i < n; ++i)
                    e += sumL[static_cast<size_t>(i)] * sumL[static_cast<size_t>(i)];
                return std::sqrt(e / static_cast<double>(n / 2));
            };
            for (const int note : {36, 60, 84}) {
                const int expectedProbe = 8 + 48 + (note - 36);
                const double gAt = voiceGainAtNote(note, 48, expectedProbe);
                const double gLo = voiceGainAtNote(note, 48, expectedProbe - 2);
                const double gHi = voiceGainAtNote(note, 48, expectedProbe + 2);
                CHECK(gAt > gLo * 1.5 && gAt > gHi * 1.5,
                      "KBT resonant peak misaligned at MIDI " + std::to_string(note)
                          + " (lo=" + std::to_string(gLo) + " at=" + std::to_string(gAt) + " hi=" + std::to_string(gHi) + ")");
            }
        }

        // NL3-004: HP-LP Series bounded peak + Multi Peak/Notch zero-delay stability and notch depth
        {
            constexpr double sr = 48000.0;
            constexpr int n = 4096;
            auto measureToneDb = [&](const FilterInputs &in, double freqHz, double amp) {
                Nl3Filter flt;
                flt.prepare(sr);
                double e = 0.0;
                int cnt = 0;
                for (int i = 0; i < n; ++i) {
                    const double y = flt.process(amp * std::sin(tables::TWO_PI * freqHz * i / sr), in);
                    if (i >= n / 2) {
                        e += y * y;
                        ++cnt;
                    }
                }
                const double rms = std::sqrt(e / std::max(1, cnt));
                const double inRms = amp * 0.7071067811865475;
                return 20.0 * std::log10((rms + 1e-12) / inRms);
            };

            // (a) HP-LP Series at f1=f2=1000 Hz, r=1.0 stays bounded (well below +46 dB / < 10.0 peak)
            FilterInputs hplp;
            hplp.filtMode = 1;
            hplp.filt2Type = 2;
            hplp.freq1Hz = 1000.0;
            hplp.freq2Hz = 1000.0;
            hplp.res01 = 1.0;
            const double hplpSmallDb = measureToneDb(hplp, 1000.0, 0.01);
            CHECK(hplpSmallDb < 26.0, "HP-LP Series small-signal gain at f1=f2, r=1.0 too high: " + std::to_string(hplpSmallDb));
            Nl3Filter hplpF;
            hplpF.prepare(sr);
            double hplpPeak = 0.0;
            for (int i = 0; i < n; ++i) {
                const double s = std::sin(tables::TWO_PI * 1000.0 * i / sr);
                hplpPeak = std::max(hplpPeak, std::abs(hplpF.process(s, hplp)));
            }
            CHECK(std::isfinite(hplpPeak) && hplpPeak < 4.5, "HP-LP Series large-signal peak unbounded: " + std::to_string(hplpPeak));

            // (b) Multi Peak at f1=1000, f2Param=100, r=1.0 attenuates Nyquist instead of peaking +17 dB
            FilterInputs mpk;
            mpk.filtMode = 1;
            mpk.filt2Type = 4;
            mpk.freq1Hz = 1000.0;
            mpk.freq2Param = 100.0;
            mpk.res01 = 1.0;
            const double mpkNyqDb = measureToneDb(mpk, sr * 0.49, 0.25);
            CHECK(mpkNyqDb < -5.0, "Multi Peak must attenuate Nyquist instead of peaking: " + std::to_string(mpkNyqDb));

            // (c) Multi Notch keeps deep notches (<= -30 dB) and aligned frequencies at r=0.5 and r=1.0
            auto findNotchDb = [&](double r, double expectedHz) {
                FilterInputs mnt;
                mnt.filtMode = 1;
                mnt.filt2Type = 5;
                mnt.freq1Hz = 1000.0;
                mnt.freq2Param = 100.0;
                mnt.res01 = r;
                return measureToneDb(mnt, expectedHz, 0.2);
            };
            CHECK(findNotchDb(0.5, 287.0) <= -30.0 && findNotchDb(0.5, 1000.0) <= -30.0 && findNotchDb(0.5, 3468.0) <= -30.0,
                  "Multi Notch r=0.5 notches must stay <= -30 dB at aligned frequencies");
            CHECK(findNotchDb(1.0, 302.0) <= -30.0 && findNotchDb(1.0, 1000.0) <= -30.0 && findNotchDb(1.0, 3312.0) <= -30.0,
                  "Multi Notch r=1.0 notches must stay <= -30 dB at aligned frequencies");
        }

        // NL3-005: smooth release tail across 10 ms windows (dry + NL3 ensemble + non-repeating ModEnv).
        {
            constexpr double sr = 48000.0;
            constexpr int kWin = 480;
            auto checkRelease = [](bool nl3EnsembleOn) {
                Nl3Engine eng;
                eng.prepare(sr);
                Program p = Program::soundInit();
                p.core[P_OSC1_WAVE] = 1;
                p.core[P_OSCMIX] = 0;
                p.core[P_FILT_FREQ1] = 127;
                p.core[P_FILT_RES] = 0;
                p.core[P_AENV_ATK] = 0;
                p.core[P_AENV_DEC] = 0;
                p.core[P_AENV_SUS] = 127;
                p.core[P_AENV_REL] = 48;
                p.core[P_MENV_MODE] = 1;
                p.core[P_MENV_REPEAT] = 0;
                p.core[P_MENV_ATK] = 0;
                p.core[P_MENV_DEC_REL] = 48;
                p.core[P_MENV_AMT] = 40;
                p.core[P_MENV_DEST] = 3;
                p.core[P_NL3_UNISON] = nl3EnsembleOn ? 1 : 0;
                eng.loadProgram(p, false);
                eng.noteOn(60, 110);
                std::vector<float> wL(kWin), wR(kWin);
                int warm = 0;
                while (warm < 25) {
                    eng.process(wL.data(), wR.data(), kWin);
                    warm++;
                }
                auto nextWinRms = [&]() {
                    eng.process(wL.data(), wR.data(), kWin);
                    double acc = 0.0;
                    int idx = 0;
                    while (idx < kWin) {
                        const double lVal = static_cast<double>(wL[static_cast<size_t>(idx)]);
                        const double rVal = static_cast<double>(wR[static_cast<size_t>(idx)]);
                        acc += 0.5 * (lVal * lVal + rVal * rVal);
                        idx++;
                    }
                    return static_cast<float>(std::sqrt(acc / static_cast<double>(kWin)));
                };
                float prevRms = nextWinRms();
                CHECK(prevRms > 0.03f, "NL3-005 sustained RMS too low");
                eng.noteOff(60);
                bool cliff = false;
                bool steepStep = false;
                bool sawDeepTail = false;
                int w = 0;
                while (w < 160) {
                    const float curRms = nextWinRms();
                    if (prevRms > 0.012589f && curRms < 3.1623e-5f)
                        cliff = true;
                    if (prevRms > 1e-3f && curRms < prevRms * 0.316f)
                        steepStep = true;
                    if (curRms > 0.0f && curRms < 5e-4f)
                        sawDeepTail = true;
                    prevRms = curRms;
                    w++;
                }
                CHECK(!cliff && !steepStep, "NL3-005 abrupt release cliff or step");
                CHECK(sawDeepTail, "NL3-005 missed smooth deep tail (0 < rms < 5e-4)");
                CHECK(eng.getTelemetry().activeVoices == 0 && prevRms == 0.0f,
                      "NL3-005 did not reach exact idle silence");
            };
            checkRelease(false);
            checkRelease(true);
        }
    }
    benchmarkCpuRtf();

    if (gFailures > 0) {
        std::fprintf(stderr, "engine_tests FAILED (%d failures)\n", gFailures);
        return 1;
    }
    std::printf("engine_tests PASSED\n");
    return 0;
}
