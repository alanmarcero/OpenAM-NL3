/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
#pragma once
#include "PluginProcessor.h"
#include "WindowSize.h"
#include "suite/ExtendedSettingsDialog.h"
#include "suite/PatchBrowserComponent.h"
#include "suite/SuiteToolbar.h"
#include "ui/EditViews.h"
#include "ui/Look.h"
#include "ui/Render.h"
#include <array>
#include <memory>
#include <vector>

class OpenAmNl3Editor final : public juce::AudioProcessorEditor,
                              public juce::SettableTooltipClient,
                              public juce::FileDragAndDropTarget,
                              private juce::Timer
{
public:
    explicit OpenAmNl3Editor(OpenAmNl3Processor &p);
    ~OpenAmNl3Editor() override;

    void paint(juce::Graphics &g) override;
    void resized() override;
    void mouseMove(const juce::MouseEvent &e) override;
    void mouseExit(const juce::MouseEvent &e) override;
    void mouseDown(const juce::MouseEvent &e) override;
    void mouseDrag(const juce::MouseEvent &e) override;
    void mouseUp(const juce::MouseEvent &e) override;
    void mouseDoubleClick(const juce::MouseEvent &e) override;
    void mouseWheelMove(const juce::MouseEvent &e, const juce::MouseWheelDetails &wheel) override;
    bool keyPressed(const juce::KeyPress &key) override;
    bool keyStateChanged(bool isKeyDown) override;
    void focusLost(FocusChangeType cause) override;
    bool isInterestedInFileDrag(const juce::StringArray &files) override;
    void filesDropped(const juce::StringArray &files, int x, int y) override;

    // Deterministic hooks for headless snapshot & verification harness (tools/snapshot.cpp)
    void setFrozenForSnapshot(bool freeze);
    void setActivePage(int page);
    void setEditTab(int tab);
    void setLcdOverride(const juce::String &l1, const juce::String &l2);
    void setMorphAssignModeForSnapshot(int morphGroup);
    void setDemoPulseLevels(float lfo1, float lfo2, float modEnv, float midiIn);
    void setDemoControllersForSnapshot(float pitch, float mod, uint64_t notesLo, uint64_t notesHi);
    void setBrowserOverlayVisible(bool visible);
    bool isBrowserOverlayVisible() const noexcept;
    void triggerBrowserAutoAuditionForTesting();
    bool syncQwertyState(const std::function<bool(int)> &isKeyDown, juce::ModifierKeys mods);
    void setSettingsOverlayVisible(bool visible);
    juce::Point<float> panelPtToEditorPt(juce::Point<float> panelPx) const noexcept;
    void formatPitch7Seg(juce::String &out) const;
    int topChromeHeight() const noexcept { return suite::SuiteToolbar::kBarHeight; }
    int bottomChromeHeight() const noexcept { return hoverBarEnabled_ ? suite::HoverInfoBar::kBarHeight : 0; }
    int totalHeightForScale(float scale) const noexcept;
    static juce::Rectangle<float> pitchStickSlotPx() noexcept;
    static juce::Rectangle<float> modWheelSlotPx() noexcept;
    static juce::Point<float> keyCenterPx(int key0to48) noexcept;
    bool isTooltipsEnabled() const noexcept { return tooltipsEnabled_; }
    bool hasActiveTooltipWindow() const noexcept { return tooltipWindow_ != nullptr; }
    nl3ui::EditViewsPanel &editPanel() noexcept { return editViews_; }
    suite::PatchBrowserComponent *patchBrowserForTesting() noexcept { return patchBrowser_.get(); }
    suite::ExtendedSettingsDialog *settingsDialogForTesting() noexcept { return settingsDialog_.get(); }
    std::vector<int> collectFrontReachableParamIds() const;

private:
    struct EncoderDef
    {
        juce::Point<float> centerMm;
        int morphSlot; // 0..25
        nl3ui::RingColorClass colorClass;
        nl3ui::EncoderScale scale;
        const char *label;
        const char *shiftLabel; // optional
        int shiftBoolParam;     // optional param toggled on Shift+click
        bool hasShiftLed;
        float radiusScale = 1.0f;
    };

    struct TopKnobDef
    {
        juce::Point<float> centerMm;
        int paramId;
        const char *label;
        bool masterWedge;
        int shiftToggleParam;
    };

    struct ButtonDef
    {
        juce::Point<float> centerMm;
        nl3ui::ButtonStyle style;
        int actionId;
        int primaryParamId;     // for right-click Lock/CC/Value (-1 if UI action)
        const char *capLabel;
        const char *tooltip;
    };

    void timerCallback() override;
    void buildControlDefs();
    void ensureStaticCache(float physScale);
    void paintStaticFrontLayer(juce::Graphics &g);
    void paintDynamicTopBar(juce::Graphics &g, juce::Rectangle<float> clipMm);
    void paintDynamicFrontBody(juce::Graphics &g, juce::Rectangle<float> clipMm);
    void paintDynamicPerformanceDeck(juce::Graphics &g, juce::Rectangle<float> clipPanelPx);
    void repaintPanelMm(juce::Rectangle<float> mmRect);
    void repaintPanelPx(juce::Rectangle<float> pxRect);

    juce::Point<float> panelPxFromEvent(const juce::MouseEvent &e) const noexcept;
    juce::Point<float> panelPosFromEvent(const juce::MouseEvent &e) const noexcept;
    juce::Rectangle<int> panelMmToScreenRect(juce::Rectangle<float> mmRect) const;
    juce::Rectangle<int> actionButtonScreenRect(int actionId) const;
    void applyTooltipsEnabled(bool enabled, bool persistSettings);
    static int hitKeybedNote(juce::Point<float> pxPt, int &outVel) noexcept;
    static float modWheelFromY(float py) noexcept;
    static float pitchStickFromX(float pxX, bool fine) noexcept;
    void stopBrowserAudition();
    bool isTextEntryActive() const noexcept;
    bool isOverlayBlockingKeys() const noexcept;
    void releaseAllPerformanceInputs();
    int resolveBaseEncoderParam(int encIdx) const noexcept;
    int resolveEncoderParam(int encIdx) const noexcept;
    int resolveTopKnobParam(int knobIdx) const noexcept;
    void syncStackAutoEnable(int stackVal);
    int hitEncoder(juce::Point<float> mm) const noexcept;
    int hitTopKnob(juce::Point<float> mm) const noexcept;
    int hitButton(juce::Point<float> mm) const noexcept;
    bool hitLcd(juce::Point<float> mm) const noexcept;
    bool hitRotaryDial(juce::Point<float> mm) const noexcept;

    void handleButtonClick(const ButtonDef &b, bool shiftHeld);
    void showProgramBrowserMenu();
    void openPatchBrowserOverlay();
    void openExtendedSettingsOverlay();
    void applyScalePreset(float scaleOrFit);
    void applyUiPreferencesFromSettings(const suite::ExtendedSettings &s);
    void updateHoverInfoForParam(int pid, const juce::String &fallbackDesc = {});
    void showWriteDialog();
    void showImportDialog();
    void showInitMenu();
    void showClockMenu();
    void showSynthMenu();
    void showUnisonModelMenu(juce::Rectangle<int> at);
    void showTransientLcd(const juce::String &l1, const juce::String &l2);
    void showPitchStickLcd(float bend);
    void showModWheelLcd(float norm01);
    void computeLcdLines(juce::String &l1, juce::String &l2) const;

    OpenAmNl3Processor &proc_;
    nl3ui::Look look_;
    nl3ui::EditViewsPanel editViews_;
    std::unique_ptr<suite::SuiteToolbar> suiteToolbar_;
    suite::HoverInfoBar hoverInfoBar_;
    std::unique_ptr<suite::PatchBrowserComponent> patchBrowser_;
    std::unique_ptr<suite::ExtendedSettingsDialog> settingsDialog_;
    std::unique_ptr<juce::TooltipWindow> tooltipWindow_;
    juce::ComponentBoundsConstrainer constrainer_;
    std::unique_ptr<juce::FileChooser> suiteFileChooser_;

    juce::Image bgCache_;
    float bgCacheScale_ = 0.0f;
    bool qwertyCaptureEnabled_ = false;
    bool scrollWheelEnabled_ = true;
    bool hoverBarEnabled_ = true;
    bool keyboardVisible_ = true;
    suite::UiTheme uiTheme_ = suite::UiTheme::Original;

    std::vector<EncoderDef> encoders_;
    std::vector<TopKnobDef> topKnobs_;
    std::vector<ButtonDef> buttons_;

    int uiPage_ = 0;          // 0 = FRONT, 1 = EDIT
    int morphAssignGrp_ = -1; // -1 = normal play, 0..3 = Wheel/AT/Vel/Kbd morph assign latched
    bool shiftLatched_ = false;
    bool monitorMode_ = false;
    int copiedKnobVal_ = -1;
    bool tooltipsEnabled_ = true;

    int hoveredEnc_ = -1;
    int hoveredTopKnob_ = -1;
    int hoveredBtn_ = -1;
    bool hoveredLcd_ = false;
    bool hoveredDial_ = false;
    bool hoveredPitch_ = false;
    bool hoveredMod_ = false;
    int pressedBtn_ = -1;
    bool auditionNoteHeld_ = false;
    int activeMouseNote_ = -1;
    std::array<bool, 24> qwertyHeld_ = {};

    // Active drag state
    enum class DragKind : uint8_t { None = 0, Encoder, TopKnob, RotaryDial, PitchStick, ModWheel, Keybed };
    DragKind dragKind_ = DragKind::None;
    int dragIdx_ = -1;
    int dragParamId_ = -1;
    float dragStartY_ = 0.0f;
    float dragLastY_ = 0.0f;
    float dragFracAccum_ = 0.0f;
    float dragMovedPx_ = 0.0f;
    int dragStartVal_ = 0;
    bool dragPendingShiftToggle_ = false;
    float modDragStartY_ = 0.0f;
    float modDragStartVal_ = 0.0f;
    float dialAngleRad_ = 0.45f;
    std::array<float, 26> encCapAngles_{};
    bool gestureOpen_ = false;

    // LCD transient parameter readout
    juce::String lcdTempL1_;
    juce::String lcdTempL2_;
    int lcdTempTicks_ = 0;
    bool inCtor_ = true;
    bool frozenSnapshot_ = false;
    float demoLfo1_ = 0.0f;
    float demoLfo2_ = 0.0f;
    float demoModEnv_ = 0.0f;
    float demoMidiIn_ = 0.0f;
    float demoPitch_ = 0.0f;
    float demoMod_ = 0.0f;
    uint64_t demoNotesLo_ = 0;
    uint64_t demoNotesHi_ = 0;
    float liveLfoPhase1_ = 0.0f;
    float liveLfoPhase2_ = 0.0f;
    bool auditionActive_ = false;
    uint64_t auditionGen_ = 0;

    // Dirty-tracking state for timerCallback() so idle UI and single-knob automation do zero full-panel repaints
    uint64_t lastUiParamHash_ = 0;
    uint32_t lastMidiCcRev_ = 0;
    uint8_t lastMuteMask_ = 0;
    bool lastComparing_ = false;
    int lastUnisonModel_ = -1;
    int lastAbSlot_ = -1;
    bool lastCanUndo_ = false;
    bool lastCanRedo_ = false;
    std::array<int, nl3::N_TOTAL_PARAMS> lastParamVals_{};
    bool hasParamVals_ = false;
    bool lastPatchDirty_ = false;
    int lastActiveNotes_ = -1;
    int lastActiveVoices_ = -1;
    uint64_t lastHeldLo_ = 0;
    uint64_t lastHeldHi_ = 0;
    float lastPitchStick_ = 0.0f;
    float lastModWheel_ = 0.0f;
    float lastMorphWheel_ = -1.0f;
    float lastMorphAtouch_ = -1.0f;
    float lastMorphVel_ = -1.0f;
    float lastMorphKbd_ = -1.0f;
    int lastArpStep_ = -1;
    bool lastChordLearn_ = false;
    bool lastStackLearn_ = false;
    int lastLfo1Step_ = -1;
    int lastLfo2Step_ = -1;
    bool lastMidiLed_ = false;
    bool lastModEnvLed_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OpenAmNl3Editor)
};
