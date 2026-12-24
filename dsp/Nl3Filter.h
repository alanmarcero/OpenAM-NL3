/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
// Lead 3 Single (6 modes) and Multi (6 modes) ZDF filter section, including BP 6 dB Peak EQ, Classic, Dist LP, Multi Peak/Notch.
#pragma once
#include "Nl3Tables.h"
#include <algorithm>
#include <cmath>

namespace nl3
{

struct FilterInputs
{
    int filtMode = 0;      // 0=Single, 1=Multi
    int filt1Type = 0;     // 0=LP, 1=HP, 2=BP, 3=BR, 4=Classic, 5=Dist LP
    int filt1Slope = 2;    // 0=6dB, 1=12dB, 2=24dB
    int filt2Type = 0;     // 0=LP-BP Par, 1=LP-HP Par, 2=HP-LP Ser, 3=BP-BP Par, 4=Multi Peak, 5=Multi Notch
    double freq1Hz = 20000.0;
    double freq2Hz = 6000.0;
    double freq2Param = 100.0; // Raw 0..127 for Multi Peak/Notch spread
    double res01 = 0.0;        // 0..1
    double dist01 = 0.0;       // 0..1 (DIST LP overdrive)
    bool muteFilter = false;
};

class Nl3Filter
{
public:
    void prepare(double sampleRate) noexcept
    {
        sr_ = std::max(8000.0, sampleRate);
        invSr_ = 1.0 / sr_;
        maxFreq_ = std::min(20000.0, sr_ * 0.45);
        distSatEvery_ = std::max(1, static_cast<int>(std::lround(sr_ / 96000.0)));
        cachedF1_ = -1.0;
        cachedF2_ = -1.0;
        cachedLadG_ = -1.0;
        for (auto &ap : ap_)
            ap.invalidate();
    }

    void reset() noexcept
    {
        svf1_.reset();
        svf2_.reset();
        onePoleState_ = 0.0;
        for (double &s : ladder_)
            s = 0.0;
        for (auto &ap : ap_)
            ap.reset();
    }

    double process(double x, const FilterInputs &in) noexcept
    {
        if (in.muteFilter)
            return x;

        const double f1 = std::clamp(in.freq1Hz, 12.0, maxFreq_);
        const double f2 = std::clamp(in.freq2Hz, 12.0, maxFreq_);
        const double r = std::clamp(in.res01, 0.0, 1.0);

        if (in.filtMode == 0)
            return processSingle(x, f1, r, in.filt1Type, in.filt1Slope, std::clamp(in.dist01, 0.0, 1.0));
        return processMulti(x, f1, f2, in.freq2Param, r, in.filt2Type);
    }

private:
    struct ZdfSvf
    {
        double ic1 = 0.0;
        double ic2 = 0.0;
        double cachedG = -1.0;
        double cachedK = -1.0;
        double a1 = 1.0;
        double a2 = 0.0;
        double a3 = 0.0;
        int satCount = 0;

        void reset() noexcept
        {
            ic1 = 0.0;
            ic2 = 0.0;
            satCount = 0;
        }

        void prepareCoeffs(double g, double k) noexcept
        {
            if (g == cachedG && k == cachedK)
                return;
            cachedG = g;
            cachedK = k;
            a1 = 1.0 / (1.0 + g * (g + k));
            a2 = g * a1;
            a3 = g * a2;
        }

        struct Out { double lp, bp, hp, notch; };

        Out step(double x, double g, double k) noexcept
        {
            prepareCoeffs(g, k);
            const double v3 = x - ic2;
            const double v1 = a1 * ic1 + a2 * v3;
            const double v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0 * v1 - ic1;
            ic2 = 2.0 * v2 - ic2;
            const double hp = x - k * v1 - v2;
            return {v2, v1, hp, hp + v2};
        }

