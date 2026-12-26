/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
#include "EditViews.h"
#include "TipsText.h"
#include <algorithm>
#include <cmath>

namespace nl3ui
{

namespace
{

void drawEditFramePx(juce::Graphics &g, juce::Rectangle<float> r, const juce::String &title, float tabW)
{
    const float rad = 9.0f;
    juce::ColourGradient fill(col::moduleGreyHi.darker(0.08f), r.getX(), r.getY(),
                              col::moduleGreyLo.darker(0.14f), r.getX(), r.getBottom(), false);
    g.setGradientFill(fill);
    g.fillRoundedRectangle(r, rad);
    g.setColour(col::amber);
    g.drawRoundedRectangle(r.reduced(1.5f), rad, 2.8f);

    if (title.isNotEmpty()) {
        const float tabH = 19.0f;
        juce::Path tab;
        tab.startNewSubPath(r.getX(), r.getY() + tabH);
        tab.lineTo(r.getX(), r.getY() + rad);
        tab.quadraticTo(r.getX(), r.getY(), r.getX() + rad, r.getY());
        tab.lineTo(r.getX() + tabW, r.getY());
        tab.lineTo(r.getX() + tabW - 6.0f, r.getY() + tabH);
        tab.closeSubPath();
        g.setColour(col::amber);
        g.fillPath(tab);
        g.setColour(col::inkShiftGrey);
        g.setFont(makeFont(Face::michroma, 10.5f, 0.03f));
        g.drawText(title, juce::Rectangle<float>(r.getX() + 7.0f, r.getY() + 1.0f, tabW - 14.0f, tabH - 2.0f),
                   juce::Justification::centredLeft, false);
    }
}

void addGridControls(std::vector<nl3ui::EditViewsPanel::ControlItem> &out,
                     juce::Rectangle<float> box, int cols, int rows,
                     const std::initializer_list<std::tuple<int, const char *, bool>> &items)
{
    const bool compact = (box.getHeight() / static_cast<float>(rows)) < 80.0f;
    const float padX = 8.0f;
    const float padTop = compact ? 21.0f : 23.0f;
    const float padBot = compact ? 3.0f : 5.0f;
    const float cw = (box.getWidth() - padX * 2.0f) / static_cast<float>(cols);
    const float ch = (box.getHeight() - padTop - padBot) / static_cast<float>(rows);
    int idx = 0;
    for (const auto &it : items) {
        const int pid = std::get<0>(it);
        const char *lbl = std::get<1>(it);
        const bool bip = std::get<2>(it);
        const int c = idx % cols;
        const int r = idx / cols;
        const auto cell = juce::Rectangle<float>(
            box.getX() + padX + static_cast<float>(c) * cw,
            box.getY() + padTop + static_cast<float>(r) * ch,
            cw, ch).reduced(3.0f, compact ? 1.0f : 2.0f);

        const auto info = nl3::getParamInfo(pid);
        auto kind = nl3ui::EditViewsPanel::ControlKind::Knob;
        if (info.isBool)
            kind = nl3ui::EditViewsPanel::ControlKind::Toggle;
        if (!info.isBool && (info.maxVal - info.minVal) <= 11 && pid != nl3::P_OCTAVE_SHIFT
            && pid != nl3::P_MASTER_TUNE_SEMI && pid != nl3::P_BEND_DOWN && pid != nl3::P_BEND_UP) {
            kind = nl3ui::EditViewsPanel::ControlKind::Choice;
        }
        out.push_back({cell, kind, pid, lbl, bip});
        ++idx;
    }
}

} // namespace

EditViewsPanel::EditViewsPanel(OpenAmNl3Processor &proc,
                               std::function<void(const juce::String &, const juce::String &)> lcdNotify,
                               std::function<void()> onTooltipsChanged)
    : proc_(proc),
      lcdNotify_(std::move(lcdNotify)),
      onTooltipsChanged_(std::move(onTooltipsChanged))
{
    activeTab_ = std::clamp(proc_.editSubTab.load(std::memory_order_relaxed), 0, 2);
    rebuildLayout();
}

EditViewsPanel::~EditViewsPanel()
{
    if (gestureOpen_ && activeParamGesture_ >= 0) {
        if (auto *param = proc_.apvts.getParameter(proc_.paramIdAt(activeParamGesture_)))
            param->endChangeGesture();
    }
    gestureOpen_ = false;
    activeParamGesture_ = -1;
}

void EditViewsPanel::setTooltipsEnabled(bool enabled)
{
    tooltipsEnabled_ = enabled;
    if (!tooltipsEnabled_)
        setTooltip({});
    repaint();
}

void EditViewsPanel::setActiveTab(int tabIndex)
{
    const int next = std::clamp(tabIndex, 0, 2);
    if (next == activeTab_)
        return;
    activeTab_ = next;
    proc_.editSubTab.store(next, std::memory_order_relaxed);
    proc_.markSessionStateDirty();
    hoveredCtrl_ = -1;
    hoveredAction_ = -1;
    rebuildLayout();
    repaint();
}

void EditViewsPanel::refreshFromProcessor()
{
    repaint();
}

void EditViewsPanel::rebuildLayout()
{
    controls_.clear();
    actions_.clear();
    pianoKeys_.clear();

    // Persistent 3-view sub-tab bar (top of EDIT area, y = 4..30 relative to EditViewsPanel)
    actions_.push_back({{8.0f, 4.0f, 224.0f, 26.0f}, "1: OSC / FILTER / AMP", 100, activeTab_ == 0});
    actions_.push_back({{240.0f, 4.0f, 278.0f, 26.0f}, "2: LFO / MODENV / MORPH (4x26)", 101, activeTab_ == 1});
    actions_.push_back({{526.0f, 4.0f, 268.0f, 26.0f}, "3: VOICE / ARP / CHORD / GLOBAL", 102, activeTab_ == 2});

    if (activeTab_ == 0) { buildView1(); return; }
    if (activeTab_ == 1) { buildView2(); return; }
    buildView3();
}

void EditViewsPanel::buildView1()
{
    // Top row: y = 38..244 (h = 206), Bottom row: y = 252..466 (h = 214)
    addGridControls(controls_, {8.0f, 38.0f, 326.0f, 206.0f}, 3, 2, {
        {nl3::P_OSC1_WAVE,       "Waveform",   false},
        {nl3::P_OSC1_SYNC,       "Sync / FM",  false},
        {nl3::P_OSC1_SHAPE,      "Shape 1",    false},
        {nl3::P_OSC1_SYNC_TUNE,  "Sync Tune",  false},
        {nl3::P_OSC1_NOISE_SEED, "Noise Seed", false},
        {nl3::P_OSC1_FM_AMT,     "DS FM Amt",  false},
    });

    addGridControls(controls_, {344.0f, 38.0f, 1054.0f, 206.0f}, 7, 2, {
        {nl3::P_OSC2_WAVE,          "Waveform",   false},
        {nl3::P_OSC2_SYNC,          "Sync / FM",  false},
        {nl3::P_OSC2_COARSE,        "Coarse",     true},
        {nl3::P_OSC2_FINE,          "Fine",       true},
        {nl3::P_OSC2_KBT_OFF,       "KBT Off Hz", false},
        {nl3::P_OSC2_PARTIAL,       "Partial No", false},
        {nl3::P_OSC2_SHAPE,         "Shape 2",    false},
        {nl3::P_OSC2_SYNC_TUNE,     "Sync Tune",  false},
        {nl3::P_OSC2_NOISE_SEED,    "Noise Seed", false},
        {nl3::P_OSC2_FM_AMT,        "DS FM Amt",  false},
        {nl3::P_OSC2_CARRIER_PITCH, "DS Carrier",   false},
        {nl3::P_OSC2_MOD_PITCH,     "DS Modulator", false},
        {nl3::P_OSC2_NOISE_TYPE,    "Noise Type", true},
        {nl3::P_OSC2_NOISE_FREQ,    "Noise Freq", false},
    });

    addGridControls(controls_, {1408.0f, 38.0f, 376.0f, 206.0f}, 2, 2, {
        {nl3::P_OSCMOD_TYPE,  "Mod Mode",   false},
        {nl3::P_OSCMOD_AMT,   "Mod Amount", false},
        {nl3::P_OSCMIX,       "Osc Mix",    true},
        {nl3::P_OSCMIX_NOISE, "Noise3 Mix", false},
    });

    addGridControls(controls_, {8.0f, 252.0f, 924.0f, 214.0f}, 6, 2, {
        {nl3::P_FILT_MODE,   "Mode",        false},
        {nl3::P_FILT1_TYPE,  "Single Type", false},
        {nl3::P_FILT1_SLOPE, "Slope",       false},
        {nl3::P_FILT_FREQ1,  "Freq 1",      false},
        {nl3::P_FILT_RES,    "Resonance",   false},
        {nl3::P_FILT1_KBT,   "KB Track",    false},
        {nl3::P_FILT_BYPASS, "Osc2Byp/N3",  false},
        {nl3::P_FILT_DIST,   "Dist LP",     false},
        {nl3::P_FILT2_TYPE,  "Multi Type",  false},
        {nl3::P_FILT_FREQ2,  "Freq 2",     false},
        {nl3::P_FILT2_ENV,   "Filt2 Env",  false},
    });

    addGridControls(controls_, {942.0f, 252.0f, 476.0f, 214.0f}, 4, 2, {
        {nl3::P_FENV_ATK,     "Attack",   false},
        {nl3::P_FENV_DEC,     "Decay",    false},
        {nl3::P_FENV_SUS,     "Sustain",  false},
        {nl3::P_FENV_REL,     "Release",  false},
        {nl3::P_FENV_AMT,     "Env Amt",  false},
        {nl3::P_FENV_EXP_ATK, "Exp Atk",  false},
        {nl3::P_FENV_VEL,     "Velocity", false},
        {nl3::P_FENV_INV,     "Invert",   false},
    });

    addGridControls(controls_, {1428.0f, 252.0f, 356.0f, 214.0f}, 3, 2, {
        {nl3::P_AENV_ATK,     "Attack",   false},
        {nl3::P_AENV_DEC,     "Decay",    false},
        {nl3::P_AENV_SUS,     "Sustain",  false},
        {nl3::P_AENV_REL,     "Release",  false},
        {nl3::P_AENV_EXP_ATK, "Exp Atk",  false},
        {nl3::P_OUTPUT_LVL,   "Out Level",false},
    });
}

void EditViewsPanel::buildView2()
{
    // Left Column: LFO 1, LFO 2, MOD ENV (x = 8..582, w = 574)
    addGridControls(controls_, {8.0f, 38.0f, 574.0f, 138.0f}, 5, 2, {
        {nl3::P_LFO1_RATE,     "Rate",     false},
        {nl3::P_LFO1_SYNC,     "Clk Sync", false},
        {nl3::P_LFO1_SYNC_DIV, "Sync Div", false},
        {nl3::P_LFO1_WAVE,     "Wave",     false},
        {nl3::P_LFO1_DEST,     "Dest",     false},
        {nl3::P_LFO1_AMT,      "Amount",   false},
        {nl3::P_LFO1_INV,      "Invert",   false},
        {nl3::P_LFO1_ENV_KBS,  "Trig",     false},
        {nl3::P_LFO1_MONO,     "Mono",     false},
    });

    addGridControls(controls_, {8.0f, 182.0f, 574.0f, 138.0f}, 5, 2, {
        {nl3::P_LFO2_RATE,     "Rate",     false},
        {nl3::P_LFO2_SYNC,     "Clk Sync", false},
        {nl3::P_LFO2_SYNC_DIV, "Sync Div", false},
        {nl3::P_LFO2_WAVE,     "Wave",     false},
        {nl3::P_LFO2_DEST,     "Dest",     false},
        {nl3::P_LFO2_AMT,      "Amount",   false},
        {nl3::P_LFO2_INV,      "Invert",   false},
        {nl3::P_LFO2_ENV_KBS,  "Trig",     false},
        {nl3::P_LFO2_MONO,     "Mono",     false},
    });

    addGridControls(controls_, {8.0f, 326.0f, 574.0f, 140.0f}, 4, 2, {
        {nl3::P_MENV_ATK,     "Attack",   false},
        {nl3::P_MENV_DEC_REL, "Dec / Rel",false},
        {nl3::P_MENV_DEST,    "Dest",     false},
        {nl3::P_MENV_AMT,     "Amount",   false},
        {nl3::P_MENV_EXP_ATK, "Exp Atk",  false},
        {nl3::P_MENV_MODE,    "A/D - A/R",false},
        {nl3::P_MENV_INV,     "Invert",   false},
        {nl3::P_MENV_REPEAT,  "Repeat",   false},
    });

    // Right Column: Complete 4 x 26 Morph Matrix (x = 592..1784, w = 1192, y = 38..466)
    // Display order of columns matches panel order: Velocity (2), Keyboard (3), AT/Ped (1), Wheel (0)
    static constexpr int COL_GROUP[4] = {nl3::MORPH_VELOCITY, nl3::MORPH_KEYBOARD, nl3::MORPH_ATOUCH, nl3::MORPH_WHEEL};
    static const char *const COL_SHORT[4] = {"Vel", "Kbd", "AT", "Whl"};

    // Per-group Copy/Paste/Clear toolbar inside top header of Morph Matrix (y = 62..82)
    for (int gCol = 0; gCol < 4; ++gCol) {
        const float gx = 740.0f + static_cast<float>(gCol) * 255.0f;
        actions_.push_back({{gx, 42.0f, 68.0f, 18.0f}, juce::String(COL_SHORT[gCol]) + " Copy", 200 + COL_GROUP[gCol], false});
        actions_.push_back({{gx + 72.0f, 42.0f, 70.0f, 18.0f}, juce::String(COL_SHORT[gCol]) + " Paste", 210 + COL_GROUP[gCol], false});
        actions_.push_back({{gx + 146.0f, 42.0f, 68.0f, 18.0f}, juce::String(COL_SHORT[gCol]) + " Clear", 220 + COL_GROUP[gCol], false});
    }

    // Two side-by-side 13-row tables (slots 0..12 left, slots 13..25 right)
    const float tableY = 86.0f;
    const float rowH = 28.5f;
    const float nameW = 118.0f;
    const float cellW = 112.0f;

    for (int half = 0; half < 2; ++half) {
        const float tx = (half == 0) ? 604.0f : 1198.0f;
        for (int r = 0; r < 13; ++r) {
            const int slot = half * 13 + r;
            const float ry = tableY + static_cast<float>(r) * rowH;
            for (int c = 0; c < 4; ++c) {
                const int grp = COL_GROUP[c];
                const int pid = nl3::morphParamId(grp, slot);
                const auto cell = juce::Rectangle<float>(
                    tx + nameW + static_cast<float>(c) * cellW + 2.0f, ry + 2.0f, cellW - 4.0f, rowH - 4.0f);
                controls_.push_back({cell, ControlKind::MorphCell, pid, nl3::MORPH_SLOT_NAME[slot], true});
            }
        }
    }
}

void EditViewsPanel::buildView3()
{
    // Top-Left: VOICE / GLIDE / DUAL UNISON (NL3 + NL2) / VIBRATO (18 controls: 9x2 grid)
    addGridControls(controls_, {8.0f, 38.0f, 948.0f, 206.0f}, 9, 2, {
        {nl3::P_MONO_MODE,         "Mono",      false},
        {nl3::P_MONO_ALLOC,        "Priority",  false},
        {nl3::P_LEGATO_MODE,       "Legato",    false},
        {nl3::P_GLIDE_MODE,        "Glide",     false},
        {nl3::P_GLIDE_RATE,        "Glide Rt",  false},
        {nl3::P_NL3_UNISON,        "NL3 Uni",   false},
        {nl3::P_NL3_UNISON_DETUNE, "NL3 Det",   false},
        {nl3::P_NL2_UNISON,        "Uni Stack", false},
        {nl3::P_NL2_STACK,         "Stack",     false},
        {nl3::P_NL2_UNISON_DETUNE, "Stack Det", false},
        {nl3::P_NL2_SPREAD,        "Spread",    false},
        {nl3::P_VIB_SOURCE,        "Vib Src",   false},
        {nl3::P_VIB_RATE,          "Vib Rate",  false},
        {nl3::P_VIB_AMT,           "Vib Amt",   false},
        {nl3::P_OCTAVE_SHIFT,      "Octave",    true},
        {nl3::P_KB_HOLD,           "KB Hold",   false},
    });
    // Program Category selector occupies cell (col=7..8, row=1) of Top-Left frame
    controls_.push_back({{754.0f, 152.0f, 190.0f, 82.0f}, ControlKind::Category, -1, "Category", false});

    // Top-Right: ARPEGGIATOR & SUB-ARP (10 controls in 5x2 grid, generous vertical clearance for mini-knobs)
    addGridControls(controls_, {966.0f, 38.0f, 818.0f, 146.0f}, 5, 2, {
        {nl3::P_ARP_RUN,       "Arp Run",   false},
        {nl3::P_ARP_RATE,      "Arp Rate",  false},
        {nl3::P_ARP_SYNC,      "Clk Sync",  false},
        {nl3::P_ARP_SYNC_DIV,  "Sync Div",  false},
        {nl3::P_ARP_MODE,      "Direction", false},
        {nl3::P_ARP_RANGE,     "Range",     false},
        {nl3::P_ARP_SUB_MODE,  "Arp Mode",  false},
        {nl3::P_ARP_KBD_SYNC,  "KB Sync",   false},
        {nl3::P_SUB_ARP_MODE,  "Sub Dir",   false},
        {nl3::P_SUB_ARP_RANGE, "Sub Range", false},
    });

    // Mid-Right: ARP MASK (16-STEP GRID) (x = 966..1784, y = 190..266, h = 76)
    maskLenRect_ = {978.0f, 214.0f, 92.0f, 44.0f};
    const float gridX = 1080.0f;
    const float stepW = 35.0f;
    for (int i = 0; i < 16; ++i)
        maskStepRects_[static_cast<size_t>(i)] = {gridX + static_cast<float>(i) * stepW, 214.0f, stepW - 4.0f, 44.0f};
    actions_.push_back({{1648.0f, 213.0f, 40.0f, 20.0f}, "All", 300, false});
    actions_.push_back({{1692.0f, 213.0f, 40.0f, 20.0f}, "Inv", 301, false});
    actions_.push_back({{1736.0f, 213.0f, 40.0f, 20.0f}, "Clr", 302, false});
    actions_.push_back({{1648.0f, 237.0f, 60.0f, 20.0f}, "Len -", 303, false});
    actions_.push_back({{1714.0f, 237.0f, 62.0f, 20.0f}, "Len +", 304, false});

    // Bottom-Left: CHORD MEMORY / STACK interactive editor (x = 8..956, y = 252..466, h = 214)
    controls_.push_back({{18.0f, 280.0f, 118.0f, 60.0f}, ControlKind::Toggle, nl3::P_CHORD_MEM, "Chord Mem", false});
    actions_.push_back({{146.0f, 286.0f, 108.0f, 26.0f}, "Chord Learn", 400, false});
    actions_.push_back({{260.0f, 286.0f, 108.0f, 26.0f}, "Stack Learn", 401, false});
    actions_.push_back({{374.0f, 286.0f, 76.0f, 26.0f},  "Undo",        402, false});
    actions_.push_back({{456.0f, 286.0f, 76.0f, 26.0f},  "Clear",       403, false});
    actions_.push_back({{538.0f, 286.0f, 92.0f, 26.0f},  "Stack x3",    404, false});
    actions_.push_back({{636.0f, 286.0f, 92.0f, 26.0f},  "Stack x6",    405, false});

    // 2-octave clickable mini piano (C3..C5: 15 white keys + 10 black keys, y = 348..454)
    static constexpr int WHITE_OFFS[15] = {0, 2, 4, 5, 7, 9, 11, 12, 14, 16, 17, 19, 21, 23, 24};
    static constexpr int BLACK_SLOTS[10] = {0, 1, 3, 4, 5, 7, 8, 10, 11, 12};
    static constexpr int BLACK_OFFS[10] = {1, 3, 6, 8, 10, 13, 15, 18, 20, 22};
    const float kbX = 22.0f;
    const float kbY = 352.0f;
    const float wKeyW = 61.0f;
    const float wKeyH = 102.0f;
    for (int i = 0; i < 15; ++i)
        pianoKeys_.push_back({{kbX + static_cast<float>(i) * wKeyW, kbY, wKeyW - 2.0f, wKeyH}, WHITE_OFFS[i] - 12, false});
    for (int i = 0; i < 10; ++i) {
        const float bx = kbX + (static_cast<float>(BLACK_SLOTS[i]) + 0.65f) * wKeyW;
        pianoKeys_.push_back({{bx, kbY, wKeyW * 0.66f, wKeyH * 0.60f}, BLACK_OFFS[i] - 12, true});
    }

    // Bottom-Right: GLOBAL / MASTER CLOCK / PLUGIN (14 global params + Tooltips toggle = 15 controls, 8x2 grid)
    addGridControls(controls_, {966.0f, 272.0f, 818.0f, 194.0f}, 8, 2, {
        {nl3::P_MASTER_VOL,       "Master",   false},
        {nl3::P_CLOCK_SOURCE,     "Clk Src",  false},
        {nl3::P_MASTER_BPM,       "BPM",      false},
        {nl3::P_CLOCK_KEY_SYNC,   "Clk Sync", false},
        {nl3::P_MASTER_TUNE_SEMI, "Tune St",  true},
        {nl3::P_MASTER_TUNE_CENT, "Tune Ct",  true},
        {nl3::P_BEND_DOWN,        "Bend Dn",  false},
        {nl3::P_BEND_UP,          "Bend Up",  false},
        {nl3::P_MORPH3_SRC,       "Morph3",   false},
        {nl3::P_ACT_PSTICK,       "P.Stick",  false},
        {nl3::P_ACT_SPEDAL,       "S.Pedal",  false},
        {nl3::P_ACT_WHEEL,        "Wheel",    false},
        {nl3::P_POLYPHONY,        "Voices",   false},
        {nl3::P_QUALITY,          "Quality",  false},
    });
    // Tooltips toggle aligned cleanly in cell (col=6, row=1) directly beside Quality (identical LED-pill style)
    controls_.push_back({{1578.5f, 380.0f, 94.0f, 80.0f}, ControlKind::TooltipToggle, -1, "Tooltips", false});
}

std::vector<int> EditViewsPanel::collectAllReachableParamIds()
{
    const int savedTab = activeTab_;
    std::vector<int> ids;
    for (int t = 0; t < 3; ++t) {
        activeTab_ = t;
        rebuildLayout();
        for (const auto &c : controls_) {
            if (c.paramId >= 0)
                ids.push_back(c.paramId);
        }
    }
    activeTab_ = savedTab;
    rebuildLayout();
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    return ids;
}

void EditViewsPanel::ensureStaticCache(float physScale)
{
    const float clamped = std::clamp(physScale, 0.5f, 4.0f);
    const int w = std::max(1, getWidth());
    const int h = std::max(1, getHeight());
    if (staticBgCache_.isValid() && staticCacheTab_ == activeTab_
        && std::abs(staticCacheScale_ - clamped) < 0.02f
        && staticBgCache_.getWidth() == static_cast<int>(std::ceil(static_cast<float>(w) * clamped))
        && staticBgCache_.getHeight() == static_cast<int>(std::ceil(static_cast<float>(h) * clamped))) {
        return;
    }
    staticCacheTab_ = activeTab_;
    staticCacheScale_ = clamped;
    const int iw = std::max(1, static_cast<int>(std::ceil(static_cast<float>(w) * clamped)));
    const int ih = std::max(1, static_cast<int>(std::ceil(static_cast<float>(h) * clamped)));
    staticBgCache_ = juce::Image(juce::Image::RGB, iw, ih, false);
    juce::Graphics ig(staticBgCache_);
    ig.addTransform(juce::AffineTransform::scale(clamped));
    ig.fillAll(col::slateDark);
    ig.setColour(col::slateDeep);
    ig.fillRect(0.0f, 0.0f, static_cast<float>(w), 34.0f);
    ig.setColour(col::amber.withAlpha(0.55f));
    ig.drawLine(0.0f, 33.5f, static_cast<float>(w), 33.5f, 1.2f);
    if (activeTab_ == 0) drawView1Frames(ig);
    if (activeTab_ == 1) drawView2Frames(ig);
    if (activeTab_ == 2) drawView3Frames(ig);
}

void EditViewsPanel::paint(juce::Graphics &g)
{
    const float physScale = static_cast<float>(g.getInternalContext().getPhysicalPixelScaleFactor());
    ensureStaticCache(physScale);
    const auto clip = g.getClipBounds().toFloat();
    const float sx = static_cast<float>(staticBgCache_.getWidth()) / static_cast<float>(std::max(1, getWidth()));
    const float sy = static_cast<float>(staticBgCache_.getHeight()) / static_cast<float>(std::max(1, getHeight()));
    const auto dirty = clip.expanded(1.0f).getIntersection(getLocalBounds().toFloat());
    if (!dirty.isEmpty()) {
        const int srcX = std::clamp(static_cast<int>(std::floor(dirty.getX() * sx)), 0, staticBgCache_.getWidth() - 1);
        const int srcY = std::clamp(static_cast<int>(std::floor(dirty.getY() * sy)), 0, staticBgCache_.getHeight() - 1);
        const int srcR = std::clamp(static_cast<int>(std::ceil(dirty.getRight() * sx)), srcX + 1, staticBgCache_.getWidth());
        const int srcB = std::clamp(static_cast<int>(std::ceil(dirty.getBottom() * sy)), srcY + 1, staticBgCache_.getHeight());
        juce::Graphics::ScopedSaveState qs(g);
        g.setColour(juce::Colours::white);
        g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
        const auto subBg = staticBgCache_.getClippedImage({srcX, srcY, srcR - srcX, srcB - srcY});
        const juce::Rectangle<float> dstRect(
            static_cast<float>(srcX) / sx,
            static_cast<float>(srcY) / sy,
            static_cast<float>(srcR - srcX) / sx,
            static_cast<float>(srcB - srcY) / sy);
        g.drawImage(subBg, dstRect);
    }

    if (clip.getY() < 36.0f)
        drawTabBar(g);

    drawControls(g);

    if (activeTab_ == 2) {
        drawArpMaskGrid(g);
        drawChordEditor(g);
    }

    // Draw action buttons
    for (size_t i = 0; i < actions_.size(); ++i) {
        const auto &b = actions_[i];
        if (!clip.intersects(b.bounds.expanded(2.0f)))
            continue;
        const bool isTab = (b.actionId >= 100 && b.actionId <= 102);
        const bool hov = (static_cast<int>(i) == hoveredAction_);
        const juce::Colour bg = b.active
            ? (isTab ? col::amber : col::chassisRed)
            : (hov ? col::btnCharcoalTop.brighter(0.12f) : col::btnCharcoal);
        g.setColour(bg);
        g.fillRoundedRectangle(b.bounds, isTab ? 5.0f : 4.0f);
        g.setColour(b.active ? col::amberHi : col::slateBorder);
        g.drawRoundedRectangle(b.bounds, isTab ? 5.0f : 4.0f, 1.2f);
        g.setColour(b.active && isTab ? col::inkShiftGrey : col::inkWhite);
        g.setFont(makeFont(isTab ? Face::michroma : Face::archivoCond, isTab ? 10.5f : 11.5f));
        g.drawText(b.label, b.bounds, juce::Justification::centred, false);
    }
}

void EditViewsPanel::drawTabBar(juce::Graphics &g)
{
    const auto tel = proc_.getTelemetry();
    const juce::String status = juce::String::formatted("NOTES %d/24  |  VOICES %d/576  |  RIGHT-CLICK ANY CONTROL FOR LOCK / CC / VALUE",
                                                        tel.activeLogicalNotes, tel.activeVoices);
    g.setColour(col::inkShiftSlate);
    g.setFont(makeFont(Face::mono, 11.5f));
    g.drawText(status, juce::Rectangle<float>(810.0f, 4.0f, 970.0f, 26.0f), juce::Justification::centredRight, false);
}

void EditViewsPanel::drawView1Frames(juce::Graphics &g)
{
    drawEditFramePx(g, {8.0f, 38.0f, 326.0f, 206.0f}, "OSC 1 (6)", 110.0f);
    drawEditFramePx(g, {344.0f, 38.0f, 1054.0f, 206.0f}, "OSC 2 | FULL FM / SYNC / NOISE (14)", 315.0f);
    drawEditFramePx(g, {1408.0f, 38.0f, 376.0f, 206.0f}, "OSC MOD & MIX (4)", 180.0f);
    drawEditFramePx(g, {8.0f, 252.0f, 924.0f, 214.0f}, "FILTER 1 & 2 | SINGLE / MULTI / DIST LP (11)", 365.0f);
    drawEditFramePx(g, {942.0f, 252.0f, 476.0f, 214.0f}, "FILTER ENV (8)", 145.0f);
    drawEditFramePx(g, {1428.0f, 252.0f, 356.0f, 214.0f}, "AMP ENV & OUTPUT (6)", 200.0f);
}

void EditViewsPanel::drawView2Frames(juce::Graphics &g)
{
    drawEditFramePx(g, {8.0f, 38.0f, 574.0f, 138.0f}, "LFO 1 (9)", 105.0f);
    drawEditFramePx(g, {8.0f, 182.0f, 574.0f, 138.0f}, "LFO 2 (9)", 105.0f);
    drawEditFramePx(g, {8.0f, 326.0f, 574.0f, 140.0f}, "MOD ENV (8)", 125.0f);
    drawEditFramePx(g, {592.0f, 38.0f, 1192.0f, 428.0f}, "MORPH MATRIX 4 x 26", 190.0f);

    // Table column headers & row labels
    static const char *const HEADS[4] = {"VELOCITY", "KEYBOARD", "AT / PED", "WHEEL"};
    const float headerY = 66.0f;
    const float tableY = 86.0f;
    const float rowH = 28.5f;
    const float nameW = 118.0f;
    const float cellW = 112.0f;

    for (int half = 0; half < 2; ++half) {
        const float tx = (half == 0) ? 604.0f : 1198.0f;
        g.setColour(col::inkShiftGrey);
        g.setFont(makeFont(Face::archivoBold, 11.0f));
        g.drawText("PARAMETER", juce::Rectangle<float>(tx, headerY, nameW, 18.0f), juce::Justification::centredLeft, false);
        for (int c = 0; c < 4; ++c) {
            g.drawText(HEADS[c], juce::Rectangle<float>(tx + nameW + static_cast<float>(c) * cellW, headerY, cellW, 18.0f),
                       juce::Justification::centred, false);
        }
        for (int r = 0; r < 13; ++r) {
            const int slot = half * 13 + r;
            const float ry = tableY + static_cast<float>(r) * rowH;
            if ((r & 1) != 0) {
                g.setColour(col::slateDark.withAlpha(0.18f));
                g.fillRect(tx - 2.0f, ry, nameW + cellW * 4.0f + 4.0f, rowH);
            }
            g.setColour(col::inkWhite);
            g.setFont(makeFont(Face::archivoCond, 12.0f));
            g.drawText(nl3::MORPH_SLOT_NAME[slot], juce::Rectangle<float>(tx, ry, nameW - 4.0f, rowH),
                       juce::Justification::centredLeft, true);
        }
    }
}

void EditViewsPanel::drawView3Frames(juce::Graphics &g)
{
    drawEditFramePx(g, {8.0f, 38.0f, 948.0f, 206.0f}, "VOICE / GLIDE / DUAL UNISON (NL3 + STACK) / VIBRATO (17)", 455.0f);
    drawEditFramePx(g, {966.0f, 38.0f, 818.0f, 146.0f}, "ARPEGGIATOR & SUB-ARP (10)", 240.0f);
    drawEditFramePx(g, {966.0f, 190.0f, 818.0f, 76.0f}, "ARP MASK | 16-STEP POLYMETRIC GRID", 300.0f);
    drawEditFramePx(g, {8.0f, 252.0f, 948.0f, 214.0f}, "CHORD MEMORY / STACK (UP TO 24 VOICES | ZERO POLYPHONY LOSS)", 495.0f);
    drawEditFramePx(g, {966.0f, 272.0f, 818.0f, 194.0f}, "GLOBAL / MASTER CLOCK / PLUGIN (15)", 300.0f);
}

void EditViewsPanel::drawControls(juce::Graphics &g)
{
    const auto clip = g.getClipBounds().toFloat();
    const nl3::Program snap = proc_.getCurrentProgramSnapshot();

    for (size_t i = 0; i < controls_.size(); ++i) {
        const auto &c = controls_[i];
        if (!clip.intersects(c.bounds.expanded(2.0f)))
            continue;
        const bool hov = (static_cast<int>(i) == hoveredCtrl_);
        const bool locked = (c.paramId >= 0) && proc_.isParamLocked(c.paramId);

        if (c.kind == ControlKind::MorphCell) {
            const int val = proc_.getEffectiveParamValue(c.paramId);
            const float norm = static_cast<float>(val) / 127.0f;
            g.setColour(val != 0 ? col::readoutBg.brighter(0.08f) : col::readoutBg);
            g.fillRoundedRectangle(c.bounds, 3.0f);

            // Center-zero bipolar horizontal bar
            const float midX = c.bounds.getCentreX();
            const float halfW = (c.bounds.getWidth() - 6.0f) * 0.5f;
            if (val != 0) {
                const float bw = std::abs(norm) * halfW;
                const float bx = (val > 0) ? midX : (midX - bw);
                g.setColour(val > 0 ? col::ledRed.withAlpha(0.55f) : col::ledGreen.withAlpha(0.48f));
                g.fillRoundedRectangle(bx, c.bounds.getY() + 3.0f, bw, c.bounds.getHeight() - 6.0f, 2.0f);
            }
            g.setColour(col::inkWhite.withAlpha(0.2f));
            g.drawVerticalLine(static_cast<int>(midX), c.bounds.getY() + 2.0f, c.bounds.getBottom() - 2.0f);
            g.setColour(locked ? col::amber : (hov ? col::inkWhite : col::slateBorder));
            g.drawRoundedRectangle(c.bounds, 3.0f, locked || hov ? 1.4f : 1.0f);

            const juce::String txt = (val == 0) ? "0" : juce::String::formatted("%+d", val);
            g.setColour(val == 0 ? col::inkWhite.withAlpha(0.45f) : col::inkWhite);
            g.setFont(makeFont(Face::mono, 12.0f));
            g.drawText(txt, c.bounds, juce::Justification::centred, false);
            continue;
        }

        // Top label (clean compact height leaves generous gap above knobs and pills)
        const bool isTight = c.bounds.getHeight() < 64.0f;
        const float lblH = isTight ? 12.0f : 14.0f;
        g.setColour(col::inkWhite);
        g.setFont(makeFont(Face::archivoCond, isTight ? 10.8f : 11.5f));
        g.drawText(c.label, juce::Rectangle<float>(c.bounds.getX(), c.bounds.getY(), c.bounds.getWidth(), lblH),
                   juce::Justification::centred, true);

        if (c.kind == ControlKind::Category) {
            const int cat = proc_.getCurrentCategory();
            const juce::String txt = nl3::CATEGORY_NAMES[std::clamp(cat, 0, nl3::N_CATEGORIES - 1)];
            drawEditReadoutPill(g, c.bounds.reduced(8.0f, 22.0f).translated(0.0f, 6.0f), txt, hov);
            continue;
        }

        if (c.kind == ControlKind::TooltipToggle) {
            const float bw = std::min(84.0f, std::max(54.0f, c.bounds.getWidth() - 6.0f));
            const auto btnR = juce::Rectangle<float>(
                c.bounds.getCentreX() - bw * 0.5f, c.bounds.getY() + 18.0f, bw,
                std::min(24.0f, c.bounds.getHeight() - 34.0f));
            g.setColour(tooltipsEnabled_ ? col::chassisRed : col::btnCharcoal);
            g.fillRoundedRectangle(btnR, 4.0f);
            g.setColour(hov ? col::inkWhite : col::slateBorder);
            g.drawRoundedRectangle(btnR, 4.0f, 1.1f);
            g.setColour(tooltipsEnabled_ ? col::ledGreen : col::ledOff);
            g.fillEllipse(btnR.getX() + 5.5f, btnR.getCentreY() - 3.0f, 6.0f, 6.0f);
            g.setColour(col::inkWhite);
            g.setFont(makeFont(Face::mono, 10.5f));
            g.drawText(tooltipsEnabled_ ? "On" : "Off", btnR.withTrimmedLeft(13.0f).withTrimmedRight(2.0f),
                       juce::Justification::centred, false);
            continue;
        }

        const auto info = nl3::getParamInfo(c.paramId);
        const int val = proc_.getEffectiveParamValue(c.paramId);
        const juce::String valStr(nl3::formatParamValue(c.paramId, val, &snap));

        if (c.kind == ControlKind::Toggle) {
            const bool on = (val != 0);
            const float bw = std::min(84.0f, std::max(54.0f, c.bounds.getWidth() - 6.0f));
            const float btnH = std::min(24.0f, std::max(18.0f, c.bounds.getHeight() - lblH - 12.0f));
            const float btnY = c.bounds.getY() + lblH + std::max(4.0f, (c.bounds.getHeight() - lblH - btnH) * 0.35f);
            const auto btnR = juce::Rectangle<float>(c.bounds.getCentreX() - bw * 0.5f, btnY, bw, btnH);
            g.setColour(on ? col::chassisRed : col::btnCharcoal);
            g.fillRoundedRectangle(btnR, 4.0f);
            g.setColour(locked ? col::amber : (hov ? col::inkWhite : col::slateBorder));
            g.drawRoundedRectangle(btnR, 4.0f, locked ? 1.6f : 1.1f);
            // Status LED dot inside toggle
            g.setColour(on ? col::ledGreen : col::ledOff);
            g.fillEllipse(btnR.getX() + 5.5f, btnR.getCentreY() - 3.0f, 6.0f, 6.0f);
            g.setColour(col::inkWhite);
            g.setFont(makeFont(Face::mono, 10.5f));
            g.drawText(valStr, btnR.withTrimmedLeft(13.0f).withTrimmedRight(2.0f), juce::Justification::centred, true);
            continue;
        }

        if (c.kind == ControlKind::Choice) {
            const float boxW = std::min(148.0f, c.bounds.getWidth() - 6.0f);
            const float boxH = std::min(28.0f, std::max(19.0f, c.bounds.getHeight() - lblH - 10.0f));
            const float boxY = c.bounds.getY() + lblH + std::max(4.0f, (c.bounds.getHeight() - lblH - boxH) * 0.35f);
            const auto box = juce::Rectangle<float>(c.bounds.getCentreX() - boxW * 0.5f, boxY, boxW, boxH);
            drawEditReadoutPill(g, box, valStr, hov || locked);
            continue;
        }

        // Knob + numeric readout pill (guaranteed non-overlapping gaps top & bottom at every card density)
        const float pillH = isTight ? 14.0f : 16.5f;
        const float topGap = isTight ? 2.0f : 3.5f;
        const float botGap = isTight ? 2.0f : 3.5f;
        const float availH = std::max(18.0f, c.bounds.getHeight() - lblH - pillH - topGap - botGap);
        const float kSide = std::min(availH, std::min(46.0f, c.bounds.getWidth() - 10.0f));
        const float knobTop = c.bounds.getY() + lblH + topGap + (availH - kSide) * 0.5f;
        const auto knobR = juce::Rectangle<float>(c.bounds.getCentreX() - kSide * 0.5f, knobTop, kSide, kSide);
        const float span = static_cast<float>(std::max(1, info.maxVal - info.minVal));
        const float norm = static_cast<float>(val - info.minVal) / span;
        // Osc 2 Coarse is unipolar in Partial No. mode (0.5..64.0) and bipolar in Semitone mode (-60..+60)
        const bool isBipolar = c.bipolar && !(c.paramId == nl3::P_OSC2_COARSE && snap.core[nl3::P_OSC2_PARTIAL] != 0);
        drawEditMiniKnob(g, knobR, norm, isBipolar, hov, locked);

        const float pillW = std::min(116.0f, c.bounds.getWidth() - 4.0f);
        const auto pillR = juce::Rectangle<float>(
            c.bounds.getCentreX() - pillW * 0.5f, c.bounds.getBottom() - pillH, pillW, pillH);
        drawEditReadoutPill(g, pillR, valStr, locked);
    }
}

void EditViewsPanel::drawArpMaskGrid(juce::Graphics &g)
{
    const uint16_t mask = proc_.getArpMask();
    const int len = proc_.getArpMaskLen();
    const auto tel = proc_.getTelemetry();
    const bool arpOn = proc_.getEffectiveParamValue(nl3::P_ARP_RUN) != 0;

    drawEditReadoutPill(g, maskLenRect_, "LEN: " + juce::String(len), true);

    for (int i = 0; i < 16; ++i) {
        const auto &r = maskStepRects_[static_cast<size_t>(i)];
        const bool inRange = (i < len);
        const bool stepOn = ((mask >> (15 - i)) & 1U) != 0;
        const bool isPlayhead = arpOn && inRange && (tel.arpMaskStep == i);

        g.setColour(inRange ? col::readoutBg : col::slateDeep.withAlpha(0.6f));
        g.fillRoundedRectangle(r, 4.0f);
        g.setColour(isPlayhead ? col::amber : col::slateBorder);
        g.drawRoundedRectangle(r, 4.0f, isPlayhead ? 2.0f : 1.0f);

        const float cx = r.getCentreX();
        const float cy = r.getCentreY() - 5.0f;
        if (stepOn && inRange) {
            g.setColour(col::ledGreen);
            g.fillEllipse(cx - 6.5f, cy - 6.5f, 13.0f, 13.0f);
            g.setColour(col::ledGreenCore);
            g.fillEllipse(cx - 2.5f, cy - 2.5f, 5.0f, 5.0f);
        }
        if (!stepOn || !inRange) {
            g.setColour(inRange ? col::inkWhite.withAlpha(0.45f) : col::inkWhite.withAlpha(0.18f));
            g.drawEllipse(cx - 5.5f, cy - 5.5f, 11.0f, 11.0f, 1.6f);
        }
        g.setColour(inRange ? col::inkWhite : col::inkWhite.withAlpha(0.35f));
        g.setFont(makeFont(Face::mono, 10.0f));
        g.drawText(juce::String(i + 1), juce::Rectangle<float>(r.getX(), r.getBottom() - 14.0f, r.getWidth(), 13.0f),
                   juce::Justification::centred, false);
    }
}

void EditViewsPanel::drawChordEditor(juce::Graphics &g)
{
    const int count = proc_.getChordCount();
    const auto pos = proc_.getChordPositions();
    const auto tel = proc_.getTelemetry();

    // Format authentic NL3 Chord Mem summary: "Chord Mem (5): -12 0(2) +7 +12"
    juce::String desc = "Chord Mem (" + juce::String(count) + "): ";
    int idx = 0;
    while (idx < count) {
        const int v = pos[static_cast<size_t>(idx)];
        int rep = 1;
        while (idx + rep < count && pos[static_cast<size_t>(idx + rep)] == v)
            ++rep;
        desc += (v > 0 ? ("+" + juce::String(v)) : juce::String(v));
        if (rep > 1)
            desc += "(" + juce::String(rep) + ")";
        desc += " ";
        idx += rep;
    }
    if (tel.chordLearning) desc = "CHORD LEARN: Hold MIDI chord, then click Chord Learn again to store";
    if (tel.stackLearning) desc = "STACK LEARN: Press MIDI keys sequentially (same key N times = N stack)";

    drawEditReadoutPill(g, {146.0f, 318.0f, 796.0f, 24.0f}, desc.trim(),
                        tel.chordLearning || tel.stackLearning || proc_.getEffectiveParamValue(nl3::P_CHORD_MEM) != 0);

    // Draw white keys first, then black keys, highlighting stored semitone offsets & stack counts
    auto countOnOffset = [&](int semi) {
        int n = 0;
        for (int i = 0; i < count; ++i) {
            if (static_cast<int>(pos[static_cast<size_t>(i)]) == semi)
                ++n;
        }
        return n;
    };

    for (const auto &k : pianoKeys_) {
        if (k.isBlack)
            continue;
        const int stacks = countOnOffset(k.semitoneOffset);
        g.setColour(stacks > 0 ? col::amberHi : juce::Colour(0xffe8ecf0));
        g.fillRoundedRectangle(k.bounds, 3.0f);
        g.setColour(col::slateBorder);
        g.drawRoundedRectangle(k.bounds, 3.0f, 1.0f);
        if (k.semitoneOffset == 0) {
            g.setColour(col::chassisRed);
            g.setFont(makeFont(Face::archivoBold, 10.5f));
            g.drawText("ROOT", k.bounds.withTrimmedTop(k.bounds.getHeight() - 32.0f).withHeight(14.0f),
                       juce::Justification::centred, false);
        }
        if (stacks > 0) {
            g.setColour(col::inkShiftGrey);
            g.setFont(makeFont(Face::mono, 11.5f));
            g.drawText("x" + juce::String(stacks), k.bounds.withTrimmedTop(k.bounds.getHeight() - 18.0f),
                       juce::Justification::centred, false);
        }
    }
    for (const auto &k : pianoKeys_) {
        if (!k.isBlack)
            continue;
        const int stacks = countOnOffset(k.semitoneOffset);
        g.setColour(stacks > 0 ? col::chassisRed : juce::Colour(0xff1b1e24));
        g.fillRoundedRectangle(k.bounds, 3.0f);
        g.setColour(col::slateBorder);
        g.drawRoundedRectangle(k.bounds, 3.0f, 1.0f);
        if (stacks > 0) {
            g.setColour(col::inkWhite);
            g.setFont(makeFont(Face::mono, 10.5f));
            g.drawText("x" + juce::String(stacks), k.bounds.withTrimmedTop(k.bounds.getHeight() - 18.0f),
                       juce::Justification::centred, false);
        }
    }
}

int EditViewsPanel::hitControl(juce::Point<float> p) const noexcept
{
    for (size_t i = 0; i < controls_.size(); ++i) {
        if (controls_[i].bounds.contains(p))
            return static_cast<int>(i);
    }
    return -1;
}

int EditViewsPanel::hitAction(juce::Point<float> p) const noexcept
{
    for (size_t i = 0; i < actions_.size(); ++i) {
        if (actions_[i].bounds.contains(p))
            return static_cast<int>(i);
    }
    return -1;
}

int EditViewsPanel::hitMaskStep(juce::Point<float> p) const noexcept
{
    if (activeTab_ != 2)
        return -1;
    for (int i = 0; i < 16; ++i) {
        if (maskStepRects_[static_cast<size_t>(i)].contains(p))
            return i;
    }
    return -1;
}

int EditViewsPanel::hitPianoKey(juce::Point<float> p) const noexcept
{
    if (activeTab_ != 2)
        return -1;
    // Check black keys first since they sit on top of white keys
    for (size_t i = 0; i < pianoKeys_.size(); ++i) {
        if (pianoKeys_[i].isBlack && pianoKeys_[i].bounds.contains(p))
            return pianoKeys_[i].semitoneOffset;
    }
    for (size_t i = 0; i < pianoKeys_.size(); ++i) {
        if (!pianoKeys_[i].isBlack && pianoKeys_[i].bounds.contains(p))
            return pianoKeys_[i].semitoneOffset;
    }
    return -999;
}

void EditViewsPanel::mouseMove(const juce::MouseEvent &e)
{
    const auto p = e.position;
    const int hc = hitControl(p);
    const int ha = hitAction(p);
    if (hc != hoveredCtrl_ || ha != hoveredAction_) {
        hoveredCtrl_ = hc;
        hoveredAction_ = ha;
        const int pid = (hc >= 0) ? controls_[static_cast<size_t>(hc)].paramId : -1;
        const juce::String tip = (pid >= 0) ? tooltipForParam(pid) : juce::String{};
        setTooltip(tooltipsEnabled_ ? tip : juce::String{});
        if (onHoverParam_)
            onHoverParam_(pid, tip);
        repaint();
    }
}

void EditViewsPanel::mouseExit(const juce::MouseEvent &)
{
    hoveredCtrl_ = -1;
    hoveredAction_ = -1;
    setTooltip({});
    if (onHoverParam_)
        onHoverParam_(-1, {});
    repaint();
}

void EditViewsPanel::mouseDown(const juce::MouseEvent &e)
{
    const auto p = e.position;
    const int hc = hitControl(p);

    // Unified Right-click or Alt-click -> Lock Param / CC Assignment / Value (NEVER trigger drag/toggle!)
    if (e.mods.isPopupMenu() || e.mods.isAltDown()) {
        if (hc >= 0 && controls_[static_cast<size_t>(hc)].paramId >= 0) {
            proc_.midiCc.showMenu(proc_.paramIdAt(controls_[static_cast<size_t>(hc)].paramId), *this,
                                  {e.getScreenX(), e.getScreenY(), 1, 1});
        }
        return;
    }

    const int ha = hitAction(p);
    if (ha >= 0) {
        handleAction(actions_[static_cast<size_t>(ha)].actionId);
        return;
    }

    const int ms = hitMaskStep(p);
    if (ms >= 0) {
        const uint16_t bit = static_cast<uint16_t>(1U << (15 - ms));
        proc_.setArpMaskFromUi(static_cast<uint16_t>(proc_.getArpMask() ^ bit), proc_.getArpMaskLen());
        repaint();
        return;
    }

    const int semi = hitPianoKey(p);
    if (semi > -900) {
        handlePianoClick(semi);
        return;
    }

    if (hc < 0)
        return;
    const auto &c = controls_[static_cast<size_t>(hc)];

    if (c.kind == ControlKind::TooltipToggle) {
        tooltipsEnabled_ = !tooltipsEnabled_;
        if (onTooltipsChanged_)
            onTooltipsChanged_();
        repaint();
        return;
    }

    if (c.kind == ControlKind::Category) {
        juce::PopupMenu menu;
        const int cur = proc_.getCurrentCategory();
        for (int i = 0; i < nl3::N_CATEGORIES; ++i)
            menu.addItem(i + 1, nl3::CATEGORY_NAMES[i], true, i == cur);
        const auto targetArea = localAreaToGlobal(c.bounds.toNearestInt());
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(targetArea),
            [safe = juce::Component::SafePointer<EditViewsPanel>(this)](int sel) {
                if (safe != nullptr && sel > 0 && sel <= nl3::N_CATEGORIES) {
                    safe->proc_.setCurrentNameAndCategory(safe->proc_.getCurrentProgramDisplayName(), sel - 1);
                    safe->repaint();
                }
            });
        return;
    }

