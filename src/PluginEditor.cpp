/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
#include "PluginEditor.h"
#include "PanelDialog.h"
#include "PatchFolderIO.h"
#include "TipsText.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace
{

// Action IDs for FRONT panel sculpted buttons
enum FrontAction : int
{
    ACT_WRITE = 1,
    ACT_IMPORT,
    ACT_INIT,
    ACT_BANK_PREV,
    ACT_BANK_NEXT,
    ACT_PROG_PREV,
    ACT_PROG_NEXT,
    ACT_COMPARE,
    ACT_CLOCK_MENU,
    ACT_SOUND_EDIT,
    ACT_SYNTH_MENU,
    ACT_PANIC,
    ACT_PAGE_FRONT,
    ACT_PAGE_EDIT,

    ACT_ACTIVE_DEVICE,
    ACT_OCT_DOWN,
    ACT_OCT_UP,
    ACT_VIB_SRC,
    ACT_ARP_RUN,
    ACT_CHORD_MEM,
    ACT_KB_HOLD,
    ACT_GLIDE_MODE,
    ACT_MONO_MODE,
    ACT_LEGATO_MODE,
    ACT_NL3_UNISON,
    ACT_NL2_UNISON,
    ACT_UNISON_ANALOG,

    ACT_MORPH_VEL,
    ACT_MORPH_KBD,
    ACT_MORPH_AT,
    ACT_MORPH_WHL,
    ACT_MONITOR,
    ACT_SHIFT,

    ACT_LFO1_WAVE,
    ACT_LFO1_DEST,
    ACT_LFO2_WAVE,
    ACT_LFO2_DEST,
    ACT_MENV_DEST,
    ACT_OSC1_WAVE,
    ACT_OSC2_PARTIAL,
    ACT_OSC2_WAVE,
    ACT_OSCMOD_TYPE,
    ACT_FENV_VEL,
    ACT_FILT_SLOPE,
    ACT_FILT1_TYPE,
    ACT_FILT1_KBT,
    ACT_FILT2_TYPE
};

const juce::Rectangle<float> LCD_BEZEL_MM{226.0f, 13.6f, 76.8f, 29.4f};
const juce::Point<float> ROTARY_DIAL_MM{317.8f, 44.0f};
const juce::Rectangle<float> PITCH_7SEG_MM{204.2f, 77.6f, 21.0f, 10.8f};

constexpr int kFirstKeyMidi = 36;
constexpr int kNumKeys = 49;
constexpr int kNumWhiteKeys = 29;
constexpr std::array<bool, 12> kIsBlack = {
    false, true, false, true, false, false, true, false, true, false, true, false
};
constexpr std::array<int, 24> kQwertyKeys = {
    'Z', 'S', 'X', 'D', 'C', 'V', 'G', 'B', 'H', 'N', 'J', 'M',
    'Q', '2', 'W', '3', 'E', 'R', '5', 'T', '6', 'Y', '7', 'U'
};

template <size_t... Is>
constexpr std::array<int, sizeof...(Is)> makeKeyIndices(std::index_sequence<Is...>) noexcept
{
    return {static_cast<int>(Is)...};
}

constexpr auto kAllKeyIndices = makeKeyIndices(std::make_index_sequence<kNumKeys>{});

// Zero-dead-zone exponential pitch-stick transfer curve
float applyPitchStickCurve(float linearNorm) noexcept
{
    const float c = std::clamp(linearNorm, -1.0f, 1.0f);
    const float a = std::abs(c);
    const float curved = 0.45f * a + 0.55f * a * a;
    return (c < 0.0f) ? -curved : curved;
}

} // namespace

OpenAmNl3Editor::OpenAmNl3Editor(OpenAmNl3Processor &p)
    : AudioProcessorEditor(&p),
      proc_(p),
      editViews_(p,
                 [this](const juce::String &l1, const juce::String &l2) { showTransientLcd(l1, l2); },
                 [this]() { applyTooltipsEnabled(editViews_.tooltipsEnabled(), true); })
{
    setLookAndFeel(&look_);
    setTitle("OpenAM-NL3 Synthesizer");
    setDescription("OpenAM-NL3 virtual analog and FM synthesizer with hardware front panel, patch browser, and extended settings");

    const auto initExt = proc_.getExtendedSettings();
    qwertyCaptureEnabled_ = initExt.qwertyCaptureEnabled;
    scrollWheelEnabled_ = initExt.scrollWheelEnabled;
    hoverBarEnabled_ = initExt.hoverBarEnabled;
    keyboardVisible_ = initExt.keyboardVisible;
    uiTheme_ = initExt.theme;
    setWantsKeyboardFocus(qwertyCaptureEnabled_);
    editViews_.setHoverCallback([this](int pid, const juce::String &desc) { updateHoverInfoForParam(pid, desc); });
    applyTooltipsEnabled(initExt.tooltipsEnabled, false);

    buildControlDefs();
    editViews_.setOpaque(true);
    addChildComponent(editViews_);

    suite::SuiteToolbar::Callbacks tbCb;
    tbCb.onOpenBrowser = [this]() { openPatchBrowserOverlay(); };
    tbCb.onPrevPatch = [this]() { proc_.stepProgram(-1); lcdTempTicks_ = 0; repaint(); };
    tbCb.onNextPatch = [this]() { proc_.stepProgram(1); lcdTempTicks_ = 0; repaint(); };
    tbCb.onUndo = [this]() { proc_.performUndo(); repaint(); };
    tbCb.onRedo = [this]() { proc_.performRedo(); repaint(); };
    tbCb.onSelectAb = [this](int slot) { proc_.selectAbSlot(slot); repaint(); };
    tbCb.onCopyAb = [this]() { proc_.copyActiveAbSlot(); repaint(); };
    tbCb.onPanic = [this]() {
        releaseAllPerformanceInputs();
        proc_.sendPanic();
        showTransientLcd("MIDI Panic", "All Notes Off");
        repaint();
    };
    tbCb.onMasterVolumeChanged = [this](float db) {
        auto s = proc_.getExtendedSettings();
        s.rt.masterVolumeDb = db;
        proc_.applyExtendedSettings(s);
        if (settingsDialog_ != nullptr && settingsDialog_->isVisible())
            settingsDialog_->setSettings(s);
    };
    tbCb.onLimiterModeChanged = [this](int mode) {
        auto s = proc_.getExtendedSettings();
        s.rt.limiterMode = mode;
        proc_.applyExtendedSettings(s);
        if (settingsDialog_ != nullptr && settingsDialog_->isVisible())
            settingsDialog_->setSettings(s);
    };
    tbCb.onMasterLockToggled = [this](bool locked) {
        auto s = proc_.getExtendedSettings();
        s.rt.lockMasterSection = locked;
        proc_.applyExtendedSettings(s);
        if (settingsDialog_ != nullptr && settingsDialog_->isVisible())
            settingsDialog_->setSettings(s);
    };
    tbCb.onTogglePostFx = [this]() {
        auto s = proc_.getExtendedSettings();
        s.rt.postFx.enabled = !s.rt.postFx.enabled;
        proc_.applyExtendedSettings(s);
        if (suiteToolbar_ != nullptr)
            suiteToolbar_->setPostFxActive(s.rt.postFx.enabled);
        if (settingsDialog_ != nullptr && settingsDialog_->isVisible())
            settingsDialog_->setSettings(s);
    };
    tbCb.onZoomSelected = [this](float sc) { applyScalePreset(sc); };
    tbCb.onToggleKeyboard = [this]() {
        auto s = proc_.getExtendedSettings();
        s.keyboardVisible = !s.keyboardVisible;
        proc_.applyExtendedSettings(s);
        applyUiPreferencesFromSettings(s);
        if (settingsDialog_ != nullptr && settingsDialog_->isVisible())
            settingsDialog_->setSettings(s);
    };
    tbCb.onOpenSettings = [this]() { openExtendedSettingsOverlay(); };
    tbCb.onRenderWav = [this]() { return proc_.renderPreviewWav(); };
    tbCb.onRenderMidi = [this]() { return proc_.renderArpMidiFile(); };

    suiteToolbar_ = std::make_unique<suite::SuiteToolbar>(std::move(tbCb), true, true, true);
    addAndMakeVisible(*suiteToolbar_);
    addAndMakeVisible(hoverInfoBar_);
    hoverInfoBar_.setVisible(hoverBarEnabled_);

    const auto th = suite::ToolbarTheme::forTheme(uiTheme_, nl3ui::col::chassisRed);
    suiteToolbar_->setTheme(th);
    hoverInfoBar_.setTheme(th);
    suiteToolbar_->setMasterState(initExt.rt.masterVolumeDb, initExt.rt.limiterMode, initExt.rt.lockMasterSection);
    suiteToolbar_->setPostFxActive(initExt.rt.postFx.enabled);
    suiteToolbar_->setKeyboardVisibleState(keyboardVisible_);
    suiteToolbar_->setPatchDisplay(proc_.getCurrentProgramDisplayName(), proc_.isPatchDirty());
    suiteToolbar_->setUndoState(proc_.canUndo(), proc_.canRedo());
    suiteToolbar_->setAbState(proc_.abActiveSlot());

    uiPage_ = std::clamp(proc_.uiPage.load(std::memory_order_relaxed), 0, 1);
    editViews_.setVisible(uiPage_ == 1);

    const float initialScale = proc_.windowScaleSet.load(std::memory_order_relaxed)
        ? proc_.windowScale.load(std::memory_order_relaxed)
        : static_cast<float>(winsize::last("OpenAM-NL3", 0.75));
    const float savedScale = std::clamp(initialScale, 0.40f, 2.00f);
    const int initW = static_cast<int>(std::round(nl3ui::PANEL_W * savedScale));
    const int initH = totalHeightForScale(savedScale);
    constrainer_.setFixedAspectRatio(static_cast<double>(initW) / static_cast<double>(std::max(1, initH)));
    constrainer_.setMinimumWidth(static_cast<int>(std::round(nl3ui::PANEL_W * 0.40)));
    constrainer_.setMaximumWidth(static_cast<int>(std::round(nl3ui::PANEL_W * 2.00)));
    setConstrainer(&constrainer_);
    setResizable(true, true);

    setSize(initW, initH);
    inCtor_ = false;

    startTimerHz(30);
}

OpenAmNl3Editor::~OpenAmNl3Editor()
{
    stopTimer();
    suiteFileChooser_.reset();
    if (gestureOpen_ && dragParamId_ >= 0) {
        if (auto *param = proc_.apvts.getParameter(proc_.paramIdAt(dragParamId_)))
            param->endChangeGesture();
    }
    gestureOpen_ = false;
    if (auditionActive_) {
        auditionActive_ = false;
        proc_.triggerAuditionNote(false, 60);
    }
    releaseAllPerformanceInputs();
    juce::PopupMenu::dismissAllActiveMenus();
    tooltipWindow_.reset();
    setLookAndFeel(nullptr);
}

void OpenAmNl3Editor::buildControlDefs()
{
    using RC = nl3ui::RingColorClass;
    using ES = nl3ui::EncoderScale;
    using BS = nl3ui::ButtonStyle;

    // All 26 15-LED Ring Encoders (exact Rack 3 grid coordinates in mm, tuned for crisp zero-overlap clearance)
    encoders_ = {
        // Column 1: LFO 1 (y=86.6), LFO 2 (y=122.8), MOD ENV (y=159.0)
        {{50.0f,  86.6f}, nl3::MS_LFO1_RATE,    RC::AllRed,             ES::LfoRate,    "Rate",       "Clock",   nl3::P_LFO1_SYNC,    true},
        {{140.5f, 86.6f}, nl3::MS_LFO1_AMT,     RC::ZeroOffGreen,       ES::ZeroToTen,  "Amount",     "Invert",  nl3::P_LFO1_INV,     true},
        {{50.0f, 122.8f}, nl3::MS_LFO2_RATE,    RC::AllRed,             ES::LfoRate,    "Rate",       "Clock",   nl3::P_LFO2_SYNC,    true},
        {{140.5f,122.8f}, nl3::MS_LFO2_AMT,     RC::ZeroOffGreen,       ES::ZeroToTen,  "Amount",     "Invert",  nl3::P_LFO2_INV,     true},
        {{50.0f, 159.0f}, nl3::MS_MENV_ATK,     RC::AllRed,             ES::EnvTime,    "Attack",     "",        nl3::P_MENV_EXP_ATK, true},
        {{82.7f, 159.0f}, nl3::MS_MENV_DEC_REL, RC::AllRed,             ES::EnvTime,    "Decay",      "Release", nl3::P_MENV_MODE,    true},
        {{140.5f,159.0f}, nl3::MS_MENV_AMT,     RC::ZeroOffGreen,       ES::ZeroToTen,  "Amount",     "Invert",  nl3::P_MENV_INV,     true},

        // Column 2: OSC 1, OSC 2, Osc Mod, Osc Mix (compact 0.86x rings on Osc Mod/Mix for crisp margins!)
        {{173.2f,122.5f}, nl3::MS_OSC1_SHAPE,   RC::ZeroOffGreen,       ES::None,       "Shape1",     "",        -1,                  false, 1.0f},
        {{206.0f,103.6f}, nl3::MS_OSC2_COARSE,  RC::BipolarCenterGreen, ES::None,       "Coarse",     "",        -1,                  false, 1.0f},
        {{206.0f,130.0f}, nl3::MS_OSC2_FINE,    RC::BipolarCenterGreen, ES::None,       "Fine",       "NoiseSel",-1,                  false, 1.0f},
        {{238.5f,122.5f}, nl3::MS_OSC2_SHAPE,   RC::ZeroOffGreen,       ES::None,       "Shape2",     "",        -1,                  false, 1.0f},
        {{173.2f,162.4f}, nl3::MS_OSCMOD,       RC::ZeroOffGreen,       ES::ZeroToTen,  "Modulation", "",        -1,                  false, 0.86f},
        {{237.6f,160.8f}, nl3::MS_OSCMIX,       RC::AllRed,             ES::None,       "Osc Mix",    "Noise3",  nl3::P_OSCMIX_NOISE, true,  0.86f},

        // Column 3: AMP ENV, OUTPUT, FILTER ENV, FILTER
        {{272.3f, 86.6f}, nl3::MS_AENV_ATK,     RC::AllRed,             ES::EnvTime,    "Attack",     "",        nl3::P_AENV_EXP_ATK, true},
        {{304.6f, 86.6f}, nl3::MS_AENV_DEC,     RC::AllRed,             ES::EnvTime,    "Decay",      "",        -1,                  false},
        {{337.2f, 86.6f}, nl3::MS_AENV_SUS,     RC::AllRed,             ES::ZeroToTen,  "Sustain",    "",        -1,                  false},
        {{369.8f, 86.6f}, nl3::MS_AENV_REL,     RC::AllRed,             ES::EnvTime,    "Release",    "",        -1,                  false},
        {{413.3f, 86.6f}, nl3::MS_OUTPUT_LVL,   RC::AllRed,             ES::ZeroToTen,  "Level",      "",        -1,                  false},

        {{272.3f,123.0f}, nl3::MS_FENV_ATK,     RC::AllRed,             ES::EnvTime,    "Attack",     "",        nl3::P_FENV_EXP_ATK, true},
        {{304.6f,123.0f}, nl3::MS_FENV_DEC,     RC::AllRed,             ES::EnvTime,    "Decay",      "",        -1,                  false},
        {{337.2f,123.0f}, nl3::MS_FENV_SUS,     RC::AllRed,             ES::ZeroToTen,  "Sustain",    "",        -1,                  false},
        {{369.8f,123.0f}, nl3::MS_FENV_REL,     RC::AllRed,             ES::EnvTime,    "Release",    "",        -1,                  false},
        {{413.3f,123.0f}, nl3::MS_FENV_AMT,     RC::ZeroOffGreen,       ES::ZeroToTen,  "EnvAmt",     "",        nl3::P_FENV_INV,     true},

        {{272.0f,160.8f}, nl3::MS_FILT_FREQ1,   RC::AllRed,             ES::FilterFreq, "Frequency1", "",        -1,                  false},
        {{340.5f,160.8f}, nl3::MS_FILT_RES,     RC::AllRed,             ES::ZeroToTen,  "Resonance",  "",        -1,                  false},
        {{389.0f,160.8f}, nl3::MS_FILT_FREQ2,   RC::AllRed,             ES::FilterFreq, "Freq2/Dist", "",        -1,                  false},
    };

    // 6 Top-Row White-Pointer Performance Knobs
    topKnobs_ = {
        {{21.5f,   27.5f}, nl3::P_MASTER_VOL,        "LEVEL",  true,  -1},
        {{84.8f,   29.0f}, nl3::P_ARP_RATE,          "Rate",   false, nl3::P_ARP_SYNC},
        {{123.2f,  29.0f}, nl3::P_GLIDE_RATE,        "Rate",   false, -1},
        {{161.5f,  29.0f}, nl3::P_NL3_UNISON_DETUNE, "Detune", false, -1},
        {{178.25f, 29.0f}, nl3::P_NL2_STACK,         "Stack",  false, -1},
        {{195.0f,  29.0f}, nl3::P_NL2_SPREAD,        "Spread", false, -1},
    };

    // Sculpted Hardware Buttons across Top Bar & FRONT Sound Panel
    buttons_ = {
        // Top-Center Slate Display & Program Controls (always visible on FRONT & EDIT)
        {{215.6f, 21.5f}, BS::RedH,      ACT_WRITE,       -1, "WRITE", "Save current program (.oamnl3 + native 261B .syx)"},
        {{215.6f, 36.0f}, BS::CharcoalH, ACT_IMPORT,      -1, "IMPORT","Import .syx / .mid / .zip banks or open Programs folder"},
        {{215.6f, 50.5f}, BS::CharcoalH, ACT_INIT,        -1, "INIT",  "Initialize Sound Init (Shift+click: FM Init)"},
        {{232.0f, 55.0f}, BS::CompactH,  ACT_BANK_PREV,   -1, "BNK-",  "Previous Program Bank"},
        {{248.0f, 55.0f}, BS::CompactH,  ACT_BANK_NEXT,   -1, "BNK+",  "Next Program Bank"},
        {{264.0f, 55.0f}, BS::CompactH,  ACT_PROG_PREV,   -1, "PREV",  "Previous Program"},
        {{280.0f, 55.0f}, BS::CompactH,  ACT_PROG_NEXT,   -1, "NEXT",  "Next Program"},
        {{296.5f, 55.0f}, BS::CompactH,  ACT_COMPARE,     -1, "COMP",  "Compare edited sound with stored original"},
        {{342.5f, 19.5f}, BS::CompactH,  ACT_CLOCK_MENU,  -1, "CLK",   "Master Clock source, BPM, and Key Sync menu"},
        {{342.5f, 31.5f}, BS::CompactH,  ACT_SOUND_EDIT,  -1, "SND",   "Open Voice / Arp / Chord Memory EDIT view"},
        {{342.5f, 43.5f}, BS::CompactH,  ACT_SYNTH_MENU,  -1, "SYN",   "Global Synth settings (Bend, Tune, Quality, Polyphony)"},
        {{342.5f, 55.5f}, BS::CompactH,  ACT_PANIC,       -1, "PNC",   "Panic: All Notes Off"},

        // Top-Right Native Page Switchers (FRONT / EDIT)
        {{380.0f, 53.0f}, BS::CharcoalH, ACT_PAGE_FRONT,  -1, "FRONT", "Main hardware front panel"},
        {{412.0f, 53.0f}, BS::CharcoalH, ACT_PAGE_EDIT,   -1, "EDIT",  "3-view deep editor (all 220 params, 4x26 Morph, Arp Mask, Chord/Stack)"},

        // Top-Left Performance Band
        {{13.2f,  52.5f}, BS::CharcoalV, ACT_ACTIVE_DEVICE, nl3::P_ACT_PSTICK, "", "Cycle Active Device (P.Stick / S.Pedal; Shift+click: Wheel)"},
        {{42.6f,  54.0f}, BS::CompactH,  ACT_OCT_DOWN,      nl3::P_OCTAVE_SHIFT, "-", "Octave Shift Down"},
        {{50.8f,  54.0f}, BS::CompactH,  ACT_OCT_UP,        nl3::P_OCTAVE_SHIFT, "+", "Octave Shift Up (Shift+hold: Note Trig C4 audition)"},
        {{65.6f,  55.5f}, BS::CharcoalH, ACT_VIB_SRC,       nl3::P_VIB_SOURCE,   "", "Global Vibrato Source (Off / Wheel / A.Touch; Shift: Edit)"},
        {{84.8f,  55.5f}, BS::CharcoalH, ACT_ARP_RUN,       nl3::P_ARP_RUN,      "", "Arpeggiator Run (Shift: Arp Edit)"},
        {{104.0f, 36.0f}, BS::CharcoalH, ACT_CHORD_MEM,     nl3::P_CHORD_MEM,    "", "Chord Memory On/Off (Hold: Learn Chord; Shift+click: Stack Learn)"},
        {{104.0f, 55.5f}, BS::CharcoalH, ACT_KB_HOLD,       nl3::P_KB_HOLD,      "", "Keyboard / Arp Hold latch (Shift+click: Panic)"},
        {{123.2f, 55.5f}, BS::CharcoalH, ACT_GLIDE_MODE,    nl3::P_GLIDE_MODE,   "", "Glide Mode (Off / On / Auto)"},
        {{142.4f, 36.0f}, BS::CharcoalH, ACT_MONO_MODE,     nl3::P_MONO_MODE,    "", "Poly / Mono Voice Mode (Shift+click: cycle Last / Lo / Hi)"},
        {{142.4f,  55.5f}, BS::CharcoalH, ACT_LEGATO_MODE,   nl3::P_LEGATO_MODE,  "", "Mono / Polyphonic Legato Mode"},
        {{161.5f,  55.5f}, BS::CharcoalH, ACT_NL3_UNISON,    nl3::P_NL3_UNISON,   "", "NL3 UNISON: classic 5-virtual-voice stereo ensemble (zero polyphony loss)"},
        {{178.25f, 55.5f}, BS::CharcoalH, ACT_NL2_UNISON,    nl3::P_NL2_UNISON,   "", "UNISON STACK (NL2): enable true 1-24 voice stacked stereo unison (zero polyphony loss)"},
        {{195.0f,  55.5f}, BS::CharcoalH, ACT_UNISON_ANALOG, -1,                  "", "Analog Unison Model: click to cycle Analog 60% / Analog Full / Classic (right-click for Model, Body & Vintage menu)"},

        // Bottom-Left Utility Column (FRONT only)
        {{22.8f,  81.6f}, BS::CompactH,   ACT_MORPH_VEL,  -1, "", "Latch Velocity Morph Assign (Shift+click: Clear group)"},
        {{22.8f,  94.8f}, BS::CompactH,   ACT_MORPH_KBD,  -1, "", "Latch Keyboard Morph Assign (Shift+click: Clear group)"},
        {{22.8f, 108.0f}, BS::CompactH,   ACT_MORPH_AT,   -1, "", "Latch Aftertouch / Ctrl Pedal Morph Assign (Shift+click: Clear)"},
        {{22.8f, 121.2f}, BS::CompactH,   ACT_MORPH_WHL,  -1, "", "Latch Mod Wheel Morph Assign (Shift+click: Clear group)"},
        {{18.8f, 136.0f}, BS::CharcoalH,  ACT_MONITOR,    -1, "", "Monitor / Copy / Mute mode (Shift+click: Paste value)"},
        {{18.5f, 162.0f}, BS::LightGreyV, ACT_SHIFT,      -1, "", "Shift (click to latch alt functions, or hold Shift key)"},

        // Bottom Sound Engine Selector Buttons (FRONT only)
        {{82.2f,  95.4f}, BS::CompactH,   ACT_LFO1_WAVE,    nl3::P_LFO1_WAVE,    "", "LFO 1 Waveform (Shift: Free / Env / KB Sync)"},
        {{110.5f, 95.4f}, BS::CompactH,   ACT_LFO1_DEST,    nl3::P_LFO1_DEST,    "", "LFO 1 Destination (Shift: Mono; Monitor: Mute)"},
        {{82.2f, 131.6f}, BS::CompactH,   ACT_LFO2_WAVE,    nl3::P_LFO2_WAVE,    "", "LFO 2 Waveform (Shift: Free / Env / KB Sync)"},
        {{110.5f,131.6f}, BS::CompactH,   ACT_LFO2_DEST,    nl3::P_LFO2_DEST,    "", "LFO 2 Destination (Shift: Mono; Monitor: Mute)"},
        {{110.5f,167.4f}, BS::CompactH,   ACT_MENV_DEST,    nl3::P_MENV_DEST,    "", "Mod Env Destination (Shift: Repeat; Monitor: Mute)"},
        {{173.2f, 94.4f}, BS::CompactH,   ACT_OSC1_WAVE,    nl3::P_OSC1_WAVE,    "", "Osc 1 Waveform (Shift: Sync / Dual Sine FM; Monitor: Mute)"},
        {{195.2f, 83.8f}, BS::CompactH,   ACT_OSC2_PARTIAL, nl3::P_OSC2_PARTIAL, "", "Osc 2 Partial No. mode (Shift: KBT Off fixed Hz)"},
        {{240.0f, 94.4f}, BS::CompactH,   ACT_OSC2_WAVE,    nl3::P_OSC2_WAVE,    "", "Osc 2 Waveform (Shift: Sync / Dual Sine FM; Monitor: Mute)"},
        {{196.2f,162.2f}, BS::CompactH,   ACT_OSCMOD_TYPE,  nl3::P_OSCMOD_TYPE,  "", "Osc Mod Mode: DM/DIST/FILT/FM/DFM/RM (Monitor: Mute)"},
        {{391.5f,123.0f}, BS::CharcoalV,  ACT_FENV_VEL,     nl3::P_FENV_VEL,     "", "Filter Env Velocity sensitivity On/Off"},
        {{297.2f,167.2f}, BS::CompactH,   ACT_FILT_SLOPE,   nl3::P_FILT1_SLOPE,  "", "Single Filter Slope: 6 dB (BP=Peak EQ) / 12 dB / 24 dB"},
        {{314.5f,167.2f}, BS::CompactH,   ACT_FILT1_TYPE,   nl3::P_FILT1_TYPE,   "", "Single Filter Type (activates Single Mode; Monitor: Mute Filter)"},
        {{364.2f,158.0f}, BS::CharcoalV,  ACT_FILT1_KBT,    nl3::P_FILT1_KBT,    "", "Filter 1 KB Track (Shift: Osc2 Bypass / Noise3 Only)"},
        {{418.0f,167.2f}, BS::CompactH,   ACT_FILT2_TYPE,   nl3::P_FILT2_TYPE,   "", "Multi Filter Type (activates Multi Mode; Shift: Filt2 Env)"},
    };
}