        // Nonlinear 12 dB LP with in-loop overdrive for DIST LP (Manual p. 89)
        double stepDistLp(double x, double g, double k, double dist01, int satEvery) noexcept
        {
            const double drive = 1.0 + 9.0 * dist01 * dist01;
            const double drivenIn = (dist01 > 0.001) ? (tables::fastTanh(x * drive) / tables::fastTanh(drive)) : x;
            prepareCoeffs(g, k);
            const double v3 = drivenIn - ic2;
            const double v1 = a1 * ic1 + a2 * v3;
            const double v2 = ic2 + a2 * ic1 + a3 * v3;
            // In-loop nonlinearity produces overtones above cutoff as shown on Manual p. 89
            const double satDrive = 1.0 + 4.5 * dist01;
            const double invSat = 1.0 / satDrive;
            ic1 = 2.0 * v1 - ic1;
            ic2 = 2.0 * v2 - ic2;
            // Clip the states at about 96 kHz, so the level does not change with the sample rate.
            if (++satCount >= satEvery) {
                satCount = 0;
                ic1 = tables::fastTanh(ic1 * satDrive) * invSat;
                ic2 = tables::fastTanh(ic2 * satDrive) * invSat;
            }
            const double postBoost = 1.0 + 0.55 * dist01;
            return tables::fastTanh(v2 * postBoost * (1.0 + 1.5 * dist01)) / tables::fastTanh(1.0 + 1.5 * dist01);
        }
    };

    // 2nd-order 180-degree phase-shift allpass section for Multi Peak / Multi Notch (Manual pp. 95-96)
    struct Allpass2
    {
        double z1 = 0.0;
        double z2 = 0.0;
        double cachedW0 = -1.0;
        double cachedQ = -1.0;
        double b0 = 0.0;
        double b1 = 0.0;

        void reset() noexcept
        {
            z1 = 0.0;
            z2 = 0.0;
        }

        void invalidate() noexcept
        {
            cachedW0 = -1.0;
            cachedQ = -1.0;
        }

        void prepareCoeffs(double w0, double q) noexcept
        {
            if (w0 == cachedW0 && q == cachedQ)
                return;
            cachedW0 = w0;
            cachedQ = q;
            const double sn = std::sin(w0);
            const double cs = std::cos(w0);
            const double alpha = sn / (2.0 * q);
            const double invA0 = 1.0 / (1.0 + alpha);
            b0 = (1.0 - alpha) * invA0;
            b1 = (-2.0 * cs) * invA0;
        }

        double step(double x) noexcept
        {
            const double y = b0 * x + z1;
            z1 = flushDn(b1 * x - b1 * y + z2);
            z2 = flushDn(x - b0 * y);
            return y;
        }
    };

    static inline double flushDn(double x) noexcept { return std::abs(x) < 1e-30 ? 0.0 : x; }

    // C1 soft limiter: exact unity inside [-1.5, 1.5], asymptotically bounded to (-4.0, 4.0).
    static inline double softLimit(double v) noexcept
    {
        constexpr double THRESH = 1.5;
        constexpr double HEADROOM = 2.5;
        const double a = std::abs(v);
        if (a <= THRESH)
            return v;
        const double sat = THRESH + HEADROOM * tables::fastTanh((a - THRESH) * (1.0 / HEADROOM));
        return v > 0.0 ? sat : -sat;
    }

    static inline double fastTan(double x) noexcept
    {
        if (x < 0.6) {
            const double x2 = x * x;
            return x * (945.0 - x2 * (105.0 - x2)) / (945.0 - x2 * (420.0 - 15.0 * x2));
        }
        return std::tan(x);
    }

    inline double warpF1(double f1) noexcept
    {
        if (f1 != cachedF1_) {
            cachedF1_ = f1;
            cachedG1_ = fastTan(tables::PI * f1 * invSr_);
        }
        return cachedG1_;
    }

    inline double warpF2(double f2) noexcept
    {
        if (f2 != cachedF2_) {
            cachedF2_ = f2;
            cachedG2_ = fastTan(tables::PI * f2 * invSr_);
        }
        return cachedG2_;
    }