    if (c.kind == ControlKind::Toggle) {
        const int next = proc_.getEffectiveParamValue(c.paramId) != 0 ? 0 : 1;
        if (c.paramId == nl3::P_NL2_UNISON && next != 0 && proc_.getEffectiveParamValue(nl3::P_NL2_STACK) <= 1)
            proc_.setParamFromUi(nl3::P_NL2_STACK, 4);
        proc_.setParamFromUi(c.paramId, next);
        const auto snap = proc_.getCurrentProgramSnapshot();
        if (lcdNotify_)
            lcdNotify_(nl3::paramDisplayName(c.paramId), nl3::formatParamValue(c.paramId, next, &snap));
        repaint();
        return;
    }

    if (c.kind == ControlKind::Choice) {
        const auto info = nl3::getParamInfo(c.paramId);
        const int cur = proc_.getEffectiveParamValue(c.paramId);
        const int next = (cur + 1 > info.maxVal) ? info.minVal : (cur + 1);
        proc_.setParamFromUi(c.paramId, next);
        const auto snap = proc_.getCurrentProgramSnapshot();
        if (lcdNotify_)
            lcdNotify_(nl3::paramDisplayName(c.paramId), nl3::formatParamValue(c.paramId, next, &snap));
        repaint();
        return;
    }