void OpenAmNl3Editor::resized()
{
    const int topH = topChromeHeight();
    const int botH = bottomChromeHeight();
    const float scale = static_cast<float>(getWidth()) / static_cast<float>(nl3ui::PANEL_W);
    if (!inCtor_ && !frozenSnapshot_) {
        proc_.windowScale.store(scale, std::memory_order_relaxed);
        proc_.windowScaleSet.store(true, std::memory_order_relaxed);
        winsize::remember("OpenAM-NL3", static_cast<double>(scale));
        proc_.markSessionStateDirty();
    }

    if (suiteToolbar_ != nullptr) {
        suiteToolbar_->setBounds(0, 0, getWidth(), topH);
        suiteToolbar_->setZoomPercent(static_cast<int>(std::round(scale * 100.0f)));
    }
    hoverInfoBar_.setBounds(0, getHeight() - botH, getWidth(), botH);
    hoverInfoBar_.setVisible(hoverBarEnabled_);

    // Position 3-view EDIT panel over the exact bottom sound-engine zone, scaled with editor
    const int ex = static_cast<int>(std::round(24.0f * scale));
    const int ey = topH + static_cast<int>(std::round(282.0f * scale));
    editViews_.setBounds(0, 0, 1792, 474);
    editViews_.setTransform(juce::AffineTransform::scale(scale).translated(static_cast<float>(ex), static_cast<float>(ey)));

    const auto overlayBounds = juce::Rectangle<int>(0, topH, getWidth(), std::max(100, getHeight() - topH - botH)).reduced(18, 12);
    if (patchBrowser_ != nullptr)
        patchBrowser_->setBounds(overlayBounds);
    if (settingsDialog_ != nullptr)
        settingsDialog_->setBounds(overlayBounds);
}

void OpenAmNl3Editor::ensureStaticCache(float physScale)
{
    const float clamped = std::clamp(physScale, 0.5f, 4.0f);
    if (bgCache_.isValid() && std::abs(clamped - bgCacheScale_) < 0.01f)
        return;
    bgCacheScale_ = clamped;
    const int w = std::max(1, static_cast<int>(std::ceil(nl3ui::PANEL_W * clamped)));
    const int h = std::max(1, static_cast<int>(std::ceil(nl3ui::PANEL_H * clamped)));
    bgCache_ = juce::Image(juce::Image::RGB, w, h, false);
    juce::Graphics ig(bgCache_);
    ig.addTransform(juce::AffineTransform::scale(clamped));
    paintStaticFrontLayer(ig);
}

void OpenAmNl3Editor::paintStaticFrontLayer(juce::Graphics &g)
{
    using namespace nl3ui;

    drawChassisBase(g);
    drawTopJackStrip(g);
    drawWordmark(g);

    // Top-Left Performance Band headers & dividers
    drawLabel(g, "MASTER LEVEL", {22.5f, 15.2f}, 2.45f, col::inkWhite, Face::michroma, juce::Justification::centred, 34.0f);
    drawLabel(g, "MIDI In", {42.0f, 20.5f}, 1.9f, col::inkWhite, Face::archivoCond);

    // ACTIVE DEVICE dark inset box
    const auto actBox = rectMm(7.8f, 40.5f, 30.0f, 21.5f);
    g.setColour(col::slateDark);
    g.fillRoundedRectangle(actBox, px(1.8f));
    g.setColour(col::amber.withAlpha(0.8f));
    g.drawRoundedRectangle(actBox, px(1.8f), px(0.55f));
    drawLabel(g, "ACTIVE DEVICE", {22.8f, 43.2f}, 1.75f, col::amber, Face::michroma, juce::Justification::centred, 28.0f);
    drawLabel(g, "P.Stick", {28.0f, 47.6f}, 1.85f, col::inkWhite, Face::archivoCond, juce::Justification::centredLeft, 15.0f);
    drawLabel(g, "S.Pedal", {28.0f, 52.6f}, 1.85f, col::inkWhite, Face::archivoCond, juce::Justification::centredLeft, 15.0f);
    drawLabel(g, "Wheel",   {28.0f, 57.6f}, 1.85f, col::inkShiftSlate, Face::archivoCond, juce::Justification::centredLeft, 15.0f);

    // Octave Shift labels
    drawLabel(g, "Octave Shift", {46.7f, 40.0f}, 1.9f, col::inkWhite, Face::archivoCond, juce::Justification::centred, 18.0f);
    drawLabel(g, "Note Trig", {50.8f, 59.8f}, 1.65f, col::inkShiftGrey, Face::archivoCond, juce::Justification::centred, 14.0f);

    // 5 Performance Columns + Expanded 52.0 mm UNISON module
    struct PerfCol { float x; float w; const char *title; };
    static constexpr PerfCol PERF_COLS[6] = {
        {56.5f,  18.2f, "VIBRATO"},
        {75.7f,  18.2f, "ARPEGGIO"},
        {94.9f,  18.2f, "KEYBOARD"},
        {114.1f, 18.2f, "GLIDE"},
        {133.3f, 18.2f, "VOICE MODE"},
        {152.5f, 51.5f, "UNISON"},
    };
    for (int i = 0; i < 6; ++i) {
        const auto &pc = PERF_COLS[i];
        // Vertical dark slate separator on left edge
        g.setColour(col::slateDark);
        g.fillRect(rectMm(pc.x - 1.0f, 11.4f, 0.9f, 52.4f));
        drawAmberSubBar(g, {pc.x + 0.4f, 12.2f, pc.w - 0.8f, 4.8f}, pc.title);
    }

    // Performance column silkscreen labels
    drawLabel(g, "Wheel",    {64.6f, 41.5f}, 1.9f, col::inkWhite, Face::archivoCond, juce::Justification::centredLeft, 12.0f);
    drawLabel(g, "A.Touch",  {64.6f, 47.0f}, 1.9f, col::inkWhite, Face::archivoCond, juce::Justification::centredLeft, 12.0f);
    drawLabel(g, "Edit",     {65.6f, 61.0f}, 1.85f, col::inkShiftGrey, Face::archivoCond);

    drawLabel(g, "Rate",     {84.8f, 20.6f}, 1.95f, col::inkWhite, Face::archivoBold);
    drawLabel(g, "Clock",    {87.0f, 41.5f}, 1.9f, col::inkShiftGrey, Face::archivoCond, juce::Justification::centredLeft, 12.0f);
    drawLabel(g, "Run",      {87.0f, 47.0f}, 1.9f, col::inkWhite, Face::archivoCond, juce::Justification::centredLeft, 12.0f);

    drawLabel(g, "ChordMem", {104.0f, 29.5f}, 1.85f, col::inkWhite, Face::archivoCond, juce::Justification::centred, 18.0f);
    drawLabel(g, "Stack",    {104.0f, 40.3f}, 1.85f, col::inkShiftGrey, Face::archivoCond);
    drawLabel(g, "KB Hold",  {104.0f, 49.6f}, 1.85f, col::inkWhite, Face::archivoCond);
    drawLabel(g, "Panic",    {104.0f, 61.0f}, 1.85f, col::inkShiftGrey, Face::archivoCond);

    drawLabel(g, "Rate",     {123.2f, 20.6f}, 1.95f, col::inkWhite, Face::archivoBold);
    drawLabel(g, "On",       {125.5f, 41.5f}, 1.9f, col::inkWhite, Face::archivoCond, juce::Justification::centredLeft, 10.0f);
    drawLabel(g, "Auto",     {125.5f, 47.0f}, 1.9f, col::inkWhite, Face::archivoCond, juce::Justification::centredLeft, 10.0f);

    drawLabel(g, "Mono",     {142.4f, 29.5f}, 1.9f, col::inkWhite, Face::archivoCond);
    drawLabel(g, "Lo",       {138.8f, 41.2f}, 1.85f, col::inkShiftGrey, Face::archivoCond);
    drawLabel(g, "Hi",       {146.0f, 41.2f}, 1.85f, col::inkShiftGrey, Face::archivoCond);
    drawLabel(g, "Legato",   {143.2f, 49.4f}, 1.9f, col::inkWhite, Face::archivoCond);

    // Expanded UNISON Module labels & symmetric routing brackets
    drawLabel(g, "Detune",   {161.5f,  20.6f}, 1.95f, col::inkWhite, Face::archivoBold);
    drawLabel(g, "Stack",    {178.25f, 20.6f}, 1.95f, col::inkWhite, Face::archivoBold);
    drawLabel(g, "Spread",   {195.0f,  20.6f}, 1.95f, col::inkWhite, Face::archivoBold);
    g.setColour(col::inkWhite.withAlpha(0.32f));
    g.drawLine(px(161.5f), px(39.8f), px(178.25f), px(39.8f), 1.0f);
    g.setColour(col::inkWhite.withAlpha(0.72f));
    g.drawLine(px(161.5f), px(36.2f), px(161.5f), px(41.8f), 1.15f);
    g.drawLine(px(178.25f), px(36.2f), px(178.25f), px(41.8f), 1.15f);
    g.drawLine(px(195.0f), px(36.2f), px(195.0f), px(41.8f), 1.15f);
    g.drawLine(px(178.25f), px(39.8f), px(195.0f), px(39.8f), 1.15f);

    drawLabel(g, "NL3 UNI",  {161.5f,  48.2f}, 1.85f, col::inkWhite, Face::archivoCond, juce::Justification::centred, 16.0f);
    drawLabel(g, "Ensemble", {161.5f,  61.0f}, 1.65f, col::inkShiftGrey, Face::archivoCond, juce::Justification::centred, 16.0f);
    drawLabel(g, "STACK",    {178.25f, 48.2f}, 1.85f, col::inkWhite, Face::archivoCond, juce::Justification::centred, 16.0f);
    drawLabel(g, "1-24",     {178.25f, 61.0f}, 1.65f, col::inkShiftGrey, Face::archivoCond, juce::Justification::centred, 16.0f);
    drawLabel(g, "ANALOG",   {195.0f,  48.2f}, 1.85f, col::inkWhite, Face::archivoCond, juce::Justification::centred, 16.0f);
    drawLabel(g, "Model",    {195.0f,  61.0f}, 1.65f, col::inkShiftGrey, Face::archivoCond, juce::Justification::centred, 16.0f);

    // Top-Center Slate labels
    drawLabel(g, "PROGRAM / DATA", {317.8f, 27.5f}, 1.85f, col::amber, Face::archivoCond, juce::Justification::centred, 26.0f);
    drawLabel(g, "FM Init", {215.6f, 56.5f}, 1.75f, col::inkShiftSlate, Face::archivoCond);

    // === BOTTOM SOUND ENGINE FRAMES (FRONT Page) ===
    // Left MORPH ASSIGN column
    drawLabel(g, "MORPH",  {18.8f, 70.0f}, 2.15f, col::amber, Face::michroma);
    drawLabel(g, "ASSIGN", {18.8f, 73.2f}, 1.9f,  col::amber, Face::michroma);
    const auto morphBox = rectMm(7.5f, 75.5f, 22.8f, 54.0f);
    g.setColour(col::moduleGrey);
    g.fillRoundedRectangle(morphBox, px(2.0f));
    g.setColour(col::amber);
    g.drawRoundedRectangle(morphBox, px(2.0f), px(0.55f));
    drawLabel(g, "Velocity", {18.8f, 77.6f}, 1.72f, col::inkWhite, Face::archivoCond);
    drawLabel(g, "Clear",    {18.8f, 85.4f}, 1.48f, col::inkShiftGrey, Face::archivoCond);
    drawLabel(g, "Keyboard", {18.8f, 90.8f}, 1.72f, col::inkWhite, Face::archivoCond);
    drawLabel(g, "Clear",    {18.8f, 98.6f}, 1.48f, col::inkShiftGrey, Face::archivoCond);
    drawLabel(g, "A.Touch",  {18.8f, 104.0f}, 1.72f, col::inkWhite, Face::archivoCond);
    drawLabel(g, "Clear",    {18.8f, 111.8f}, 1.48f, col::inkShiftGrey, Face::archivoCond);
    drawLabel(g, "Wheel",    {18.8f, 117.2f}, 1.72f, col::inkWhite, Face::archivoCond);
    drawLabel(g, "Clear",    {18.8f, 125.0f}, 1.48f, col::inkShiftGrey, Face::archivoCond);

    drawLabel(g, "Monitor/Mute", {18.8f, 131.6f}, 1.65f, col::inkWhite, Face::archivoCond, juce::Justification::centred, 24.0f);
    drawLabel(g, "Paste",        {18.8f, 141.0f}, 1.65f, col::inkShiftSlate, Face::archivoCond);
    drawLabel(g, "SHIFT",        {18.5f, 152.5f}, 2.25f, col::inkWhite, Face::michroma);

    // Column 1: LFO 1, LFO 2, MOD ENV
    drawModuleFrame(g, {33.2f,  68.2f, 123.2f, 36.2f}, "LFO 1", 21.0f);
    drawModuleFrame(g, {33.2f, 105.0f, 123.2f, 35.6f}, "LFO 2", 21.0f);
    drawModuleFrame(g, {33.2f, 141.2f, 123.2f, 35.4f}, "MOD ENV", 28.0f);

    // LFO 1 & 2 icons and Dest labels (shifted +1.6 mm down so 1/2 LEDs sit completely clear above SHAPE!)
    for (int l = 0; l < 2; ++l) {
        const float wy = (l == 0) ? 84.8f : 121.0f;
        drawLfoWaveIcons(g, {82.2f, wy});
        drawLabel(g, "Env", {79.6f, wy + 15.2f}, 1.68f, col::inkShiftGrey, Face::archivoCond);
        drawLabel(g, "KBS", {85.1f, wy + 15.2f}, 1.68f, col::inkShiftGrey, Face::archivoCond);

        drawLabel(g, "1", {102.2f, wy - 12.2f}, 1.6f, col::inkWhite, Face::archivoCond);
        drawLabel(g, "2", {106.8f, wy - 12.2f}, 1.6f, col::inkWhite, Face::archivoCond);
        drawLabel(g, "OSC",    {106.2f, wy + 3.0f}, 1.55f, col::inkWhite, Face::archivoCond, juce::Justification::centredRight, 11.0f);
        drawLabel(g, "FILTER", {106.2f, wy},        1.55f, col::inkWhite, Face::archivoCond, juce::Justification::centredRight, 11.0f);
        drawLabel(g, "SHAPE",  {106.2f, wy - 3.0f}, 1.55f, col::inkWhite, Face::archivoCond, juce::Justification::centredRight, 11.0f);
        drawLabel(g, "OSCMOD", {114.8f, wy - 3.0f}, 1.55f, col::inkWhite, Face::archivoCond, juce::Justification::centredLeft, 12.0f);
        drawLabel(g, l == 0 ? "OSCMIX" : "RES", {114.8f, wy}, 1.55f, col::inkWhite, Face::archivoCond, juce::Justification::centredLeft, 12.0f);
        drawLabel(g, l == 0 ? "AMP" : "PAN",    {114.8f, wy + 3.0f}, 1.55f, col::inkWhite, Face::archivoCond, juce::Justification::centredLeft, 12.0f);
        drawLabel(g, "Mono", {111.5f, wy + 15.2f}, 1.55f, col::inkShiftGrey, Face::archivoCond);
    }

    // MOD ENV Dest labels
    {
        const float wy = 156.8f;
        drawLabel(g, "1", {102.2f, wy - 12.2f}, 1.6f, col::inkWhite, Face::archivoCond);
        drawLabel(g, "2", {106.8f, wy - 12.2f}, 1.6f, col::inkWhite, Face::archivoCond);
        drawLabel(g, "OSC",    {106.2f, wy + 3.0f}, 1.55f, col::inkWhite, Face::archivoCond, juce::Justification::centredRight, 11.0f);
        drawLabel(g, "FILTER", {106.2f, wy},        1.55f, col::inkWhite, Face::archivoCond, juce::Justification::centredRight, 11.0f);
        drawLabel(g, "SHAPE",  {106.2f, wy - 3.0f}, 1.55f, col::inkWhite, Face::archivoCond, juce::Justification::centredRight, 11.0f);
        drawLabel(g, "OSCMOD", {114.8f, wy - 3.0f}, 1.55f, col::inkWhite, Face::archivoCond, juce::Justification::centredLeft, 12.0f);
        drawLabel(g, "OSCMIX", {114.8f, wy},        1.55f, col::inkWhite, Face::archivoCond, juce::Justification::centredLeft, 12.0f);
        drawLabel(g, "LFO1",   {114.8f, wy + 3.0f}, 1.55f, col::inkWhite, Face::archivoCond, juce::Justification::centredLeft, 12.0f);
        drawLabel(g, "Repeat", {111.5f, wy + 15.2f}, 1.55f, col::inkShiftGrey, Face::archivoCond);
        drawExpAttackIcon(g, {51.5f, 172.0f}, col::inkShiftGrey);
    }

    // Column 2: OSC 1 / OSC 2 / Osc Mod / Osc Mix (zero collar/bar overlap!)
    drawModuleFrame(g, {158.0f, 68.2f, 95.1f, 108.4f}, "OSC 1", 21.0f);
    g.setColour(col::amber);
    g.fillRect(rectMm(188.0f, 68.2f, 0.75f, 78.8f));
    drawAmberSubBar(g, {188.5f, 68.6f, 22.0f, 4.4f}, "OSC 2");
    drawAmberSubBar(g, {159.0f, 146.1f, 62.0f, 3.2f}, "Osc Mod");
    drawAmberSubBar(g, {222.2f, 146.1f, 30.0f, 3.2f}, "Osc Mix");
    g.setColour(col::amber);
    g.fillRect(rectMm(221.4f, 146.1f, 0.75f, 30.3f));

    drawOscWaveIcons(g, {173.2f, 83.2f});
    drawOscWaveIcons(g, {240.0f, 83.2f});
    drawLabel(g, "Sync", {168.5f, 100.0f}, 1.65f, col::inkShiftGrey, Face::archivoCond);
    drawDarkPill(g, {179.0f, 100.0f}, 8.0f, 3.4f, "FM");
    drawDarkPill(g, {173.2f, 138.8f}, 13.0f, 3.4f, "FM Amt");

    drawLabel(g, "Sync", {235.2f, 100.0f}, 1.65f, col::inkShiftGrey, Face::archivoCond);
    drawDarkPill(g, {245.5f, 100.0f}, 8.0f, 3.4f, "FM");
    drawDarkPill(g, {238.5f, 138.8f}, 13.0f, 3.4f, "FM Amt");

    drawLabel(g, "Partial", {195.2f, 78.6f}, 1.65f, col::inkWhite, Face::archivoCond);
    drawLabel(g, "KBT Off", {195.2f, 89.2f}, 1.55f, col::inkShiftGrey, Face::archivoCond);
    drawLabel(g, "Pitch",   {214.7f, 75.2f}, 1.8f,  col::inkWhite, Face::archivoBold);
    drawDarkPill(g, {207.8f, 90.4f}, 10.6f, 3.0f, "Carrier");
    drawDarkPill(g, {220.8f, 90.4f}, 14.0f, 3.0f, "Modulator");
    drawNoiseFilterIcons(g, {206.0f, 130.0f});

    // Osc Mod 2x3 Mode labels
    {
        const float my = 162.2f;
        drawLabel(g, "DM",   {206.8f, my + 3.0f}, 1.6f, col::inkWhite, Face::archivoCond, juce::Justification::centredRight, 9.0f);
        drawLabel(g, "DIST", {206.8f, my},        1.6f, col::inkWhite, Face::archivoCond, juce::Justification::centredRight, 9.0f);
        drawLabel(g, "FILT", {206.8f, my - 3.0f}, 1.6f, col::inkWhite, Face::archivoCond, juce::Justification::centredRight, 9.0f);
        drawLabel(g, "FM",   {215.6f, my - 3.0f}, 1.6f, col::inkWhite, Face::archivoCond, juce::Justification::centredLeft, 9.0f);
        drawLabel(g, "DFM",  {215.6f, my},        1.6f, col::inkWhite, Face::archivoCond, juce::Justification::centredLeft, 9.0f);
        drawLabel(g, "RM",   {215.6f, my + 3.0f}, 1.6f, col::inkWhite, Face::archivoCond, juce::Justification::centredLeft, 9.0f);
    }
    drawLabel(g, "Osc1", {226.8f, 169.9f}, 1.68f, col::inkWhite, Face::archivoCond);
    drawLabel(g, "Osc2", {248.0f, 169.9f}, 1.68f, col::inkWhite, Face::archivoCond);

    // Column 3: AMP ENV, OUTPUT, FILTER
    drawModuleFrame(g, {255.1f,  68.2f, 131.5f, 35.6f}, "AMP ENV", 27.0f);
    drawModuleFrame(g, {390.5f,  68.2f,  42.5f, 35.6f}, "OUTPUT", 25.0f);
    drawModuleFrame(g, {255.1f, 105.0f, 177.9f, 71.6f}, "FILTER", 24.0f);

    drawAdsrIcon(g, {321.0f, 71.0f}, false);
    drawExpAttackIcon(g, {273.5f, 100.0f}, col::inkShiftGrey);
    drawAdsrIcon(g, {321.0f, 107.8f}, false);
    drawExpAttackIcon(g, {273.5f, 136.4f}, col::inkShiftGrey);
    drawAdsrIcon(g, {414.5f, 136.4f}, true);
    drawLabel(g, "Velocity", {391.5f, 113.0f}, 1.7f, col::inkWhite, Face::archivoCond);

    // Filter Row 2 sub-headers & labels
    drawFilterCutoffIcon(g, {260.0f, 147.2f});
    drawFilterResIcon(g,    {328.5f, 147.2f});
    drawAmberSubBar(g, {289.5f, 142.0f, 35.5f, 4.0f}, "Single Filter");
    drawAmberSubBar(g, {376.5f, 142.0f, 54.0f, 4.0f}, "Multi Filter");
    drawLabel(g, "24dB", {297.6f, 151.0f}, 1.5f, col::inkWhite, Face::archivoCond);
    drawLabel(g, "12dB", {297.6f, 155.2f}, 1.5f, col::inkWhite, Face::archivoCond);
    drawLabel(g, "6dB",  {297.6f, 159.4f}, 1.5f, col::inkWhite, Face::archivoCond);

    // Single Filter 2x3 labels
    {
        const float fy = 155.2f;
        drawLabel(g, "LP",      {310.2f, fy + 3.0f}, 1.5f, col::inkWhite, Face::archivoCond, juce::Justification::centredRight, 8.0f);
        drawLabel(g, "HP",      {310.2f, fy},        1.5f, col::inkWhite, Face::archivoCond, juce::Justification::centredRight, 8.0f);
        drawLabel(g, "BP",      {310.2f, fy - 3.0f}, 1.5f, col::inkWhite, Face::archivoCond, juce::Justification::centredRight, 8.0f);
        drawLabel(g, "BR",      {318.8f, fy - 3.0f}, 1.62f, col::inkWhite, Face::archivoCond, juce::Justification::centredLeft, 10.0f);
        drawLabel(g, "CLASSIC", {318.8f, fy},        1.58f, col::inkWhite, Face::archivoCond, juce::Justification::centredLeft, 13.0f);
        drawLabel(g, "DIST LP", {318.8f, fy + 3.0f}, 1.58f, col::inkWhite, Face::archivoCond, juce::Justification::centredLeft, 13.0f);
    }

    drawLabel(g, "KBT",     {364.2f, 148.5f}, 1.8f, col::inkWhite, Face::archivoBold);
    drawLabel(g, "Osc2Byp", {364.2f, 169.8f}, 1.5f, col::inkShiftGrey, Face::archivoCond);
    drawLabel(g, "Noise3",  {364.2f, 172.8f}, 1.5f, col::inkShiftGrey, Face::archivoCond);

    drawMultiFilterIcons(g, {418.0f, 155.2f});
    drawLabel(g, "Filt.Env", {418.0f, 173.4f}, 1.6f, col::inkShiftGrey, Face::archivoCond);

    // Draw all 26 encoder radial scales, primary/shift labels, and static collar bases onto static cache
    for (const auto &enc : encoders_) {
        drawEncoderScaleMarks(g, enc.centerMm, enc.scale, enc.radiusScale);
        const float lblY = enc.centerMm.y + (10.5f * enc.radiusScale);
        const float shiftY = enc.centerMm.y + (enc.radiusScale < 0.95f ? 12.2f : 13.3f);
        drawLabel(g, enc.label, {enc.centerMm.x, lblY}, 1.85f, col::inkWhite, Face::archivoBold);
        if (enc.shiftLabel[0] != '\0') {
            drawLabel(g, enc.shiftLabel, {enc.centerMm.x + (enc.hasShiftLed ? 2.2f : 0.0f), shiftY},
                      1.68f, col::inkShiftGrey, Face::archivoCond);
        }
        drawEncoderBaseStatic(g, enc.centerMm, enc.radiusScale);
    }

    // Bake all 47 unpressed, unhovered, unhighlighted sculpted buttons onto static cache
    for (const auto &b : buttons_)
        drawSculptedButton(g, b.centerMm, b.style, false, false, false, b.capLabel);
}