    double resPow75(double r) noexcept
    {
        if (r != cachedR75_) {
            cachedR75_ = r;
            cachedRPow75_ = std::pow(r, 0.75);
        }
        return cachedRPow75_;
    }

    double resPow65(double r) noexcept
    {
        if (r != cachedR65_) {
            cachedR65_ = r;
            cachedRPow65_ = std::pow(r, 0.65);
        }
        return cachedRPow65_;
    }

    double svfDamping(double r) noexcept
    {
        // Q=0.5 (k=2.0) at r=0 down to sharp ringing near self-oscillation at r=1
        // estimate: concave mapping for smooth hardware-like resonance sweep
        if (r != cachedSvfR_) {
            cachedSvfR_ = r;
            cachedSvfK_ = 2.0 - 1.93 * std::pow(r, 0.72);
        }
        return cachedSvfK_;
    }

    double stepLadder4(double x, double g, double r, bool classicMode) noexcept
    {
        // ZDF 4-pole transistor ladder (uncompensated 1/(1+k) passband drop matching Manual p. 86)
        // estimate: k ceiling 3.88 (24dB LP) / 3.92 (Classic) for crisp ringing without runaway DC
        const bool gChanged = (g != cachedLadG_ || classicMode != cachedLadClassic_);
        const bool rChanged = (r != cachedLadR_);
        if (rChanged) {
            cachedLadR_ = r;
            cachedLadRPow_ = std::pow(r, 0.85);
        }
        if (gChanged) {
            cachedLadG_ = g;
            cachedLadClassic_ = classicMode;
            constexpr double gMax = 7.85; // tan(pi * 0.46) - clamp warped cutoff frequency, not G in (0, 1)
            const double g1 = classicMode ? std::min(gMax, g * 1.18) : g;
            const double g2 = g;
            const double g4 = classicMode ? std::min(gMax, g * 0.86) : g;
            const double inv1 = 1.0 / (1.0 + g1);
            const double inv2 = classicMode ? (1.0 / (1.0 + g2)) : inv1;
            const double inv4 = classicMode ? (1.0 / (1.0 + g4)) : inv1;
            ladG1_ = g1 * inv1;
            ladG2_ = g2 * inv2;
            ladG4_ = g4 * inv4;
            const double g34 = ladG2_ * ladG4_;
            ladS0_ = ladG2_ * g34 * inv1;
            ladS1_ = g34 * inv2;
            ladS2_ = ladG4_ * inv2;
            ladS3_ = inv4;
            ladG_ = ladG1_ * ladG2_ * g34;
        }
        const double k = (classicMode ? 3.92 : 3.88) * cachedLadRPow_;
        if (gChanged || rChanged)
            ladInvKG_ = 1.0 / (1.0 + k * ladG_);

        const double S = ladS0_ * ladder_[0] + ladS1_ * ladder_[1] + ladS2_ * ladder_[2] + ladS3_ * ladder_[3];
        const double u = (x - k * S) * ladInvKG_;
        const double satIn = classicMode ? tables::fastTanh(u * 1.25) * 0.8 : tables::fastTanh(u * 0.85) * 1.176;

        auto stage = [](double input, double Gval, double &state, bool sat) noexcept -> double {
            const double v = (input - state) * Gval;
            const double y = v + state;
            state = y + v;
            if (sat) {
                const double sy = tables::fastTanh(y * 1.1) * 0.909;
                state = std::clamp(state, -2.5, 2.5);
                return sy;
            }
            return y;
        };

        const double y1 = stage(satIn, ladG1_, ladder_[0], classicMode);
        const double y2 = stage(y1, ladG2_, ladder_[1], classicMode);
        const double y3 = stage(y2, ladG2_, ladder_[2], classicMode);
        const double y4 = stage(y3, ladG4_, ladder_[3], classicMode);
        return classicMode ? (0.14 * y2 + 0.86 * y4) : y4;
    }