    // Begin single atomic drag gesture on Knob or MorphCell
    draggingCtrl_ = hc;
    dragStartY_ = p.y;
    dragStartVal_ = proc_.getEffectiveParamValue(c.paramId);
    activeParamGesture_ = c.paramId;
    if (auto *param = proc_.apvts.getParameter(proc_.paramIdAt(c.paramId))) {
        param->beginChangeGesture();
        gestureOpen_ = true;
    }
}

void EditViewsPanel::mouseDrag(const juce::MouseEvent &e)
{
    if (draggingCtrl_ < 0 || draggingCtrl_ >= static_cast<int>(controls_.size()))
        return;
    const auto &c = controls_[static_cast<size_t>(draggingCtrl_)];
    const auto info = nl3::getParamInfo(c.paramId);
    const float span = static_cast<float>(std::max(1, info.maxVal - info.minVal));
    const bool fine = e.mods.isShiftDown() || e.mods.isCommandDown();
    const float dy = dragStartY_ - e.position.y;
    const float pxPerFull = fine ? 360.0f : 110.0f;
    const int delta = static_cast<int>(std::lround((dy / pxPerFull) * span));
    const int next = std::clamp(dragStartVal_ + delta, info.minVal, info.maxVal);

    if (auto *param = proc_.apvts.getParameter(proc_.paramIdAt(c.paramId))) {
        proc_.midiCc.clearOverride(proc_.paramIdAt(c.paramId));
        param->setValueNotifyingHost(param->convertTo0to1(static_cast<float>(next)));
    }
    if (c.paramId == nl3::P_NL2_STACK && (next != dragStartVal_ || std::abs(e.position.y - dragStartY_) >= 3.0f)) {
        const int wantOn = (next > 1) ? 1 : 0;
        if (proc_.getEffectiveParamValue(nl3::P_NL2_UNISON) != wantOn)
            proc_.setParamFromUi(nl3::P_NL2_UNISON, wantOn);
    }
    const auto snap = proc_.getCurrentProgramSnapshot();
    if (lcdNotify_)
        lcdNotify_(nl3::paramDisplayName(c.paramId), nl3::formatParamValue(c.paramId, next, &snap));
    if (onHoverParam_)
        onHoverParam_(c.paramId, {});
    repaint();
}