void OpenAmNl3Editor::paint(juce::Graphics &g)
{
    const int topH = topChromeHeight();
    const int botH = bottomChromeHeight();
    const juce::Rectangle<int> panelArea(0, topH, getWidth(), std::max(1, getHeight() - topH - botH));
    const float panelScale = static_cast<float>(panelArea.getWidth()) / static_cast<float>(nl3ui::PANEL_W);
    const float physScale = static_cast<float>(g.getInternalContext().getPhysicalPixelScaleFactor());
    ensureStaticCache(panelScale * physScale);

    // Clip to hardware panel area so top/bottom suite chrome never overlaps or distorts the panel
    juce::Graphics::ScopedSaveState ss(g);
    g.reduceClipRegion(panelArea);
    const auto clipEditor = g.getClipBounds();
    if (clipEditor.isEmpty())
        return;

    g.addTransform(juce::AffineTransform::translation(0.0f, static_cast<float>(topH)));
    const float invScale = 1.0f / std::max(0.01f, panelScale);
    const juce::Rectangle<float> clipPanelPx(
        static_cast<float>(clipEditor.getX()) * invScale,
        static_cast<float>(clipEditor.getY() - topH) * invScale,
        static_cast<float>(clipEditor.getWidth()) * invScale,
        static_cast<float>(clipEditor.getHeight()) * invScale);
    const juce::Rectangle<float> clipMm(
        clipPanelPx.getX() / nl3ui::MM, clipPanelPx.getY() / nl3ui::MM,
        clipPanelPx.getWidth() / nl3ui::MM, clipPanelPx.getHeight() / nl3ui::MM);

    // Blit only the dirty intersection of bgCache_ (avoids full-frame copy on partial repaints)
    const juce::Rectangle<float> fullLogical(0.0f, 0.0f, static_cast<float>(nl3ui::PANEL_W), static_cast<float>(nl3ui::PANEL_H));
    const auto dirtyLogical = clipPanelPx.expanded(2.0f).getIntersection(fullLogical);
    if (!dirtyLogical.isEmpty()) {
        const float sx = static_cast<float>(bgCache_.getWidth()) / static_cast<float>(nl3ui::PANEL_W);
        const float sy = static_cast<float>(bgCache_.getHeight()) / static_cast<float>(nl3ui::PANEL_H);
        const int srcX = std::clamp(static_cast<int>(std::floor(dirtyLogical.getX() * sx)), 0, bgCache_.getWidth() - 1);
        const int srcY = std::clamp(static_cast<int>(std::floor(dirtyLogical.getY() * sy)), 0, bgCache_.getHeight() - 1);
        const int srcR = std::clamp(static_cast<int>(std::ceil(dirtyLogical.getRight() * sx)), srcX + 1, bgCache_.getWidth());
        const int srcB = std::clamp(static_cast<int>(std::ceil(dirtyLogical.getBottom() * sy)), srcY + 1, bgCache_.getHeight());
        juce::Graphics::ScopedSaveState qs(g);
        g.setColour(juce::Colours::white);
        g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
        const auto subBg = bgCache_.getClippedImage({srcX, srcY, srcR - srcX, srcB - srcY});
        const juce::Rectangle<float> dstRect(
            static_cast<float>(srcX) / sx * panelScale,
            static_cast<float>(srcY) / sy * panelScale,
            static_cast<float>(srcR - srcX) / sx * panelScale,
            static_cast<float>(srcB - srcY) / sy * panelScale);
        g.drawImage(subBg, dstRect);
    }

    // Switch into logical 1840x990 coordinate space for all dynamic hardware renderers
    g.addTransform(juce::AffineTransform::scale(panelScale));

    if (clipMm.getY() < 68.0f)
        paintDynamicTopBar(g, clipMm);
    if (uiPage_ == 0 && clipMm.getBottom() > 64.0f && clipPanelPx.getY() < 775.0f)
        paintDynamicFrontBody(g, clipMm);
    if (keyboardVisible_ && clipPanelPx.getBottom() > 765.0f)
        paintDynamicPerformanceDeck(g, clipPanelPx);
}

void OpenAmNl3Editor::repaintPanelMm(juce::Rectangle<float> mmRect)
{
    repaintPanelPx({mmRect.getX() * nl3ui::MM, mmRect.getY() * nl3ui::MM,
                    mmRect.getWidth() * nl3ui::MM, mmRect.getHeight() * nl3ui::MM});
}

void OpenAmNl3Editor::repaintPanelPx(juce::Rectangle<float> pxRect)
{
    const float scale = static_cast<float>(getWidth()) / static_cast<float>(nl3ui::PANEL_W);
    const int topH = topChromeHeight();
    const juce::Rectangle<float> edRect(pxRect.getX() * scale, static_cast<float>(topH) + pxRect.getY() * scale,
                                        pxRect.getWidth() * scale, pxRect.getHeight() * scale);
    repaint(edRect.getSmallestIntegerContainer().expanded(2));
}

void OpenAmNl3Editor::paintDynamicTopBar(juce::Graphics &g, juce::Rectangle<float> clipMm)
{
    using namespace nl3ui;
    const auto tel = proc_.getTelemetry();
    const auto visiblePt = [&](juce::Point<float> p, float padMm) {
        return clipMm.intersects(juce::Rectangle<float>(p.x - padMm, p.y - padMm, padMm * 2.0f, padMm * 2.0f));
    };

    // 1. 6 Top-Row White-Pointer Performance Knobs
    const bool stackOn = (proc_.getEffectiveParamValue(nl3::P_NL2_UNISON) != 0);
    for (size_t i = 0; i < topKnobs_.size(); ++i) {
        const auto &k = topKnobs_[i];
        if (!visiblePt(k.centerMm, 10.0f))
            continue;
        const int pid = resolveTopKnobParam(static_cast<int>(i));
        const auto info = nl3::getParamInfo(pid);
        const int val = proc_.getEffectiveParamValue(pid);
        const float norm = static_cast<float>(val - info.minVal) / static_cast<float>(std::max(1, info.maxVal - info.minVal));
        const bool locked = proc_.isParamLocked(pid);
        const bool dimmed = (!stackOn && (i == 4 || i == 5));
        drawTopPointerKnob(g, k.centerMm, norm, k.masterWedge, static_cast<int>(i) == hoveredTopKnob_, locked, dimmed);
    }

    auto drawLedIfVis = [&](juce::Point<float> p, bool isGreen, float lvl) {
        if (visiblePt(p, 4.5f))
            drawCircularLed(g, p, isGreen, lvl);
    };

    // 2. Top-Left Status LEDs
    const float midiLed = frozenSnapshot_ ? demoMidiIn_ : (tel.activeLogicalNotes > 0 ? 1.0f : 0.0f);
    drawLedIfVis({42.0f, 26.5f}, false, midiLed);

    // ACTIVE DEVICE 3 green LEDs
    drawLedIfVis({22.0f, 47.6f}, true, proc_.getEffectiveParamValue(nl3::P_ACT_PSTICK) ? 1.0f : 0.0f);
    drawLedIfVis({22.0f, 52.6f}, true, proc_.getEffectiveParamValue(nl3::P_ACT_SPEDAL) ? 1.0f : 0.0f);
    drawLedIfVis({22.0f, 57.6f}, true, proc_.getEffectiveParamValue(nl3::P_ACT_WHEEL) ? 1.0f : 0.0f);

    // Octave Shift 5 green LEDs (-2..+2)
    const int oct = proc_.getEffectiveParamValue(nl3::P_OCTAVE_SHIFT);
    for (int i = 0; i < 5; ++i)
        drawLedIfVis({40.3f + static_cast<float>(i) * 3.2f, 45.8f}, true, (oct == i) ? 1.0f : 0.0f);

    // Performance Column LEDs
    const int vibSrc = proc_.getEffectiveParamValue(nl3::P_VIB_SOURCE);
    drawLedIfVis({60.2f, 41.5f}, false, vibSrc == 1 ? 1.0f : 0.0f);
    drawLedIfVis({60.2f, 47.0f}, false, vibSrc == 2 ? 1.0f : 0.0f);

    drawLedIfVis({81.4f, 41.5f}, false, proc_.getEffectiveParamValue(nl3::P_ARP_SYNC) ? 1.0f : 0.0f);
    drawLedIfVis({81.4f, 47.0f}, false, proc_.getEffectiveParamValue(nl3::P_ARP_RUN) ? 1.0f : 0.0f);

    const bool chordOn = proc_.getEffectiveParamValue(nl3::P_CHORD_MEM) != 0 || tel.chordLearning || tel.stackLearning;
    drawLedIfVis({104.0f, 24.5f}, false, chordOn ? 1.0f : 0.0f);
    drawLedIfVis({104.0f, 45.4f}, false, proc_.getEffectiveParamValue(nl3::P_KB_HOLD) ? 1.0f : 0.0f);

    const int glide = proc_.getEffectiveParamValue(nl3::P_GLIDE_MODE);
    drawLedIfVis({119.8f, 41.5f}, false, glide == 1 ? 1.0f : 0.0f);
    drawLedIfVis({119.8f, 47.0f}, false, glide == 2 ? 1.0f : 0.0f);

    const bool mono = proc_.getEffectiveParamValue(nl3::P_MONO_MODE) != 0;
    const int prio = proc_.getEffectiveParamValue(nl3::P_MONO_ALLOC);
    drawLedIfVis({142.4f, 24.5f}, false, mono ? 1.0f : 0.0f);
    drawLedIfVis({138.8f, 44.6f}, false, (mono && prio == 1) ? 1.0f : 0.0f);
    drawLedIfVis({146.0f, 44.6f}, false, (mono && prio == 2) ? 1.0f : 0.0f);
    drawLedIfVis({136.0f, 49.4f}, false, proc_.getEffectiveParamValue(nl3::P_LEGATO_MODE) ? 1.0f : 0.0f);

    // Unison Green LEDs (NL3 UNI, STACK 1-24, ANALOG Model)
    drawLedIfVis({161.5f,  43.8f}, true, proc_.getEffectiveParamValue(nl3::P_NL3_UNISON) ? 1.0f : 0.0f);
    drawLedIfVis({178.25f, 43.8f}, true, proc_.getEffectiveParamValue(nl3::P_NL2_UNISON) ? 1.0f : 0.0f);
    drawLedIfVis({195.0f,  43.8f}, true, proc_.getExtendedSettings().rt.unisonModel != 0 ? 1.0f : 0.0f);

    // Compare LED + Page Switcher Green LEDs (positioned cleanly directly above FRONT / EDIT caps)
    drawLedIfVis({296.5f, 49.6f}, false, proc_.isComparing() ? 1.0f : 0.0f);
    drawLedIfVis({380.0f, 45.2f}, true, uiPage_ == 0 ? 1.0f : 0.0f);
    drawLedIfVis({412.0f, 45.2f}, true, uiPage_ == 1 ? 1.0f : 0.0f);

    // 3. 2x16 Backlit Green LCD & Large Dimpled Rotary Dial
    if (clipMm.intersects(LCD_BEZEL_MM.expanded(12.0f))) {
        juce::String l1, l2;
        computeLcdLines(l1, l2);
        drawGreenLcd(g, LCD_BEZEL_MM, l1, l2, hoveredLcd_);
    }
    if (visiblePt(ROTARY_DIAL_MM, 13.0f))
        drawRotaryDial(g, ROTARY_DIAL_MM, dialAngleRad_, hoveredDial_);

    // 4. All Top-Bar Buttons (y < 65 mm)
    for (size_t i = 0; i < buttons_.size(); ++i) {
        const auto &b = buttons_[i];
        if (b.centerMm.y >= 65.0f)
            continue;
        if (!clipMm.intersects(buttonBoundsMm(b.centerMm, b.style).expanded(2.0f)))
            continue;
        const bool down = (static_cast<int>(i) == pressedBtn_);
        const bool hov = (static_cast<int>(i) == hoveredBtn_);
        const bool activeHi = (b.actionId == ACT_PAGE_FRONT && uiPage_ == 0)
                           || (b.actionId == ACT_PAGE_EDIT && uiPage_ == 1)
                           || (b.actionId == ACT_COMPARE && proc_.isComparing());
        if (!down && !hov && !activeHi)
            continue;
        drawSculptedButton(g, b.centerMm, b.style, down, hov, activeHi, b.capLabel);
    }
}

