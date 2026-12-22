/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
#include "Look.h"
#include "BinaryData.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace nl3ui
{

namespace
{
juce::SharedResourcePointer<UiResources> gRes;
}

UiResources::UiResources()
{
    michroma = juce::Typeface::createSystemTypefaceFor(BinaryData::MichromaRegular_ttf, BinaryData::MichromaRegular_ttfSize);
    archivoBold = juce::Typeface::createSystemTypefaceFor(BinaryData::ArchivoSemiCondensedBold_ttf, BinaryData::ArchivoSemiCondensedBold_ttfSize);
    archivoCond = juce::Typeface::createSystemTypefaceFor(BinaryData::ArchivoCondensedBold_ttf, BinaryData::ArchivoCondensedBold_ttfSize);
    jostMed = juce::Typeface::createSystemTypefaceFor(BinaryData::JostMedium_ttf, BinaryData::JostMedium_ttfSize);
    jostSemi = juce::Typeface::createSystemTypefaceFor(BinaryData::JostSemiBold_ttf, BinaryData::JostSemiBold_ttfSize);
    mono = juce::Typeface::createSystemTypefaceFor(BinaryData::JetBrainsMonoMedium_ttf, BinaryData::JetBrainsMonoMedium_ttfSize);
}

juce::Font makeFont(Face f, float heightPx, float tracking)
{
    juce::Typeface::Ptr tf = gRes->archivoBold;
    if (f == Face::michroma) tf = gRes->michroma;
    if (f == Face::archivoCond) tf = gRes->archivoCond;
    if (f == Face::jostMed) tf = gRes->jostMed;
    if (f == Face::jostSemi) tf = gRes->jostSemi;
    if (f == Face::mono) tf = gRes->mono;

    juce::FontOptions opts(tf);
    opts = opts.withHeight(heightPx);
    juce::Font font(opts);
    if (tracking != 0.0f)
        font.setExtraKerningFactor(tracking);
    return font;
}

Look::Look()
{
    setColour(juce::PopupMenu::backgroundColourId, col::menuBg);
    setColour(juce::PopupMenu::textColourId, col::inkWhite);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, col::menuHi);
    setColour(juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    setColour(juce::AlertWindow::backgroundColourId, col::slateDark);
    setColour(juce::AlertWindow::textColourId, col::inkWhite);
    setColour(juce::AlertWindow::outlineColourId, col::amber);
    setColour(juce::TextButton::buttonColourId, col::btnCharcoal);
    setColour(juce::TextButton::buttonOnColourId, col::chassisRed);
    setColour(juce::TextButton::textColourOffId, col::inkWhite);
    setColour(juce::TextButton::textColourOnId, juce::Colours::white);
    setColour(juce::TextEditor::backgroundColourId, col::readoutBg);
    setColour(juce::TextEditor::textColourId, col::inkWhite);
    setColour(juce::TextEditor::outlineColourId, col::amber.withAlpha(0.6f));
    setColour(juce::ComboBox::backgroundColourId, col::readoutBg);
    setColour(juce::ComboBox::textColourId, col::inkWhite);
    setColour(juce::ComboBox::outlineColourId, col::amber.withAlpha(0.6f));
}

juce::Typeface::Ptr Look::getTypefaceForFont(const juce::Font &f)
{
    if (f.getTypefacePtr() != nullptr)
        return f.getTypefacePtr();
    return gRes->archivoBold;
}

void Look::drawPopupMenuBackground(juce::Graphics &g, int w, int h)
{
    g.fillAll(col::menuBg);
    g.setColour(col::amber.withAlpha(0.75f));
    g.drawRect(0, 0, w, h, 1);
}

void Look::drawPopupMenuSectionHeader(juce::Graphics &g, const juce::Rectangle<int> &area,
                                      const juce::String &sectionName)
{
    g.setColour(col::slateDark);
    g.fillRect(area);
    g.setColour(col::amber);
    g.setFont(makeFont(Face::michroma, 12.0f, 0.04f));
    g.drawText(sectionName, area.reduced(8, 0), juce::Justification::centredLeft, true);
}

void Look::drawCornerResizer(juce::Graphics &g, int w, int h, bool isMouseOver, bool isMouseDragging)
{
    g.setColour((isMouseOver || isMouseDragging) ? col::amber : col::inkWhite.withAlpha(0.35f));
    for (int i = 0; i < 3; ++i) {
        const float off = static_cast<float>(4 + i * 4);
        g.drawLine(static_cast<float>(w) - off, static_cast<float>(h),
                   static_cast<float>(w), static_cast<float>(h) - off, 1.4f);
    }
}

namespace
{
juce::Image makeBloomKernel(juce::Colour tint)
{
    constexpr int n = 65;
    juce::Image src(juce::Image::ARGB, n, n, true);
    juce::Graphics sg(src);
    const float c = (n - 1) * 0.5f;
    sg.setColour(tint);
    sg.fillEllipse(c - 6.0f, c - 6.0f, 12.0f, 12.0f);
    sg.setColour(juce::Colours::white);
    sg.fillEllipse(c - 2.2f, c - 2.2f, 4.4f, 4.4f);

    juce::Image dst(juce::Image::ARGB, n, n, true);
    juce::ImageConvolutionKernel kernel(31);
    kernel.createGaussianBlur(8.5f);
    kernel.applyToImage(dst, src, dst.getBounds());
    return dst;
}

struct BloomKernelCache final : private juce::DeletedAtShutdown
{
    std::array<juce::Image, 4> kernels {
        makeBloomKernel(juce::Colour(0xffff2436)),
        makeBloomKernel(juce::Colour(0xffb6ea34)),
        makeBloomKernel(juce::Colour(0xffffb62e)),
        makeBloomKernel(juce::Colour(0xffc6ee62)),
    };

    ~BloomKernelCache() override { instance_ = nullptr; }

    static const std::array<juce::Image, 4> &get()
    {
        if (instance_ == nullptr)
            instance_ = new BloomKernelCache();
        return instance_->kernels;
    }

private:
    static inline BloomKernelCache *instance_ = nullptr;
};

const juce::Image &bloomKernel(BloomTint tint)
{
    return BloomKernelCache::get()[static_cast<size_t>(tint)];
}
}

void paintLedBloom(juce::Graphics &g, float cx, float cy, float diameterPx, BloomTint tint, float alpha)
{
    if (alpha <= 0.01f || diameterPx <= 1.0f)
        return;
    juce::Graphics::ScopedSaveState ss(g);
    g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
    g.setColour(juce::Colours::white.withAlpha(std::clamp(alpha, 0.0f, 1.0f)));
    const auto &img = bloomKernel(tint);
    g.drawImage(img, juce::Rectangle<float>(cx - diameterPx * 0.5f, cy - diameterPx * 0.5f, diameterPx, diameterPx));
}

void shadeSurface(juce::Graphics &g, juce::Rectangle<float> bounds, bool powderBrush)
{
    if (bounds.isEmpty())
        return;
    juce::Graphics::ScopedSaveState ss(g);
    g.reduceClipRegion(bounds.toNearestInt());

    juce::ColourGradient satin(juce::Colours::white.withAlpha(0.15f), bounds.getX(), bounds.getY(),
                               juce::Colours::transparentWhite, bounds.getX(),
                               bounds.getY() + bounds.getHeight() * 0.30f, false);
    g.setGradientFill(satin);
    g.fillRect(bounds);

    const float edge = juce::jmin(34.0f, bounds.getWidth() * 0.045f);
    juce::ColourGradient left(juce::Colours::black.withAlpha(0.30f), bounds.getX(), bounds.getCentreY(),
                              juce::Colours::transparentBlack, bounds.getX() + edge, bounds.getCentreY(), false);
    g.setGradientFill(left);
    g.fillRect(bounds.getX(), bounds.getY(), edge, bounds.getHeight());

    juce::ColourGradient right(juce::Colours::black.withAlpha(0.34f), bounds.getRight(), bounds.getCentreY(),
                               juce::Colours::transparentBlack, bounds.getRight() - edge, bounds.getCentreY(), false);
    g.setGradientFill(right);
    g.fillRect(bounds.getRight() - edge, bounds.getY(), edge, bounds.getHeight());

    juce::ColourGradient bottom(juce::Colours::black.withAlpha(0.28f), bounds.getCentreX(), bounds.getBottom(),
                                juce::Colours::transparentBlack, bounds.getCentreX(),
                                bounds.getBottom() - edge * 1.4f, false);
    g.setGradientFill(bottom);
    g.fillRect(bounds.getX(), bounds.getBottom() - edge * 1.4f, bounds.getWidth(), edge * 1.4f);

    if (!powderBrush)
        return;

    juce::Random rng(0xB4054E4Cu);
    for (int i = 0; i < 110; ++i) {
        const float y = bounds.getY() + rng.nextFloat() * bounds.getHeight();
        const float x = bounds.getX() + rng.nextFloat() * bounds.getWidth();
        const float w = 18.0f + rng.nextFloat() * 70.0f;
        g.setColour(rng.nextBool() ? juce::Colours::white.withAlpha(0.035f)
                                   : juce::Colours::black.withAlpha(0.045f));
        g.drawLine(x, y, x + w, y, 1.0f);
    }
}

void drawWoodEndCheek(juce::Graphics &g, juce::Rectangle<float> bounds, bool isLeft)
{
    uint32_t outer = 0xFF6A2A1Cu;
    uint32_t inner = 0xFF2C0E0Au;
    if (!isLeft) {
        outer = 0xFF2C0E0Au;
        inner = 0xFF642418u;
    }
    juce::ColourGradient wood(juce::Colour(outer), isLeft ? bounds.getX() : bounds.getRight(), bounds.getY(),
                              juce::Colour(inner), isLeft ? bounds.getRight() : bounds.getX(), bounds.getY(), false);
    wood.addColour(0.55, juce::Colour(0xFF4E1A12u));
    g.setGradientFill(wood);
    g.fillRect(bounds);

    juce::Graphics::ScopedSaveState ss(g);
    g.reduceClipRegion(bounds.toNearestInt());
    juce::Random rng(isLeft ? 0x574F4F11u : 0x574F4F22u);
    for (int i = 0; i < 48; ++i) {
        const float gx = bounds.getX() + rng.nextFloat() * bounds.getWidth();
        const float sway = (rng.nextFloat() - 0.5f) * 4.0f;
        const bool dark = (i % 3) != 0;
        g.setColour(dark ? juce::Colour(0xFF1E0704u).withAlpha(0.34f)
                         : juce::Colour(0xFFC56A48u).withAlpha(0.16f));
        g.drawLine(gx, bounds.getY(), gx + sway, bounds.getBottom(), dark ? 1.35f : 0.85f);
    }
    for (int i = 0; i < 36; ++i) {
        const float px0 = bounds.getX() + rng.nextFloat() * bounds.getWidth();
        const float py0 = bounds.getY() + rng.nextFloat() * bounds.getHeight();
        g.setColour(juce::Colour(0xFF1A0604u).withAlpha(0.28f));
        g.fillEllipse(px0, py0, 1.3f, 2.4f);
    }
    juce::ColourGradient sheen(juce::Colours::white.withAlpha(0.10f), bounds.getX(), bounds.getY(),
                               juce::Colours::black.withAlpha(0.28f), bounds.getX(), bounds.getBottom(), false);
    g.setGradientFill(sheen);
    g.fillRect(bounds);

    const float seamX = isLeft ? bounds.getRight() - 2.2f : bounds.getX();
    g.setColour(juce::Colours::black.withAlpha(0.72f));
    g.fillRect(seamX, bounds.getY(), 2.2f, bounds.getHeight());
    const float hiX = isLeft ? bounds.getX() + 1.1f : bounds.getRight() - 2.2f;
    g.setColour(juce::Colour(0xFFE8A888u).withAlpha(0.28f));
    g.fillRect(hiX, bounds.getY(), 1.15f, bounds.getHeight());
}

void paintCapCatchlight(juce::Graphics &g, float cx, float cy, float radiusPx)
{
    g.setColour(juce::Colours::white.withAlpha(0.14f));
    g.fillEllipse(cx - radiusPx * 0.62f, cy - radiusPx * 0.78f, radiusPx * 1.05f, radiusPx * 0.46f);
    g.setColour(juce::Colours::white.withAlpha(0.48f));
    g.fillEllipse(cx - radiusPx * 0.46f, cy - radiusPx * 0.62f, radiusPx * 0.36f, radiusPx * 0.16f);
}

void drawChassisBase(juce::Graphics &g)
{
    const auto full = rectMm(0.0f, 0.0f, FACE_W_MM, FACE_H_MM);

    // Satin powder-coated chassis red body with top-left 45-degree studio key light
    juce::ColourGradient redGrad(col::chassisRedHi, 0.0f, 0.0f,
                                 col::chassisRedDark, full.getWidth(), full.getHeight(), false);
    redGrad.addColour(0.45, col::chassisRed);
    g.setGradientFill(redGrad);
    g.fillRect(full);

    // Subtle deterministic powder-coat aluminum micro-grain (fixed seed -> byte-identical renders)
    juce::Random rng(0x4E4C3001);
    for (int i = 0; i < 6500; ++i) {
        const float rx = rng.nextFloat() * full.getWidth();
        const float ry = rng.nextFloat() * full.getHeight();
        const bool bright = rng.nextBool();
        g.setColour(bright ? juce::Colours::white.withAlpha(0.024f)
                           : juce::Colours::black.withAlpha(0.028f));
        g.fillRect(rx, ry, 1.2f, 1.2f);
    }

    shadeSurface(g, full, true);

    // Outer chamfered aluminum edge bevel
    g.setColour(juce::Colours::white.withAlpha(0.24f));
    g.drawLine(0.0f, 1.0f, full.getWidth(), 1.0f, 2.0f);
    g.drawLine(1.0f, 0.0f, 1.0f, full.getHeight(), 2.0f);
    g.setColour(col::chassisEdge.withAlpha(0.75f));
    g.drawLine(0.0f, full.getHeight() - 1.0f, full.getWidth(), full.getHeight() - 1.0f, 2.5f);
    g.drawLine(full.getWidth() - 1.0f, 0.0f, full.getWidth() - 1.0f, full.getHeight(), 2.5f);

    // Top-left performance grey backing band & Top-center dark slate display block
    {
        const auto topGrey = rectMm(5.5f, 10.6f, 199.5f, 54.0f);
        g.setColour(col::slateBorder);
        g.fillRoundedRectangle(topGrey.expanded(px(0.6f)), px(3.0f));
        juce::ColourGradient greyGrad(col::moduleGreyHi, topGrey.getX(), topGrey.getY(),
                                      col::moduleGreyLo, topGrey.getX(), topGrey.getBottom(), false);
        g.setGradientFill(greyGrad);
        g.fillRoundedRectangle(topGrey, px(2.6f));
        shadeSurface(g, topGrey, false);

        // Subtle Lexan matte grain inside top grey band
        for (int i = 0; i < 1200; ++i) {
            const float gx = topGrey.getX() + rng.nextFloat() * topGrey.getWidth();
            const float gy = topGrey.getY() + rng.nextFloat() * topGrey.getHeight();
            g.setColour(rng.nextBool() ? juce::Colours::white.withAlpha(0.018f)
                                       : juce::Colours::black.withAlpha(0.020f));
            g.fillRect(gx, gy, 1.1f, 1.1f);
        }

        // Top-center dark slate display & program block
        const auto topSlate = rectMm(205.8f, 10.6f, 147.2f, 54.0f);
        g.setColour(col::slateBorder);
        g.fillRoundedRectangle(topSlate.expanded(px(0.6f)), px(3.0f));
        juce::ColourGradient slateGrad(col::slateDark.brighter(0.05f), topSlate.getX(), topSlate.getY(),
                                       col::slateDeep, topSlate.getX(), topSlate.getBottom(), false);
        g.setGradientFill(slateGrad);
        g.fillRoundedRectangle(topSlate, px(2.6f));
        shadeSurface(g, topSlate, false);
    }

    // Horizontal hardware center fold seam between top and bottom halves (y = 65.5..66.8 mm)
    g.setColour(juce::Colour(0xff100709));
    g.fillRect(rectMm(0.0f, 65.4f, FACE_W_MM, 1.3f));
    g.setColour(juce::Colours::white.withAlpha(0.14f));
    g.fillRect(rectMm(0.0f, 66.7f, FACE_W_MM, 0.35f));

    // Bottom dark Lexan surround plate behind sound engine (stepping around lower-left red Shift pocket)
    {
        juce::Path surround;
        const float r = px(2.6f);
        const float xL = px(5.5f);
        const float xShiftRight = px(32.2f);
        const float xR = px(434.2f);
        const float yTop = px(67.3f);
        const float yPocketTop = px(143.5f);
        const float yBot = px(181.6f);

        surround.startNewSubPath(xL + r, yTop);
        surround.lineTo(xR - r, yTop);
        surround.quadraticTo(xR, yTop, xR, yTop + r);
        surround.lineTo(xR, yBot - r);
        surround.quadraticTo(xR, yBot, xR - r, yBot);
        surround.lineTo(xShiftRight + r, yBot);
        surround.quadraticTo(xShiftRight, yBot, xShiftRight, yBot - r);
        surround.lineTo(xShiftRight, yPocketTop + r);
        surround.quadraticTo(xShiftRight, yPocketTop, xShiftRight - r, yPocketTop);
        surround.lineTo(xL + r, yPocketTop);
        surround.quadraticTo(xL, yPocketTop, xL, yPocketTop - r);
        surround.lineTo(xL, yTop + r);
        surround.quadraticTo(xL, yTop, xL + r, yTop);
        surround.closeSubPath();

        g.setColour(col::slateBorder);
        g.strokePath(surround, juce::PathStrokeType(px(1.0f)));
        juce::ColourGradient botSlate(col::slateDark.brighter(0.04f), xL, yTop,
                                      col::slateDeep, xL, yBot, false);
        g.setGradientFill(botSlate);
        g.fillPath(surround);
    }

    // Bottom tagline right-aligned under FILTER/OUTPUT
    drawLabel(g, "ADVANCED SUBTRACTIVE SYNTHESIZER", {376.0f, 179.3f}, 2.15f,
              col::inkWhite.withAlpha(0.92f), Face::michroma, juce::Justification::centredRight, 120.0f);

    // Authentic Nord Lead 3 lower left-hand cheek overlay: dark slate Lexan + diagonal Signal Red lower-left bevel
    {
        juce::Path cheekLexan;
        constexpr float x0 = 24.0f;
        constexpr float x1 = 264.0f;
        constexpr float y0 = 770.0f;
        constexpr float yDiagLeft = 928.0f;
        constexpr float yDiagRight = 980.0f;
        constexpr float r = 7.5f;

        cheekLexan.startNewSubPath(x0 + r, y0);
        cheekLexan.lineTo(x1 - r, y0);
        cheekLexan.quadraticTo(x1, y0, x1, y0 + r);
        cheekLexan.lineTo(x1, yDiagRight - r);
        cheekLexan.quadraticTo(x1, yDiagRight, x1 - r, yDiagRight - 1.5f);
        cheekLexan.lineTo(x0 + r, yDiagLeft + 1.5f);
        cheekLexan.quadraticTo(x0, yDiagLeft, x0, yDiagLeft - r);
        cheekLexan.lineTo(x0, y0 + r);
        cheekLexan.quadraticTo(x0, y0, x0 + r, y0);
        cheekLexan.closeSubPath();

        g.setColour(col::slateBorder);
        g.strokePath(cheekLexan, juce::PathStrokeType(2.2f));
        juce::ColourGradient cheekGrad(col::slateDark.brighter(0.06f), x0, y0,
                                       col::slateDeep, x0, yDiagRight, false);
        g.setGradientFill(cheekGrad);
        g.fillPath(cheekLexan);

        g.setColour(juce::Colours::white.withAlpha(0.09f));
        g.strokePath(cheekLexan, juce::PathStrokeType(0.95f));

        // Staggered Pitch Stick & Mod Wheel silkscreen labels
        g.setFont(makeFont(Face::archivoBold, 11.2f));
        g.setColour(col::inkWhite);
        g.drawText("Pitch Stick", juce::Rectangle<float>(PITCH_STICK_X, 782.0f, PITCH_STICK_W, 15.0f),
                   juce::Justification::centred, false);
        g.setFont(makeFont(Face::archivoBold, 10.6f));
        g.drawText("Mod Wheel", juce::Rectangle<float>(MOD_WHEEL_X - 25.0f, 806.0f, MOD_WHEEL_W + 50.0f, 15.0f),
                   juce::Justification::centred, false);
    }

    // Obsidian keybed tray + bent Signal Red overhang lip + deep crimson velvet felt strip
    {
        const juce::Rectangle<float> tray(KEYBED_X - 4.0f, 770.0f, KEYBED_W + 8.0f, 212.0f);
        g.setColour(juce::Colour(0xff0a0b0e));
        g.fillRect(tray);

        juce::ColourGradient redLip(col::chassisRedHi, 0.0f, 770.0f,
                                    col::chassisEdge, 0.0f, 778.0f, false);
        g.setGradientFill(redLip);
        g.fillRect(tray.getX(), 770.0f, tray.getWidth(), 7.5f);

        juce::ColourGradient felt(juce::Colour(0xff3e0408), 0.0f, KEYBED_Y - 6.0f,
                                  juce::Colour(0xff9c121b), 0.0f, KEYBED_Y, false);
        g.setGradientFill(felt);
        g.fillRect(KEYBED_X, KEYBED_Y - 6.0f, KEYBED_W, 6.0f);
    }

    // Corner recessed Phillips chassis screws (subtle hardware grounding)
    const juce::Point<float> screws[4] = {{8.6f, 5.2f}, {430.2f, 5.2f}, {8.6f, 231.5f}, {430.2f, 231.5f}};
    for (const auto &sc : screws) {
        const auto c = pt(sc.x, sc.y);
        const float sr = px(1.65f);
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.fillEllipse(c.x - sr - 0.6f, c.y - sr - 0.6f, sr * 2.0f + 1.2f, sr * 2.0f + 1.2f);
        juce::ColourGradient sg(juce::Colour(0xff525860), c.x - sr, c.y - sr,
                                juce::Colour(0xff1e2228), c.x + sr, c.y + sr, false);
        g.setGradientFill(sg);
        g.fillEllipse(c.x - sr, c.y - sr, sr * 2.0f, sr * 2.0f);
        g.setColour(juce::Colour(0xff0d0f12));
        g.drawLine(c.x - sr * 0.55f, c.y, c.x + sr * 0.55f, c.y, 1.2f);
        g.drawLine(c.x, c.y - sr * 0.55f, c.x, c.y + sr * 0.55f, 1.2f);
    }

    const float cheek = px(4.4f);
    drawWoodEndCheek(g, {0.0f, 0.0f, cheek, full.getHeight()}, true);
    drawWoodEndCheek(g, {full.getWidth() - cheek, 0.0f, cheek, full.getHeight()}, false);
}

void drawTopJackStrip(juce::Graphics &g)
{
    struct Jack { float xMm; const char *label; };
    static constexpr Jack JACKS[] = {
        {24.0f,  "HEADPHONES"},
        {64.0f,  "OUT A"},
        {96.0f,  "OUT B (MONO)"},
        {132.0f, "OUT C"},
        {162.0f, "OUT D"},
        {214.0f, "MIDI IN"},
        {248.0f, "MIDI OUT"},
        {284.0f, "MIDI THRU"},
        {338.0f, "CONTROL PEDAL"},
        {394.0f, "SUSTAIN PEDAL"},
    };
    for (const auto &j : JACKS) {
        drawLabel(g, j.label, {j.xMm, 5.2f}, 2.25f, col::inkWhite.withAlpha(0.92f),
                  Face::archivoCond, juce::Justification::centred, 44.0f);
        // Subtle tiny upward tick toward rear edge
        g.setColour(col::inkWhite.withAlpha(0.55f));
        g.drawLine(px(j.xMm), px(0.9f), px(j.xMm), px(2.6f), 1.1f);
    }
}

void drawWordmark(juce::Graphics &g)
{
    const auto zone = rectMm(354.5f, 11.5f, 82.0f, 34.0f);
    // Crisp satin-white hardware silkscreen wordmark with subtle engraved shadow on red chassis
    const auto titleRect = zone.withHeight(px(14.0f)).translated(0.0f, px(3.8f));
    g.setFont(makeFont(Face::jostSemi, px(10.3f), -0.01f));
    g.setColour(juce::Colours::black.withAlpha(0.35f));
    g.drawText("OpenAM-NL3", titleRect.translated(px(0.35f), px(0.45f)), juce::Justification::centred, false);
    g.setColour(juce::Colour(0xfff6f8fa));
    g.drawText("OpenAM-NL3", titleRect, juce::Justification::centred, false);

    // Crisp off-white hairline rule under wordmark
    g.setColour(col::inkWhite.withAlpha(0.55f));
    g.drawLine(px(361.5f), px(29.8f), px(429.5f), px(29.8f), 1.4f);

    const auto pill = rectMm(361.0f, 31.4f, 70.0f, 6.6f);
    g.setColour(juce::Colour(0xff140c0e).withAlpha(0.46f));
    g.fillRoundedRectangle(pill, px(1.15f));
    g.setColour(col::inkWhite.withAlpha(0.72f));
    g.drawRoundedRectangle(pill.reduced(0.6f), px(1.15f), 1.05f);
    g.setColour(col::inkWhite.withAlpha(0.96f));
    g.setFont(makeFont(Face::jostMed, px(2.15f), 0.11f));
    g.drawText("ADVANCED SUBTRACTIVE SYNTH", pill, juce::Justification::centred, false);
}

void drawModuleFrame(juce::Graphics &g, juce::Rectangle<float> mmBounds, const juce::String &title,
                     float tabWidthMm, bool fillGrey)
{
    const auto r = rectMm(mmBounds.getX(), mmBounds.getY(), mmBounds.getWidth(), mmBounds.getHeight());
    const float rad = px(3.0f);
    const float strokeW = px(0.82f);

    g.setColour(juce::Colours::black.withAlpha(0.34f));
    g.fillRoundedRectangle(r.translated(0.0f, px(0.7f)), rad);

    if (fillGrey) {
        juce::ColourGradient fill(col::moduleGreyHi, r.getX(), r.getY(),
                                  col::moduleGreyLo, r.getX(), r.getBottom(), false);
        g.setGradientFill(fill);
        g.fillRoundedRectangle(r, rad);
        shadeSurface(g, r, false);
        g.setColour(juce::Colours::white.withAlpha(0.16f));
        g.drawLine(r.getX() + rad, r.getY() + 1.5f, r.getRight() - rad, r.getY() + 1.5f, 1.15f);
        g.setColour(juce::Colours::black.withAlpha(0.30f));
        g.drawLine(r.getX() + rad, r.getBottom() - 1.6f, r.getRight() - rad, r.getBottom() - 1.6f, 1.45f);
    }

    // Ochre-gold rounded frame outline
    g.setColour(col::amber);
    g.drawRoundedRectangle(r.reduced(strokeW * 0.5f), rad, strokeW);

    // Solid rounded-top-left amber header tab (compact 4.0 mm height leaves clean clearance above radial scales)
    if (title.isNotEmpty() && tabWidthMm > 0.0f) {
        const float tabH = px(4.0f);
        const float tabW = px(tabWidthMm);
        juce::Path tab;
        tab.startNewSubPath(r.getX(), r.getY() + tabH);
        tab.lineTo(r.getX(), r.getY() + rad);
        tab.quadraticTo(r.getX(), r.getY(), r.getX() + rad, r.getY());
        tab.lineTo(r.getX() + tabW, r.getY());
        tab.lineTo(r.getX() + tabW - px(1.4f), r.getY() + tabH);
        tab.closeSubPath();
        g.setColour(col::amber);
        g.fillPath(tab);

        g.setColour(col::inkShiftGrey);
        g.setFont(makeFont(Face::michroma, px(2.45f), 0.03f));
        g.drawText(title, juce::Rectangle<float>(r.getX() + px(1.6f), r.getY() + px(0.05f),
                                                 tabW - px(3.2f), tabH),
                   juce::Justification::centredLeft, false);
    }
}

void drawAmberSubBar(juce::Graphics &g, juce::Rectangle<float> mmBounds, const juce::String &title)
{
    const auto r = rectMm(mmBounds.getX(), mmBounds.getY(), mmBounds.getWidth(), mmBounds.getHeight());
    g.setColour(col::amber);
    g.fillRoundedRectangle(r, px(1.1f));
    g.setColour(col::inkShiftGrey);
    g.setFont(makeFont(Face::archivoBold, px(2.45f), 0.02f));
    g.drawText(title, r, juce::Justification::centred, false);
}

void drawDarkPill(juce::Graphics &g, juce::Point<float> centerMm, float wMm, float hMm, const juce::String &text)
{
    const auto r = rectMm(centerMm.x - wMm * 0.5f, centerMm.y - hMm * 0.5f, wMm, hMm);
    g.setColour(col::pillDark);
    g.fillRoundedRectangle(r, px(1.2f));
    g.setColour(col::inkWhite);
    g.setFont(makeFont(Face::archivoCond, px(2.15f), 0.0f));
    g.drawText(text, r, juce::Justification::centred, false);
}

void drawLabel(juce::Graphics &g, const juce::String &text, juce::Point<float> centerMm,
               float capMm, juce::Colour colour, Face face,
               juce::Justification just, float maxWidthMm)
{
    const float h = px(capMm * 1.42f);
    const float w = px(maxWidthMm);
    const auto c = pt(centerMm.x, centerMm.y);
    float x = c.x - w * 0.5f;
    if (just.testFlags(juce::Justification::left))
        x = c.x;
    if (just.testFlags(juce::Justification::right))
        x = c.x - w;
    g.setColour(colour);
    g.setFont(makeFont(face, px(capMm * 1.25f)));
    g.drawText(text, juce::Rectangle<float>(x, c.y - h * 0.5f, w, h), just, false);
}

void drawLfoWaveIcons(juce::Graphics &g, juce::Point<float> winCenterMm)
{
    // Left column (bottom->top): 0=Tri, 1=DownSaw, 2=Square
    // Right column (top->bottom): 3=Random S&H, 4=Smooth Rand, 5=Special 3-peak
    // Clean horizontal wide-aspect single-cycle icons with generous row spacing
    const float dxL = -6.4f;
    const float dxR = +6.4f;
    const float rowY[3] = {winCenterMm.y + 3.15f, winCenterMm.y, winCenterMm.y - 3.15f};
    const float iw = px(3.9f);
    const float ih = px(1.55f);
    g.setColour(col::inkWhite);
    const juce::PathStrokeType st(1.45f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded);

    // 0: Triangle (bottom-left)
    {
        const auto c = pt(winCenterMm.x + dxL, rowY[0]);
        juce::Path p;
        p.startNewSubPath(c.x - iw * 0.5f, c.y);
        p.lineTo(c.x - iw * 0.25f, c.y - ih * 0.5f);
        p.lineTo(c.x + iw * 0.25f, c.y + ih * 0.5f);
        p.lineTo(c.x + iw * 0.5f, c.y);
        g.strokePath(p, st);
    }
    // 1: Downward Saw (mid-left): crisp horizontal |\|\ ramp
    {
        const auto c = pt(winCenterMm.x + dxL, rowY[1]);
        juce::Path p;
        p.startNewSubPath(c.x - iw * 0.5f, c.y - ih * 0.48f);
        p.lineTo(c.x, c.y + ih * 0.48f);
        p.lineTo(c.x, c.y - ih * 0.48f);
        p.lineTo(c.x + iw * 0.5f, c.y + ih * 0.48f);
        g.strokePath(p, st);
    }
    // 2: Square (top-left): crisp horizontal _|¯|_
    {
        const auto c = pt(winCenterMm.x + dxL, rowY[2]);
        juce::Path p;
        p.startNewSubPath(c.x - iw * 0.5f, c.y + ih * 0.45f);
        p.lineTo(c.x - iw * 0.28f, c.y + ih * 0.45f);
        p.lineTo(c.x - iw * 0.28f, c.y - ih * 0.45f);
        p.lineTo(c.x + iw * 0.22f, c.y - ih * 0.45f);
        p.lineTo(c.x + iw * 0.22f, c.y + ih * 0.45f);
        p.lineTo(c.x + iw * 0.5f, c.y + ih * 0.45f);
        g.strokePath(p, st);
    }
    // 3: Random Stepped S&H (top-right)
    {
        const auto c = pt(winCenterMm.x + dxR, rowY[2]);
        juce::Path p;
        p.startNewSubPath(c.x - iw * 0.5f, c.y + ih * 0.35f);
        p.lineTo(c.x - iw * 0.18f, c.y + ih * 0.35f);
        p.lineTo(c.x - iw * 0.18f, c.y - ih * 0.48f);
        p.lineTo(c.x + iw * 0.18f, c.y - ih * 0.48f);
        p.lineTo(c.x + iw * 0.18f, c.y + ih * 0.1f);
        p.lineTo(c.x + iw * 0.5f, c.y + ih * 0.1f);
        g.strokePath(p, st);
    }
    // 4: Smooth Random (mid-right)
    {
        const auto c = pt(winCenterMm.x + dxR, rowY[1]);
        juce::Path p;
        p.startNewSubPath(c.x - iw * 0.5f, c.y + ih * 0.3f);
        p.cubicTo(c.x - iw * 0.22f, c.y - ih * 0.7f, c.x + iw * 0.05f, c.y + ih * 0.7f, c.x + iw * 0.5f, c.y - ih * 0.35f);
        g.strokePath(p, st);
    }
    // 5: Special Triple-Peak (bottom-right)
    {
        const auto c = pt(winCenterMm.x + dxR, rowY[0]);
        juce::Path p;
        for (int i = 0; i <= 16; ++i) {
            const float u = static_cast<float>(i) / 16.0f;
            const float a = 6.2831853f * u;
            const float y = (std::sin(a) + 0.5f * std::sin(2.0f * a) + std::sin(3.0f * a)) / 2.02f;
            const float xx = c.x - iw * 0.5f + u * iw;
            const float yy = c.y - y * ih * 0.52f;
            if (i == 0) p.startNewSubPath(xx, yy);
            if (i > 0) p.lineTo(xx, yy);
        }
        g.strokePath(p, st);
    }
}

void drawOscWaveIcons(juce::Graphics &g, juce::Point<float> winCenterMm)
{
    // Left column (bottom->top): 0=Saw, 1=Pulse, 2=Tri
    // Right column (top->bottom): 3=Sine, 4=Noise, 5=Dual Sine
    const float dxL = -6.4f;
    const float dxR = +6.4f;
    const float rowY[3] = {winCenterMm.y + 3.15f, winCenterMm.y, winCenterMm.y - 3.15f};
    const float iw = px(3.9f);
    const float ih = px(1.55f);
    g.setColour(col::inkWhite);
    const juce::PathStrokeType st(1.45f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded);

    // 0: Sawtooth (bottom-left): unmistakable horizontal /|/| ramp
    {
        const auto c = pt(winCenterMm.x + dxL, rowY[0]);
        juce::Path p;
        p.startNewSubPath(c.x - iw * 0.5f, c.y + ih * 0.48f);
        p.lineTo(c.x, c.y - ih * 0.48f);
        p.lineTo(c.x, c.y + ih * 0.48f);
        p.lineTo(c.x + iw * 0.5f, c.y - ih * 0.48f);
        g.strokePath(p, st);
    }
    // 1: Pulse (mid-left): unmistakable horizontal _|¯|__ pulse
    {
        const auto c = pt(winCenterMm.x + dxL, rowY[1]);
        juce::Path p;
        p.startNewSubPath(c.x - iw * 0.5f, c.y + ih * 0.45f);
        p.lineTo(c.x - iw * 0.30f, c.y + ih * 0.45f);
        p.lineTo(c.x - iw * 0.30f, c.y - ih * 0.45f);
        p.lineTo(c.x + iw * 0.08f, c.y - ih * 0.45f);
        p.lineTo(c.x + iw * 0.08f, c.y + ih * 0.45f);
        p.lineTo(c.x + iw * 0.5f, c.y + ih * 0.45f);
        g.strokePath(p, st);
    }
    // 2: Triangle (top-left): crisp wide single-cycle triangle
    {
        const auto c = pt(winCenterMm.x + dxL, rowY[2]);
        juce::Path p;
        p.startNewSubPath(c.x - iw * 0.5f, c.y);
        p.lineTo(c.x - iw * 0.25f, c.y - ih * 0.5f);
        p.lineTo(c.x + iw * 0.25f, c.y + ih * 0.5f);
        p.lineTo(c.x + iw * 0.5f, c.y);
        g.strokePath(p, st);
    }
    // 3: Sine (top-right)
    {
        const auto c = pt(winCenterMm.x + dxR, rowY[2]);
        juce::Path p;
        for (int i = 0; i <= 12; ++i) {
            const float u = static_cast<float>(i) / 12.0f;
            const float xx = c.x - iw * 0.5f + u * iw;
            const float yy = c.y - std::sin(6.2831853f * u) * ih * 0.52f;
            if (i == 0) p.startNewSubPath(xx, yy);
            if (i > 0) p.lineTo(xx, yy);
        }
        g.strokePath(p, st);
    }
    // 4: Noise (mid-right)
    {
        const auto c = pt(winCenterMm.x + dxR, rowY[1]);
        static constexpr float NY[7] = {0.2f, -0.48f, 0.42f, -0.38f, 0.5f, -0.44f, 0.15f};
        juce::Path p;
        for (int i = 0; i < 7; ++i) {
            const float xx = c.x - iw * 0.5f + (static_cast<float>(i) / 6.0f) * iw;
            const float yy = c.y + NY[i] * ih;
            if (i == 0) p.startNewSubPath(xx, yy);
            if (i > 0) p.lineTo(xx, yy);
        }
        g.strokePath(p, st);
    }
    // 5: Dual Sine (bottom-right: double stacked sine)
    {
        const auto c = pt(winCenterMm.x + dxR, rowY[0]);
        for (int k = 0; k < 2; ++k) {
            const float yOff = (k == 0) ? -ih * 0.28f : ih * 0.28f;
            juce::Path p;
            for (int i = 0; i <= 10; ++i) {
                const float u = static_cast<float>(i) / 10.0f;
                const float xx = c.x - iw * 0.5f + u * iw;
                const float yy = c.y + yOff - std::sin(6.2831853f * u) * ih * 0.26f;
                if (i == 0) p.startNewSubPath(xx, yy);
                if (i > 0) p.lineTo(xx, yy);
            }
            g.strokePath(p, juce::PathStrokeType(1.25f));
        }
    }
}

void drawMultiFilterIcons(juce::Graphics &g, juce::Point<float> winCenterMm)
{
    // Compact crisp response icons left (0..2 bottom->top) & right (3..5 top->bottom)
    static const char *const LABELS_L[3] = {"LP+BP", "LP+HP", "HP-LP"};
    static const char *const LABELS_R[3] = {"BP+BP", "PEAK3", "NOTCH"};
    const float rowY[3] = {winCenterMm.y + 3.0f, winCenterMm.y, winCenterMm.y - 3.0f};
    for (int r = 0; r < 3; ++r) {
        drawLabel(g, LABELS_L[r], {winCenterMm.x - 4.2f, rowY[r]}, 1.75f, col::inkWhite,
                  Face::archivoCond, juce::Justification::centredRight, 11.0f);
        drawLabel(g, LABELS_R[r], {winCenterMm.x + 4.2f, rowY[2 - r]}, 1.75f, col::inkWhite,
                  Face::archivoCond, juce::Justification::centredLeft, 11.0f);
    }
}

void drawAdsrIcon(juce::Graphics &g, juce::Point<float> centerMm, bool inverted)
{
    const auto c = pt(centerMm.x, centerMm.y);
    const float w = px(5.6f);
    const float h = px(2.6f);
    const float dir = inverted ? -1.0f : 1.0f;
    const float yBase = c.y + dir * h * 0.45f;
    const float yPeak = c.y - dir * h * 0.45f;
    const float ySus = c.y - dir * h * 0.05f;
    juce::Path p;
    p.startNewSubPath(c.x - w * 0.5f, yBase);
    p.lineTo(c.x - w * 0.25f, yPeak);
    p.lineTo(c.x, ySus);
    p.lineTo(c.x + w * 0.25f, ySus);
    p.lineTo(c.x + w * 0.5f, yBase);
    g.setColour(inverted ? col::inkShiftGrey : col::inkWhite.withAlpha(0.9f));
    g.strokePath(p, juce::PathStrokeType(1.35f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
}

void drawExpAttackIcon(juce::Graphics &g, juce::Point<float> centerMm, juce::Colour ink)
{
    const auto c = pt(centerMm.x, centerMm.y);
    const float w = px(3.8f);
    const float h = px(2.2f);
    juce::Path p;
    p.startNewSubPath(c.x - w * 0.5f, c.y + h * 0.5f);
    p.quadraticTo(c.x + w * 0.22f, c.y + h * 0.45f, c.x + w * 0.5f, c.y - h * 0.5f);
    g.setColour(ink);
    g.strokePath(p, juce::PathStrokeType(1.35f));
}

void drawNoiseFilterIcons(juce::Graphics &g, juce::Point<float> knobCenterMm)
{
    g.setColour(col::inkShiftGrey);
    const juce::PathStrokeType st(1.35f);
    // LP at 8 o'clock
    {
        const auto c = pt(knobCenterMm.x - 10.6f, knobCenterMm.y + 6.6f);
        juce::Path p;
        p.startNewSubPath(c.x - 4.5f, c.y - 2.6f);
        p.lineTo(c.x, c.y - 2.6f);
        p.lineTo(c.x + 4.5f, c.y + 3.0f);
        g.strokePath(p, st);
    }
    // BP at 12 o'clock
    {
        const auto c = pt(knobCenterMm.x, knobCenterMm.y - 12.2f);
        juce::Path p;
        p.startNewSubPath(c.x - 4.8f, c.y + 2.6f);
        p.lineTo(c.x, c.y - 3.0f);
        p.lineTo(c.x + 4.8f, c.y + 2.6f);
        g.strokePath(p, st);
    }
    // HP at 4 o'clock
    {
        const auto c = pt(knobCenterMm.x + 10.6f, knobCenterMm.y + 6.6f);
        juce::Path p;
        p.startNewSubPath(c.x - 4.5f, c.y + 3.0f);
        p.lineTo(c.x, c.y - 2.6f);
        p.lineTo(c.x + 4.5f, c.y - 2.6f);
        g.strokePath(p, st);
    }
}

void drawFilterCutoffIcon(juce::Graphics &g, juce::Point<float> centerMm)
{
    const auto c = pt(centerMm.x, centerMm.y);
    juce::Path p;
    p.startNewSubPath(c.x - 7.0f, c.y - 3.5f);
    p.lineTo(c.x + 1.0f, c.y - 3.5f);
    p.lineTo(c.x + 7.0f, c.y + 4.0f);
    g.setColour(col::inkWhite.withAlpha(0.85f));
    g.strokePath(p, juce::PathStrokeType(1.35f));
}

void drawFilterResIcon(juce::Graphics &g, juce::Point<float> centerMm)
{
    const auto c = pt(centerMm.x, centerMm.y);
    juce::Path p;
    p.startNewSubPath(c.x - 7.0f, c.y + 1.0f);
    p.lineTo(c.x - 2.0f, c.y + 1.0f);
    p.lineTo(c.x + 1.0f, c.y - 5.5f);
    p.lineTo(c.x + 7.0f, c.y + 4.5f);
    g.setColour(col::inkWhite.withAlpha(0.85f));
    g.strokePath(p, juce::PathStrokeType(1.35f));
}

} // namespace nl3ui