void EditViewsPanel::mouseUp(const juce::MouseEvent &e)
{
    if (draggingCtrl_ >= 0 && e.mods.isRightButtonDown() && !e.mods.isLeftButtonDown())
        return;
    if (gestureOpen_ && activeParamGesture_ >= 0) {
        if (auto *param = proc_.apvts.getParameter(proc_.paramIdAt(activeParamGesture_)))
            param->endChangeGesture();
        proc_.recordUndoSnapshot(proc_.paramIdAt(activeParamGesture_));
    }
    gestureOpen_ = false;
    activeParamGesture_ = -1;
    draggingCtrl_ = -1;
}

void EditViewsPanel::mouseDoubleClick(const juce::MouseEvent &e)
{
    if (e.mods.isPopupMenu() || e.mods.isAltDown())
        return;
    const int hc = hitControl(e.position);
    if (hc < 0)
        return;
    if (gestureOpen_ && activeParamGesture_ >= 0) {
        if (auto *param = proc_.apvts.getParameter(proc_.paramIdAt(activeParamGesture_)))
            param->endChangeGesture();
    }
    gestureOpen_ = false;
    activeParamGesture_ = -1;
    draggingCtrl_ = -1;
    const auto &c = controls_[static_cast<size_t>(hc)];
    if (c.paramId < 0)
        return;
    const int def = nl3::getParamInfo(c.paramId).defVal;
    proc_.setParamFromUi(c.paramId, def);
    const auto snap = proc_.getCurrentProgramSnapshot();
    if (lcdNotify_)
        lcdNotify_(nl3::paramDisplayName(c.paramId), nl3::formatParamValue(c.paramId, def, &snap));
    repaint();
}