void OpenAmNl3Editor::paintDynamicFrontBody(juce::Graphics &g, juce::Rectangle<float> clipMm)
{
    using namespace nl3ui;
    const auto tel = proc_.getTelemetry();
    const uint8_t mutes = proc_.getSectionMuteMask();
    const auto visiblePt = [&](juce::Point<float> p, float padMm) {
        return clipMm.intersects(juce::Rectangle<float>(p.x - padMm, p.y - padMm, padMm * 2.0f, padMm * 2.0f));
    };

    // 1. All 26 15-LED Ring Encoders (only evaluate morph snapshot if at least one encoder intersects clip)
    bool anyEncVisible = false;
    for (const auto &enc : encoders_) {
        if (visiblePt(enc.centerMm, 15.0f * enc.radiusScale)) {
            anyEncVisible = true;
            break;
        }
    }
    if (anyEncVisible) {
        const nl3::Program snap = proc_.getCurrentProgramSnapshot();
        nl3::MorphSources liveSrc;
        liveSrc.wheel = tel.morphWheel;
        liveSrc.atouch = tel.morphAtouch;
        liveSrc.velocity = monitorMode_ ? tel.morphVelocity : 0.0;
        liveSrc.keyboard = monitorMode_ ? tel.morphKeyboard : 0.0;
        nl3::ResolvedMorphValues morphed;
        morphed.evaluate(snap, liveSrc);

        for (size_t i = 0; i < encoders_.size(); ++i) {
            const auto &enc = encoders_[i];
            if (!visiblePt(enc.centerMm, 15.0f * enc.radiusScale))
                continue;
            const int basePid = resolveBaseEncoderParam(static_cast<int>(i));
            const int activePid = resolveEncoderParam(static_cast<int>(i));
            const auto bm = nl3::getParamInfo(basePid);
            const double span = static_cast<double>(std::max(1, bm.maxVal - bm.minVal));
            const int rawBase = proc_.getEffectiveParamValue(basePid);
            const int scaledBase = std::clamp(
                static_cast<int>(std::lround(static_cast<double>(rawBase - bm.minVal) * 127.0 / span)), 0, 127);
            const double rawLive = morphed.slotVal[static_cast<size_t>(enc.morphSlot)];
            const int scaledLive = std::clamp(
                static_cast<int>(std::lround((rawLive - static_cast<double>(bm.minVal)) * 127.0 / span)), 0, 127);

            RingState st;
            st.baseVal = scaledBase;
            st.liveVal = scaledLive;
            st.morphAssign = (morphAssignGrp_ >= 0);
            if (morphAssignGrp_ >= 0) {
                const int rawDelta = proc_.getEffectiveParamValue(nl3::morphParamId(morphAssignGrp_, enc.morphSlot));
                st.morphDelta = static_cast<int>(std::lround(static_cast<double>(rawDelta) * 127.0 / span));
            }
            st.hovered = (static_cast<int>(i) == hoveredEnc_);
            st.locked = proc_.isParamLocked(activePid);
            st.capAngleRad = (i < encCapAngles_.size()) ? encCapAngles_[i] : 0.0f;
            drawLedRingEncoder(g, enc.centerMm, enc.colorClass, st, enc.radiusScale, true);

            if (enc.hasShiftLed && enc.shiftBoolParam >= 0) {
                const bool lit = proc_.getEffectiveParamValue(enc.shiftBoolParam) != 0;
                const float ledY = enc.centerMm.y + (enc.radiusScale < 0.95f ? 12.2f : 13.3f);
                drawCircularLed(g, {enc.centerMm.x - 5.2f, ledY}, false, lit ? 1.0f : 0.0f);
            }
        }
    }

    auto drawLedIfVis = [&](juce::Point<float> p, bool isGreen, float lvl) {
        if (visiblePt(p, 4.5f))
            drawCircularLed(g, p, isGreen, lvl);
    };
    auto drawWinIfVis = [&](juce::Point<float> p, int idx, bool dimMuted = false) {
        if (visiblePt(p, 7.5f))
            draw2x3ArrowWindow(g, p, idx, dimMuted);
    };

    // 2. MORPH ASSIGN 4 Green LEDs (lit if any slot in group != 0 or actively assigning!)
    static constexpr int MORPH_BTNS[4] = {nl3::MORPH_VELOCITY, nl3::MORPH_KEYBOARD, nl3::MORPH_ATOUCH, nl3::MORPH_WHEEL};
    static constexpr float MORPH_Y[4] = {81.6f, 94.8f, 108.0f, 121.2f};
    if (clipMm.getX() < 20.0f) {
        for (int m = 0; m < 4; ++m) {
            if (!visiblePt({12.0f, MORPH_Y[m]}, 4.5f))
                continue;
            const int grp = MORPH_BTNS[m];
            bool hasAny = (morphAssignGrp_ == grp);
            for (int s = 0; s < nl3::N_MORPH_SLOTS && !hasAny; ++s) {
                if (proc_.getEffectiveParamValue(nl3::morphParamId(grp, s)) != 0)
                    hasAny = true;
            }
            drawCircularLed(g, {12.0f, MORPH_Y[m]}, true, hasAny ? 1.0f : 0.0f);
        }
    }

    // 3. Live Green LFO 1 / LFO 2 / Mod Env Activity LEDs (dim when amount == 0 & unmodulated or muted!)
    const int l1AmtNow = proc_.getEffectiveParamValue(nl3::P_LFO1_AMT);
    const int l2AmtNow = proc_.getEffectiveParamValue(nl3::P_LFO2_AMT);
    const bool menvToLfo1 = (proc_.getEffectiveParamValue(nl3::P_MENV_DEST) == 11
                             && proc_.getEffectiveParamValue(nl3::P_MENV_AMT) > 0
                             && (mutes & nl3::MUTE_MENV) == 0);
    const bool l1Active = ((mutes & nl3::MUTE_LFO1) == 0) && (l1AmtNow > 0 || menvToLfo1);
    const bool l2Active = ((mutes & nl3::MUTE_LFO2) == 0) && (l2AmtNow > 0);
    const float l1Pulse = frozenSnapshot_ ? demoLfo1_ : (l1Active ? (0.5f + 0.5f * std::sin(liveLfoPhase1_)) : 0.0f);
    const float l2Pulse = frozenSnapshot_ ? demoLfo2_ : (l2Active ? (0.5f + 0.5f * std::sin(liveLfoPhase2_)) : 0.0f);
    const float mePulse = frozenSnapshot_ ? demoModEnv_
                                          : (((mutes & nl3::MUTE_MENV) == 0 && tel.activeLogicalNotes > 0) ? 0.85f : 0.0f);
    drawLedIfVis({63.2f,  74.4f}, true, l1Pulse);
    drawLedIfVis({63.2f, 110.6f}, true, l2Pulse);
    drawLedIfVis({66.3f, 146.8f}, true, mePulse);

    // 4. All 2x3 Green Triangular Selector Windows & Destination 1/2 LEDs (zero overlap with SHAPE!)
    // LFO 1
    drawWinIfVis({82.2f, 84.8f}, proc_.getEffectiveParamValue(nl3::P_LFO1_WAVE));
    const int l1kbs = proc_.getEffectiveParamValue(nl3::P_LFO1_ENV_KBS);
    drawLedIfVis({75.5f, 100.0f}, false, l1kbs == 1 ? 1.0f : 0.0f);
    drawLedIfVis({89.0f, 100.0f}, false, l1kbs == 2 ? 1.0f : 0.0f);

    const int l1d = proc_.getEffectiveParamValue(nl3::P_LFO1_DEST);
    const int l1Win = (l1d < 9) ? (l1d / 3) : (l1d - 6);
    drawWinIfVis({110.5f, 84.8f}, l1Win, (mutes & nl3::MUTE_LFO1) != 0);
    drawLedIfVis({102.2f, 75.4f}, true, (l1d < 9 && (l1d % 3 == 0 || l1d % 3 == 2)) ? 1.0f : 0.0f);
    drawLedIfVis({106.8f, 75.4f}, true, (l1d < 9 && (l1d % 3 == 1 || l1d % 3 == 2)) ? 1.0f : 0.0f);
    drawLedIfVis({104.2f, 100.0f}, false, proc_.getEffectiveParamValue(nl3::P_LFO1_MONO) ? 1.0f : 0.0f);

    // LFO 2
    drawWinIfVis({82.2f, 121.0f}, proc_.getEffectiveParamValue(nl3::P_LFO2_WAVE));
    const int l2kbs = proc_.getEffectiveParamValue(nl3::P_LFO2_ENV_KBS);
    drawLedIfVis({75.5f, 136.2f}, false, l2kbs == 1 ? 1.0f : 0.0f);
    drawLedIfVis({89.0f, 136.2f}, false, l2kbs == 2 ? 1.0f : 0.0f);

    const int l2d = proc_.getEffectiveParamValue(nl3::P_LFO2_DEST);
    const int l2Win = (l2d < 9) ? (l2d / 3) : (l2d - 6);
    drawWinIfVis({110.5f, 121.0f}, l2Win, (mutes & nl3::MUTE_LFO2) != 0);
    drawLedIfVis({102.2f, 111.6f}, true, (l2d < 9 && (l2d % 3 == 0 || l2d % 3 == 2)) ? 1.0f : 0.0f);
    drawLedIfVis({106.8f, 111.6f}, true, (l2d < 9 && (l2d % 3 == 1 || l2d % 3 == 2)) ? 1.0f : 0.0f);
    drawLedIfVis({104.2f, 136.2f}, false, proc_.getEffectiveParamValue(nl3::P_LFO2_MONO) ? 1.0f : 0.0f);

    // MOD ENV
    const int md = proc_.getEffectiveParamValue(nl3::P_MENV_DEST);
    const int mWin = (md < 9) ? (md / 3) : (md - 6);
    drawWinIfVis({110.5f, 156.8f}, mWin, (mutes & nl3::MUTE_MENV) != 0);
    drawLedIfVis({102.2f, 147.4f}, true, (md < 9 && (md % 3 == 0 || md % 3 == 2)) ? 1.0f : 0.0f);
    drawLedIfVis({106.8f, 147.4f}, true, (md < 9 && (md % 3 == 1 || md % 3 == 2)) ? 1.0f : 0.0f);
    drawLedIfVis({103.8f, 172.0f}, false, proc_.getEffectiveParamValue(nl3::P_MENV_REPEAT) ? 1.0f : 0.0f);

    // OSC 1 & OSC 2
    drawWinIfVis({173.2f, 83.2f}, proc_.getEffectiveParamValue(nl3::P_OSC1_WAVE), (mutes & nl3::MUTE_OSC1) != 0);
    drawLedIfVis({162.8f, 100.0f}, false, proc_.getEffectiveParamValue(nl3::P_OSC1_SYNC) ? 1.0f : 0.0f);

    drawLedIfVis({195.2f, 75.2f}, true,  proc_.getEffectiveParamValue(nl3::P_OSC2_PARTIAL) ? 1.0f : 0.0f);
    drawLedIfVis({195.2f, 93.2f}, false, proc_.getEffectiveParamValue(nl3::P_OSC2_KBT_OFF) ? 1.0f : 0.0f);
    drawWinIfVis({240.0f, 83.2f}, proc_.getEffectiveParamValue(nl3::P_OSC2_WAVE), (mutes & nl3::MUTE_OSC2) != 0);
    drawLedIfVis({229.6f, 100.0f}, false, proc_.getEffectiveParamValue(nl3::P_OSC2_SYNC) ? 1.0f : 0.0f);

    // 3-Digit Ruby-Red 7-Segment Pitch LED
    if (clipMm.intersects(PITCH_7SEG_MM.expanded(8.0f))) {
        juce::String pitchStr;
        formatPitch7Seg(pitchStr);
        drawPitch7Seg(g, PITCH_7SEG_MM, pitchStr);
    }

    // Osc Mod 2x3 Window
    drawWinIfVis({211.2f, 162.2f}, proc_.getEffectiveParamValue(nl3::P_OSCMOD_TYPE), (mutes & nl3::MUTE_OSCMOD) != 0);

    // Filter Section LEDs & 2x3 Windows
    drawLedIfVis({391.5f, 116.8f}, true, proc_.getEffectiveParamValue(nl3::P_FENV_VEL) ? 1.0f : 0.0f);

    const bool multiMode = proc_.getEffectiveParamValue(nl3::P_FILT_MODE) != 0;
    const int slope = proc_.getEffectiveParamValue(nl3::P_FILT1_SLOPE);
    const bool filtMuted = (mutes & nl3::MUTE_FILTER) != 0;
    drawLedIfVis({291.2f, 151.0f}, false, (!multiMode && slope == 2) ? 1.0f : 0.0f);
    drawLedIfVis({291.2f, 155.2f}, false, (!multiMode && slope == 1) ? 1.0f : 0.0f);
    drawLedIfVis({291.2f, 159.4f}, false, (!multiMode && slope == 0) ? 1.0f : 0.0f);
    drawWinIfVis({314.5f, 155.2f}, multiMode ? -1 : proc_.getEffectiveParamValue(nl3::P_FILT1_TYPE), filtMuted);

    drawLedIfVis({364.2f, 152.0f}, true,  proc_.getEffectiveParamValue(nl3::P_FILT1_KBT) ? 1.0f : 0.0f);
    drawLedIfVis({364.2f, 165.4f}, false, proc_.getEffectiveParamValue(nl3::P_FILT_BYPASS) ? 1.0f : 0.0f);

    drawWinIfVis({418.0f, 155.2f}, multiMode ? proc_.getEffectiveParamValue(nl3::P_FILT2_TYPE) : -1, filtMuted);
    drawLedIfVis({409.2f, 173.4f}, false, proc_.getEffectiveParamValue(nl3::P_FILT2_ENV) ? 1.0f : 0.0f);

    // 5. All Bottom FRONT Buttons (y >= 65 mm)
    for (size_t i = 0; i < buttons_.size(); ++i) {
        const auto &b = buttons_[i];
        if (b.centerMm.y < 65.0f)
            continue;
        if (!clipMm.intersects(buttonBoundsMm(b.centerMm, b.style).expanded(2.0f)))
            continue;
        const bool down = (static_cast<int>(i) == pressedBtn_);
        const bool hov = (static_cast<int>(i) == hoveredBtn_);
        const bool activeHi = (b.actionId == ACT_SHIFT && shiftLatched_)
                           || (b.actionId == ACT_MONITOR && monitorMode_)
                           || (b.actionId == ACT_MORPH_VEL && morphAssignGrp_ == nl3::MORPH_VELOCITY)
                           || (b.actionId == ACT_MORPH_KBD && morphAssignGrp_ == nl3::MORPH_KEYBOARD)
                           || (b.actionId == ACT_MORPH_AT  && morphAssignGrp_ == nl3::MORPH_ATOUCH)
                           || (b.actionId == ACT_MORPH_WHL && morphAssignGrp_ == nl3::MORPH_WHEEL);
        if (!down && !hov && !activeHi)
            continue;
        drawSculptedButton(g, b.centerMm, b.style, down, hov, activeHi, b.capLabel);
    }
}

void OpenAmNl3Editor::paintDynamicPerformanceDeck(juce::Graphics &g, juce::Rectangle<float> clipPanelPx)
{
    const auto tel = proc_.getTelemetry();
    const float pitchVal = frozenSnapshot_ ? demoPitch_ : tel.pitchStick;
    const float modVal = frozenSnapshot_ ? demoMod_ : tel.modWheel;
    const uint64_t heldLo = frozenSnapshot_ ? demoNotesLo_ : tel.heldNotesLo;
    const uint64_t heldHi = frozenSnapshot_ ? demoNotesHi_ : tel.heldNotesHi;

    const auto pitchSlot = pitchStickSlotPx();
    if (clipPanelPx.intersects(pitchSlot.expanded(12.0f))) {
        nl3ui::drawWoodenPitchStick(g, pitchSlot, pitchVal,
                                    hoveredPitch_ || dragKind_ == DragKind::PitchStick);
    }
    const auto modSlot = modWheelSlotPx();
    if (clipPanelPx.intersects(modSlot.expanded(12.0f))) {
        nl3ui::drawStoneModWheel(g, modSlot, modVal,
                                 hoveredMod_ || dragKind_ == DragKind::ModWheel);
    }
    const juce::Rectangle<float> kbRect{nl3ui::KEYBED_X, nl3ui::KEYBED_Y, nl3ui::KEYBED_W, nl3ui::KEYBED_H};
    if (clipPanelPx.intersects(kbRect.expanded(6.0f)))
        nl3ui::drawPlayableKeybed(g, kbRect, heldLo, heldHi);
}

juce::Rectangle<float> OpenAmNl3Editor::pitchStickSlotPx() noexcept
{
    return {nl3ui::PITCH_STICK_X, nl3ui::PITCH_STICK_Y, nl3ui::PITCH_STICK_W, nl3ui::PITCH_STICK_H};
}

juce::Rectangle<float> OpenAmNl3Editor::modWheelSlotPx() noexcept
{
    return {nl3ui::MOD_WHEEL_X, nl3ui::MOD_WHEEL_Y, nl3ui::MOD_WHEEL_W, nl3ui::MOD_WHEEL_H};
}

juce::Point<float> OpenAmNl3Editor::keyCenterPx(int key0to48) noexcept
{
    const int clampedKey = std::clamp(key0to48, 0, kNumKeys - 1);
    const juce::Rectangle<float> kb{nl3ui::KEYBED_X, nl3ui::KEYBED_Y, nl3ui::KEYBED_W, nl3ui::KEYBED_H};
    const float wkW = kb.getWidth() / static_cast<float>(kNumWhiteKeys);
    int whiteIdx = 0;
    juce::Point<float> result = kb.getCentre();
    std::for_each(kAllKeyIndices.begin(), kAllKeyIndices.end(), [&](int k) {
        const bool black = kIsBlack[static_cast<size_t>(k % 12)];
        if (k == clampedKey) {
            result = black
                ? nl3ui::keybedBlackKeyRectPx(kb, k, whiteIdx).getCentre()
                : juce::Point<float>(kb.getX() + (static_cast<float>(whiteIdx) + 0.5f) * wkW,
                                     kb.getY() + kb.getHeight() * 0.80f);
        }
        if (!black)
            ++whiteIdx;
    });
    return result;
}

int OpenAmNl3Editor::hitKeybedNote(juce::Point<float> pxPt, int &outVel) noexcept
{
    const juce::Rectangle<float> kb{nl3ui::KEYBED_X, nl3ui::KEYBED_Y, nl3ui::KEYBED_W, nl3ui::KEYBED_H};
    if (!kb.contains(pxPt))
        return -1;

    const float wkW = kb.getWidth() / static_cast<float>(kNumWhiteKeys);
    int foundNote = -1;
    int whiteIdx = 0;

    // Test black keys first since they overlap the upper portion of white keys
    std::for_each(kAllKeyIndices.begin(), kAllKeyIndices.end(), [&](int k) {
        const bool black = kIsBlack[static_cast<size_t>(k % 12)];
        if (!black) {
            ++whiteIdx;
            return;
        }
        if (foundNote < 0 && nl3ui::keybedBlackKeyRectPx(kb, k, whiteIdx).contains(pxPt)) {
            foundNote = kFirstKeyMidi + k;
            const float frac = std::clamp((pxPt.y - kb.getY()) / std::max(1.0f, kb.getHeight() * 0.61f), 0.0f, 1.0f);
            outVel = std::clamp(static_cast<int>(std::lround(44.0f + frac * 83.0f)), 1, 127);
        }
    });
    if (foundNote >= 0)
        return foundNote;

    whiteIdx = 0;
    std::for_each(kAllKeyIndices.begin(), kAllKeyIndices.end(), [&](int k) {
        if (kIsBlack[static_cast<size_t>(k % 12)])
            return;
        const juce::Rectangle<float> wr(kb.getX() + static_cast<float>(whiteIdx) * wkW, kb.getY(), wkW, kb.getHeight());
        if (foundNote < 0 && wr.contains(pxPt)) {
            foundNote = kFirstKeyMidi + k;
            const float frac = std::clamp((pxPt.y - kb.getY()) / std::max(1.0f, kb.getHeight()), 0.0f, 1.0f);
            outVel = std::clamp(static_cast<int>(std::lround(44.0f + frac * 83.0f)), 1, 127);
        }
        ++whiteIdx;
    });
    return foundNote;
}

float OpenAmNl3Editor::modWheelFromY(float py) noexcept
{
    const auto slot = modWheelSlotPx();
    const float topY = slot.getY() + 16.0f;
    const float botY = slot.getBottom() - 16.0f;
    return std::clamp((botY - py) / std::max(1.0f, botY - topY), 0.0f, 1.0f);
}

float OpenAmNl3Editor::pitchStickFromX(float pxX, bool fine) noexcept
{
    const auto slot = pitchStickSlotPx();
    const float scale = fine ? 2.5f : 1.0f;
    const float linear = (pxX - slot.getCentreX()) / (slot.getWidth() * 0.36f * scale);
    return applyPitchStickCurve(linear);
}

void OpenAmNl3Editor::stopBrowserAudition()
{
    ++auditionGen_;
    if (auditionActive_) {
        auditionActive_ = false;
        proc_.triggerAuditionNote(false, 60);
    }
}

bool OpenAmNl3Editor::isBrowserOverlayVisible() const noexcept
{
    return patchBrowser_ != nullptr && patchBrowser_->isVisible();
}

bool OpenAmNl3Editor::isTextEntryActive() const noexcept
{
    if (dynamic_cast<juce::TextEditor *>(juce::Component::getCurrentlyFocusedComponent()) != nullptr)
        return true;
    return juce::ModalComponentManager::getInstance()->getNumModalComponents() > 0;
}

bool OpenAmNl3Editor::isOverlayBlockingKeys() const noexcept
{
    if (isTextEntryActive())
        return true;
    if (isBrowserOverlayVisible())
        return true;
    return settingsDialog_ != nullptr && settingsDialog_->isVisible();
}

void OpenAmNl3Editor::triggerBrowserAutoAuditionForTesting()
{
    stopBrowserAudition();
    const uint64_t gen = auditionGen_;
    proc_.triggerAuditionNote(true, 60);
    auditionActive_ = true;
    juce::Timer::callAfterDelay(280, [safe = juce::Component::SafePointer<OpenAmNl3Editor>(this), gen]() {
        if (safe == nullptr || safe->auditionGen_ != gen)
            return;
        safe->auditionActive_ = false;
        safe->proc_.triggerAuditionNote(false, 60);
    });
}

void OpenAmNl3Editor::releaseAllPerformanceInputs()
{
    stopBrowserAudition();
    if (auditionNoteHeld_) {
        auditionNoteHeld_ = false;
        proc_.triggerAuditionNote(false, 60);
    }
    if (activeMouseNote_ >= 0) {
        proc_.uiNoteOff(activeMouseNote_);
        activeMouseNote_ = -1;
    }
    if (dragKind_ == DragKind::PitchStick || std::abs(proc_.getTelemetry().pitchStick) > 1e-4f) {
        if (dragKind_ == DragKind::PitchStick)
            dragKind_ = DragKind::None;
        proc_.uiSetPitchStick(0.0f);
    }
    int qi = 0;
    std::for_each(qwertyHeld_.begin(), qwertyHeld_.end(), [&](bool &down) {
        if (down) {
            down = false;
            proc_.uiNoteOff(48 + qi);
        }
        ++qi;
    });
}