    double processSingle(double x, double f1, double r, int type, int slope, double dist01) noexcept
    {
        const double g = warpF1(f1);

        // 4: CLASSIC (fixed non-linear 12-24 dB Model D-inspired ladder)
        if (type == 4)
            return stepLadder4(x, g, r, true);

        // 5: DIST LP (fixed 12 dB LP with in-loop overdrive)
        if (type == 5)
            return svf1_.stepDistLp(x, g, svfDamping(r), dist01, distSatEvery_);

        // 3: BR (fixed 12+12 dB Notch)
        if (type == 3) {
            const double k = 2.0 - 1.85 * resPow75(r);
            return svf1_.step(x, g, k).notch;
        }

        // 2: BP (6 dB = Parametric Peak EQ!, 12 dB = 2-pole BP, 24 dB = 4-pole BP)
        if (type == 2) {
            const double k = svfDamping(r);
            if (slope == 0) {
                // Documented Manual pp. 87-88: 6 dB BP is a parametric peaking EQ (passes full spectrum + peak boost)
                const double bp = svf1_.step(x, g, 1.8 - 1.45 * r).bp;
                const double boost = 2.6 * r;
                return tables::fastTanh(x + boost * bp);
            }
            if (slope == 1) {
                const double norm = 0.65 + 0.35 * k;
                return svf1_.step(x, g, k).bp * norm;
            }
            const double k2 = 2.0 - 1.75 * resPow75(r);
            const double s1 = svf1_.step(x, g, k2).bp;
            return svf2_.step(s1, g, k2).bp * (0.85 + 0.4 * k2);
        }

        // 0: LP (6 / 12 / 24 dB)
        if (type == 0) {
            if (slope == 0) {
                const double v = (x - onePoleState_) * (g / (1.0 + g));
                const double lp1 = v + onePoleState_;
                onePoleState_ = flushDn(lp1 + v);
                if (r <= 1e-9)
                    return lp1;
                // Subtle resonant presence when res > 0 (verified via 6dB Velocity patch res=62)
                const double bp = svf1_.step(x, g, svfDamping(r)).bp;
                return lp1 + 0.35 * r * bp;
            }
            if (slope == 1)
                return svf1_.step(x, g, svfDamping(r)).lp;
            return stepLadder4(x, g, r, false);
        }

        // 1: HP (6 / 12 / 24 dB)
        if (slope == 0) {
            const double v = (x - onePoleState_) * (g / (1.0 + g));
            const double lp1 = v + onePoleState_;
            onePoleState_ = flushDn(lp1 + v);
            if (r <= 1e-9)
                return x - lp1;
            const double bp = svf1_.step(x, g, svfDamping(r)).bp;
            return (x - lp1) + 0.35 * r * bp;
        }
        if (slope == 1)
            return svf1_.step(x, g, svfDamping(r)).hp;
        const double k2 = 2.0 - 1.78 * resPow75(r);
        const double hp1 = svf1_.step(x, g, k2).hp;
        return svf2_.step(hp1, g, k2).hp;
    }