void EditViewsPanel::mouseWheelMove(const juce::MouseEvent &e, const juce::MouseWheelDetails &wheel)
{
    if (draggingCtrl_ >= 0 || !proc_.getExtendedSettings().scrollWheelEnabled)
        return;
    const int hc = hitControl(e.position);
    if (hc < 0)
        return;
    const auto &c = controls_[static_cast<size_t>(hc)];
    if (c.paramId < 0)
        return;
    const auto info = nl3::getParamInfo(c.paramId);
    const int dir = (wheel.deltaY > 0.0f) ? 1 : -1;
    const bool fine = e.mods.isShiftDown() || e.mods.isCommandDown();
    const int step = (info.maxVal - info.minVal > 30 && !fine) ? 2 : 1;
    const int cur = proc_.getEffectiveParamValue(c.paramId);
    const int next = std::clamp(cur + dir * step, info.minVal, info.maxVal);
    proc_.setParamFromUi(c.paramId, next);
    if (c.paramId == nl3::P_NL2_STACK) {
        const int wantOn = (next > 1) ? 1 : 0;
        if (proc_.getEffectiveParamValue(nl3::P_NL2_UNISON) != wantOn)
            proc_.setParamFromUi(nl3::P_NL2_UNISON, wantOn);
    }
    repaint();
}