void OpenAmNl3Editor::timerCallback()
{
    if (frozenSnapshot_)
        return;

    const auto tel = proc_.getTelemetry();
    const uint64_t paramHash = proc_.computeUiParamHash();
    const bool paramsChanged = (paramHash != lastUiParamHash_);
    if (paramsChanged) {
        lastUiParamHash_ = paramHash;
        lastPatchDirty_ = proc_.isPatchDirty();
    }

    bool lcdExpired = false;
    if (lcdTempTicks_ > 0) {
        --lcdTempTicks_;
        lcdExpired = (lcdTempTicks_ == 0);
    }

    const int desiredPage = std::clamp(proc_.uiPage.load(std::memory_order_relaxed), 0, 1);
    const bool pageChanged = (desiredPage != uiPage_);
    if (pageChanged) {
        uiPage_ = desiredPage;
        editViews_.setVisible(uiPage_ == 1);
    }
    const int desiredTab = std::clamp(proc_.editSubTab.load(std::memory_order_relaxed), 0, 2);
    const bool tabChanged = (desiredTab != editViews_.activeTab());
    if (tabChanged)
        editViews_.setActiveTab(desiredTab);

    if (suiteToolbar_ != nullptr) {
        if (paramsChanged)
            suiteToolbar_->setPatchDisplay(proc_.getCurrentProgramDisplayName(), lastPatchDirty_);
        const bool canUndoNow = proc_.canUndo();
        const bool canRedoNow = proc_.canRedo();
        if (paramsChanged || canUndoNow != lastCanUndo_ || canRedoNow != lastCanRedo_) {
            lastCanUndo_ = canUndoNow;
            lastCanRedo_ = canRedoNow;
            suiteToolbar_->setUndoState(canUndoNow, canRedoNow);
        }
        const int abSlotNow = proc_.abActiveSlot();
        if (paramsChanged || abSlotNow != lastAbSlot_) {
            lastAbSlot_ = abSlotNow;
            suiteToolbar_->setAbState(abSlotNow);
        }
        suiteToolbar_->updateTelemetry(tel.peakL, tel.peakR, tel.limiterGrDb, tel.clipped, tel.activeVoices, tel.cpuLoadPct);
    }

    const bool morphChanged = std::abs(tel.morphWheel - lastMorphWheel_) > 0.002f
                           || std::abs(tel.morphAtouch - lastMorphAtouch_) > 0.002f
                           || (monitorMode_ && (std::abs(tel.morphVelocity - lastMorphVel_) > 0.002f
                                                || std::abs(tel.morphKeyboard - lastMorphKbd_) > 0.002f));
    const bool learnChanged = (tel.chordLearning != lastChordLearn_) || (tel.stackLearning != lastStackLearn_);
    const bool midiLedNow = (tel.activeLogicalNotes > 0);
    const bool midiLedChanged = (midiLedNow != lastMidiLed_);
    const bool keybedChanged = (tel.heldNotesLo != lastHeldLo_) || (tel.heldNotesHi != lastHeldHi_);
    const bool pitchChanged = std::abs(tel.pitchStick - lastPitchStick_) > 0.002f;
    const bool modChanged = std::abs(tel.modWheel - lastModWheel_) > 0.002f;
    const bool arpStepChanged = (tel.arpMaskStep != lastArpStep_) && (proc_.getEffectiveParamValue(nl3::P_ARP_RUN) != 0);
    const bool countsChanged = (tel.activeLogicalNotes != lastActiveNotes_) || (tel.activeVoices != lastActiveVoices_);

    lastMorphWheel_ = tel.morphWheel;
    lastMorphAtouch_ = tel.morphAtouch;
    lastMorphVel_ = tel.morphVelocity;
    lastMorphKbd_ = tel.morphKeyboard;
    lastChordLearn_ = tel.chordLearning;
    lastStackLearn_ = tel.stackLearning;
    lastMidiLed_ = midiLedNow;
    lastHeldLo_ = tel.heldNotesLo;
    lastHeldHi_ = tel.heldNotesHi;
    lastPitchStick_ = tel.pitchStick;
    lastModWheel_ = tel.modWheel;
    lastArpStep_ = tel.arpMaskStep;
    lastActiveNotes_ = tel.activeLogicalNotes;
    lastActiveVoices_ = tel.activeVoices;

    const uint32_t ccRevNow = proc_.midiCc.revision();
    const bool ccRevChanged = (ccRevNow != lastMidiCcRev_);
    const uint8_t muteNow = proc_.getSectionMuteMask();
    const bool compNow = proc_.isComparing();
    const int unisonNow = proc_.getExtendedSettings().rt.unisonModel;
    const bool panelMetaChanged = ccRevChanged || (muteNow != lastMuteMask_)
                               || (compNow != lastComparing_) || (unisonNow != lastUnisonModel_);
    lastMidiCcRev_ = ccRevNow;
    lastMuteMask_ = muteNow;
    lastComparing_ = compNow;
    lastUnisonModel_ = unisonNow;
    if (proc_.midiCc.isLearning() || ccRevChanged) {
        int hoverPid = -1;
        if (hoveredEnc_ >= 0) hoverPid = resolveEncoderParam(hoveredEnc_);
        if (hoverPid < 0 && hoveredTopKnob_ >= 0) hoverPid = resolveTopKnobParam(hoveredTopKnob_);
        if (hoverPid < 0 && hoveredBtn_ >= 0) hoverPid = buttons_[static_cast<size_t>(hoveredBtn_)].primaryParamId;
        updateHoverInfoForParam(hoverPid);
    }

    if (pageChanged || paramsChanged || panelMetaChanged) {
        if (uiPage_ == 1 || pageChanged || panelMetaChanged || !hasParamVals_) {
            for (int id = 0; id < nl3::N_TOTAL_PARAMS; ++id)
                lastParamVals_[static_cast<size_t>(id)] = proc_.getEffectiveParamValue(id);
            hasParamVals_ = true;
            repaint();
            if (uiPage_ == 1)
                editViews_.refreshFromProcessor();
            return;
        }

        std::array<int, 8> changedIds{};
        int changedCount = 0;
        for (int id = 0; id < nl3::N_TOTAL_PARAMS; ++id) {
            const int cur = proc_.getEffectiveParamValue(id);
            if (cur == lastParamVals_[static_cast<size_t>(id)])
                continue;
            lastParamVals_[static_cast<size_t>(id)] = cur;
            if (changedCount < static_cast<int>(changedIds.size()))
                changedIds[static_cast<size_t>(changedCount)] = id;
            ++changedCount;
        }

        bool handledPartially = false;
        if (changedCount > 0 && changedCount <= 6) {
            bool allSimpleFrontKnobs = true;
            for (int ci = 0; ci < changedCount; ++ci) {
                const int pid = changedIds[static_cast<size_t>(ci)];
                bool matched = false;
                for (int ei = 0; ei < static_cast<int>(encoders_.size()); ++ei) {
                    if (resolveEncoderParam(ei) == pid) {
                        const auto &enc = encoders_[static_cast<size_t>(ei)];
                        const float r = 14.5f * enc.radiusScale;
                        repaintPanelMm({enc.centerMm.x - r, enc.centerMm.y - r, r * 2.0f, r * 2.0f});
                        if (pid == nl3::P_OSC2_COARSE || pid == nl3::P_OSC2_FINE)
                            repaintPanelMm(PITCH_7SEG_MM.expanded(8.0f));
                        matched = true;
                        break;
                    }
                }
                if (!matched) {
                    for (int ki = 0; ki < static_cast<int>(topKnobs_.size()); ++ki) {
                        if (resolveTopKnobParam(ki) == pid) {
                            const auto &k = topKnobs_[static_cast<size_t>(ki)];
                            repaintPanelMm({k.centerMm.x - 12.0f, k.centerMm.y - 12.0f, 24.0f, 24.0f});
                            matched = true;
                            break;
                        }
                    }
                }
                if (!matched) {
                    allSimpleFrontKnobs = false;
                    break;
                }
            }
            if (allSimpleFrontKnobs) {
                repaintPanelMm(LCD_BEZEL_MM.expanded(12.0f));
                handledPartially = true;
            }
        }

        if (!handledPartially) {
            repaint();
            return;
        }
    }

    if (lcdExpired)
        repaintPanelMm(LCD_BEZEL_MM.expanded(12.0f));
    if (midiLedChanged)
        repaintPanelMm({37.0f, 21.5f, 10.0f, 10.0f});
    if (learnChanged)
        repaintPanelMm({99.0f, 19.5f, 10.0f, 10.0f});

    if (keyboardVisible_) {
        if (keybedChanged)
            repaintPanelPx({nl3ui::KEYBED_X - 4.0f, nl3ui::KEYBED_Y - 4.0f, nl3ui::KEYBED_W + 8.0f, nl3ui::KEYBED_H + 8.0f});
        if (pitchChanged)
            repaintPanelPx(pitchStickSlotPx().expanded(12.0f));
        if (modChanged)
            repaintPanelPx(modWheelSlotPx().expanded(12.0f));
    }

    if (uiPage_ == 0) {
        if (morphChanged) {
            // Live Wheel/AT morph can move LED rings in the front sound engine area
            repaintPanelMm({32.0f, 67.0f, 405.0f, 114.0f});
        } else {
            // Advance LFO 1 / LFO 2 pulse LEDs only while active (zero idle repaints when LFO depth == 0 or muted)
            const uint8_t mutes = proc_.getSectionMuteMask();
            const bool menvToLfo1 = (proc_.getEffectiveParamValue(nl3::P_MENV_DEST) == 11
                                     && proc_.getEffectiveParamValue(nl3::P_MENV_AMT) > 0
                                     && (mutes & nl3::MUTE_MENV) == 0);
            const bool l1Active = ((mutes & nl3::MUTE_LFO1) == 0)
                               && (proc_.getEffectiveParamValue(nl3::P_LFO1_AMT) > 0 || menvToLfo1);
            const bool l2Active = ((mutes & nl3::MUTE_LFO2) == 0)
                               && (proc_.getEffectiveParamValue(nl3::P_LFO2_AMT) > 0);
            int l1Step = 0;
            int l2Step = 0;
            if (l1Active) {
                const double hz1 = std::min(12.0, nl3::tables::lfoRateHz(proc_.getEffectiveParamValue(nl3::P_LFO1_RATE)));
                liveLfoPhase1_ = std::fmod(liveLfoPhase1_ + static_cast<float>(hz1 * 6.2831853 / 30.0), 6.2831853f);
                l1Step = static_cast<int>(std::lround((0.5f + 0.5f * std::sin(liveLfoPhase1_)) * 20.0f));
            }
            if (l2Active) {
                const double hz2 = std::min(12.0, nl3::tables::lfoRateHz(proc_.getEffectiveParamValue(nl3::P_LFO2_RATE)));
                liveLfoPhase2_ = std::fmod(liveLfoPhase2_ + static_cast<float>(hz2 * 6.2831853 / 30.0), 6.2831853f);
                l2Step = static_cast<int>(std::lround((0.5f + 0.5f * std::sin(liveLfoPhase2_)) * 20.0f));
            }
            if (l1Step != lastLfo1Step_) {
                lastLfo1Step_ = l1Step;
                repaintPanelMm({58.5f, 69.8f, 9.5f, 9.5f});
            }
            if (l2Step != lastLfo2Step_) {
                lastLfo2Step_ = l2Step;
                repaintPanelMm({58.5f, 106.0f, 9.5f, 9.5f});
            }
            if (midiLedNow != lastModEnvLed_) {
                lastModEnvLed_ = midiLedNow;
                repaintPanelMm({61.5f, 142.0f, 9.5f, 9.5f});
            }
        }
        return;
    }

    if (tabChanged || countsChanged || learnChanged || (editViews_.activeTab() == 2 && arpStepChanged))
        editViews_.refreshFromProcessor();
}

juce::Point<float> OpenAmNl3Editor::panelPxFromEvent(const juce::MouseEvent &e) const noexcept
{
    const float scale = static_cast<float>(getWidth()) / static_cast<float>(nl3ui::PANEL_W);
    const float topY = static_cast<float>(topChromeHeight());
    return {e.position.x / std::max(0.1f, scale), (e.position.y - topY) / std::max(0.1f, scale)};
}

juce::Point<float> OpenAmNl3Editor::panelPtToEditorPt(juce::Point<float> panelPx) const noexcept
{
    const float scale = static_cast<float>(getWidth()) / static_cast<float>(nl3ui::PANEL_W);
    return {panelPx.x * scale, static_cast<float>(topChromeHeight()) + panelPx.y * scale};
}

juce::Point<float> OpenAmNl3Editor::panelPosFromEvent(const juce::MouseEvent &e) const noexcept
{
    const auto pxPt = panelPxFromEvent(e);
    return {pxPt.x / nl3ui::MM, pxPt.y / nl3ui::MM};
}

juce::Rectangle<int> OpenAmNl3Editor::panelMmToScreenRect(juce::Rectangle<float> mmRect) const
{
    const auto tl = panelPtToEditorPt({mmRect.getX() * nl3ui::MM, mmRect.getY() * nl3ui::MM});
    const auto br = panelPtToEditorPt({mmRect.getRight() * nl3ui::MM, mmRect.getBottom() * nl3ui::MM});
    return localAreaToGlobal(juce::Rectangle<float>(tl, br).toNearestInt());
}

juce::Rectangle<int> OpenAmNl3Editor::actionButtonScreenRect(int actionId) const
{
    for (const auto &b : buttons_) {
        if (b.actionId == actionId)
            return panelMmToScreenRect(nl3ui::buttonBoundsMm(b.centerMm, b.style));
    }
    return getScreenBounds();
}

void OpenAmNl3Editor::applyTooltipsEnabled(bool enabled, bool persistSettings)
{
    tooltipsEnabled_ = enabled;
    if (tooltipsEnabled_ && tooltipWindow_ == nullptr)
        tooltipWindow_ = std::make_unique<juce::TooltipWindow>(this, 450);
    if (!tooltipsEnabled_) {
        tooltipWindow_.reset();
        setTooltip({});
    }
    editViews_.setTooltipsEnabled(tooltipsEnabled_);
    if (persistSettings) {
        auto s = proc_.getExtendedSettings();
        if (s.tooltipsEnabled != tooltipsEnabled_) {
            s.tooltipsEnabled = tooltipsEnabled_;
            proc_.applyExtendedSettings(s, false);
        }
    }
}

int OpenAmNl3Editor::resolveBaseEncoderParam(int encIdx) const noexcept
{
    if (encIdx < 0 || encIdx >= static_cast<int>(encoders_.size()))
        return -1;
    const auto &enc = encoders_[static_cast<size_t>(encIdx)];
    const int active = nl3::resolveActiveMorphTarget(
        enc.morphSlot,
        proc_.getEffectiveParamValue(nl3::P_OSC1_WAVE),
        proc_.getEffectiveParamValue(nl3::P_OSC1_SYNC),
        proc_.getEffectiveParamValue(nl3::P_OSC2_WAVE),
        proc_.getEffectiveParamValue(nl3::P_OSC2_SYNC),
        proc_.getEffectiveParamValue(nl3::P_FILT_MODE),
        proc_.getEffectiveParamValue(nl3::P_FILT1_TYPE));

    // When Clock Sync is ON for LFO 1 or LFO 2, turning Rate edits the Sync Divisor (Manual p. 43)
    if (enc.morphSlot == nl3::MS_LFO1_RATE && proc_.getEffectiveParamValue(nl3::P_LFO1_SYNC) != 0)
        return nl3::P_LFO1_SYNC_DIV;
    if (enc.morphSlot == nl3::MS_LFO2_RATE && proc_.getEffectiveParamValue(nl3::P_LFO2_SYNC) != 0)
        return nl3::P_LFO2_SYNC_DIV;
    return active;
}

int OpenAmNl3Editor::resolveEncoderParam(int encIdx) const noexcept
{
    if (encIdx < 0 || encIdx >= static_cast<int>(encoders_.size()))
        return -1;
    if (morphAssignGrp_ >= 0)
        return nl3::morphParamId(morphAssignGrp_, encoders_[static_cast<size_t>(encIdx)].morphSlot);
    return resolveBaseEncoderParam(encIdx);
}

int OpenAmNl3Editor::resolveTopKnobParam(int knobIdx) const noexcept
{
    if (knobIdx < 0 || knobIdx >= static_cast<int>(topKnobs_.size()))
        return -1;
    const int baseId = topKnobs_[static_cast<size_t>(knobIdx)].paramId;
    if (baseId == nl3::P_ARP_RATE && proc_.getEffectiveParamValue(nl3::P_ARP_SYNC) != 0)
        return nl3::P_ARP_SYNC_DIV;
    if (knobIdx == 3 && proc_.getEffectiveParamValue(nl3::P_NL2_UNISON) != 0)
        return nl3::P_NL2_UNISON_DETUNE;
    return baseId;
}

void OpenAmNl3Editor::syncStackAutoEnable(int stackVal)
{
    const bool shouldEnable = (stackVal > 1);
    const bool currentlyOn = (proc_.getEffectiveParamValue(nl3::P_NL2_UNISON) != 0);
    if (shouldEnable != currentlyOn)
        proc_.setParamFromUi(nl3::P_NL2_UNISON, shouldEnable ? 1 : 0);
}

int OpenAmNl3Editor::hitEncoder(juce::Point<float> mm) const noexcept
{
    if (uiPage_ != 0)
        return -1;
    for (size_t i = 0; i < encoders_.size(); ++i) {
        if (mm.getDistanceFrom(encoders_[i].centerMm) <= 12.2f)
            return static_cast<int>(i);
    }
    return -1;
}

int OpenAmNl3Editor::hitTopKnob(juce::Point<float> mm) const noexcept
{
    for (size_t i = 0; i < topKnobs_.size(); ++i) {
        if (mm.getDistanceFrom(topKnobs_[i].centerMm) <= 7.0f)
            return static_cast<int>(i);
    }
    return -1;
}

int OpenAmNl3Editor::hitButton(juce::Point<float> mm) const noexcept
{
    for (size_t i = 0; i < buttons_.size(); ++i) {
        if (uiPage_ != 0 && buttons_[i].centerMm.y >= 65.0f)
            continue;
        if (nl3ui::buttonBoundsMm(buttons_[i].centerMm, buttons_[i].style).expanded(1.2f).contains(mm))
            return static_cast<int>(i);
    }
    return -1;
}

bool OpenAmNl3Editor::hitLcd(juce::Point<float> mm) const noexcept { return LCD_BEZEL_MM.contains(mm); }
bool OpenAmNl3Editor::hitRotaryDial(juce::Point<float> mm) const noexcept { return mm.getDistanceFrom(ROTARY_DIAL_MM) <= 11.4f; }

void OpenAmNl3Editor::mouseMove(const juce::MouseEvent &e)
{
    const auto pxPt = panelPxFromEvent(e);
    const auto mm = juce::Point<float>{pxPt.x / nl3ui::MM, pxPt.y / nl3ui::MM};
    const int he = hitEncoder(mm);
    const int hk = hitTopKnob(mm);
    const int hb = hitButton(mm);
    const bool hl = hitLcd(mm);
    const bool hd = hitRotaryDial(mm);
    const bool hp = pitchStickSlotPx().expanded(6.0f).contains(pxPt);
    const bool hm = modWheelSlotPx().expanded(10.0f, 6.0f).contains(pxPt);
    if (he != hoveredEnc_ || hk != hoveredTopKnob_ || hb != hoveredBtn_
        || hl != hoveredLcd_ || hd != hoveredDial_ || hp != hoveredPitch_ || hm != hoveredMod_) {
        hoveredEnc_ = he;
        hoveredTopKnob_ = hk;
        hoveredBtn_ = hb;
        hoveredLcd_ = hl;
        hoveredDial_ = hd;
        hoveredPitch_ = hp;
        hoveredMod_ = hm;

        juce::String tip;
        if (tooltipsEnabled_) {
            if (he >= 0) tip = nl3ui::tooltipForParam(resolveEncoderParam(he));
            if (hk >= 0) tip = nl3ui::tooltipForParam(resolveTopKnobParam(hk));
            if (hb >= 0) tip = buttons_[static_cast<size_t>(hb)].tooltip;
            if (hl) tip = "2x16 Program LCD — click to browse all banks & categories, scroll wheel to step";
            if (hd) tip = "Program / Data Rotary Dial — drag or scroll to step programs, click to browse";
            if (hp) tip = "Wooden Pitch Stick — drag left/right to bend pitch (zero dead zone, Shift for fine vibrato)";
            if (hm) tip = "Stone Modulation Wheel — drag or scroll to sweep Morph Wheel & Vibrato (double-click resets to 0)";
        }
        setTooltip(tip);
        if (proc_.midiCc.isLearning()) {
            updateHoverInfoForParam(-1);
            repaint();
            return;
        }
        if (he >= 0)
            updateHoverInfoForParam(resolveEncoderParam(he), tip);
        else if (hk >= 0)
            updateHoverInfoForParam(resolveTopKnobParam(hk), tip);
        else if (hb >= 0 && buttons_[static_cast<size_t>(hb)].primaryParamId >= 0)
            updateHoverInfoForParam(buttons_[static_cast<size_t>(hb)].primaryParamId, tip);
        else if (tip.isNotEmpty())
            hoverInfoBar_.setInfo({}, {}, -1, false, false, tip);
        else
            hoverInfoBar_.clearInfo();
        repaint();
    }
}

void OpenAmNl3Editor::mouseExit(const juce::MouseEvent &)
{
    hoveredEnc_ = -1;
    hoveredTopKnob_ = -1;
    hoveredBtn_ = -1;
    hoveredLcd_ = false;
    hoveredDial_ = false;
    hoveredPitch_ = false;
    hoveredMod_ = false;
    updateHoverInfoForParam(-1);
    repaint();
}

void OpenAmNl3Editor::mouseDown(const juce::MouseEvent &e)
{
    const auto pxPt = panelPxFromEvent(e);
    const auto mm = juce::Point<float>{pxPt.x / nl3ui::MM, pxPt.y / nl3ui::MM};
    const int he = hitEncoder(mm);
    const int hk = hitTopKnob(mm);
    const int hb = hitButton(mm);

    // Unified Right-click OR Alt-click -> Lock Param / CC Assignment / Value (guarded against drag/toggle!)
    if (e.mods.isPopupMenu() || e.mods.isAltDown()) {
        // Open the menu at the click, on the control.
        const juce::Rectangle<int> at(e.getScreenX(), e.getScreenY(), 1, 1);
        if (he >= 0) {
            const int pid = resolveEncoderParam(he);
            if (pid >= 0) proc_.midiCc.showMenu(proc_.paramIdAt(pid), *this, at);
            return;
        }
        if (hk >= 0) {
            int pid = topKnobs_[static_cast<size_t>(hk)].paramId;
            if (hk == 3) {
                proc_.midiCc.showMenu(std::vector<juce::String>{proc_.paramIdAt(nl3::P_NL3_UNISON_DETUNE),
                                                                proc_.paramIdAt(nl3::P_NL2_UNISON_DETUNE)}, *this, at);
                return;
            }
            if (pid == nl3::P_ARP_RATE && proc_.getEffectiveParamValue(nl3::P_ARP_SYNC) != 0)
                pid = nl3::P_ARP_SYNC_DIV;
            proc_.midiCc.showMenu(proc_.paramIdAt(pid), *this, at);
            return;
        }
        if (hb >= 0 && buttons_[static_cast<size_t>(hb)].actionId == ACT_UNISON_ANALOG) {
            showUnisonModelMenu(at);
            return;
        }
        if (hb >= 0 && buttons_[static_cast<size_t>(hb)].primaryParamId >= 0) {
            proc_.midiCc.showMenu(proc_.paramIdAt(buttons_[static_cast<size_t>(hb)].primaryParamId), *this, at);
            return;
        }
        return;
    }

    const bool shiftHeld = shiftLatched_ || e.mods.isShiftDown();

    if (hitLcd(mm)) {
        showProgramBrowserMenu();
        return;
    }

    if (hitRotaryDial(mm)) {
        dragKind_ = DragKind::RotaryDial;
        dragStartY_ = e.position.y;
        dragStartVal_ = proc_.getCurrentSlotIndex();
        return;
    }

    if (hb >= 0) {
        pressedBtn_ = hb;
        const auto &b = buttons_[static_cast<size_t>(hb)];
        // Shift + Octave Up -> authentic Rack 3 Note Trig (C4 while held!)
        if (b.actionId == ACT_OCT_UP && shiftHeld) {
            auditionNoteHeld_ = true;
            proc_.triggerAuditionNote(true, 60);
            showTransientLcd("Note Trig", "C4 (MIDI 60)");
            repaint();
            return;
        }
        handleButtonClick(b, shiftHeld);
        if (b.actionId != ACT_SHIFT && shiftLatched_)
            shiftLatched_ = false;
        repaint();
        return;
    }

    if (he >= 0) {
        const auto &enc = encoders_[static_cast<size_t>(he)];
        // Panel-latched SHIFT immediately toggles dark-blue Shift function; keyboard Shift defers toggle to click
        // release so Shift+drag works seamlessly as hardware-accurate fine-tuning on every encoder!
        if (shiftLatched_ && enc.shiftBoolParam >= 0) {
            const int next = proc_.getEffectiveParamValue(enc.shiftBoolParam) != 0 ? 0 : 1;
            proc_.setParamFromUi(enc.shiftBoolParam, next);
            const auto snap = proc_.getCurrentProgramSnapshot();
            showTransientLcd(nl3::paramDisplayName(enc.shiftBoolParam),
                             nl3::formatParamValue(enc.shiftBoolParam, next, &snap));
            shiftLatched_ = false;
            repaint();
            return;
        }
        const int pid = resolveEncoderParam(he);
        if (monitorMode_) {
            // Monitor/Copy mode: inspect value and copy into knob clipboard without modifying!
            const int cur = proc_.getEffectiveParamValue(pid);
            copiedKnobVal_ = cur;
            const auto snap = proc_.getCurrentProgramSnapshot();
            showTransientLcd(nl3::paramDisplayName(pid), "Mon: " + nl3::formatParamValue(pid, cur, &snap));
            return;
        }
        dragKind_ = DragKind::Encoder;
        dragIdx_ = he;
        dragParamId_ = pid;
        dragStartY_ = pxPt.y;
        dragLastY_ = pxPt.y;
        dragFracAccum_ = 0.0f;
        dragMovedPx_ = 0.0f;
        dragPendingShiftToggle_ = e.mods.isShiftDown() && enc.shiftBoolParam >= 0;
        dragStartVal_ = proc_.getEffectiveParamValue(pid);
        if (auto *param = proc_.apvts.getParameter(proc_.paramIdAt(pid))) {
            param->beginChangeGesture();
            gestureOpen_ = true;
        }
        return;
    }

    if (hk >= 0) {
        const auto &k = topKnobs_[static_cast<size_t>(hk)];
        if (shiftLatched_ && k.shiftToggleParam >= 0) {
            const int next = proc_.getEffectiveParamValue(k.shiftToggleParam) != 0 ? 0 : 1;
            proc_.setParamFromUi(k.shiftToggleParam, next);
            showTransientLcd(nl3::paramDisplayName(k.shiftToggleParam), next ? "On" : "Off");
            shiftLatched_ = false;
            repaint();
            return;
        }
        const int pid = resolveTopKnobParam(hk);
        dragKind_ = DragKind::TopKnob;
        dragIdx_ = hk;
        dragParamId_ = pid;
        dragStartY_ = pxPt.y;
        dragLastY_ = pxPt.y;
        dragFracAccum_ = 0.0f;
        dragMovedPx_ = 0.0f;
        dragPendingShiftToggle_ = e.mods.isShiftDown() && k.shiftToggleParam >= 0;
        dragStartVal_ = proc_.getEffectiveParamValue(pid);
        if (auto *param = proc_.apvts.getParameter(proc_.paramIdAt(pid))) {
            param->beginChangeGesture();
            gestureOpen_ = true;
        }
        return;
    }

    if (!e.mods.isLeftButtonDown())
        return;

    if (pitchStickSlotPx().expanded(6.0f).contains(pxPt)) {
        grabKeyboardFocus();
        dragKind_ = DragKind::PitchStick;
        const float bend = pitchStickFromX(pxPt.x, e.mods.isShiftDown());
        proc_.uiSetPitchStick(bend);
        showPitchStickLcd(bend);
        repaint();
        return;
    }

    if (modWheelSlotPx().expanded(10.0f, 6.0f).contains(pxPt)) {
        grabKeyboardFocus();
        dragKind_ = DragKind::ModWheel;
        const float nv = modWheelFromY(pxPt.y);
        modDragStartY_ = pxPt.y;
        modDragStartVal_ = nv;
        proc_.uiSetModWheel(nv);
        showModWheelLcd(nv);
        repaint();
        return;
    }

    int vel = 100;
    const int note = hitKeybedNote(pxPt, vel);
    if (note >= 0) {
        grabKeyboardFocus();
        dragKind_ = DragKind::Keybed;
        activeMouseNote_ = note;
        proc_.uiNoteOn(note, vel);
        repaint();
    }
}