    double processMulti(double x, double f1, double f2, double f2Param, double r, int type) noexcept
    {
        if (type < 4) {
            const double g1 = warpF1(f1);
            const double g2 = warpF2(f2);
            const double k = svfDamping(r);

            // 0: LP-BP Parallel
            if (type == 0) {
                const double lp = svf1_.step(x, g1, k).lp;
                const double bp = svf2_.step(x, g2, k).bp * (0.65 + 0.35 * k);
                return 0.707 * (lp + bp);
            }
            // 1: LP-HP Parallel (matched passband polarity per Manual p. 92 plot)
            if (type == 1) {
                const double lp = svf1_.step(x, g1, k).lp;
                const double hp = svf2_.step(x, g2, k).hp;
                return 0.707 * (lp + hp);
            }
            // 2: HP-LP Series (F1 > F2 attenuates toward silence per Manual p. 93)
            if (type == 2) {
                const double k2 = 2.0 - 1.75 * resPow75(r);
                const double hp = softLimit(svf1_.step(x, g1, k2).hp);
                return softLimit(svf2_.step(hp, g2, k2).lp);
            }
            // 3: BP-BP Parallel
            const double norm = 0.65 + 0.35 * k;
            const double bp1 = svf1_.step(x, g1, k).bp * norm;
            const double bp2 = svf2_.step(x, g2, k).bp * norm;
            return 0.707 * (bp1 + bp2);
        }

        // 4: Multi Peak & 5: Multi Notch (3 x 180-deg allpass filters, Manual pp. 95-96)
        // estimate: spread ratio 1.12x to 4.2x controlled by Frequency2
        if (f2Param != cachedSpreadParam_) {
            cachedSpreadParam_ = f2Param;
            const double spreadNorm = std::clamp(f2Param, 0.0, 127.0) / 127.0;
            cachedSpread_ = 1.12 * std::pow(3.75, spreadNorm);
        }
        const double spread = cachedSpread_;
        const double fa = std::clamp(f1 / spread, 18.0, maxFreq_ * 0.92);
        const double fb = std::clamp(f1, 18.0, maxFreq_ * 0.92);
        const double fc = std::clamp(f1 * spread, 18.0, maxFreq_ * 0.92);
        const double apQ = 0.75 + 1.45 * r;

        ap_[0].prepareCoeffs(tables::TWO_PI * fa * invSr_, apQ);
        ap_[1].prepareCoeffs(tables::TWO_PI * fb * invSr_, apQ);
        ap_[2].prepareCoeffs(tables::TWO_PI * fc * invSr_, apQ);
        // Zero-delay solve through the 3 cascaded allpass sections: y = G * u + S.
        const double G = ap_[0].b0 * ap_[1].b0 * ap_[2].b0;
        const double S = ap_[2].b0 * (ap_[1].b0 * ap_[0].z1 + ap_[1].z1) + ap_[2].z1;

        if (type == 4) {
            // Multi Peak: 3 allpasses with zero-delay negative feedback
            const double fbGain = 0.92 * resPow65(r);
            const double u = softLimit((x - fbGain * S) / (1.0 + fbGain * G));
            double y = ap_[0].step(u);
            y = ap_[1].step(y);
            ap_[2].step(y);
            return u * (1.0 - 0.45 * fbGain);
        }

        // Multi Notch: 3 allpasses with zero-delay feed-forward + feedback (deep notches at all resonances)
        const double fbGain = 0.85 * resPow75(r);
        const double u = softLimit((x + fbGain * S) / (1.0 - fbGain * G));
        double y = ap_[0].step(u);
        y = ap_[1].step(y);
        y = ap_[2].step(y);
        return 0.5 * (u + y);
    }

    double sr_ = 44100.0;
    double invSr_ = 1.0 / 44100.0;
    double maxFreq_ = 20000.0;
    int distSatEvery_ = 1;
    double cachedF1_ = -1.0;
    double cachedG1_ = 0.0;
    double cachedF2_ = -1.0;
    double cachedG2_ = 0.0;
    double cachedSvfR_ = -1.0;
    double cachedSvfK_ = 2.0;
    double cachedLadR_ = -1.0;
    double cachedLadRPow_ = 0.0;
    double cachedLadG_ = -1.0;
    bool cachedLadClassic_ = false;
    double ladG1_ = 0.0, ladG2_ = 0.0, ladG4_ = 0.0, ladG_ = 0.0, ladInvKG_ = 1.0;
    double ladS0_ = 0.0, ladS1_ = 0.0, ladS2_ = 0.0, ladS3_ = 0.0;
    double cachedR75_ = -1.0;
    double cachedRPow75_ = 0.0;
    double cachedR65_ = -1.0;
    double cachedRPow65_ = 0.0;
    double cachedSpreadParam_ = -1.0;
    double cachedSpread_ = 1.12;
    ZdfSvf svf1_;
    ZdfSvf svf2_;
    double onePoleState_ = 0.0;
    double ladder_[4] = {};
    Allpass2 ap_[3];
};

} // namespace nl3
