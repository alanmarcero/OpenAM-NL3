/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
// Hardware Rack 3 palette, mm->px geometry, SIL OFL font cache, material frames, icons, and LookAndFeel.
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>

namespace nl3ui
{

// Exact physical faceplate reference: 439.0 x 183.0 mm upper panel + 53.0 mm lower keyboard/cheek deck -> 1840 x 990 logical px (1:1).
inline constexpr float FACE_W_MM = 439.0f;
inline constexpr float FACE_H_MM = 236.2f;
inline constexpr int PANEL_W = 1840;
inline constexpr int PANEL_H = 990;
inline constexpr float MM = static_cast<float>(PANEL_W) / FACE_W_MM; // ~4.191344 px/mm

inline constexpr float PITCH_STICK_X = 50.0f;
inline constexpr float PITCH_STICK_Y = 802.0f;
inline constexpr float PITCH_STICK_W = 108.0f;
inline constexpr float PITCH_STICK_H = 40.0f;
inline constexpr float MOD_WHEEL_X = 201.0f;
inline constexpr float MOD_WHEEL_Y = 826.0f;
inline constexpr float MOD_WHEEL_W = 26.0f;
inline constexpr float MOD_WHEEL_H = 134.0f;
inline constexpr float KEYBED_X = 280.0f;
inline constexpr float KEYBED_Y = 784.0f;
inline constexpr float KEYBED_W = 1536.0f;
inline constexpr float KEYBED_H = 194.0f;

inline float px(float mm) noexcept { return mm * MM; }
inline juce::Point<float> pt(float xMm, float yMm) noexcept { return {xMm * MM, yMm * MM}; }
inline juce::Rectangle<float> rectMm(float xMm, float yMm, float wMm, float hMm) noexcept
{
    return {xMm * MM, yMm * MM, wMm * MM, hMm * MM};
}

namespace col
{
inline const juce::Colour chassisRed      {0xffc61e2b};
inline const juce::Colour chassisRedHi    {0xffd82d39};
inline const juce::Colour chassisRedDark  {0xff8a111a};
inline const juce::Colour chassisEdge     {0xff4e070c};

inline const juce::Colour slateDark       {0xff2c3542};
inline const juce::Colour slateDeep       {0xff1f2630};
inline const juce::Colour slateBorder     {0xff151b23};

inline const juce::Colour moduleGrey      {0xff727e8c};
inline const juce::Colour moduleGreyHi    {0xff7d8a98};
inline const juce::Colour moduleGreyLo    {0xff667280};

inline const juce::Colour amber           {0xffe2a34c};
inline const juce::Colour amberHi         {0xffebb667};
inline const juce::Colour amberDark       {0xffb97d2c};

inline const juce::Colour inkWhite        {0xfff3f5f7};
inline const juce::Colour inkShiftGrey    {0xff10141c};
inline const juce::Colour inkShiftSlate   {0xff9eb8d2};
inline const juce::Colour pillDark        {0xff222933};
inline const juce::Colour wordmarkDark    {0xff1e242c};

inline const juce::Colour collarRim       {0xff1a1d22};
inline const juce::Colour collarFloor     {0xff0e1014};
inline const juce::Colour knobCapBase     {0xff14161a};
inline const juce::Colour knobCapTop      {0xff212429};
inline const juce::Colour knobBevel       {0xff484e58};

inline const juce::Colour ledOff          {0xff46403c};
inline const juce::Colour ledPocket       {0xff2a2624};
inline const juce::Colour ledRed          {0xffff2436};
inline const juce::Colour ledRedCore      {0xffffa6ac};
inline const juce::Colour ledRedGlow      {0xffe61424};
inline const juce::Colour ledGreen        {0xffb6ea34};
inline const juce::Colour ledGreenCore    {0xfff2ffbe};
inline const juce::Colour ledGreenGlow    {0xff7ec418};

inline const juce::Colour btnBezel        {0xff0f1115};
inline const juce::Colour btnCharcoal     {0xff2c3037};
inline const juce::Colour btnCharcoalTop  {0xff373c45};
inline const juce::Colour btnRedCap       {0xffd12e2e};
inline const juce::Colour btnRedTop       {0xffe64c4a};
inline const juce::Colour btnGreyCap      {0xffb8bcc4};
inline const juce::Colour btnGreyTop      {0xffd6dae2};

inline const juce::Colour lcdGlassTop     {0xff9ac446};
inline const juce::Colour lcdGlassBot     {0xff82aa34};
inline const juce::Colour lcdPixelOn      {0xff1a2618};
inline const juce::Colour lcdPixelOff     {0xff7ba230};

inline const juce::Colour segBg           {0xff1c0c10};
inline const juce::Colour segOff          {0xff3d181e};
inline const juce::Colour segOn           {0xffff2434};
inline const juce::Colour segCore         {0xffff9ca4};

inline const juce::Colour menuBg          {0xff1c2128};
inline const juce::Colour menuHi          {0xffc61e2b};
inline const juce::Colour readoutBg       {0xff151a21};
} // namespace col

enum class Face { michroma, archivoBold, archivoCond, jostMed, jostSemi, mono };

struct UiResources
{
    UiResources();
    ~UiResources() = default;
    juce::Typeface::Ptr michroma;
    juce::Typeface::Ptr archivoBold;
    juce::Typeface::Ptr archivoCond;
    juce::Typeface::Ptr jostMed;
    juce::Typeface::Ptr jostSemi;
    juce::Typeface::Ptr mono;
};

juce::Font makeFont(Face f, float heightPx, float tracking = 0.0f);

class Look final : public juce::LookAndFeel_V4
{
public:
    Look();
    juce::Typeface::Ptr getTypefaceForFont(const juce::Font &f) override;
    juce::Font getPopupMenuFont() override { return makeFont(Face::archivoBold, 14.5f); }
    juce::Font getAlertWindowTitleFont() override { return makeFont(Face::michroma, 16.0f); }
    juce::Font getAlertWindowMessageFont() override { return makeFont(Face::archivoBold, 14.0f); }
    juce::Font getAlertWindowFont() override { return makeFont(Face::archivoBold, 13.5f); }
    juce::Font getTextButtonFont(juce::TextButton &, int h) override
    {
        return makeFont(Face::archivoBold, juce::jmin(14.5f, static_cast<float>(h) * 0.58f));
    }
    void drawPopupMenuBackground(juce::Graphics &g, int w, int h) override;
    void drawPopupMenuSectionHeader(juce::Graphics &g, const juce::Rectangle<int> &area,
                                    const juce::String &sectionName) override;
    void drawCornerResizer(juce::Graphics &g, int w, int h, bool isMouseOver, bool isMouseDragging) override;
};

enum class BloomTint { Red, Green, Amber, Lcd };

// Convolved point-spread bloom, blitted over LEDs, the LCD, and the pitch window.
void paintLedBloom(juce::Graphics &g, float cx, float cy, float diameterPx, BloomTint tint, float alpha = 1.0f);
// Top-left satin, edge falloff, and an optional powder-coat brush.
void shadeSurface(juce::Graphics &g, juce::Rectangle<float> bounds, bool powderBrush = false);
void drawWoodEndCheek(juce::Graphics &g, juce::Rectangle<float> boundsPx, bool isLeft);
void paintCapCatchlight(juce::Graphics &g, float cx, float cy, float radiusPx);

// Static faceplate & module artwork helpers (all take mm coordinates)
void drawChassisBase(juce::Graphics &g);
void drawTopJackStrip(juce::Graphics &g);
void drawWordmark(juce::Graphics &g);
void drawModuleFrame(juce::Graphics &g, juce::Rectangle<float> mmBounds, const juce::String &title,
                     float tabWidthMm, bool fillGrey = true);
void drawAmberSubBar(juce::Graphics &g, juce::Rectangle<float> mmBounds, const juce::String &title);
void drawDarkPill(juce::Graphics &g, juce::Point<float> centerMm, float wMm, float hMm, const juce::String &text);
void drawLabel(juce::Graphics &g, const juce::String &text, juce::Point<float> centerMm,
               float capMm, juce::Colour colour, Face face = Face::archivoBold,
               juce::Justification just = juce::Justification::centred, float maxWidthMm = 40.0f);

// Crisp vector icons (all drawn in mm space)
void drawLfoWaveIcons(juce::Graphics &g, juce::Point<float> winCenterMm);
void drawOscWaveIcons(juce::Graphics &g, juce::Point<float> winCenterMm);
void drawMultiFilterIcons(juce::Graphics &g, juce::Point<float> winCenterMm);
void drawAdsrIcon(juce::Graphics &g, juce::Point<float> centerMm, bool inverted = false);
void drawExpAttackIcon(juce::Graphics &g, juce::Point<float> centerMm, juce::Colour ink);
void drawNoiseFilterIcons(juce::Graphics &g, juce::Point<float> knobCenterMm);
void drawFilterCutoffIcon(juce::Graphics &g, juce::Point<float> centerMm);
void drawFilterResIcon(juce::Graphics &g, juce::Point<float> centerMm);

} // namespace nl3ui
