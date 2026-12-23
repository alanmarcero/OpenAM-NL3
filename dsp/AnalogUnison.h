/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include "Nl3Osc.h"
#include "Nl3Tables.h"

namespace nl3
{
// Only the NL2-style stack duplicates oscillators. The stereo ensemble
// and the detune between learned chord positions remain independent.
struct AnalogUnison
{
    int model = 1;
    double vintage = 1.0;
    double body = 1.0;

    static int center(int count) noexcept { return (count - 1) / 2; }

    static double trim(uint32_t card, uint32_t lane) noexcept
    {
        uint32_t x = (card + 1u) * 0x9e3779b9u + (lane + 1u) * 0x85ebca6bu;
        x = (x ^ (x >> 16)) * 0x7feb352du;
        x = (x ^ (x >> 15)) * 0x846ca68bu;
        x ^= x >> 16;
        return static_cast<double>(x >> 8) * (1.0 / 8388608.0) - 1.0;
    }

    double cents(int index, int count, double detune) const noexcept
    {
        const int offset = index - center(count);
        const int step = offset > 0 ? 2 * offset - 1 : 2 * offset;
        const double range = 72.0 * std::pow(std::clamp(detune / 127.0, 0.0, 1.0), 1.12);
        return (model == 1 ? 0.6 : 1.0) * range * step / (count - 1);
    }
};

struct StackBody
{
    double amount = 0.0, powerRatio = 1.0;
    double band = 0.0, low = 0.0, k = 0.0, inv = 0.0;
    double gain = 0.0, target = 0.0, slew = 0.0;
    double cachedHz = -1.0, cachedInvSr = -1.0, cachedStrength = -1.0, cachedPower = -1.0;

    // Preserve the existing tapered voice weights above the fundamental.
    // The anchor gets a larger fraction of this pitch's power, never the
    // entire chord's power. All remaining weights scale by the same ratio.
    void configure(int index, int count, double body) noexcept
    {
        amount = body;
        if (amount <= 0.0)
            return;
        const int center = AnalogUnison::center(count);
        const double w = tables::stackVoiceRawWeight(center, count);
        double sum = 0.0;
        for (int j = 0; j < count; ++j) {
            const double a = tables::stackVoiceRawWeight(j, count);
            sum += a * a;
        }
        const double share = w * w / sum;
        const double goal = std::max(0.9, (count - 1) / (count - 1 + 0.65 * 0.65));
        powerRatio = index == center ? goal / share : (1.0 - goal) / (1.0 - share);
    }

    bool tune(const OscModInputs &oi, bool modulated, double invSr) noexcept
    {
        double strength = amount;
        double hz = oi.osc1FreqHz;
        if (modulated || oi.osc1Sync || oi.osc2Sync || oi.oscModAmt > 0.0 || oi.osc1Wave >= 4
            || oi.osc2Wave >= 4 || oi.osc2KbtOff || oi.osc2Partial || oi.oscMixNoise)
            strength = 0.0;
        if (strength > 0.0) {
            const double a = oi.muteOsc1 ? 0.0 : 127.0 - oi.oscMix;
            const double b = oi.muteOsc2 ? 0.0 : oi.oscMix;
            const double interval = oi.osc2Coarse - 64.0 + (oi.osc2Fine - 64.0) / 128.0;
            const double ratio = std::min(a, b) / std::max(1e-9, std::max(a, b));
            const bool separated = std::abs(interval) >= 7.0 && ratio > 0.15;
            if (!separated)
                strength *= std::clamp((0.65 - ratio) * 2.0, 0.0, 1.0);
            if (separated ? interval < 0.0 : b > a)
                hz *= tables::fastExp2(interval / 12.0);
        }
        if (strength <= 0.0 && std::abs(gain) < 1e-6)
            return false;
        if (strength != cachedStrength || powerRatio != cachedPower) {
            cachedStrength = strength;
            cachedPower = powerRatio;
            target = std::sqrt(1.0 + strength * (powerRatio - 1.0)) - 1.0;
        }
        if (slew == 0.0)
            gain = target;
        slew = 125.0 * invSr;
        if (hz != cachedHz || invSr != cachedInvSr) {
            cachedHz = hz;
            cachedInvSr = invSr;
            k = std::tan(tables::PI * std::clamp(hz * invSr, 0.00005, 0.44));
            inv = 1.0 / (1.0 + k * (k + 0.5));
        }
        return true;
    }

    double process(double x) noexcept
    {
        gain += slew * (target - gain);
        const double bp = (band + k * (x - low)) * inv;
        band = 2.0 * bp - band;
        low += 2.0 * k * bp;
        return x + 0.5 * gain * bp;
    }
};
} // namespace nl3
