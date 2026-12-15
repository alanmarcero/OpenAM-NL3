/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
#include "Render.h"
#include "LcdFont.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace nl3ui
{

namespace
{

constexpr float DEG2RAD = 0.017453292519943295f;
constexpr int kKeybedFirstMidi = 36;
constexpr int kKeybedNumKeys = 49;
constexpr int kKeybedNumWhite = 29;
constexpr std::array<bool, 12> kKeybedBlack = {
    false, true, false, true, false, false, true, false, true, false, true, false
};
constexpr std::array<float, 12> kKeybedBlackOffset = {
    0.0f, -0.07f, 0.0f, 0.07f, 0.0f, 0.0f, -0.09f, 0.0f, 0.0f, 0.09f, 0.0f, 0.0f
};

template <size_t... Is>
constexpr std::array<uint32_t, sizeof...(Is)> makeIndexArray(std::index_sequence<Is...>)
{
    return {static_cast<uint32_t>(Is)...};
}

// Angle in radians from 12 o'clock (0 = up, negative = CCW left, positive = CW right)
inline float ledIndexAngleRad(int idx) noexcept
{
    return (-126.0f + 18.0f * static_cast<float>(idx)) * DEG2RAD;
}

inline int valToLedIdx(int val) noexcept
{
    return std::clamp(static_cast<int>(std::lround(static_cast<double>(std::clamp(val, 0, 127)) * 14.0 / 127.0)), 0, 14);
}

void drawSevenSegDigit(juce::Graphics &g, float x, float y, float w, float h, char ch, bool hasDot)
{
    // Bitmask: bit0=a(top), bit1=b(tr), bit2=c(br), bit3=d(bot), bit4=e(bl), bit5=f(tl), bit6=g(mid)
    uint8_t mask = 0;
    switch (ch) {
    case '0': mask = 0x3F; break;
    case '1': mask = 0x06; break;
    case '2': mask = 0x5B; break;
    case '3': mask = 0x4F; break;
    case '4': mask = 0x66; break;
    case '5': mask = 0x6D; break;
    case '6': mask = 0x7D; break;
    case '7': mask = 0x07; break;
    case '8': mask = 0x7F; break;
    case '9': mask = 0x6F; break;
    case '-': mask = 0x40; break;
    case 'P': mask = 0x73; break;
    case 'F': mask = 0x71; break;
    case 'H': mask = 0x76; break;
    case 'L': mask = 0x38; break;
    case 'b': mask = 0x7C; break;
    case 'o': mask = 0x5C; break;
    case 'c': mask = 0x58; break;
    case 'd': mask = 0x5E; break;
    case 'E': mask = 0x79; break;
    case 'r': mask = 0x50; break;
    default:  mask = 0x00; break;
    }

    const float t = std::max(1.8f, h * 0.135f);
    const float slant = h * 0.08f; // 6-deg forward italic slant
    const float halfH = h * 0.5f;
    const float gap = t * 0.32f;

    auto shearX = [&](float px0, float py0) noexcept {
        return px0 + slant * (1.0f - (py0 - y) / std::max(1.0f, h));
    };

    auto drawHSeg = [&](float sy, bool on) {
        juce::Path p;
        const float x0 = x + t * 0.65f + gap;
        const float x1 = x + w - t * 0.65f - gap;
        const float ht = t * 0.48f;
        p.startNewSubPath(shearX(x0, sy), sy);
        p.lineTo(shearX(x0 + ht, sy - ht), sy - ht);
        p.lineTo(shearX(x1 - ht, sy - ht), sy - ht);
        p.lineTo(shearX(x1, sy), sy);
        p.lineTo(shearX(x1 - ht, sy + ht), sy + ht);
        p.lineTo(shearX(x0 + ht, sy + ht), sy + ht);
        p.closeSubPath();
        if (on) {
            g.setColour(col::segOn.withAlpha(0.32f));
            g.strokePath(p, juce::PathStrokeType(t * 0.85f));
            g.setColour(col::segOn);
            g.fillPath(p);
            g.setColour(col::segCore.withAlpha(0.75f));
            g.fillRect(shearX(x0 + ht * 1.4f, sy), sy - ht * 0.25f, (x1 - x0) - ht * 2.8f, ht * 0.5f);
            return;
        }
        g.setColour(col::segOff);
        g.fillPath(p);
    };

    auto drawVSeg = [&](float sx, float y0, float y1, bool on) {
        juce::Path p;
        const float ht = t * 0.48f;
        const float ya = y0 + gap;
        const float yb = y1 - gap;
        p.startNewSubPath(shearX(sx, ya), ya);
        p.lineTo(shearX(sx + ht, ya + ht), ya + ht);
        p.lineTo(shearX(sx + ht, yb - ht), yb - ht);
        p.lineTo(shearX(sx, yb), yb);
        p.lineTo(shearX(sx - ht, yb - ht), yb - ht);
        p.lineTo(shearX(sx - ht, ya + ht), ya + ht);
        p.closeSubPath();
        if (on) {
            g.setColour(col::segOn.withAlpha(0.32f));
            g.strokePath(p, juce::PathStrokeType(t * 0.85f));
            g.setColour(col::segOn);
            g.fillPath(p);
            return;
        }
        g.setColour(col::segOff);
        g.fillPath(p);
    };

    drawHSeg(y + t * 0.5f, (mask & 0x01) != 0);
    drawVSeg(x + w - t * 0.5f, y + t * 0.5f, y + halfH, (mask & 0x02) != 0);
    drawVSeg(x + w - t * 0.5f, y + halfH, y + h - t * 0.5f, (mask & 0x04) != 0);
    drawHSeg(y + h - t * 0.5f, (mask & 0x08) != 0);
    drawVSeg(x + t * 0.5f, y + halfH, y + h - t * 0.5f, (mask & 0x10) != 0);
    drawVSeg(x + t * 0.5f, y + t * 0.5f, y + halfH, (mask & 0x20) != 0);
    drawHSeg(y + halfH, (mask & 0x40) != 0);

    const float dr = t * 0.58f;
    const float dx = x + w + t * 0.55f;
    const float dy = y + h - t * 0.5f;
    g.setColour(hasDot ? col::segOn : col::segOff);
    g.fillEllipse(dx - dr, dy - dr, dr * 2.0f, dr * 2.0f);
    if (hasDot) {
        g.setColour(col::segCore.withAlpha(0.8f));
        g.fillEllipse(dx - dr * 0.45f, dy - dr * 0.45f, dr * 0.9f, dr * 0.9f);
    }
}

} // namespace

void drawEncoderScaleMarks(juce::Graphics &g, juce::Point<float> centerMm, EncoderScale scale, float radiusScale)
{
    if (scale == EncoderScale::None)
        return;

    static const char *const S_0_10[8]  = {"0", "", "3", "", "6", "", "9", "10"};
    static const char *const S_LFO[8]   = {"34s", "6s", "2s", "2Hz", "8Hz", "30Hz", "100", "540"};
    static const char *const S_ENV[8]   = {"0", "5m", "50m", ".3s", "1.5", "5s", "15s", "45s"};
    static const char *const S_FREQ[8]  = {"12", "45", "120", "300", "800", "2k", "6k", "20k"};

    const char *const *labels = S_0_10;
    if (scale == EncoderScale::LfoRate) labels = S_LFO;
    if (scale == EncoderScale::EnvTime) labels = S_ENV;
    if (scale == EncoderScale::FilterFreq) labels = S_FREQ;

    // 8 ticks evenly spaced every 2 LEDs (indices 0, 2, 4, 6, 8, 10, 12, 14 -> angles -126..+126 in 36 deg steps)
    const float rTextMm = 12.85f * radiusScale;
    for (int i = 0; i < 8; ++i) {
        const char *txt = labels[i];
        if (txt[0] == '\0')
            continue;
        const float ang = ledIndexAngleRad(i * 2);
        const float topTuck = (std::cos(ang) > 0.85f) ? (0.45f * radiusScale) : 0.0f;
        const float tx = centerMm.x + std::sin(ang) * rTextMm;
        const float ty = centerMm.y - std::cos(ang) * (rTextMm - topTuck);
        drawLabel(g, txt, {tx, ty}, 1.62f * (0.92f + 0.08f * radiusScale), col::inkWhite.withAlpha(0.94f),
                  Face::archivoCond, juce::Justification::centred, 8.2f);
    }
}

void drawLedRingEncoder(juce::Graphics &g, juce::Point<float> centerMm,
                        RingColorClass colorClass, const RingState &state, float radiusScale)
{
    const auto c = pt(centerMm.x, centerMm.y);
    const float s = radiusScale;
    const float rOuter = px(11.1f * s);
    const float chordY = c.y + px(8.45f * s);

    // 1. Grounded bottom-right shadow cleanly clipped to collar bottom chord (never overlaps white label below!)
    {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(juce::Rectangle<int>(
            static_cast<int>(std::floor(c.x - rOuter - 2.0f)),
            static_cast<int>(std::floor(c.y - rOuter - 2.0f)),
            static_cast<int>(std::ceil(rOuter * 2.0f + 8.0f)),
            static_cast<int>(std::ceil((chordY - (c.y - rOuter)) + px(0.9f)))));
        g.setColour(juce::Colours::black.withAlpha(0.38f));
        g.fillEllipse(c.x - rOuter + px(0.55f), c.y - rOuter + px(0.65f), rOuter * 2.0f, rOuter * 1.92f);
    }

    // 2. Dark circular collar housing clipped at bottom horizontal chord (exact Rack 3 silhouette)
    {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(juce::Rectangle<int>(
            static_cast<int>(std::floor(c.x - rOuter - 2.0f)),
            static_cast<int>(std::floor(c.y - rOuter - 2.0f)),
            static_cast<int>(std::ceil(rOuter * 2.0f + 4.0f)),
            static_cast<int>(std::ceil((chordY - (c.y - rOuter)) + 1.0f))));

        // Outer beveled collar rim
        juce::ColourGradient rimGrad(juce::Colour(0xff2c313a), c.x - rOuter, c.y - rOuter,
                                     juce::Colour(0xff0b0d10), c.x + rOuter, c.y + rOuter, false);
        g.setGradientFill(rimGrad);
        g.fillEllipse(c.x - rOuter, c.y - rOuter, rOuter * 2.0f, rOuter * 2.0f);

        // Recessed inner dark floor
        const float rFloor = px(10.35f * s);
        g.setColour(col::collarFloor);
        g.fillEllipse(c.x - rFloor, c.y - rFloor, rFloor * 2.0f, rFloor * 2.0f);

        // Hover / Lock subtle highlight rim
        if (state.hovered || state.locked) {
            g.setColour(state.locked ? col::amber.withAlpha(0.75f) : col::inkWhite.withAlpha(0.32f));
            g.drawEllipse(c.x - rOuter + 0.7f, c.y - rOuter + 0.7f,
                          rOuter * 2.0f - 1.4f, rOuter * 2.0f - 1.4f, 1.3f);
        }
    }

    // Crisp bottom chord bevel edge
    const float chordHalfW = std::sqrt(std::max(0.0f, rOuter * rOuter - (chordY - c.y) * (chordY - c.y)));
    g.setColour(juce::Colour(0xff2b3038));
    g.drawLine(c.x - chordHalfW, chordY, c.x + chordHalfW, chordY, 1.2f);

    // 3. 15 Discrete Radial LED Bars at exact 18.0-degree steps (-126..+126 deg)
    const int baseIdx = valToLedIdx(state.baseVal);
    const int liveIdx = valToLedIdx(state.liveVal);
    const int destIdx = valToLedIdx(std::clamp(state.baseVal + state.morphDelta, 0, 127));
    const int spanLo = std::min(baseIdx, destIdx);
    const int spanHi = std::max(baseIdx, destIdx);

    const float rLedIn = px(7.45f * s);
    const float rLedOut = px(9.95f * s);
    const float barWOut = px(1.42f * s);
    const float barWIn = px(1.12f * s);

    for (int i = 0; i < 15; ++i) {
        const float ang = ledIndexAngleRad(i);
        const float sn = std::sin(ang);
        const float cs = -std::cos(ang);
        const float tx = -cs; // tangential perpendicular
        const float ty = sn;

        juce::Path bar;
        bar.startNewSubPath(c.x + sn * rLedIn - tx * barWIn * 0.5f, c.y + cs * rLedIn - ty * barWIn * 0.5f);
        bar.lineTo(c.x + sn * rLedOut - tx * barWOut * 0.5f, c.y + cs * rLedOut - ty * barWOut * 0.5f);
        bar.lineTo(c.x + sn * rLedOut + tx * barWOut * 0.5f, c.y + cs * rLedOut + ty * barWOut * 0.5f);
        bar.lineTo(c.x + sn * rLedIn + tx * barWIn * 0.5f, c.y + cs * rLedIn + ty * barWIn * 0.5f);
        bar.closeSubPath();

        // Determine brightness & color class (exact Rack 3 hardware rules)
        float bright = 0.0f;
        bool useGreen = false;
        if (state.morphAssign) {
            if (state.morphDelta != 0) {
                if (i == baseIdx) {
                    bright = 1.0f;
                    useGreen = (colorClass == RingColorClass::ZeroOffGreen && i == 0)
                            || (colorClass == RingColorClass::BipolarCenterGreen && i == 7);
                }
                if (i == destIdx) {
                    bright = 1.0f;
                    useGreen = false;
                }
                if (i > spanLo && i < spanHi && bright == 0.0f) {
                    bright = 0.68f;
                    useGreen = false;
                }
            }
        }
        if (!state.morphAssign) {
            if (i == liveIdx) {
                bright = 1.0f;
                useGreen = (colorClass == RingColorClass::ZeroOffGreen && i == 0)
                        || (colorClass == RingColorClass::BipolarCenterGreen && i == 7);
            }
        }

        // Unlit translucent recess
        g.setColour(col::ledPocket);
        g.fillPath(bar);
        if (bright <= 0.01f) {
            g.setColour(col::ledOff);
            g.fillPath(bar);
            continue;
        }

        const juce::Colour body = useGreen ? col::ledGreen : col::ledRed;
        const juce::Colour core = useGreen ? col::ledGreenCore : col::ledRedCore;
        const juce::Colour glow = useGreen ? col::ledGreenGlow : col::ledRedGlow;

        const float rMid = 0.5f * (rLedIn + rLedOut);
        const float lx = c.x + sn * rMid;
        const float ly = c.y + cs * rMid;

        if (bright > 0.4f) {
            // Soft outer LED halo
            const float glowR = px(bright > 0.8f ? 2.7f : 2.1f);
            juce::ColourGradient halo(glow.withAlpha(0.42f * bright), lx, ly,
                                      glow.withAlpha(0.0f), lx + glowR, ly, true);
            g.setGradientFill(halo);
            g.fillEllipse(lx - glowR, ly - glowR, glowR * 2.0f, glowR * 2.0f);
        }

        g.setColour(body.withAlpha(bright));
        g.fillPath(bar);

        if (bright > 0.5f) {
            // Hot luminous center filament
            g.setColour(core.withAlpha(0.85f * bright));
            g.drawLine(c.x + sn * (rLedIn + 1.2f), c.y + cs * (rLedIn + 1.2f),
                       c.x + sn * (rLedOut - 1.2f), c.y + cs * (rLedOut - 1.2f), 1.6f);
        }
    }

    // 4. Fluted Matte-Black Endless Encoder Cap (18 scallops with crisp specular rim definition)
    const float rSkirt = px(6.85f * s);
    const float rTop = px(5.35f * s);

    // Cap drop shadow onto recessed floor
    g.setColour(juce::Colours::black.withAlpha(0.65f));
    g.fillEllipse(c.x - rSkirt + px(0.55f * s), c.y - rSkirt + px(0.75f * s), rSkirt * 2.0f, rSkirt * 2.0f);

    // 18-flute scalloped skirt path
    juce::Path skirt;
    constexpr int FLUTES = 18;
    constexpr int STEPS = FLUTES * 4;
    for (int i = 0; i <= STEPS; ++i) {
        const float a = static_cast<float>(i) * (6.2831853f / static_cast<float>(STEPS));
        const float wave = std::cos(static_cast<float>(FLUTES) * a);
        const float rad = rSkirt - px(0.34f * s) * (0.5f - 0.5f * wave);
        const float x = c.x + std::cos(a) * rad;
        const float y = c.y + std::sin(a) * rad;
        if (i == 0) skirt.startNewSubPath(x, y);
        if (i > 0) skirt.lineTo(x, y);
    }
    skirt.closeSubPath();

    juce::ColourGradient skirtGrad(juce::Colour(0xff343943), c.x - rSkirt, c.y - rSkirt,
                                   juce::Colour(0xff0b0c0e), c.x + rSkirt, c.y + rSkirt, false);
    g.setGradientFill(skirtGrad);
    g.fillPath(skirt);
    // Subtle specular metallic sheen catching the scalloped flute peaks
    juce::ColourGradient fluteHi(juce::Colours::white.withAlpha(0.18f), c.x - rSkirt, c.y - rSkirt,
                                 juce::Colours::black.withAlpha(0.28f), c.x + rSkirt, c.y + rSkirt, false);
    g.setGradientFill(fluteHi);
    g.strokePath(skirt, juce::PathStrokeType(0.95f));

    // Chamfered matte elastomer top cap face
    juce::ColourGradient topGrad(juce::Colour(0xff313640), c.x - rTop * 0.8f, c.y - rTop * 0.8f,
                                 juce::Colour(0xff14161a), c.x + rTop * 0.8f, c.y + rTop * 0.8f, false);
    g.setGradientFill(topGrad);
    g.fillEllipse(c.x - rTop, c.y - rTop, rTop * 2.0f, rTop * 2.0f);

    // Crisp specular top-left rim sheen
    juce::ColourGradient rimHi(juce::Colours::white.withAlpha(0.32f), c.x - rTop, c.y - rTop,
                               col::knobBevel.withAlpha(0.35f), c.x + rTop, c.y + rTop, false);
    g.setGradientFill(rimHi);
    g.drawEllipse(c.x - rTop, c.y - rTop, rTop * 2.0f, rTop * 2.0f, 1.15f);

    // Inner subtle matte grip dish
    const float rDish = rTop * 0.68f;
    g.setColour(juce::Colours::black.withAlpha(0.20f));
    g.drawEllipse(c.x - rDish, c.y - rDish, rDish * 2.0f, rDish * 2.0f, 0.9f);
}

void drawTopPointerKnob(juce::Graphics &g, juce::Point<float> centerMm, float norm01,
                        bool masterWedge, bool hovered, bool locked, bool dimmed)
{
    const auto c = pt(centerMm.x, centerMm.y);
    const float rBase = px(5.8f);
    const float rTop = px(4.5f);

    // Optional iconic dark slate tapered arc on MASTER LEVEL
    if (masterWedge) {
        juce::Path arc;
        const float rArc = px(7.9f);
        for (int i = 0; i <= 24; ++i) {
            const float u = static_cast<float>(i) / 24.0f;
            const float a = (-135.0f + 270.0f * u) * DEG2RAD;
            const float w = px(0.35f + 1.15f * u);
            const float rx = c.x + std::sin(a) * (rArc + w * 0.5f);
            const float ry = c.y - std::cos(a) * (rArc + w * 0.5f);
            if (i == 0) arc.startNewSubPath(rx, ry);
            if (i > 0) arc.lineTo(rx, ry);
        }
        for (int i = 24; i >= 0; --i) {
            const float u = static_cast<float>(i) / 24.0f;
            const float a = (-135.0f + 270.0f * u) * DEG2RAD;
            const float w = px(0.35f + 1.15f * u);
            arc.lineTo(c.x + std::sin(a) * (rArc - w * 0.5f), c.y - std::cos(a) * (rArc - w * 0.5f));
        }
        arc.closeSubPath();
        g.setColour(col::slateDark);
        g.fillPath(arc);
    }

    // Drop shadow
    g.setColour(juce::Colours::black.withAlpha(0.45f));
    g.fillEllipse(c.x - rBase + px(0.5f), c.y - rBase + px(0.75f), rBase * 2.0f, rBase * 2.0f);

    // Fluted skirt
    juce::Path skirt;
    constexpr int FLUTES = 14;
    constexpr int STEPS = FLUTES * 4;
    for (int s = 0; s <= STEPS; ++s) {
        const float a = static_cast<float>(s) * (6.2831853f / static_cast<float>(STEPS));
        const float rad = rBase - px(0.28f) * (0.5f - 0.5f * std::cos(static_cast<float>(FLUTES) * a));
        const float x = c.x + std::cos(a) * rad;
        const float y = c.y + std::sin(a) * rad;
        if (s == 0) skirt.startNewSubPath(x, y);
        if (s > 0) skirt.lineTo(x, y);
    }
    skirt.closeSubPath();

    juce::ColourGradient sGrad(juce::Colour(0xff2c3037), c.x - rBase, c.y - rBase,
                               juce::Colour(0xff0b0c0e), c.x + rBase, c.y + rBase, false);
    g.setGradientFill(sGrad);
    g.fillPath(skirt);

    // Top face
    juce::ColourGradient tGrad(juce::Colour(0xff2c313a), c.x - rTop, c.y - rTop,
                               juce::Colour(0xff15171c), c.x + rTop, c.y + rTop, false);
    g.setGradientFill(tGrad);
    g.fillEllipse(c.x - rTop, c.y - rTop, rTop * 2.0f, rTop * 2.0f);

    g.setColour(locked ? col::amber : (hovered ? col::inkWhite.withAlpha(0.75f) : col::knobBevel));
    g.drawEllipse(c.x - rTop, c.y - rTop, rTop * 2.0f, rTop * 2.0f, locked ? 1.5f : 1.0f);

    // Crisp white pointer stripe running from center across top and down chamfer (muted when bypassed)
    const float ang = (-135.0f + 270.0f * std::clamp(norm01, 0.0f, 1.0f)) * DEG2RAD;
    const float sn = std::sin(ang);
    const float cs = -std::cos(ang);
    g.setColour(dimmed ? juce::Colour(0xff6a707b) : juce::Colour(0xfff4f6f8));
    g.drawLine(c.x + sn * px(1.0f), c.y + cs * px(1.0f),
               c.x + sn * (rBase - px(0.35f)), c.y + cs * (rBase - px(0.35f)), px(0.95f));
}

void drawRotaryDial(juce::Graphics &g, juce::Point<float> centerMm, float angleRad, bool hovered)
{
    const auto c = pt(centerMm.x, centerMm.y);
    const float rOuter = px(10.8f);
    const float rTop = px(9.2f);

    // Outer recessed bevel ring
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillEllipse(c.x - rOuter + px(0.7f), c.y - rOuter + px(0.9f), rOuter * 2.0f, rOuter * 2.0f);

    juce::ColourGradient bodyGrad(juce::Colour(0xff323740), c.x - rOuter, c.y - rOuter,
                                  juce::Colour(0xff0d0f13), c.x + rOuter, c.y + rOuter, false);
    g.setGradientFill(bodyGrad);
    g.fillEllipse(c.x - rOuter, c.y - rOuter, rOuter * 2.0f, rOuter * 2.0f);

    juce::ColourGradient faceGrad(juce::Colour(0xff2c313a), c.x - rTop, c.y - rTop,
                                  juce::Colour(0xff171a20), c.x + rTop, c.y + rTop, false);
    g.setGradientFill(faceGrad);
    g.fillEllipse(c.x - rTop, c.y - rTop, rTop * 2.0f, rTop * 2.0f);

    g.setColour(hovered ? col::amber.withAlpha(0.75f) : col::knobBevel.withAlpha(0.7f));
    g.drawEllipse(c.x - rTop, c.y - rTop, rTop * 2.0f, rTop * 2.0f, 1.2f);

    // Recessed concave finger dimple
    const float dDist = px(5.1f);
    const float dx = c.x + std::sin(angleRad) * dDist;
    const float dy = c.y - std::cos(angleRad) * dDist;
    const float dr = px(2.65f);
    juce::ColourGradient dimpGrad(juce::Colour(0xff0c0e11), dx - dr, dy - dr,
                                  juce::Colour(0xff343a44), dx + dr, dy + dr, false);
    g.setGradientFill(dimpGrad);
    g.fillEllipse(dx - dr, dy - dr, dr * 2.0f, dr * 2.0f);
}

void draw2x3ArrowWindow(juce::Graphics &g, juce::Point<float> centerMm, int activeIndex, bool dimMuted)
{
    const auto r = rectMm(centerMm.x - 3.6f, centerMm.y - 4.7f, 7.2f, 9.4f);
    g.setColour(juce::Colour(0xff0d0f13));
    g.fillRoundedRectangle(r.expanded(px(0.35f)), px(1.0f));
    g.setColour(juce::Colour(0xff1a1d23));
    g.fillRoundedRectangle(r, px(0.8f));

    // Order matches hardware clockwise U-loop:
    // 0=BL(<), 1=ML(<), 2=TL(<), 3=TR(>), 4=MR(>), 5=BR(>)
    const float colX[2] = {centerMm.x - 1.55f, centerMm.x + 1.55f};
    const float rowY[3] = {centerMm.y + 2.85f, centerMm.y, centerMm.y - 2.85f};
    const float tw = px(2.15f);
    const float th = px(2.05f);

    for (int i = 0; i < 6; ++i) {
        const bool isRight = (i >= 3);
        const int row = isRight ? (5 - i) : i; // 0=bot, 1=mid, 2=top
        const auto p = pt(colX[isRight ? 1 : 0], rowY[row]);

        juce::Path tri;
        if (!isRight) {
            // Left column points LEFT (<)
            tri.startNewSubPath(p.x - tw * 0.55f, p.y);
            tri.lineTo(p.x + tw * 0.48f, p.y - th * 0.5f);
            tri.lineTo(p.x + tw * 0.48f, p.y + th * 0.5f);
            tri.closeSubPath();
        }
        if (isRight) {
            // Right column points RIGHT (>)
            tri.startNewSubPath(p.x + tw * 0.55f, p.y);
            tri.lineTo(p.x - tw * 0.48f, p.y - th * 0.5f);
            tri.lineTo(p.x - tw * 0.48f, p.y + th * 0.5f);
            tri.closeSubPath();
        }

        const bool lit = (i == activeIndex);
        if (!lit) {
            g.setColour(juce::Colour(0xff47433e));
            g.fillPath(tri);
            continue;
        }
        const float alpha = dimMuted ? 0.35f : 1.0f;
        const float glowR = px(2.6f);
        juce::ColourGradient halo(col::ledGreenGlow.withAlpha(0.45f * alpha), p.x, p.y,
                                  col::ledGreenGlow.withAlpha(0.0f), p.x + glowR, p.y, true);
        g.setGradientFill(halo);
        g.fillEllipse(p.x - glowR, p.y - glowR, glowR * 2.0f, glowR * 2.0f);

        g.setColour(col::ledGreen.withAlpha(alpha));
        g.fillPath(tri);
        g.setColour(col::ledGreenCore.withAlpha(0.75f * alpha));
        g.fillEllipse(p.x - 1.4f, p.y - 1.4f, 2.8f, 2.8f);
    }
}

void drawCircularLed(juce::Graphics &g, juce::Point<float> centerMm, bool isGreen, float level01)
{
    const auto c = pt(centerMm.x, centerMm.y);
    const float rBezel = px(1.85f);
    const float rLens = px(1.32f);
    const float lvl = std::clamp(level01, 0.0f, 1.0f);

    // Dark recessed bezel
    g.setColour(juce::Colour(0xff12151a));
    g.fillEllipse(c.x - rBezel, c.y - rBezel, rBezel * 2.0f, rBezel * 2.0f);
    g.setColour(juce::Colour(0xff383e48));
    g.drawEllipse(c.x - rBezel, c.y - rBezel, rBezel * 2.0f, rBezel * 2.0f, 0.7f);

    if (lvl <= 0.02f) {
        g.setColour(isGreen ? juce::Colour(0xff3d4834) : juce::Colour(0xff522c30));
        g.fillEllipse(c.x - rLens, c.y - rLens, rLens * 2.0f, rLens * 2.0f);
        g.setColour(juce::Colours::white.withAlpha(0.22f));
        g.fillEllipse(c.x - rLens * 0.55f, c.y - rLens * 0.55f, rLens * 0.55f, rLens * 0.55f);
        return;
    }

    const juce::Colour body = isGreen ? col::ledGreen : col::ledRed;
    const juce::Colour core = isGreen ? col::ledGreenCore : col::ledRedCore;
    const juce::Colour glow = isGreen ? col::ledGreenGlow : col::ledRedGlow;

    const float rGlow = px(3.4f);
    juce::ColourGradient halo(glow.withAlpha(0.45f * lvl), c.x, c.y,
                              glow.withAlpha(0.0f), c.x + rGlow, c.y, true);
    g.setGradientFill(halo);
    g.fillEllipse(c.x - rGlow, c.y - rGlow, rGlow * 2.0f, rGlow * 2.0f);

    g.setColour(body.withAlpha(0.3f + 0.7f * lvl));
    g.fillEllipse(c.x - rLens, c.y - rLens, rLens * 2.0f, rLens * 2.0f);

    const float rCore = rLens * 0.52f;
    g.setColour(core.withAlpha(0.92f * lvl));
    g.fillEllipse(c.x - rCore * 1.15f, c.y - rCore * 1.15f, rCore * 2.0f, rCore * 2.0f);
}

juce::Rectangle<float> buttonBoundsMm(juce::Point<float> centerMm, ButtonStyle style) noexcept
{
    float w = 8.4f;
    float h = 5.0f;
    if (style == ButtonStyle::CharcoalV || style == ButtonStyle::LightGreyV) {
        w = 5.0f;
        h = 8.4f;
    }
    if (style == ButtonStyle::CompactH) {
        w = 7.4f;
        h = 4.6f;
    }
    return {centerMm.x - w * 0.5f, centerMm.y - h * 0.5f, w, h};
}

void drawSculptedButton(juce::Graphics &g, juce::Point<float> centerMm, ButtonStyle style,
                        bool down, bool hovered, bool activeHighlight, const juce::String &capLabel)
{
    const auto mm = buttonBoundsMm(centerMm, style);
    const auto outer = rectMm(mm.getX(), mm.getY(), mm.getWidth(), mm.getHeight());
    const float rad = std::min(outer.getWidth(), outer.getHeight()) * 0.42f;

    // Grounded dark bezel pocket
    g.setColour(col::btnBezel);
    g.fillRoundedRectangle(outer.expanded(px(0.45f)), rad + 1.5f);

    juce::Colour base = col::btnCharcoal;
    juce::Colour top = col::btnCharcoalTop;
    if (style == ButtonStyle::RedH) {
        base = col::btnRedCap;
        top = col::btnRedTop;
    }
    if (style == ButtonStyle::LightGreyV) {
        base = col::btnGreyCap;
        top = col::btnGreyTop;
    }
    if (down) {
        base = base.darker(0.25f);
        top = top.darker(0.25f);
    }
    if (hovered && !down)
        top = top.brighter(0.14f);

    const auto cap = outer.reduced(px(0.35f)).translated(0.0f, down ? px(0.28f) : 0.0f);
    juce::ColourGradient grad(top, cap.getX(), cap.getY(), base.darker(0.18f), cap.getX(), cap.getBottom(), false);
    g.setGradientFill(grad);
    g.fillRoundedRectangle(cap, rad);

    // Subtle specular stadium crown highlight
    g.setColour(juce::Colours::white.withAlpha(style == ButtonStyle::LightGreyV ? 0.55f : 0.22f));
    g.drawRoundedRectangle(cap.reduced(0.6f), rad, 0.95f);

    if (activeHighlight) {
        g.setColour(style == ButtonStyle::LightGreyV ? col::ledRed : col::amber);
        g.drawRoundedRectangle(outer.expanded(px(0.3f)), rad + 1.0f, 1.4f);
    }

    if (capLabel.isNotEmpty()) {
        const juce::Colour txtCol = (style == ButtonStyle::LightGreyV) ? col::inkShiftGrey : col::inkWhite;
        g.setColour(txtCol);
        g.setFont(makeFont(Face::archivoCond, px(2.05f)));
        g.drawText(capLabel, cap, juce::Justification::centred, false);
    }
}

void drawGreenLcd(juce::Graphics &g, juce::Rectangle<float> bezelMm,
                  const juce::String &line1, const juce::String &line2, bool hovered)
{
    const auto outer = rectMm(bezelMm.getX(), bezelMm.getY(), bezelMm.getWidth(), bezelMm.getHeight());
    const float rad = px(2.2f);

    // Drop shadow behind red beveled LCD bezel
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillRoundedRectangle(outer.translated(px(0.4f), px(0.65f)), rad);

    // Mitered red LCD bevel frame
    juce::ColourGradient redFrame(col::chassisRedHi, outer.getX(), outer.getY(),
                                  col::chassisRedDark, outer.getRight(), outer.getBottom(), false);
    g.setGradientFill(redFrame);
    g.fillRoundedRectangle(outer, rad);

    // Top-left bright edge, bottom-right deep shadow
    g.setColour(juce::Colours::white.withAlpha(0.26f));
    g.drawRoundedRectangle(outer.reduced(0.7f), rad, 1.2f);
    if (hovered) {
        g.setColour(col::amber.withAlpha(0.65f));
        g.drawRoundedRectangle(outer.reduced(0.5f), rad, 1.4f);
    }

    // Inner dark recessed rubber gasket & backlit olive-green glass (64.7 x 17.3 mm proportion)
    const auto gasket = outer.reduced(px(4.8f), px(4.6f));
    g.setColour(juce::Colour(0xff141812));
    g.fillRoundedRectangle(gasket.expanded(px(1.1f)), px(1.0f));

    juce::ColourGradient glassGrad(col::lcdGlassTop, gasket.getX(), gasket.getY(),
                                   col::lcdGlassBot, gasket.getX(), gasket.getBottom(), false);
    g.setGradientFill(glassGrad);
    g.fillRoundedRectangle(gasket, px(0.7f));

    // Inner top bezel shadow cast onto green glass
    g.setColour(juce::Colours::black.withAlpha(0.28f));
    g.fillRect(gasket.getX(), gasket.getY(), gasket.getWidth(), px(0.9f));
    g.fillRect(gasket.getX(), gasket.getY(), px(0.7f), gasket.getHeight());

    // 2 x 16 dot-matrix character grid via LcdFont.h
    const auto textArea = gasket.reduced(px(2.4f), px(1.9f));
    const float cellW = textArea.getWidth() / 16.0f;
    const float rowH = textArea.getHeight() * 0.48f;
    const float cellH = rowH * 0.88f;

    auto pad16 = [](const juce::String &s) {
        juce::String out = s.substring(0, 16);
        while (out.length() < 16)
            out += ' ';
        return out;
    };
    const juce::String l1 = pad16(line1);
    const juce::String l2 = pad16(line2);

    const float dotPitchX = (cellW * 0.86f) / 5.0f;
    const float dotPitchY = cellH / 8.0f;
    const float dotSz = std::max(1.0f, std::min(dotPitchX, dotPitchY) * 0.78f);

    for (int row = 0; row < 2; ++row) {
        const juce::String &line = (row == 0) ? l1 : l2;
        const float ry = textArea.getY() + (row == 0 ? 0.0f : (textArea.getHeight() - cellH));
        for (int colIdx = 0; colIdx < 16; ++colIdx) {
            const float cx = textArea.getX() + static_cast<float>(colIdx) * cellW + cellW * 0.07f;
            const uint32_t ch = static_cast<uint32_t>(static_cast<unsigned char>(line[colIdx]));
            const auto *glyph = lcdfont::glyph(ch);
            for (int gy = 0; gy < 8; ++gy) {
                const uint8_t bits = glyph[gy];
                for (int gx = 0; gx < 5; ++gx) {
                    const bool on = ((bits >> (4 - gx)) & 1U) != 0;
                    g.setColour(on ? col::lcdPixelOn : col::lcdPixelOff.withAlpha(0.32f));
                    g.fillRect(cx + static_cast<float>(gx) * dotPitchX,
                               ry + static_cast<float>(gy) * dotPitchY, dotSz, dotSz);
                }
            }
        }
    }

    // Subtle diagonal glass glare
    juce::Path glare;
    glare.startNewSubPath(gasket.getX(), gasket.getY());
    glare.lineTo(gasket.getX() + gasket.getWidth() * 0.42f, gasket.getY());
    glare.lineTo(gasket.getX() + gasket.getWidth() * 0.20f, gasket.getBottom());
    glare.lineTo(gasket.getX(), gasket.getBottom());
    glare.closeSubPath();
    g.setColour(juce::Colours::white.withAlpha(0.065f));
    g.fillPath(glare);
}

void drawPitch7Seg(juce::Graphics &g, juce::Rectangle<float> winMm, const juce::String &text)
{
    const auto r = rectMm(winMm.getX(), winMm.getY(), winMm.getWidth(), winMm.getHeight());
    g.setColour(juce::Colour(0xff0a0507));
    g.fillRoundedRectangle(r.expanded(px(0.45f)), px(1.0f));
    g.setColour(col::segBg);
    g.fillRoundedRectangle(r, px(0.8f));
    g.setColour(juce::Colour(0xff381c22));
    g.drawRoundedRectangle(r, px(0.8f), 1.0f);

    // Parse up to 3 characters + optional decimal point attached to preceding digit
    char digits[3] = {' ', ' ', ' '};
    bool dots[3] = {false, false, false};
    int dIdx = 0;
    for (int i = 0; i < text.length() && dIdx < 3; ++i) {
        const char c = static_cast<char>(text[i]);
        if (c == '.') {
            if (dIdx > 0)
                dots[dIdx - 1] = true;
            continue;
        }
        digits[dIdx++] = c;
    }
    // Right-align if fewer than 3 digits
    while (dIdx < 3 && dIdx > 0) {
        digits[2] = digits[1]; digits[1] = digits[0]; digits[0] = ' ';
        dots[2] = dots[1];     dots[1] = dots[0];     dots[0] = false;
        ++dIdx;
    }

    const auto inner = r.reduced(px(2.1f), px(1.7f));
    const float slotW = inner.getWidth() / 3.0f;
    const float digW = slotW * 0.72f;
    const float digH = inner.getHeight();
    for (int i = 0; i < 3; ++i) {
        drawSevenSegDigit(g, inner.getX() + static_cast<float>(i) * slotW + slotW * 0.08f,
                          inner.getY(), digW, digH, digits[i], dots[i]);
    }
}

void drawEditMiniKnob(juce::Graphics &g, juce::Rectangle<float> boundsPx, float norm01,
                      bool bipolar, bool hovered, bool locked)
{
    const auto c = boundsPx.getCentre();
    // Fit the full outer track arc + stroke strictly inside boundsPx (zero overlap with labels/pills)
    const float strokeW = (boundsPx.getHeight() < 32.0f) ? 2.2f : 2.8f;
    const float arcGap = (boundsPx.getHeight() < 32.0f) ? 2.4f : 3.0f;
    const float maxOuter = std::min(boundsPx.getWidth(), boundsPx.getHeight()) * 0.5f - 1.0f;
    const float rArc = std::max(7.5f, maxOuter - strokeW * 0.5f);
    const float rad = std::max(5.5f, rArc - arcGap);

    const float startA = -135.0f * DEG2RAD;
    const float endA = +135.0f * DEG2RAD;
    const float valA = startA + (endA - startA) * std::clamp(norm01, 0.0f, 1.0f);

    juce::Path bgArc;
    bgArc.addCentredArc(c.x, c.y, rArc, rArc, 0.0f, startA, endA, true);
    g.setColour(col::collarFloor);
    g.strokePath(bgArc, juce::PathStrokeType(strokeW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    juce::Path valArc;
    const float a0 = bipolar ? 0.0f : startA;
    valArc.addCentredArc(c.x, c.y, rArc, rArc, 0.0f, std::min(a0, valA), std::max(a0, valA), true);
    const bool isZeroGreen = (!bipolar && norm01 <= 0.005f) || (bipolar && std::abs(norm01 - 0.5f) < 0.015f);
    g.setColour(isZeroGreen ? col::ledGreen : col::ledRed);
    g.strokePath(valArc, juce::PathStrokeType(strokeW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Matte black cap
    g.setColour(juce::Colours::black.withAlpha(0.45f));
    g.fillEllipse(c.x - rad + 0.8f, c.y - rad + 1.1f, rad * 2.0f, rad * 2.0f);
    juce::ColourGradient grad(juce::Colour(0xff2d323b), c.x - rad, c.y - rad,
                              juce::Colour(0xff13151a), c.x + rad, c.y + rad, false);
    g.setGradientFill(grad);
    g.fillEllipse(c.x - rad, c.y - rad, rad * 2.0f, rad * 2.0f);
    g.setColour(locked ? col::amber : (hovered ? col::inkWhite : col::knobBevel));
    g.drawEllipse(c.x - rad, c.y - rad, rad * 2.0f, rad * 2.0f, locked ? 1.4f : 0.95f);

    // Crisp white pointer
    const float sn = std::sin(valA);
    const float cs = -std::cos(valA);
    g.setColour(col::inkWhite);
    g.drawLine(c.x + sn * (rad * 0.25f), c.y + cs * (rad * 0.25f),
               c.x + sn * (rad * 0.88f), c.y + cs * (rad * 0.88f), (boundsPx.getHeight() < 32.0f) ? 1.6f : 2.0f);
}

void drawEditReadoutPill(juce::Graphics &g, juce::Rectangle<float> boundsPx,
                         const juce::String &text, bool accent)
{
    g.setColour(col::readoutBg);
    g.fillRoundedRectangle(boundsPx, 3.0f);
    g.setColour(accent ? col::amber.withAlpha(0.7f) : col::slateBorder);
    g.drawRoundedRectangle(boundsPx, 3.0f, 1.0f);
    g.setColour(accent ? col::ledGreen : col::inkWhite);
    g.setFont(makeFont(Face::mono, std::min(12.0f, boundsPx.getHeight() * 0.72f)));
    g.drawText(text, boundsPx.reduced(2.0f, 0.0f), juce::Justification::centred, true);
}

void drawWoodenPitchStick(juce::Graphics &g, juce::Rectangle<float> slot, float normMinus1To1, bool active)
{
    // Authentic Clavia horizontal carved Scandinavian beechwood U-saddle Pitch Stick
    g.setColour(juce::Colour(0xff06070a));
    g.fillRoundedRectangle(slot.expanded(1.2f), 2.5f);
    juce::ColourGradient slotGrad(juce::Colour(0xff050608), slot.getX(), slot.getY(),
                                  juce::Colour(0xff161920), slot.getX(), slot.getBottom(), false);
    g.setGradientFill(slotGrad);
    g.fillRoundedRectangle(slot, 2.0f);

    g.setColour(active ? col::amber : juce::Colours::white.withAlpha(0.16f));
    g.drawRoundedRectangle(slot, 2.0f, active ? 1.2f : 0.85f);

    // Subtle zero-crossing center tick below horizontal slot
    const float midX = slot.getCentreX();
    g.setColour(col::inkWhite.withAlpha(0.55f));
    g.fillRect(midX - 0.8f, slot.getBottom() + 4.0f, 1.6f, 5.0f);

    // Sculpted rectangular Scandinavian beechwood U-saddle block (W:H ~= 1.82:1)
    const float bend = std::clamp(normMinus1To1, -1.0f, 1.0f);
    const float woodH = slot.getHeight() - 4.5f;
    const float woodW = std::min(slot.getWidth() * 0.61f, woodH * 1.82f);
    const float maxVisualTravel = (slot.getWidth() - woodW) * 0.44f;
    const float cx = midX + bend * maxVisualTravel;
    const juce::Rectangle<float> wood(cx - woodW * 0.5f, slot.getCentreY() - woodH * 0.5f, woodW, woodH);

    // Dynamic cast shadow inside dark recessed cutout
    g.setColour(juce::Colours::black.withAlpha(0.72f));
    g.fillRoundedRectangle(wood.translated(3.4f - bend * 2.5f, 2.6f), 2.2f);

    // 3D outer side flank depth (toasted beechwood right wall)
    const float flankW = std::max(3.8f, woodW * 0.11f);
    juce::ColourGradient flankGrad(juce::Colour(0xff8c5320), wood.getRight() - flankW, wood.getY(),
                                   juce::Colour(0xff562d0c), wood.getRight(), wood.getBottom(), false);
    g.setGradientFill(flankGrad);
    g.fillRoundedRectangle(wood, 2.2f);

    // Concave U-shaped finger saddle top face (raised left & right cheeks, scooped honey-beech valley)
    const juce::Rectangle<float> face(wood.getX(), wood.getY(), woodW - flankW * 0.65f, woodH);
    const uint32_t crestHex = active ? 0xfff9ddaau : 0xfff3d196u;
    const uint32_t valleyHex = active ? 0xffd99a4eu : 0xffcc8c40u;
    juce::ColourGradient saddleGrad(juce::Colour(0xffe4b069), face.getX(), face.getY(),
                                    juce::Colour(0xffa76726), face.getRight(), face.getY(), false);
    saddleGrad.addColour(0.11, juce::Colour(crestHex));
    saddleGrad.addColour(0.26, juce::Colour(0xffb4732f));
    saddleGrad.addColour(0.52, juce::Colour(valleyHex));
    saddleGrad.addColour(0.80, juce::Colour(0xffe6b46c));
    saddleGrad.addColour(0.91, juce::Colour(crestHex));
    g.setGradientFill(saddleGrad);
    g.fillRoundedRectangle(face, 2.0f);

    g.saveState();
    juce::Path faceClip;
    faceClip.addRoundedRectangle(face, 2.0f);
    g.reduceClipRegion(faceClip);

    struct WoodFiber { float u; float bend; float width; bool dark; };
    static constexpr std::array<WoodFiber, 11> kGrainFibers = {{
        {-0.22f, 2.2f, 0.90f, true},  {-0.07f, 1.4f, 0.75f, false},
        { 0.06f, 2.8f, 1.05f, true},  { 0.17f, 1.1f, 0.70f, false},
        { 0.31f, 3.1f, 0.95f, true},  { 0.46f, 1.9f, 0.80f, false},
        { 0.58f, 2.5f, 1.05f, true},  { 0.71f, 1.3f, 0.70f, false},
        { 0.86f, 2.9f, 0.95f, true},  { 1.02f, 1.7f, 0.75f, false},
        { 1.18f, 2.1f, 0.90f, true},
    }};
    std::for_each(kGrainFibers.begin(), kGrainFibers.end(), [&](const WoodFiber &f) {
        const float x0 = face.getX() + f.u * face.getWidth();
        g.setColour(f.dark ? juce::Colour(0x286b3610) : juce::Colour(0x1effecc8));
        juce::Path fiber;
        fiber.startNewSubPath(x0 - 8.0f, face.getBottom() + 1.0f);
        fiber.quadraticTo(x0 + f.bend, face.getCentreY(), x0 + 9.0f, face.getY() - 1.0f);
        g.strokePath(fiber, juce::PathStrokeType(f.width));
    });

    juce::ColourGradient vertLight(juce::Colour(0x3cfff6e0), face.getX(), face.getY(),
                                   juce::Colour(0x34461e06), face.getX(), face.getBottom(), false);
    vertLight.addColour(0.45, juce::Colours::transparentBlack);
    g.setGradientFill(vertLight);
    g.fillRect(face);

    juce::Path topLip;
    topLip.startNewSubPath(face.getX() + 2.0f, face.getY() + 1.5f);
    topLip.quadraticTo(face.getCentreX(), face.getY() + 3.4f, face.getRight() - 2.0f, face.getY() + 1.5f);
    g.setColour(juce::Colour(0x74fff6e2));
    g.strokePath(topLip, juce::PathStrokeType(1.15f));
    g.restoreState();

    g.setColour(active ? juce::Colour(0xccfcea9au) : juce::Colour(0xb84a260bu));
    g.drawRoundedRectangle(wood, 2.2f, 0.95f);
}

void drawStoneModWheel(juce::Graphics &g, juce::Rectangle<float> slot, float norm0To1, bool active)
{
    // Authentic Clavia narrow arched pale Swedish stone Modulation Wheel with carved V-notch
    g.setColour(juce::Colour(0xff050608));
    g.fillRoundedRectangle(slot.expanded(1.2f), 2.5f);
    g.setColour(active ? col::amber : juce::Colours::white.withAlpha(0.16f));
    g.drawRoundedRectangle(slot.expanded(1.2f), 2.5f, active ? 1.2f : 0.85f);

    const juce::Rectangle<float> wheel = slot.reduced(2.2f, 3.0f);
    const float xL = wheel.getX();
    const float xR = wheel.getRight();
    const float yT = wheel.getY();
    const float yB = wheel.getBottom();
    const float yM = wheel.getCentreY();
    const float tipR = wheel.getWidth() * 0.42f;

    juce::Path stonePath;
    stonePath.startNewSubPath(xL + 2.8f, yT + tipR);
    stonePath.quadraticTo(xL + wheel.getWidth() * 0.48f, yT - 0.5f, xR - 1.2f, yT + tipR);
    stonePath.lineTo(xR - 0.8f, yB - tipR);
    stonePath.quadraticTo(xL + wheel.getWidth() * 0.48f, yB + 0.5f, xL + 2.8f, yB - tipR);
    stonePath.quadraticTo(xL - 1.3f, yM, xL + 2.8f, yT + tipR);
    stonePath.closeSubPath();

    g.setColour(juce::Colour(0xb0000000));
    g.fillPath(stonePath, juce::AffineTransform::translation(1.4f, 0.8f));

    g.saveState();
    g.reduceClipRegion(stonePath);

    const uint32_t crownHex = active ? 0xffeaece8u : 0xffdfe2ddu;
    juce::ColourGradient cylGrad(juce::Colour(0xff7b7f7d), xL, yT,
                                 juce::Colour(0xff666a68), xL, yB, false);
    cylGrad.addColour(0.14, juce::Colour(0xffc5c8c3));
    cylGrad.addColour(0.38, juce::Colour(crownHex));
    cylGrad.addColour(0.68, juce::Colour(0xffc2c6c1));
    cylGrad.addColour(0.88, juce::Colour(0xff999d99));
    g.setGradientFill(cylGrad);
    g.fillRect(wheel.expanded(2.0f));

    juce::ColourGradient rimGrad(juce::Colour(0x38ffffff), xL, yM,
                                 juce::Colour(0x58242827), xR, yM, false);
    rimGrad.addColour(0.36, juce::Colour(0x46ffffff));
    rimGrad.addColour(0.65, juce::Colours::transparentWhite);
    g.setGradientFill(rimGrad);
    g.fillRect(wheel.expanded(2.0f));

    const float clamped = std::clamp(norm0To1, 0.0f, 1.0f);
    const float scrollY = (1.0f - clamped) * 72.0f;
    static constexpr auto kSpeckIndices = makeIndexArray(std::make_index_sequence<96>{});
    std::for_each(kSpeckIndices.begin(), kSpeckIndices.end(), [&](uint32_t idx) {
        const uint32_t h = idx * 747796405u + 2891336453u;
        const float fx = static_cast<float>(h & 255u) / 255.0f;
        const float fy = static_cast<float>((h >> 8) & 255u) / 255.0f;
        const float sx = xL + 1.0f + fx * (wheel.getWidth() - 2.0f);
        const float sy = yT + std::fmod(fy * wheel.getHeight() + scrollY, wheel.getHeight());
        const uint32_t kind = (h >> 16) & 3u;
        const juce::Colour speck = (kind == 0u) ? juce::Colour(0x4c3e4240)
                                 : (kind == 1u) ? juce::Colour(0x58f7f9f5)
                                                : juce::Colour(0x406e7270);
        g.setColour(speck);
        const float sz = (h & 0x40000u) ? 1.55f : 1.0f;
        g.fillEllipse(sx, sy, sz, sz);
    });

    const float topY = slot.getY() + 16.0f;
    const float botY = slot.getBottom() - 16.0f;
    const float ny = botY - clamped * (botY - topY);
    const float notchX = xL + 2.5f;
    const float notchW = wheel.getWidth() - 5.0f;

    g.setColour(juce::Colour(0x64626664));
    g.fillRoundedRectangle(notchX - 0.5f, ny - 2.3f, notchW + 1.0f, 1.1f, 0.55f);
    g.setColour(juce::Colour(0xc4424644));
    g.fillRoundedRectangle(notchX, ny - 1.3f, notchW, 2.0f, 0.95f);
    g.setColour(juce::Colour(0xe0f7f9f5));
    g.fillRoundedRectangle(notchX, ny + 0.8f, notchW, 1.2f, 0.6f);

    juce::ColourGradient topAO(juce::Colour(0x98000000), xL, yT, juce::Colours::transparentBlack, xL, yT + 10.0f, false);
    g.setGradientFill(topAO);
    g.fillRect(xL - 2.0f, yT, wheel.getWidth() + 4.0f, 11.0f);
    juce::ColourGradient botAO(juce::Colours::transparentBlack, xL, yB - 10.0f, juce::Colour(0x98000000), xL, yB, false);
    g.setGradientFill(botAO);
    g.fillRect(xL - 2.0f, yB - 11.0f, wheel.getWidth() + 4.0f, 11.0f);
    g.restoreState();

    g.setColour(juce::Colour(0x88242826));
    g.strokePath(stonePath, juce::PathStrokeType(0.85f));
}

juce::Rectangle<float> keybedBlackKeyRectPx(juce::Rectangle<float> keybedPx, int keyIndex0to48, int whiteIndexBefore) noexcept
{
    const float wkW = keybedPx.getWidth() / static_cast<float>(kKeybedNumWhite);
    const float bkW = wkW * 0.62f;
    const float bkH = keybedPx.getHeight() * 0.61f;
    const float offset = kKeybedBlackOffset[static_cast<size_t>(keyIndex0to48 % 12)] * wkW;
    return {keybedPx.getX() + static_cast<float>(whiteIndexBefore) * wkW - bkW * 0.5f + offset,
            keybedPx.getY(), bkW, bkH};
}

void drawPlayableKeybed(juce::Graphics &g, juce::Rectangle<float> keybedPx, uint64_t heldLo, uint64_t heldHi)
{
    const float wkW = keybedPx.getWidth() / static_cast<float>(kKeybedNumWhite);
    auto isHeld = [&](int midi) -> bool {
        return (midi < 64) ? ((heldLo & (1ULL << midi)) != 0)
                           : ((heldHi & (1ULL << (midi - 64))) != 0);
    };

    static constexpr auto kKeyIndices = makeIndexArray(std::make_index_sequence<kKeybedNumKeys>{});

    // 1. Sculpted semi-weighted warm-ivory white keys
    int whiteIdx = 0;
    std::for_each(kKeyIndices.begin(), kKeyIndices.end(), [&](uint32_t i) {
        const int note = kKeybedFirstMidi + static_cast<int>(i);
        if (kKeybedBlack[static_cast<size_t>(note % 12)])
            return;

        const bool held = isHeld(note);
        const juce::Rectangle<float> r(keybedPx.getX() + static_cast<float>(whiteIdx) * wkW + 0.5f,
                                       keybedPx.getY(), wkW - 1.2f, keybedPx.getHeight());
        const juce::Colour topC(held ? 0xffeae2da : 0xfffdfbf6);
        const juce::Colour midC(held ? 0xffdfd5cb : 0xfff3efe5);
        const juce::Colour botC(held ? 0xffc8bcb2 : 0xffddd7c9);

        juce::ColourGradient kg(topC, r.getX(), r.getY(), botC, r.getX(), r.getBottom(), false);
        kg.addColour(0.84, midC);
        g.setGradientFill(kg);
        g.fillRoundedRectangle(r, 2.8f);

        g.setColour(juce::Colours::white.withAlpha(held ? 0.14f : 0.36f));
        g.drawLine(r.getX() + 1.0f, r.getY() + 2.0f, r.getX() + 1.0f, r.getBottom() - 4.0f, 0.85f);

        g.setColour(juce::Colour(0xff23252a).withAlpha(0.55f));
        g.drawRoundedRectangle(r, 2.8f, 0.75f);

        if (held) {
            juce::ColourGradient pressGlow(col::chassisRed.withAlpha(0.18f), r.getX(), r.getBottom() - 42.0f,
                                           col::ledRed.withAlpha(0.0f), r.getX(), r.getY() + 12.0f, false);
            g.setGradientFill(pressGlow);
            g.fillRoundedRectangle(r, 2.8f);
            g.setColour(col::ledRed.withAlpha(0.88f));
            g.fillRoundedRectangle(r.getX() + 4.0f, r.getBottom() - 7.5f, r.getWidth() - 8.0f, 3.4f, 1.6f);
        }

        if (note % 12 == 0) {
            const int oct = (note / 12) - 1;
            g.setFont(makeFont(Face::mono, 10.0f));
            g.setColour(held ? col::chassisRed : juce::Colour(0xff6b655c));
            g.drawText("C" + juce::String(oct),
                       juce::Rectangle<float>(r.getX(), r.getBottom() - 25.0f, r.getWidth(), 14.0f),
                       juce::Justification::centred, false);
        }
        ++whiteIdx;
    });

    // Overhang cast shadow along top of white keys
    juce::ColourGradient topShadow(juce::Colours::black.withAlpha(0.50f), 0.0f, keybedPx.getY(),
                                   juce::Colours::transparentBlack, 0.0f, keybedPx.getY() + 16.0f, false);
    g.setGradientFill(topShadow);
    g.fillRect(keybedPx.getX(), keybedPx.getY(), keybedPx.getWidth(), 16.0f);

    // 2. Sculpted beveled ebony black keys with authentic Fatar offsets
    whiteIdx = 0;
    std::for_each(kKeyIndices.begin(), kKeyIndices.end(), [&](uint32_t i) {
        const int keyIdx = static_cast<int>(i);
        const int note = kKeybedFirstMidi + keyIdx;
        if (!kKeybedBlack[static_cast<size_t>(note % 12)]) {
            ++whiteIdx;
            return;
        }

        const bool held = isHeld(note);
        const juce::Rectangle<float> r = keybedBlackKeyRectPx(keybedPx, keyIdx, whiteIdx);

        g.setColour(juce::Colours::black.withAlpha(held ? 0.36f : 0.60f));
        g.fillRoundedRectangle(r.translated(held ? 1.5f : 3.2f, held ? 2.5f : 4.5f), 2.8f);

        juce::ColourGradient bg(juce::Colour(held ? 0xff46161b : 0xff2c303a), r.getX(), r.getY(),
                                juce::Colour(held ? 0xff22090c : 0xff0d0f14), r.getX(), r.getBottom(), false);
        bg.addColour(0.75, juce::Colour(held ? 0xff321014 : 0xff161920));
        g.setGradientFill(bg);
        g.fillRoundedRectangle(r, 2.6f);

        const juce::Rectangle<float> topFace = r.reduced(3.4f, 0.0f).withTrimmedTop(2.0f).withTrimmedBottom(12.0f);
        juce::ColourGradient topG(juce::Colour(held ? 0xff5a1d24 : 0xff3b404c), topFace.getX(), topFace.getY(),
                                  juce::Colour(held ? 0xff381217 : 0xff1f222a), topFace.getX(), topFace.getBottom(), false);
        g.setGradientFill(topG);
        g.fillRoundedRectangle(topFace, 1.8f);

        g.setColour(juce::Colours::white.withAlpha(held ? 0.14f : 0.24f));
        g.drawHorizontalLine(static_cast<int>(r.getBottom() - 10.5f), r.getX() + 4.0f, r.getRight() - 4.0f);

        if (held) {
            g.setColour(col::ledRed.withAlpha(0.92f));
            g.fillRoundedRectangle(r.getX() + 4.5f, r.getBottom() - 6.8f, r.getWidth() - 9.0f, 2.8f, 1.3f);
        }

        g.setColour(juce::Colours::black.withAlpha(0.88f));
        g.drawRoundedRectangle(r, 2.6f, 0.9f);
    });
}

} // namespace nl3ui