void OpenAmNl3Editor::mouseDrag(const juce::MouseEvent &e)
{
    if (dragKind_ == DragKind::None)
        return;

    if (dragKind_ == DragKind::PitchStick) {
        const auto pxPt = panelPxFromEvent(e);
        const float bend = pitchStickFromX(pxPt.x, e.mods.isShiftDown());
        proc_.uiSetPitchStick(bend);
        showPitchStickLcd(bend);
        repaint();
        return;
    }

    if (dragKind_ == DragKind::ModWheel) {
        const auto pxPt = panelPxFromEvent(e);
        const float nv = e.mods.isShiftDown()
            ? std::clamp(modDragStartVal_ + (modDragStartY_ - pxPt.y) / 360.0f, 0.0f, 1.0f)
            : modWheelFromY(pxPt.y);
        proc_.uiSetModWheel(nv);
        showModWheelLcd(nv);
        repaint();
        return;
    }

    if (dragKind_ == DragKind::Keybed) {
        const auto pxPt = panelPxFromEvent(e);
        int vel = 100;
        const int note = hitKeybedNote(pxPt, vel);
        if (note == activeMouseNote_)
            return;
        if (activeMouseNote_ >= 0)
            proc_.uiNoteOff(activeMouseNote_);
        activeMouseNote_ = note;
        if (activeMouseNote_ >= 0)
            proc_.uiNoteOn(activeMouseNote_, vel);
        repaint();
        return;
    }

    if (dragKind_ == DragKind::RotaryDial) {
        const int steps = static_cast<int>(std::lround((dragStartY_ - e.position.y) / 14.0f));
        const int bank = proc_.getCurrentBankIndex();
        const int n = std::max(1, proc_.getBankSize(bank));
        int next = (dragStartVal_ + steps) % n;
        if (next < 0) next += n;
        if (next != proc_.getCurrentSlotIndex()) {
            proc_.selectBankAndSlot(bank, next);
            dialAngleRad_ += (steps > 0 ? 0.35f : -0.35f);
            repaint();
        }
        return;
    }

    if (dragParamId_ < 0)
        return;
    const auto pxPt = panelPxFromEvent(e);
    const float incDy = dragLastY_ - pxPt.y;
    dragLastY_ = pxPt.y;
    dragMovedPx_ += std::abs(incDy);
    if (dragMovedPx_ >= 3.0f)
        dragPendingShiftToggle_ = false;

    const auto info = nl3::getParamInfo(dragParamId_);
    const float span = static_cast<float>(std::max(1, info.maxVal - info.minVal));
    const bool fine = e.mods.isShiftDown() || e.mods.isCommandDown();
    // Zoom-normalized incremental drag: 110 logical px full sweep normal (360 px fine),
    // with gentle hardware-style velocity acceleration on rapid encoder sweeps.
    const float pxPerFull = fine ? 360.0f : 110.0f;
    const float accel = (!fine && dragKind_ == DragKind::Encoder && std::abs(incDy) > 10.0f)
        ? std::min(1.85f, 1.0f + (std::abs(incDy) - 10.0f) * 0.045f)
        : 1.0f;
    dragFracAccum_ += (incDy / pxPerFull) * span * accel;
    const int stepDelta = static_cast<int>(std::trunc(dragFracAccum_));
    if (stepDelta != 0)
        dragFracAccum_ -= static_cast<float>(stepDelta);

    const int cur = proc_.getEffectiveParamValue(dragParamId_);
    const int next = std::clamp(cur + stepDelta, info.minVal, info.maxVal);

    if (dragKind_ == DragKind::Encoder && dragIdx_ >= 0 && dragIdx_ < static_cast<int>(encCapAngles_.size()))
        encCapAngles_[static_cast<size_t>(dragIdx_)] += incDy * (fine ? 0.015f : 0.042f);

    if (stepDelta != 0 && next != cur) {
        if (auto *param = proc_.apvts.getParameter(proc_.paramIdAt(dragParamId_))) {
            proc_.midiCc.clearOverride(proc_.paramIdAt(dragParamId_));
            param->setValueNotifyingHost(param->convertTo0to1(static_cast<float>(next)));
        }
    }
    // Keep top Detune knob updating both unison detunes when both NL3 & Unison Stack are active
    if (dragKind_ == DragKind::TopKnob && dragIdx_ == 3
        && dragParamId_ == nl3::P_NL2_UNISON_DETUNE
        && proc_.getEffectiveParamValue(nl3::P_NL3_UNISON) != 0) {
        proc_.setParamFromUi(nl3::P_NL3_UNISON_DETUNE, next);
    }
    // Turning the Stack knob above 1 automatically enables Unison Stack; dialing to 1 disables it
    if (dragKind_ == DragKind::TopKnob && dragParamId_ == nl3::P_NL2_STACK
        && (next != dragStartVal_ || dragMovedPx_ >= 3.0f)) {
        syncStackAutoEnable(next);
    }

    const auto snap = proc_.getCurrentProgramSnapshot();
    juce::String l1 = nl3::paramDisplayName(dragParamId_);
    juce::String l2 = nl3::formatParamValue(dragParamId_, next, &snap);
    if (dragParamId_ == nl3::P_NL2_STACK) {
        l1 = "Unison Stack";
        l2 = (next > 1) ? (juce::String(next) + " Voices (ON)") : "1 Voice (OFF)";
    }

    // Authentic hardware LFO & Multi-Filter ratio readouts on LCD (Manual p. 135)
    if (dragParamId_ == nl3::P_LFO1_RATE || dragParamId_ == nl3::P_LFO2_RATE) {
        const double r1 = nl3::tables::lfoRateHz(proc_.getEffectiveParamValue(nl3::P_LFO1_RATE));
        const double r2 = nl3::tables::lfoRateHz(proc_.getEffectiveParamValue(nl3::P_LFO2_RATE));
        const double ratio = (dragParamId_ == nl3::P_LFO1_RATE) ? (r2 / std::max(1e-6, r1)) : (r1 / std::max(1e-6, r2));
        l1 = (dragParamId_ == nl3::P_LFO1_RATE ? "LFO1 " : "LFO2 ") + juce::String::formatted("*%.2f", ratio);
    }
    if ((dragParamId_ == nl3::P_FILT_FREQ1 || dragParamId_ == nl3::P_FILT_FREQ2)
        && proc_.getEffectiveParamValue(nl3::P_FILT_MODE) != 0) {
        const double f1 = nl3::tables::filterCutoffHz(proc_.getEffectiveParamValue(nl3::P_FILT_FREQ1));
        const double f2 = nl3::tables::filterCutoffHz(proc_.getEffectiveParamValue(nl3::P_FILT_FREQ2));
        l1 = juce::String(dragParamId_ == nl3::P_FILT_FREQ1 ? "Flt1 /" : "Flt2 *")
           + juce::String::formatted("%.2f", f2 / std::max(1.0, f1));
    }

    showTransientLcd(l1, l2);
    updateHoverInfoForParam(dragParamId_);
    if (dragKind_ == DragKind::Encoder && dragIdx_ >= 0 && dragIdx_ < static_cast<int>(encoders_.size())) {
        const auto &enc = encoders_[static_cast<size_t>(dragIdx_)];
        const float r = 14.5f * enc.radiusScale;
        repaintPanelMm({enc.centerMm.x - r, enc.centerMm.y - r, r * 2.0f, r * 2.0f});
        repaintPanelMm(LCD_BEZEL_MM.expanded(12.0f));
        if (dragParamId_ == nl3::P_OSC2_COARSE || dragParamId_ == nl3::P_OSC2_FINE)
            repaintPanelMm(PITCH_7SEG_MM.expanded(8.0f));
        return;
    }
    if (dragKind_ == DragKind::TopKnob && dragIdx_ >= 0 && dragIdx_ < static_cast<int>(topKnobs_.size())) {
        const auto &k = topKnobs_[static_cast<size_t>(dragIdx_)];
        repaintPanelMm({k.centerMm.x - 12.0f, k.centerMm.y - 12.0f, 24.0f, 24.0f});
        repaintPanelMm(LCD_BEZEL_MM.expanded(12.0f));
        return;
    }
    repaint();
}

void OpenAmNl3Editor::mouseUp(const juce::MouseEvent &e)
{
    if (dragKind_ != DragKind::None && e.mods.isRightButtonDown() && !e.mods.isLeftButtonDown())
        return;
    if (auditionNoteHeld_) {
        auditionNoteHeld_ = false;
        proc_.triggerAuditionNote(false, 60);
    }
    if (dragKind_ == DragKind::PitchStick)
        proc_.uiSetPitchStick(0.0f);
    if (activeMouseNote_ >= 0) {
        proc_.uiNoteOff(activeMouseNote_);
        activeMouseNote_ = -1;
    }
    if (gestureOpen_ && dragParamId_ >= 0) {
        if (auto *param = proc_.apvts.getParameter(proc_.paramIdAt(dragParamId_)))
            param->endChangeGesture();
        proc_.recordUndoSnapshot(proc_.paramIdAt(dragParamId_));
    }
    if (dragPendingShiftToggle_ && dragMovedPx_ < 3.0f) {
        int shiftPid = -1;
        if (dragKind_ == DragKind::Encoder && dragIdx_ >= 0 && dragIdx_ < static_cast<int>(encoders_.size()))
            shiftPid = encoders_[static_cast<size_t>(dragIdx_)].shiftBoolParam;
        else if (dragKind_ == DragKind::TopKnob && dragIdx_ >= 0 && dragIdx_ < static_cast<int>(topKnobs_.size()))
            shiftPid = topKnobs_[static_cast<size_t>(dragIdx_)].shiftToggleParam;
        if (shiftPid >= 0) {
            const int next = proc_.getEffectiveParamValue(shiftPid) != 0 ? 0 : 1;
            proc_.setParamFromUi(shiftPid, next);
            const auto snap = proc_.getCurrentProgramSnapshot();
            showTransientLcd(nl3::paramDisplayName(shiftPid), nl3::formatParamValue(shiftPid, next, &snap));
        }
    }
    gestureOpen_ = false;
    dragKind_ = DragKind::None;
    dragIdx_ = -1;
    dragParamId_ = -1;
    dragPendingShiftToggle_ = false;
    pressedBtn_ = -1;
    repaint();
}

void OpenAmNl3Editor::mouseDoubleClick(const juce::MouseEvent &e)
{
    if (e.mods.isPopupMenu() || e.mods.isAltDown())
        return;
    const auto pxPt = panelPxFromEvent(e);
    if (modWheelSlotPx().expanded(10.0f, 6.0f).contains(pxPt)) {
        dragKind_ = DragKind::None;
        proc_.uiSetModWheel(0.0f);
        showModWheelLcd(0.0f);
        repaint();
        return;
    }
    const auto mm = juce::Point<float>{pxPt.x / nl3ui::MM, pxPt.y / nl3ui::MM};
    auto finishActiveDrag = [&]() {
        if (gestureOpen_ && dragParamId_ >= 0) {
            if (auto *param = proc_.apvts.getParameter(proc_.paramIdAt(dragParamId_)))
                param->endChangeGesture();
        }
        gestureOpen_ = false;
        dragKind_ = DragKind::None;
        dragIdx_ = -1;
        dragParamId_ = -1;
        dragPendingShiftToggle_ = false;
    };
    const int he = hitEncoder(mm);
    if (he >= 0) {
        finishActiveDrag();
        const int pid = resolveEncoderParam(he);
        const int def = nl3::getParamInfo(pid).defVal;
        proc_.setParamFromUi(pid, def);
        const auto snap = proc_.getCurrentProgramSnapshot();
        showTransientLcd(nl3::paramDisplayName(pid), nl3::formatParamValue(pid, def, &snap));
        repaint();
        return;
    }
    const int hk = hitTopKnob(mm);
    if (hk >= 0) {
        finishActiveDrag();
        const int pid = resolveTopKnobParam(hk);
        const int def = nl3::getParamInfo(pid).defVal;
        proc_.setParamFromUi(pid, def);
        if (hk == 3 && pid == nl3::P_NL2_UNISON_DETUNE && proc_.getEffectiveParamValue(nl3::P_NL3_UNISON) != 0)
            proc_.setParamFromUi(nl3::P_NL3_UNISON_DETUNE, nl3::getParamInfo(nl3::P_NL3_UNISON_DETUNE).defVal);
        const auto snap = proc_.getCurrentProgramSnapshot();
        showTransientLcd(nl3::paramDisplayName(pid), nl3::formatParamValue(pid, def, &snap));
        repaint();
    }
}

void OpenAmNl3Editor::mouseWheelMove(const juce::MouseEvent &e, const juce::MouseWheelDetails &wheel)
{
    if (!scrollWheelEnabled_ || dragKind_ != DragKind::None)
        return;
    const auto pxPt = panelPxFromEvent(e);
    if (modWheelSlotPx().expanded(10.0f, 6.0f).contains(pxPt)) {
        const float step = (e.mods.isShiftDown() || e.mods.isCommandDown()) ? 0.01f : 0.05f;
        const float cur = proc_.getTelemetry().modWheel;
        const float next = std::clamp(cur + (wheel.deltaY > 0.0f ? step : -step), 0.0f, 1.0f);
        proc_.uiSetModWheel(next);
        showModWheelLcd(next);
        repaint();
        return;
    }
    const auto mm = juce::Point<float>{pxPt.x / nl3ui::MM, pxPt.y / nl3ui::MM};
    const int dir = (wheel.deltaY > 0.0f) ? 1 : -1;

    if (hitLcd(mm) || hitRotaryDial(mm)) {
        proc_.stepProgram(-dir);
        dialAngleRad_ += (dir > 0 ? -0.35f : 0.35f);
        repaint();
        return;
    }

    int pid = -1;
    const int he = hitEncoder(mm);
    if (he >= 0) {
        pid = resolveEncoderParam(he);
        if (he < static_cast<int>(encCapAngles_.size()))
            encCapAngles_[static_cast<size_t>(he)] += static_cast<float>(dir) * 0.22f;
    }
    const int hk = hitTopKnob(mm);
    if (hk >= 0) pid = resolveTopKnobParam(hk);
    if (pid < 0)
        return;

    const auto info = nl3::getParamInfo(pid);
    const bool fine = e.mods.isShiftDown() || e.mods.isCommandDown();
    const int step = (info.maxVal - info.minVal > 30 && !fine) ? 2 : 1;
    const int next = std::clamp(proc_.getEffectiveParamValue(pid) + dir * step, info.minVal, info.maxVal);
    proc_.setParamFromUi(pid, next);
    if (hk == 3 && pid == nl3::P_NL2_UNISON_DETUNE && proc_.getEffectiveParamValue(nl3::P_NL3_UNISON) != 0)
        proc_.setParamFromUi(nl3::P_NL3_UNISON_DETUNE, next);
    if (pid == nl3::P_NL2_STACK)
        syncStackAutoEnable(next);
    const auto snap = proc_.getCurrentProgramSnapshot();
    juce::String l1 = nl3::paramDisplayName(pid);
    juce::String l2 = nl3::formatParamValue(pid, next, &snap);
    if (pid == nl3::P_NL2_STACK) {
        l1 = "Unison Stack";
        l2 = (next > 1) ? (juce::String(next) + " Voices (ON)") : "1 Voice (OFF)";
    }
    showTransientLcd(l1, l2);
    repaint();
}

bool OpenAmNl3Editor::keyPressed(const juce::KeyPress &key)
{
    if (key.isKeyCode(juce::KeyPress::escapeKey)) {
        if (isBrowserOverlayVisible()) {
            if (patchBrowser_ != nullptr)
                return patchBrowser_->handleEscapeAction();
            setBrowserOverlayVisible(false);
            return true;
        }
        if (settingsDialog_ != nullptr && settingsDialog_->isVisible()) {
            setSettingsOverlayVisible(false);
            return true;
        }
        if (proc_.midiCc.isLearning()) {
            proc_.midiCc.cancelLearn();
            repaint();
            return true;
        }
        releaseAllPerformanceInputs();
        proc_.sendPanic();
        repaint();
        return true;
    }
    if (isTextEntryActive())
        return false;
    const auto mods = key.getModifiers();
    if (mods.isCommandDown() || mods.isCtrlDown()) {
        const int kc = key.getKeyCode();
        if (kc == 'Z' || kc == 'z') {
            const bool didAct = mods.isShiftDown() ? proc_.performRedo() : proc_.performUndo();
            if (didAct)
                repaint();
            return true;
        }
        if (kc == 'Y' || kc == 'y') {
            if (proc_.performRedo())
                repaint();
            return true;
        }
        return false;
    }
    if (!qwertyCaptureEnabled_ || isOverlayBlockingKeys())
        return false;
    if (key.isKeyCode(juce::KeyPress::leftKey)) { proc_.stepProgram(-1); repaint(); return true; }
    if (key.isKeyCode(juce::KeyPress::rightKey)) { proc_.stepProgram(1); repaint(); return true; }
    return false;
}

bool OpenAmNl3Editor::syncQwertyState(const std::function<bool(int)> &isKeyDown, juce::ModifierKeys mods)
{
    if (!qwertyCaptureEnabled_)
        return false;
    const bool blockNewNotes = (mods.isAnyModifierKeyDown() && !mods.isShiftDown()) || isOverlayBlockingKeys();
    bool handled = false;
    int qi = 0;
    std::for_each(kQwertyKeys.begin(), kQwertyKeys.end(), [&](int keyCode) {
        const size_t idx = static_cast<size_t>(qi++);
        const bool down = isKeyDown(keyCode);
        if (qwertyHeld_[idx] && !down) {
            qwertyHeld_[idx] = false;
            proc_.uiNoteOff(48 + static_cast<int>(idx));
            handled = true;
            return;
        }
        if (!qwertyHeld_[idx] && down && !blockNewNotes) {
            qwertyHeld_[idx] = true;
            proc_.uiNoteOn(48 + static_cast<int>(idx), 104);
            handled = true;
        }
    });
    if (handled)
        repaint();
    return handled;
}

bool OpenAmNl3Editor::keyStateChanged(bool)
{
    return syncQwertyState([](int keyCode) { return juce::KeyPress::isKeyCurrentlyDown(keyCode); },
                           juce::ModifierKeys::getCurrentModifiersRealtime());
}

void OpenAmNl3Editor::focusLost(FocusChangeType)
{
    releaseAllPerformanceInputs();
    repaint();
}