void EditViewsPanel::handleAction(int actionId)
{
    if (actionId >= 100 && actionId <= 102) {
        setActiveTab(actionId - 100);
        return;
    }
    if (actionId >= 200 && actionId < 204) {
        const int g = actionId - 200;
        for (int s = 0; s < nl3::N_MORPH_SLOTS; ++s)
            morphClipboard_[static_cast<size_t>(s)] = proc_.getEffectiveParamValue(nl3::morphParamId(g, s));
        hasMorphClipboard_ = true;
        if (lcdNotify_) lcdNotify_("Morph Copied", nl3::MORPH_GROUP_NAME[g]);
        return;
    }
    if (actionId >= 210 && actionId < 214) {
        if (!hasMorphClipboard_)
            return;
        const int g = actionId - 210;
        for (int s = 0; s < nl3::N_MORPH_SLOTS; ++s)
            proc_.setParamFromUi(nl3::morphParamId(g, s), morphClipboard_[static_cast<size_t>(s)]);
        if (lcdNotify_) lcdNotify_("Morph Pasted", nl3::MORPH_GROUP_NAME[g]);
        repaint();
        return;
    }
    if (actionId >= 220 && actionId < 224) {
        const int g = actionId - 220;
        for (int s = 0; s < nl3::N_MORPH_SLOTS; ++s)
            proc_.setParamFromUi(nl3::morphParamId(g, s), 0);
        if (lcdNotify_) lcdNotify_("Morph Cleared", nl3::MORPH_GROUP_NAME[g]);
        repaint();
        return;
    }
    if (actionId == 300) { proc_.setArpMaskFromUi(0xFFFF, proc_.getArpMaskLen()); repaint(); return; }
    if (actionId == 301) { proc_.setArpMaskFromUi(static_cast<uint16_t>(~proc_.getArpMask()), proc_.getArpMaskLen()); repaint(); return; }
    if (actionId == 302) { proc_.setArpMaskFromUi(0x0000, proc_.getArpMaskLen()); repaint(); return; }
    if (actionId == 303) { proc_.setArpMaskFromUi(proc_.getArpMask(), std::max(1, proc_.getArpMaskLen() - 1)); repaint(); return; }
    if (actionId == 304) { proc_.setArpMaskFromUi(proc_.getArpMask(), std::min(16, proc_.getArpMaskLen() + 1)); repaint(); return; }

    if (actionId == 400) {
        if (proc_.getTelemetry().chordLearning) { proc_.commitChordLearn(); repaint(); return; }
        proc_.startChordLearn();
        repaint();
        return;
    }
    if (actionId == 401) {
        if (proc_.getTelemetry().stackLearning) { proc_.commitStackLearn(); repaint(); return; }
        proc_.startStackLearn();
        repaint();
        return;
    }
    if (actionId == 402) {
        const int cnt = proc_.getChordCount();
        if (cnt > 0) {
            auto pos = proc_.getChordPositions();
            pos[static_cast<size_t>(cnt - 1)] = 0;
            proc_.setChordMemoryFromUi(cnt - 1, pos);
        }
        repaint();
        return;
    }
    if (actionId == 403) {
        std::array<int8_t, nl3::MAX_CHORD_NOTES> empty = {};
        proc_.setChordMemoryFromUi(0, empty);
        repaint();
        return;
    }
    if (actionId == 404 || actionId == 405) {
        const int n = (actionId == 404) ? 3 : 6;
        std::array<int8_t, nl3::MAX_CHORD_NOTES> zeros = {};
        proc_.setChordMemoryFromUi(n, zeros);
        proc_.setParamFromUi(nl3::P_CHORD_MEM, 1);
        if (lcdNotify_) lcdNotify_("Stack Preset", "0(" + juce::String(n) + ") Unison");
        repaint();
    }
}

void EditViewsPanel::handlePianoClick(int semitone)
{
    // Clicking the same key repeatedly stacks identical voices (authentic NL3 Stack behavior!)
    int cnt = proc_.getChordCount();
    auto pos = proc_.getChordPositions();
    if (cnt >= nl3::MAX_CHORD_NOTES)
        return;
    pos[static_cast<size_t>(cnt++)] = static_cast<int8_t>(std::clamp(semitone, -127, 127));
    proc_.setChordMemoryFromUi(cnt, pos);
    proc_.setParamFromUi(nl3::P_CHORD_MEM, 1);
    repaint();
}

} // namespace nl3ui
