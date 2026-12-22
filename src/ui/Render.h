/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
// Hardware-grade Rack 3 control and display renderers: 15-LED ring encoders, top knobs, 2x3 windows, LCD, 7-seg.
#pragma once
#include "Look.h"

namespace nl3ui
{

enum class RingColorClass : uint8_t
{
    AllRed = 0,
    ZeroOffGreen,       // Index 0 (7:48) is lime-green when at 0
    BipolarCenterGreen  // Index 7 (12:00) is lime-green when centered
};

enum class EncoderScale : uint8_t
{
    None = 0,
    ZeroToTen,       // 0, 2, 4, 5, 6, 8, 10
    LfoRate,         // 34s, 6s, 2s, 2Hz, 8Hz, 30Hz, 100Hz, 540Hz
    EnvTime,         // 0, 5m, 50m, 0.3s, 1.5s, 5s, 15s, 45s
    FilterFreq       // 12Hz, 45, 120, 300, 800, 2k, 6k, 20k
};

struct RingState
{
    int baseVal = 0;         // 0..127
    int liveVal = 0;         // 0..127 (includes live Wheel/AT morph)
    bool morphAssign = false;
    int morphDelta = 0;      // -127..+127 when morphAssign == true
    bool hovered = false;
    bool locked = false;
    float capAngleRad = 0.0f; // continuous endless encoder cap rotation angle
};

// Exact Nord Lead 3 OS v1.20 15-LED ring quantization (ROM $12938E / $129380)
int valToLedIdx(int val, RingColorClass colorClass = RingColorClass::ZeroOffGreen) noexcept;

enum class ButtonStyle : uint8_t
{
    CharcoalH = 0, // 8.8 x 5.2 mm
    CharcoalV,     // 5.2 x 8.8 mm
    RedH,          // WRITE button (8.8 x 5.2 mm)
    LightGreyV,    // Shift button (5.2 x 8.8 mm)
    CompactH       // 7.2 x 4.4 mm (sub-toolbar & Bank/Prev/Next)
};

// Static radial scale ticks & static collar base drawn onto cached background around each 15-LED collar
void drawEncoderScaleMarks(juce::Graphics &g, juce::Point<float> centerMm, EncoderScale scale, float radiusScale = 1.0f);
void drawEncoderBaseStatic(juce::Graphics &g, juce::Point<float> centerMm, float radiusScale = 1.0f);

// Signature 24.9 mm 15-LED circular collar + fluted matte-black endless encoder cap
void drawLedRingEncoder(juce::Graphics &g, juce::Point<float> centerMm,
                        RingColorClass colorClass, const RingState &state,
                        float radiusScale = 1.0f, bool basePrebaked = false);

// Top-row 11.6 mm fluted performance pot with white pointer stripe (optional Master Level curved wedge)
void drawTopPointerKnob(juce::Graphics &g, juce::Point<float> centerMm, float norm01,
                        bool masterWedge = false, bool hovered = false, bool locked = false,
                        bool dimmed = false);

// Large 22.0 mm smooth-skirt Rotary Dial with recessed concave finger dimple
void drawRotaryDial(juce::Graphics &g, juce::Point<float> centerMm, float angleRad, bool hovered = false);

// 2x3 triangular LED selector window (0..2 left col bottom->top pointing <, 3..5 right col top->bottom pointing >)
void draw2x3ArrowWindow(juce::Graphics &g, juce::Point<float> centerMm, int activeIndex, bool dimMuted = false);

// Circular status LED (3.0 mm lens in 4.0 mm bezel, red or lime-green)
void drawCircularLed(juce::Graphics &g, juce::Point<float> centerMm, bool isGreen, float level01);

// Sculpted stadium-crowned hardware button
juce::Rectangle<float> buttonBoundsMm(juce::Point<float> centerMm, ButtonStyle style) noexcept;
void drawSculptedButton(juce::Graphics &g, juce::Point<float> centerMm, ButtonStyle style,
                        bool down = false, bool hovered = false, bool activeHighlight = false,
                        const juce::String &capLabel = {});

// Beveled chassis-red 2x16 backlit green dot-matrix LCD (76.9 x 29.6 mm bezel, 64.7 x 17.3 mm glass)
void drawGreenLcd(juce::Graphics &g, juce::Rectangle<float> bezelMm,
                  const juce::String &line1, const juce::String &line2, bool hovered = false);

// 3-digit ruby-red 7-segment Pitch display (23.0 x 11.8 mm)
void drawPitch7Seg(juce::Graphics &g, juce::Rectangle<float> winMm, const juce::String &text);

// Compact rack-styled knob & dark readout pill for EDIT views
void drawEditMiniKnob(juce::Graphics &g, juce::Rectangle<float> boundsPx, float norm01,
                      bool bipolar = false, bool hovered = false, bool locked = false);
void drawEditReadoutPill(juce::Graphics &g, juce::Rectangle<float> boundsPx,
                         const juce::String &text, bool accent = false);

// Authentic Clavia lower performance deck: Wooden Pitch Stick, Stone Mod Wheel, and 49-key Fatar Keybed (logical px)
void drawWoodenPitchStick(juce::Graphics &g, juce::Rectangle<float> slotPx, float normMinus1To1, bool active);
void drawStoneModWheel(juce::Graphics &g, juce::Rectangle<float> slotPx, float norm0To1, bool active);
void drawPlayableKeybed(juce::Graphics &g, juce::Rectangle<float> keybedPx, uint64_t heldLo, uint64_t heldHi);
juce::Rectangle<float> keybedBlackKeyRectPx(juce::Rectangle<float> keybedPx, int keyIndex0to48, int whiteIndexBefore) noexcept;

} // namespace nl3ui