void OpenAmNl3Editor::handleButtonClick(const ButtonDef &b, bool shiftHeld)
{
    auto cycleParam = [&](int pid, int maxState) {
        const int cur = proc_.getEffectiveParamValue(pid);
        const int next = (cur + 1 > maxState) ? 0 : (cur + 1);
        proc_.setParamFromUi(pid, next);
        const auto snap = proc_.getCurrentProgramSnapshot();
        showTransientLcd(nl3::paramDisplayName(pid), nl3::formatParamValue(pid, next, &snap));
    };

    switch (b.actionId) {
    case ACT_WRITE:       showWriteDialog(); return;
    case ACT_IMPORT:      showImportDialog(); return;
    case ACT_INIT:
        if (shiftHeld) { proc_.loadFmInit(); showTransientLcd("Initialized", "Init FM sound"); return; }
        showInitMenu();
        return;
    case ACT_BANK_PREV:   proc_.stepBank(-1); lcdTempTicks_ = 0; return;
    case ACT_BANK_NEXT:   proc_.stepBank(1); lcdTempTicks_ = 0; return;
    case ACT_PROG_PREV:   proc_.stepProgram(-1); lcdTempTicks_ = 0; return;
    case ACT_PROG_NEXT:   proc_.stepProgram(1); lcdTempTicks_ = 0; return;
    case ACT_COMPARE:     proc_.toggleCompare(); showTransientLcd("Compare", proc_.isComparing() ? "Original" : "Edited"); return;
    case ACT_CLOCK_MENU:  showClockMenu(); return;
    case ACT_SOUND_EDIT:  setActivePage(1); setEditTab(2); return;
    case ACT_SYNTH_MENU:  showSynthMenu(); return;
    case ACT_PANIC:       releaseAllPerformanceInputs(); proc_.sendPanic(); showTransientLcd("MIDI Panic", "All Notes Off"); return;
    case ACT_PAGE_FRONT:  setActivePage(0); return;
    case ACT_PAGE_EDIT:   setActivePage(1); return;

    case ACT_ACTIVE_DEVICE:
        if (shiftHeld) { cycleParam(nl3::P_ACT_WHEEL, 1); return; }
        {
            const int ps = proc_.getEffectiveParamValue(nl3::P_ACT_PSTICK);
            const int sp = proc_.getEffectiveParamValue(nl3::P_ACT_SPEDAL);
            const int comb = (((ps ? 1 : 0) | (sp ? 2 : 0)) + 1) & 3;
            proc_.setParamFromUi(nl3::P_ACT_PSTICK, (comb & 1) ? 1 : 0);
            proc_.setParamFromUi(nl3::P_ACT_SPEDAL, (comb & 2) ? 1 : 0);
            showTransientLcd("Active Device", juce::String((comb & 1) ? "PStk " : "") + ((comb & 2) ? "SPdl" : ""));
        }
        return;
    case ACT_OCT_DOWN: {
        const int next = std::max(0, proc_.getEffectiveParamValue(nl3::P_OCTAVE_SHIFT) - 1);
        proc_.setParamFromUi(nl3::P_OCTAVE_SHIFT, next);
        showTransientLcd("Octave Shift", nl3::formatParamValue(nl3::P_OCTAVE_SHIFT, next));
        return;
    }
    case ACT_OCT_UP: {
        const int next = std::min(4, proc_.getEffectiveParamValue(nl3::P_OCTAVE_SHIFT) + 1);
        proc_.setParamFromUi(nl3::P_OCTAVE_SHIFT, next);
        showTransientLcd("Octave Shift", nl3::formatParamValue(nl3::P_OCTAVE_SHIFT, next));
        return;
    }
    case ACT_VIB_SRC:
        if (shiftHeld) { setActivePage(1); setEditTab(2); return; }
        cycleParam(nl3::P_VIB_SOURCE, 2);
        return;
    case ACT_ARP_RUN:
        if (shiftHeld) { setActivePage(1); setEditTab(2); return; }
        cycleParam(nl3::P_ARP_RUN, 1);
        return;
    case ACT_CHORD_MEM:
        if (shiftHeld) {
            if (proc_.getTelemetry().stackLearning) {
                proc_.commitStackLearn();
                showTransientLcd("Stack Stored", "Count: " + juce::String(proc_.getChordCount()));
                return;
            }
            proc_.startStackLearn();
            showTransientLcd("Stack Learn", "Play keys, click");
            return;
        }
        if (proc_.getTelemetry().chordLearning) {
            proc_.commitChordLearn();
            showTransientLcd("Chord Stored", "Count: " + juce::String(proc_.getChordCount()));
            return;
        }
        cycleParam(nl3::P_CHORD_MEM, 1);
        return;
    case ACT_KB_HOLD:
        if (shiftHeld) { releaseAllPerformanceInputs(); proc_.sendPanic(); showTransientLcd("MIDI Panic", "All Notes Off"); return; }
        cycleParam(nl3::P_KB_HOLD, 1);
        return;
    case ACT_GLIDE_MODE: cycleParam(nl3::P_GLIDE_MODE, 2); return;
    case ACT_MONO_MODE:
        if (shiftHeld) { cycleParam(nl3::P_MONO_ALLOC, 2); return; }
        cycleParam(nl3::P_MONO_MODE, 1);
        return;
    case ACT_LEGATO_MODE: cycleParam(nl3::P_LEGATO_MODE, 1); return;
    case ACT_NL3_UNISON:  cycleParam(nl3::P_NL3_UNISON, 1); return;
    case ACT_NL2_UNISON: {
        const int next = proc_.getEffectiveParamValue(nl3::P_NL2_UNISON) != 0 ? 0 : 1;
        int stackCount = proc_.getEffectiveParamValue(nl3::P_NL2_STACK);
        if (next != 0 && stackCount <= 1) {
            stackCount = 4;
            proc_.setParamFromUi(nl3::P_NL2_STACK, stackCount);
        }
        proc_.setParamFromUi(nl3::P_NL2_UNISON, next);
        showTransientLcd(next != 0 ? "Unison Stack ON" : "Unison Stack OFF",
                         next != 0 ? (juce::String(stackCount) + " Voices") : "1 Voice");
        return;
    }
    case ACT_UNISON_ANALOG: {
        auto s = proc_.getExtendedSettings();
        const int next = (s.rt.unisonModel == 1) ? 2 : (s.rt.unisonModel == 2 ? 0 : 1);
        s.rt.unisonModel = next;
        proc_.applyExtendedSettings(s);
        showTransientLcd("Unison Model", next == 1 ? "Analog 60%" : (next == 2 ? "Analog Full" : "Classic"));
        return;
    }

    case ACT_MORPH_VEL:
    case ACT_MORPH_KBD:
    case ACT_MORPH_AT:
    case ACT_MORPH_WHL: {
        const int grp = (b.actionId == ACT_MORPH_VEL) ? nl3::MORPH_VELOCITY
                      : (b.actionId == ACT_MORPH_KBD) ? nl3::MORPH_KEYBOARD
                      : (b.actionId == ACT_MORPH_AT)  ? nl3::MORPH_ATOUCH
                                                      : nl3::MORPH_WHEEL;
        if (shiftHeld) {
            for (int s = 0; s < nl3::N_MORPH_SLOTS; ++s)
                proc_.setParamFromUi(nl3::morphParamId(grp, s), 0);
            showTransientLcd("Morph Cleared", nl3::MORPH_GROUP_NAME[grp]);
            return;
        }
        morphAssignGrp_ = (morphAssignGrp_ == grp) ? -1 : grp;
        showTransientLcd("Morph Assign", morphAssignGrp_ >= 0 ? nl3::MORPH_GROUP_NAME[grp] : "Off");
        return;
    }
    case ACT_MONITOR:
        if (shiftHeld && copiedKnobVal_ >= 0 && hoveredEnc_ >= 0) {
            const int pid = resolveEncoderParam(hoveredEnc_);
            proc_.setParamFromUi(pid, copiedKnobVal_);
            showTransientLcd("Pasted Value", juce::String(copiedKnobVal_));
            return;
        }
        monitorMode_ = !monitorMode_;
        showTransientLcd("Monitor / Mute", monitorMode_ ? "Active" : "Off");
        return;
    case ACT_SHIFT:
        shiftLatched_ = !shiftLatched_;
        return;

    case ACT_LFO1_WAVE:
        if (shiftHeld) { cycleParam(nl3::P_LFO1_ENV_KBS, 2); return; }
        cycleParam(nl3::P_LFO1_WAVE, 5);
        return;
    case ACT_LFO1_DEST:
        if (monitorMode_) { proc_.toggleSectionMuteBit(nl3::MUTE_LFO1); showTransientLcd("LFO 1 Mute", (proc_.getSectionMuteMask() & nl3::MUTE_LFO1) ? "Muted" : "Active"); return; }
        if (shiftHeld) { cycleParam(nl3::P_LFO1_MONO, 1); return; }
        cycleParam(nl3::P_LFO1_DEST, 11);
        return;
    case ACT_LFO2_WAVE:
        if (shiftHeld) { cycleParam(nl3::P_LFO2_ENV_KBS, 2); return; }
        cycleParam(nl3::P_LFO2_WAVE, 5);
        return;
    case ACT_LFO2_DEST:
        if (monitorMode_) { proc_.toggleSectionMuteBit(nl3::MUTE_LFO2); showTransientLcd("LFO 2 Mute", (proc_.getSectionMuteMask() & nl3::MUTE_LFO2) ? "Muted" : "Active"); return; }
        if (shiftHeld) { cycleParam(nl3::P_LFO2_MONO, 1); return; }
        cycleParam(nl3::P_LFO2_DEST, 11);
        return;
    case ACT_MENV_DEST:
        if (monitorMode_) { proc_.toggleSectionMuteBit(nl3::MUTE_MENV); showTransientLcd("ModEnv Mute", (proc_.getSectionMuteMask() & nl3::MUTE_MENV) ? "Muted" : "Active"); return; }
        if (shiftHeld) { cycleParam(nl3::P_MENV_REPEAT, 1); return; }
        cycleParam(nl3::P_MENV_DEST, 11);
        return;
    case ACT_OSC1_WAVE:
        if (monitorMode_) { proc_.toggleSectionMuteBit(nl3::MUTE_OSC1); showTransientLcd("Osc 1 Mute", (proc_.getSectionMuteMask() & nl3::MUTE_OSC1) ? "Muted" : "Active"); return; }
        if (shiftHeld) { cycleParam(nl3::P_OSC1_SYNC, 1); return; }
        cycleParam(nl3::P_OSC1_WAVE, 5);
        return;
    case ACT_OSC2_PARTIAL:
        if (shiftHeld) { cycleParam(nl3::P_OSC2_KBT_OFF, 1); return; }
        cycleParam(nl3::P_OSC2_PARTIAL, 1);
        return;
    case ACT_OSC2_WAVE:
        if (monitorMode_) { proc_.toggleSectionMuteBit(nl3::MUTE_OSC2); showTransientLcd("Osc 2 Mute", (proc_.getSectionMuteMask() & nl3::MUTE_OSC2) ? "Muted" : "Active"); return; }
        if (shiftHeld) { cycleParam(nl3::P_OSC2_SYNC, 1); return; }
        cycleParam(nl3::P_OSC2_WAVE, 5);
        return;
    case ACT_OSCMOD_TYPE:
        if (monitorMode_) { proc_.toggleSectionMuteBit(nl3::MUTE_OSCMOD); showTransientLcd("OscMod Mute", (proc_.getSectionMuteMask() & nl3::MUTE_OSCMOD) ? "Muted" : "Active"); return; }
        cycleParam(nl3::P_OSCMOD_TYPE, 5);
        return;
    case ACT_FENV_VEL:   cycleParam(nl3::P_FENV_VEL, 1); return;
    case ACT_FILT_SLOPE:
        proc_.setParamFromUi(nl3::P_FILT_MODE, 0);
        cycleParam(nl3::P_FILT1_SLOPE, 2);
        return;
    case ACT_FILT1_TYPE:
        if (monitorMode_) { proc_.toggleSectionMuteBit(nl3::MUTE_FILTER); showTransientLcd("Filter Mute", (proc_.getSectionMuteMask() & nl3::MUTE_FILTER) ? "Bypassed" : "Active"); return; }
        if (proc_.getEffectiveParamValue(nl3::P_FILT_MODE) != 0) {
            proc_.setParamFromUi(nl3::P_FILT_MODE, 0);
            showTransientLcd("Single Filter", nl3::formatParamValue(nl3::P_FILT1_TYPE, proc_.getEffectiveParamValue(nl3::P_FILT1_TYPE)));
            return;
        }
        cycleParam(nl3::P_FILT1_TYPE, 5);
        return;
    case ACT_FILT1_KBT:
        if (shiftHeld) { cycleParam(nl3::P_FILT_BYPASS, 1); return; }
        cycleParam(nl3::P_FILT1_KBT, 1);
        return;
    case ACT_FILT2_TYPE:
        if (shiftHeld) { cycleParam(nl3::P_FILT2_ENV, 1); return; }
        if (proc_.getEffectiveParamValue(nl3::P_FILT_MODE) == 0) {
            proc_.setParamFromUi(nl3::P_FILT_MODE, 1);
            showTransientLcd("Multi Filter", nl3::formatParamValue(nl3::P_FILT2_TYPE, proc_.getEffectiveParamValue(nl3::P_FILT2_TYPE)));
            return;
        }
        cycleParam(nl3::P_FILT2_TYPE, 5);
        return;
    default:
        break;
    }
}

void OpenAmNl3Editor::showProgramBrowserMenu()
{
    juce::PopupMenu menu;
    const int nb = proc_.getNumBanks();
    const int curBank = proc_.getCurrentBankIndex();
    const int curSlot = proc_.getCurrentSlotIndex();

    for (int b = 0; b < nb; ++b) {
        juce::PopupMenu bankSub;
        const int sz = proc_.getBankSize(b);
        int flatOffset = 0;
        for (int k = 0; k < b; ++k)
            flatOffset += proc_.getBankSize(k);
        for (int s = 0; s < sz; ++s) {
            const juce::String nm = proc_.getProgramName(flatOffset + s);
            bankSub.addItem(10000 + b * 256 + s, nm, true, b == curBank && s == curSlot);
        }
        menu.addSubMenu(proc_.getBankName(b), bankSub, true, nullptr, b == curBank);
    }

    juce::Component::SafePointer<OpenAmNl3Editor> sp(this);
    menu.showMenuAsync(
        juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(panelMmToScreenRect(LCD_BEZEL_MM)),
        [sp](int sel) {
            if (sp == nullptr)
                return;
            if (sel >= 10000) {
                const int code = sel - 10000;
                sp->proc_.selectBankAndSlot(code / 256, code % 256);
                sp->lcdTempTicks_ = 0;
                sp->repaint();
            }
        });
}

void OpenAmNl3Editor::showWriteDialog()
{
    auto *w = new juce::AlertWindow("WRITE PROGRAM",
                                    "Save current sound to Documents/OpenAM-NL3/Programs (.oamnl3 + native 261B .syx):",
                                    juce::MessageBoxIconType::NoIcon);
    w->setLookAndFeel(&look_);
    w->addTextEditor("name", proc_.getCurrentProgramDisplayName(), "Program Name (max 16 chars):");
    juce::StringArray cats;
    for (int i = 0; i < nl3::N_CATEGORIES; ++i)
        cats.add(nl3::CATEGORY_NAMES[i]);
    w->addComboBox("cat", cats, "Category:");
    if (auto *cb = w->getComboBoxComponent("cat"))
        cb->setSelectedItemIndex(std::clamp(proc_.getCurrentCategory(), 0, nl3::N_CATEGORIES - 1), juce::dontSendNotification);
    w->addButton("Save .oamnl3 + .syx", 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("Save .oamnl3 Only", 2);
    w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    addAndMakeVisible(w);
    w->setCentrePosition(getLocalBounds().getCentre());
    w->toFront(true);

    juce::Component::SafePointer<OpenAmNl3Editor> sp(this);
    juce::Component::SafePointer<juce::AlertWindow> safeW(w);
    w->enterModalState(true, juce::ModalCallbackFunction::create([sp, safeW](int res) {
        if (sp == nullptr || safeW == nullptr || res <= 0)
            return;
        const juce::String name = safeW->getTextEditorContents("name").substring(0, 16);
        int cat = sp->proc_.getCurrentCategory();
        if (auto *cb = safeW->getComboBoxComponent("cat"))
            cat = std::max(0, cb->getSelectedItemIndex());
        juce::String msg;
        sp->proc_.writeCurrentProgram(name.isEmpty() ? "Untitled" : name, cat, res == 1, msg);
        sp->showTransientLcd("Saved Program", name.isEmpty() ? "Untitled" : name);
        pfio::tell(*sp, "WRITE", msg);
        sp->repaint();
    }), true);
}

void OpenAmNl3Editor::showImportDialog()
{
    auto *w = new juce::AlertWindow("IMPORT / PROGRAMS FOLDER",
                                    "Import native 261-byte .syx / .mid banks, .oamnl3 programs, or .zip archives:",
                                    juce::MessageBoxIconType::NoIcon);
    w->setLookAndFeel(&look_);
    pfio::addButtons(*w);
    w->addButton("Close", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    addAndMakeVisible(w);
    w->setCentrePosition(getLocalBounds().getCentre());
    w->toFront(true);

    juce::Component::SafePointer<OpenAmNl3Editor> sp(this);
    w->enterModalState(true, juce::ModalCallbackFunction::create([sp](int res) {
        if (sp == nullptr)
            return;
        pfio::handle(res, *sp, sp->proc_.programFolder(), ".syx;.mid;.oamnl3", "program",
                     [sp]() { if (sp != nullptr) { sp->proc_.rescanUserBanks(); sp->repaint(); } }, true);
    }), true);
}

void OpenAmNl3Editor::showInitMenu()
{
    juce::PopupMenu menu;
    menu.addItem(1, "Sound Init (Subtractive Saw)");
    menu.addItem(2, "FM Init (4-Op Dual Sine DFM + Env LFOs)");
    menu.addSeparator();
    menu.addItem(3, "Unlock All Locked Parameters");
    juce::Component::SafePointer<OpenAmNl3Editor> sp(this);
    menu.showMenuAsync(
        juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(actionButtonScreenRect(ACT_INIT)),
        [sp](int sel) {
            if (sp == nullptr)
                return;
            if (sel == 1) { sp->proc_.loadSoundInit(); sp->showTransientLcd("Initialized", "Init sound"); sp->repaint(); return; }
            if (sel == 2) { sp->proc_.loadFmInit(); sp->showTransientLcd("Initialized", "Init FM sound"); sp->repaint(); return; }
            if (sel == 3) { sp->proc_.midiCc.unlockAll(); sp->showTransientLcd("Lock Param", "All Unlocked"); sp->repaint(); }
        });
}

void OpenAmNl3Editor::showClockMenu()
{
    juce::PopupMenu menu;
    const int src = proc_.getEffectiveParamValue(nl3::P_CLOCK_SOURCE);
    const int ksync = proc_.getEffectiveParamValue(nl3::P_CLOCK_KEY_SYNC);
    menu.addItem(1, "Clock: Host DAW Sync", true, src == 0);
    menu.addItem(2, "Clock: Internal (" + juce::String(proc_.getEffectiveParamValue(nl3::P_MASTER_BPM)) + " BPM)", true, src == 1);
    menu.addSeparator();
    menu.addItem(3, "Clock Key Sync", true, ksync != 0);
    menu.addItem(4, "Open Global Clock / Arp View...");
    juce::Component::SafePointer<OpenAmNl3Editor> sp(this);
    menu.showMenuAsync(
        juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(actionButtonScreenRect(ACT_CLOCK_MENU)),
        [sp](int sel) {
            if (sp == nullptr)
                return;
            if (sel == 1) { sp->proc_.setParamFromUi(nl3::P_CLOCK_SOURCE, 0); sp->repaint(); return; }
            if (sel == 2) { sp->proc_.setParamFromUi(nl3::P_CLOCK_SOURCE, 1); sp->repaint(); return; }
            if (sel == 3) {
                sp->proc_.setParamFromUi(nl3::P_CLOCK_KEY_SYNC, sp->proc_.getEffectiveParamValue(nl3::P_CLOCK_KEY_SYNC) ? 0 : 1);
                sp->repaint();
                return;
            }
            if (sel == 4) { sp->setActivePage(1); sp->setEditTab(2); }
        });
}

void OpenAmNl3Editor::showSynthMenu()
{
    juce::PopupMenu menu;
    const int poly = proc_.getEffectiveParamValue(nl3::P_POLYPHONY);
    const int qual = proc_.getEffectiveParamValue(nl3::P_QUALITY);
    menu.addSectionHeader("QUALITY & POLYPHONY");
    menu.addItem(1, "Oversampling: Standard 1x", true, qual == 0);
    menu.addItem(2, "Oversampling: HQ 2x", true, qual == 1);
    menu.addSeparator();
    menu.addItem(3, "Polyphony: 8 Voices",  true, poly == 0);
    menu.addItem(4, "Polyphony: 16 Voices", true, poly == 1);
    menu.addItem(5, "Polyphony: 24 Voices", true, poly == 2);
    menu.addSeparator();
    menu.addItem(6, "Tooltips Enabled", true, tooltipsEnabled_);
    menu.addItem(7, "Open Full Global Settings (EDIT View 3)...");
    juce::Component::SafePointer<OpenAmNl3Editor> sp(this);
    menu.showMenuAsync(
        juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(actionButtonScreenRect(ACT_SYNTH_MENU)),
        [sp](int sel) {
            if (sp == nullptr)
                return;
            if (sel == 1) { sp->proc_.setParamFromUi(nl3::P_QUALITY, 0); return; }
            if (sel == 2) { sp->proc_.setParamFromUi(nl3::P_QUALITY, 1); return; }
            if (sel >= 3 && sel <= 5) { sp->proc_.setParamFromUi(nl3::P_POLYPHONY, sel - 3); return; }
            if (sel == 6) {
                sp->applyTooltipsEnabled(!sp->tooltipsEnabled_, true);
                return;
            }
            if (sel == 7) { sp->setActivePage(1); sp->setEditTab(2); }
        });
}

void OpenAmNl3Editor::showUnisonModelMenu(juce::Rectangle<int> at)
{
    const auto cur = proc_.getExtendedSettings().rt;
    juce::PopupMenu menu;
    menu.addSectionHeader("UNISON MODEL");
    menu.addItem(1, "Analog (60% detune)", true, cur.unisonModel == 1);
    menu.addItem(2, "Analog (full detune)", true, cur.unisonModel == 2);
    menu.addItem(3, "Classic", true, cur.unisonModel == 0);
    menu.addSeparator();

    juce::PopupMenu bodySub;
    juce::PopupMenu vintSub;
    for (int i = 0; i <= 4; ++i) {
        const float v = static_cast<float>(i) * 0.25f;
        const juce::String lbl = juce::String(i * 25) + "%";
        bodySub.addItem(10 + i, lbl, true, std::abs(cur.unisonBody - v) < 0.13f);
        vintSub.addItem(20 + i, lbl, true, std::abs(cur.unisonVintage - v) < 0.13f);
    }
    menu.addSubMenu("Unison Body", bodySub);
    menu.addSubMenu("Unison Vintage", vintSub);

    juce::Component::SafePointer<OpenAmNl3Editor> sp(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(at),
        [sp](int sel) {
            if (sp == nullptr || sel <= 0)
                return;
            auto s = sp->proc_.getExtendedSettings();
            if (sel == 1 || sel == 2 || sel == 3) {
                s.rt.unisonModel = (sel == 3) ? 0 : sel;
                sp->proc_.applyExtendedSettings(s);
                sp->showTransientLcd("Unison Model", s.rt.unisonModel == 1 ? "Analog 60%" : (s.rt.unisonModel == 2 ? "Analog Full" : "Classic"));
            }
            if (sel >= 10 && sel <= 14) {
                s.rt.unisonBody = static_cast<float>(sel - 10) * 0.25f;
                sp->proc_.applyExtendedSettings(s);
                sp->showTransientLcd("Unison Body", juce::String((sel - 10) * 25) + "%");
            }
            if (sel >= 20 && sel <= 24) {
                s.rt.unisonVintage = static_cast<float>(sel - 20) * 0.25f;
                sp->proc_.applyExtendedSettings(s);
                sp->showTransientLcd("Unison Vintage", juce::String((sel - 20) * 25) + "%");
            }
            sp->repaint();
        });
}

void OpenAmNl3Editor::showTransientLcd(const juce::String &l1, const juce::String &l2)
{
    lcdTempL1_ = l1.substring(0, 16);
    lcdTempL2_ = l2.substring(0, 16);
    lcdTempTicks_ = 60; // ~2 seconds at 30 Hz
}

void OpenAmNl3Editor::showPitchStickLcd(float bend)
{
    const int range = (bend >= 0.0f) ? proc_.getEffectiveParamValue(nl3::P_BEND_UP)
                                     : proc_.getEffectiveParamValue(nl3::P_BEND_DOWN);
    showTransientLcd("Pitch Stick", juce::String::formatted("%+.2f semi", bend * static_cast<float>(range)));
}

void OpenAmNl3Editor::showModWheelLcd(float norm01)
{
    const float c = std::clamp(norm01, 0.0f, 1.0f);
    const int ccVal = static_cast<int>(std::lround(c * 127.0f));
    showTransientLcd("Mod Wheel", juce::String::formatted("CC1 %d (%d%%)", ccVal, static_cast<int>(std::lround(c * 100.0f))));
}

void OpenAmNl3Editor::formatPitch7Seg(juce::String &out) const
{
    const int wave = proc_.getEffectiveParamValue(nl3::P_OSC2_WAVE);
    const bool kbtOff = proc_.getEffectiveParamValue(nl3::P_OSC2_KBT_OFF) != 0;
    const bool partial = proc_.getEffectiveParamValue(nl3::P_OSC2_PARTIAL) != 0;

    if (kbtOff) {
        const double hz = nl3::tables::osc2FixedHz(proc_.getEffectiveParamValue(nl3::P_OSC2_COARSE),
                                                   proc_.getEffectiveParamValue(nl3::P_OSC2_FINE));
        if (hz >= 10000.0) { out = juce::String::formatted("%.1f", hz * 0.001); return; }
        if (hz >= 1000.0) { out = juce::String::formatted("%.2f", hz * 0.001); return; }
        if (hz >= 100.0)  { out = juce::String::formatted("%3.0f", hz); return; }
        out = juce::String::formatted("%.1f", hz);
        return;
    }
    if (wave == 5) {
        const int cVal = proc_.getEffectiveParamValue(nl3::P_OSC2_CARRIER_PITCH);
        const int mVal = proc_.getEffectiveParamValue(nl3::P_OSC2_MOD_PITCH);
        // Carrier pitch left of the dot, modulator pitch right of it (manual pp. 64, 68-69).
        if (partial) {
            const int cp = nl3::tables::dualSineCarrierPartialIndex(cVal);
            const double mp = nl3::tables::partialDisplayValue(mVal);
            // A trailing dot marks a half step: -1.5 shows as "-1.".
            const bool half = std::abs(std::abs(mp - std::trunc(mp)) - 0.5) < 1e-9;
            out = juce::String(cp) + "." + juce::String(static_cast<int>(half ? std::trunc(mp) : std::round(mp))) + (half ? "." : "");
            return;
        }
        out = juce::String(nl3::tables::dualSineCarrierSemitones(cVal)) + "."
            + juce::String(nl3::tables::dualSineModulatorSemitones(mVal));
        return;
    }
    if (partial) {
        const double p = nl3::tables::partialDisplayValue(proc_.getEffectiveParamValue(nl3::P_OSC2_COARSE));
        if (std::abs(p) < 10.0) { out = juce::String::formatted("%.1f", p); return; }
        out = juce::String::formatted("%.0f", p);
        return;
    }
    const int semi = proc_.getEffectiveParamValue(nl3::P_OSC2_COARSE) - 64;
    out = juce::String(semi);
}

void OpenAmNl3Editor::computeLcdLines(juce::String &l1, juce::String &l2) const
{
    if (lcdTempTicks_ > 0 || frozenSnapshot_) {
        if (lcdTempL1_.isNotEmpty() || lcdTempL2_.isNotEmpty()) {
            l1 = lcdTempL1_;
            l2 = lcdTempL2_;
            return;
        }
    }
    const int bank = proc_.getCurrentBankIndex() + 1;
    const int slot = proc_.getCurrentSlotIndex() + 1;
    const int bpm = proc_.getEffectiveParamValue(nl3::P_MASTER_BPM);
    const char *cat = nl3::CATEGORY_NAMES[std::clamp(proc_.getCurrentCategory(), 0, nl3::N_CATEGORIES - 1)];
    l1 = juce::String::formatted("Prg %d:%03d%c %3d", bank, slot, proc_.isComparing() ? 'C' : ' ', bpm);
    l2 = proc_.getCurrentProgramDisplayName();
    if (l2.isEmpty())
        l2 = cat;
}

void OpenAmNl3Editor::setFrozenForSnapshot(bool freeze)
{
    frozenSnapshot_ = freeze;
    if (freeze) stopTimer();
    if (!freeze) startTimerHz(30);
}

void OpenAmNl3Editor::setActivePage(int page)
{
    uiPage_ = std::clamp(page, 0, 1);
    proc_.uiPage.store(uiPage_, std::memory_order_relaxed);
    editViews_.setVisible(uiPage_ == 1);
    if (!frozenSnapshot_)
        proc_.markSessionStateDirty();
    repaint();
}

void OpenAmNl3Editor::setEditTab(int tab)
{
    editViews_.setActiveTab(tab);
    repaint();
}

void OpenAmNl3Editor::setLcdOverride(const juce::String &l1, const juce::String &l2)
{
    lcdTempL1_ = l1.substring(0, 16);
    lcdTempL2_ = l2.substring(0, 16);
    lcdTempTicks_ = 9999;
    if (suiteToolbar_ != nullptr)
        suiteToolbar_->setPatchDisplay(proc_.getCurrentProgramDisplayName(), proc_.isPatchDirty());
    repaint();
}

void OpenAmNl3Editor::setMorphAssignModeForSnapshot(int morphGroup)
{
    morphAssignGrp_ = morphGroup;
    repaint();
}

void OpenAmNl3Editor::setDemoPulseLevels(float lfo1, float lfo2, float modEnv, float midiIn)
{
    demoLfo1_ = lfo1;
    demoLfo2_ = lfo2;
    demoModEnv_ = modEnv;
    demoMidiIn_ = midiIn;
    repaint();
}

void OpenAmNl3Editor::setDemoControllersForSnapshot(float pitch, float mod, uint64_t notesLo, uint64_t notesHi)
{
    demoPitch_ = std::clamp(pitch, -1.0f, 1.0f);
    demoMod_ = std::clamp(mod, 0.0f, 1.0f);
    demoNotesLo_ = notesLo;
    demoNotesHi_ = notesHi;
    repaint();
}

std::vector<int> OpenAmNl3Editor::collectFrontReachableParamIds() const
{
    std::vector<int> ids;
    for (size_t i = 0; i < encoders_.size(); ++i)
        ids.push_back(nl3::MORPH_SLOT_DEFAULT_PARAM[encoders_[i].morphSlot]);
    for (const auto &k : topKnobs_)
        ids.push_back(k.paramId);
    for (const auto &b : buttons_) {
        if (b.primaryParamId >= 0)
            ids.push_back(b.primaryParamId);
    }
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    return ids;
}

bool OpenAmNl3Editor::isInterestedInFileDrag(const juce::StringArray &files)
{
    for (const auto &f : files) {
        const juce::File file(f);
        if (file.hasFileExtension("syx") || file.hasFileExtension("mid") || file.hasFileExtension("fxp")
            || file.hasFileExtension("zip") || file.hasFileExtension("oamnl3")
            || file.hasFileExtension("scl") || file.hasFileExtension("kbm") || file.hasFileExtension("tun")) {
            return true;
        }
    }
    return false;
}

void OpenAmNl3Editor::filesDropped(const juce::StringArray &files, int, int)
{
    for (const auto &f : files) {
        const juce::File file(f);
        if (file.hasFileExtension("scl")) {
            if (proc_.loadScalaFile(file))
                showTransientLcd("Scala Loaded", file.getFileNameWithoutExtension());
            continue;
        }
        if (file.hasFileExtension("kbm")) {
            if (proc_.loadKbmFile(file))
                showTransientLcd("KBM Loaded", file.getFileNameWithoutExtension());
            continue;
        }
        if (file.hasFileExtension("tun")) {
            if (proc_.loadTunFile(file))
                showTransientLcd("TUN Loaded", file.getFileNameWithoutExtension());
            continue;
        }
        juce::String summary;
        if (proc_.importAnyPatchFile(file, summary)) {
            showTransientLcd("Imported", file.getFileNameWithoutExtension());
            if (patchBrowser_ != nullptr)
                patchBrowser_->reload();
        }
    }
    repaint();
}

int OpenAmNl3Editor::totalHeightForScale(float scale) const noexcept
{
    const float logicalPanelH = keyboardVisible_ ? static_cast<float>(nl3ui::PANEL_H) : 770.0f;
    return topChromeHeight() + bottomChromeHeight() + static_cast<int>(std::round(logicalPanelH * scale));
}

void OpenAmNl3Editor::applyScalePreset(float scaleOrFit)
{
    float sc = scaleOrFit;
    if (sc <= 0.0f) {
        const auto area = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea;
        const float maxW = static_cast<float>(area.getWidth() - 60) / static_cast<float>(nl3ui::PANEL_W);
        const float maxH = static_cast<float>(area.getHeight() - 120) / static_cast<float>(nl3ui::PANEL_H);
        sc = std::clamp(std::min(maxW, maxH), 0.50f, 1.50f);
    } else {
        sc = std::clamp(sc, 0.40f, 2.00f);
    }
    const int w = static_cast<int>(std::round(nl3ui::PANEL_W * sc));
    const int h = totalHeightForScale(sc);
    constrainer_.setFixedAspectRatio(static_cast<double>(w) / static_cast<double>(std::max(1, h)));
    setSize(w, h);
}

void OpenAmNl3Editor::applyUiPreferencesFromSettings(const suite::ExtendedSettings &s)
{
    const bool kbChanged = (keyboardVisible_ != s.keyboardVisible);
    const bool hoverChanged = (hoverBarEnabled_ != s.hoverBarEnabled);
    qwertyCaptureEnabled_ = s.qwertyCaptureEnabled;
    scrollWheelEnabled_ = s.scrollWheelEnabled;
    hoverBarEnabled_ = s.hoverBarEnabled;
    keyboardVisible_ = s.keyboardVisible;
    uiTheme_ = s.theme;

    setWantsKeyboardFocus(qwertyCaptureEnabled_);
    applyTooltipsEnabled(s.tooltipsEnabled, false);

    const auto th = suite::ToolbarTheme::forTheme(uiTheme_, nl3ui::col::chassisRed);
    if (suiteToolbar_ != nullptr) {
        suiteToolbar_->setTheme(th);
        suiteToolbar_->setMasterState(s.rt.masterVolumeDb, s.rt.limiterMode, s.rt.lockMasterSection);
        suiteToolbar_->setPostFxActive(s.rt.postFx.enabled);
        suiteToolbar_->setKeyboardVisibleState(keyboardVisible_);
    }
    hoverInfoBar_.setTheme(th);
    hoverInfoBar_.setVisible(hoverBarEnabled_);
    if (patchBrowser_ != nullptr)
        patchBrowser_->setTheme(th);
    if (settingsDialog_ != nullptr)
        settingsDialog_->setTheme(th);

    if (kbChanged && !keyboardVisible_)
        releaseAllPerformanceInputs();
    if (kbChanged || hoverChanged) {
        const float curScale = static_cast<float>(getWidth()) / static_cast<float>(nl3ui::PANEL_W);
        applyScalePreset(curScale);
    }
    repaint();
}

void OpenAmNl3Editor::updateHoverInfoForParam(int pid, const juce::String &fallbackDesc)
{
    if (proc_.midiCc.isLearning()) {
        const auto learnName = proc_.midiCc.learningDisplayName();
        hoverInfoBar_.setInfo(learnName.isNotEmpty() ? learnName : juce::String("MIDI Learn"),
                              "Waiting...", -1, false, true,
                              "Move any MIDI CC (0-119) to bind, or press Esc to cancel");
        return;
    }
    if (pid < 0 || pid >= nl3::N_TOTAL_PARAMS) {
        hoverInfoBar_.clearInfo();
        return;
    }
    const auto idStr = proc_.paramIdAt(pid);
    const auto snap = proc_.getCurrentProgramSnapshot();
    const int val = proc_.getEffectiveParamValue(pid);
    hoverInfoBar_.setInfo(
        nl3::paramDisplayName(pid),
        nl3::formatParamValue(pid, val, &snap),
        proc_.midiCc.assignment(idStr),
        proc_.midiCc.isLocked(idStr),
        proc_.midiCc.isLearning(idStr),
        fallbackDesc.isNotEmpty() ? fallbackDesc : nl3ui::tooltipForParam(pid));
}

void OpenAmNl3Editor::openPatchBrowserOverlay()
{
    if (settingsDialog_ != nullptr)
        settingsDialog_->setVisible(false);

    if (patchBrowser_ == nullptr) {
        proc_.syncPatchBankManager();
        suite::PatchBrowserComponent::Callbacks cb;
        cb.onLoadPatch = [this](const suite::PatchRecord &rec) {
            proc_.selectBankAndSlot(rec.bankIndex, rec.slotIndex);
            if (patchBrowser_ != nullptr)
                patchBrowser_->setCurrentPatchUri(rec.uri, false);
            repaint();
        };
        cb.onAutoAudition = [this]() { triggerBrowserAutoAuditionForTesting(); };
        cb.onStopAudition = [this]() { stopBrowserAudition(); };
        cb.onClose = [this]() {
            stopBrowserAudition();
            repaint();
        };
        cb.onSavePatch = [this](const juce::String &name, const juce::String &) {
            juce::String msg;
            proc_.writeCurrentProgram(name.isEmpty() ? proc_.getCurrentProgramDisplayName() : name,
                                      proc_.getCurrentCategory(), false, msg);
            if (patchBrowser_ != nullptr)
                patchBrowser_->reload();
        };
        cb.onSavePatchAs = [this](const juce::String &name, const juce::String &) {
            juce::String msg;
            const auto target = name.isEmpty() ? (proc_.getCurrentProgramDisplayName() + " Copy") : name;
            proc_.writeCurrentProgram(target, proc_.getCurrentCategory(), false, msg);
            if (patchBrowser_ != nullptr)
                patchBrowser_->reload();
        };
        cb.onRevertPatch = [this]() { proc_.revertCurrentPatch(); repaint(); };
        cb.onInitPatch = [this]() { proc_.loadSoundInit(); repaint(); };
        cb.onMutatePatch = [this](float amt) { proc_.mutateCurrentPatch(amt); repaint(); };
        cb.onCopyPatch = [this]() { proc_.copyPatchToClipboard(); };
        cb.onPastePatch = [this]() { proc_.pastePatchFromClipboard(); repaint(); };
        cb.onCreateUserBank = [this](const juce::String &name) { proc_.createUserBankFolder(name); };
        cb.onRescan = [this]() {
            proc_.rescanUserBanks();
            proc_.syncPatchBankManager();
        };
        cb.onImportFiles = [this]() {
            suiteFileChooser_ = std::make_unique<juce::FileChooser>("Import Patch / Bank (.syx, .mid, .fxp, .zip)",
                proc_.programFolder(), "*.syx;*.mid;*.fxp;*.zip;*.oamnl3");
            juce::Component::SafePointer<OpenAmNl3Editor> safe(this);
            suiteFileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                [safe](const juce::FileChooser &fc) {
                    if (safe == nullptr) return;
                    const auto f = fc.getResult();
                    juce::String sum;
                    if (f.existsAsFile() && safe->proc_.importAnyPatchFile(f, sum)) {
                        safe->showTransientLcd("Imported", f.getFileNameWithoutExtension());
                        if (safe->patchBrowser_ != nullptr)
                            safe->patchBrowser_->reload();
                    }
                });
        };
        cb.onExportSyx = [this]() {
            const auto stem = suite::WavDragButton::sanitizeStem(proc_.getCurrentProgramDisplayName(), "Program");
            suiteFileChooser_ = std::make_unique<juce::FileChooser>("Export Program SysEx (.syx)",
                proc_.sysexExportFolder().getChildFile(stem + ".syx"), "*.syx");
            juce::Component::SafePointer<OpenAmNl3Editor> safe(this);
            suiteFileChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                [safe](const juce::FileChooser &fc) {
                    if (safe == nullptr) return;
                    const auto f = fc.getResult();
                    juce::String warn;
                    if (f != juce::File())
                        safe->proc_.exportCurrentProgramSyx(f, warn);
                });
        };
        cb.onExportZip = [this]() {
            const auto stem = suite::WavDragButton::sanitizeStem(proc_.getCurrentProgramDisplayName(), "Program");
            suiteFileChooser_ = std::make_unique<juce::FileChooser>("Export Portable Pack (.zip)",
                proc_.programFolder().getChildFile(stem + ".zip"), "*.zip");
            juce::Component::SafePointer<OpenAmNl3Editor> safe(this);
            suiteFileChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                [safe](const juce::FileChooser &fc) {
                    if (safe == nullptr) return;
                    const auto f = fc.getResult();
                    if (f != juce::File())
                        safe->proc_.exportCurrentBankZip(f);
                });
        };

        patchBrowser_ = std::make_unique<suite::PatchBrowserComponent>(proc_.patchBankManager(), std::move(cb));
        patchBrowser_->setTheme(suite::ToolbarTheme::forTheme(uiTheme_, nl3ui::col::chassisRed));
        addChildComponent(*patchBrowser_);
    }

    const bool nextVis = !patchBrowser_->isVisible();
    if (!nextVis)
        stopBrowserAudition();
    if (nextVis) {
        proc_.syncPatchBankManager();
        patchBrowser_->reload();
        patchBrowser_->setCurrentPatchUri(proc_.currentPatchUri(), proc_.isPatchDirty());
    }
    patchBrowser_->setVisible(nextVis);
    resized();
    if (nextVis)
        patchBrowser_->toFront(true);
}

void OpenAmNl3Editor::openExtendedSettingsOverlay()
{
    stopBrowserAudition();
    if (patchBrowser_ != nullptr)
        patchBrowser_->setVisible(false);

    if (settingsDialog_ != nullptr && settingsDialog_->isVisible()) {
        settingsDialog_->setVisible(false);
        return;
    }
    if (settingsDialog_ != nullptr) {
        settingsDialog_->setSettings(proc_.getExtendedSettings());
        settingsDialog_->setTheme(suite::ToolbarTheme::forTheme(uiTheme_, nl3ui::col::chassisRed));
        settingsDialog_->setVisible(true);
        resized();
        settingsDialog_->toFront(true);
        return;
    }

    suite::ExtendedSettingsDialog::Callbacks cb;
    cb.onSettingsChanged = [this](const suite::ExtendedSettings &s) {
        proc_.applyExtendedSettings(s);
        applyUiPreferencesFromSettings(s);
    };
    cb.onSaveDefaults = [this]() {
        proc_.saveDefaultPreferences();
        showTransientLcd("Preferences", "Saved Defaults");
    };
    cb.onLoadScala = [this](const juce::File &f) {
        if (proc_.loadScalaFile(f))
            showTransientLcd("Scala Loaded", f.getFileNameWithoutExtension());
    };
    cb.onLoadKbm = [this](const juce::File &f) {
        if (proc_.loadKbmFile(f))
            showTransientLcd("KBM Loaded", f.getFileNameWithoutExtension());
    };
    cb.onLoadTun = [this](const juce::File &f) {
        if (proc_.loadTunFile(f))
            showTransientLcd("TUN Loaded", f.getFileNameWithoutExtension());
    };
    cb.onResetTuning = [this]() {
        proc_.resetMicrotuning();
        showTransientLcd("Tuning", "Reset to 12-TET");
    };
    cb.onSaveCcProfile = [this](const juce::File &f) { proc_.midiCc.saveProfile(f); };
    cb.onLoadCcProfile = [this](const juce::File &f) { proc_.midiCc.loadProfile(f); };

    suite::HardwareRomInfo hwInfo;
    hwInfo.isHardwareEmulator = false;

    suite::ExtendedSettingsCapabilities caps;
    caps.showSafetyBuffer = false;
    caps.showTurboMidi = false;
    caps.showMulticore = false;
    caps.showOpenGl = false;
    caps.showAuthenticDac = false;
    caps.hasPanelQuality = true;
    caps.maxQualityIndex = 1;
    settingsDialog_ = std::make_unique<suite::ExtendedSettingsDialog>(
        proc_.getExtendedSettings(), &proc_.midiCc, &proc_.mtsClient(), hwInfo, std::move(cb), "OpenAM-NL3", caps);
    settingsDialog_->setTheme(suite::ToolbarTheme::forTheme(uiTheme_, nl3ui::col::chassisRed));
    addAndMakeVisible(*settingsDialog_);
    resized();
    settingsDialog_->toFront(true);
}

void OpenAmNl3Editor::setBrowserOverlayVisible(bool visible)
{
    if (visible) {
        if (patchBrowser_ == nullptr || !patchBrowser_->isVisible())
            openPatchBrowserOverlay();
        return;
    }
    stopBrowserAudition();
    if (patchBrowser_ != nullptr)
        patchBrowser_->setVisible(false);
}

void OpenAmNl3Editor::setSettingsOverlayVisible(bool visible)
{
    if (visible) {
        if (settingsDialog_ == nullptr || !settingsDialog_->isVisible())
            openExtendedSettingsOverlay();
        return;
    }
    if (settingsDialog_ != nullptr)
        settingsDialog_->setVisible(false);
}
