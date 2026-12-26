/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
// Complete 3-view EDIT page covering all 220 parameters, 16-step Arp Mask, 24-note Chord/Stack editor, and Globals.
#pragma once
#include "PluginProcessor.h"
#include "Render.h"
#include <array>
#include <functional>
#include <vector>

namespace nl3ui
{

class EditViewsPanel final : public juce::Component, public juce::SettableTooltipClient
{
public:
    enum class ControlKind : uint8_t { Knob = 0, Toggle, Choice, MorphCell, Category, TooltipToggle };

    struct ControlItem
    {
        juce::Rectangle<float> bounds;
        ControlKind kind = ControlKind::Knob;
        int paramId = -1;
        juce::String label;
        bool bipolar = false;
    };

    EditViewsPanel(OpenAmNl3Processor &proc,
                   std::function<void(const juce::String &, const juce::String &)> lcdNotify,
                   std::function<void()> onTooltipsChanged);
    ~EditViewsPanel() override;

    void setActiveTab(int tabIndex);
    int activeTab() const noexcept { return activeTab_; }
    void setTooltipsEnabled(bool enabled);
    bool tooltipsEnabled() const noexcept { return tooltipsEnabled_; }
    void setHoverCallback(std::function<void(int, const juce::String &)> fn) { onHoverParam_ = std::move(fn); }
    void refreshFromProcessor();

    void paint(juce::Graphics &g) override;
    void mouseMove(const juce::MouseEvent &e) override;
    void mouseExit(const juce::MouseEvent &e) override;
    void mouseDown(const juce::MouseEvent &e) override;
    void mouseDrag(const juce::MouseEvent &e) override;
    void mouseUp(const juce::MouseEvent &e) override;
    void mouseDoubleClick(const juce::MouseEvent &e) override;
    void mouseWheelMove(const juce::MouseEvent &e, const juce::MouseWheelDetails &wheel) override;

    // For snapshot automated reachability verification: returns all unique ParamIds reachable across all 3 EDIT views.
    std::vector<int> collectAllReachableParamIds();

private:
    struct ActionBtn
    {
        juce::Rectangle<float> bounds;
        juce::String label;
        int actionId = 0; // 100+ tab, 200+ morph copy/paste/clear, 300+ arp mask, 400+ chord/stack
        bool active = false;
    };

    struct KeyRect
    {
        juce::Rectangle<float> bounds;
        int semitoneOffset = 0; // relative to C4 (0..24)
        bool isBlack = false;
    };

    void rebuildLayout();
    void buildView1();
    void buildView2();
    void buildView3();

    void drawTabBar(juce::Graphics &g);
    void ensureStaticCache(float physScale);
    void drawView1Frames(juce::Graphics &g);
    void drawView2Frames(juce::Graphics &g);
    void drawView3Frames(juce::Graphics &g);
    void drawControls(juce::Graphics &g);
    void drawArpMaskGrid(juce::Graphics &g);
    void drawChordEditor(juce::Graphics &g);

    int hitControl(juce::Point<float> p) const noexcept;
    int hitAction(juce::Point<float> p) const noexcept;
    int hitMaskStep(juce::Point<float> p) const noexcept;
    int hitPianoKey(juce::Point<float> p) const noexcept;
    void handleAction(int actionId);
    void handlePianoClick(int semitone);

    OpenAmNl3Processor &proc_;
    std::function<void(const juce::String &, const juce::String &)> lcdNotify_;
    std::function<void()> onTooltipsChanged_;
    std::function<void(int, const juce::String &)> onHoverParam_;

    int activeTab_ = 0;
    bool tooltipsEnabled_ = true;
    int hoveredCtrl_ = -1;
    int hoveredAction_ = -1;
    int draggingCtrl_ = -1;
    float dragStartY_ = 0.0f;
    int dragStartVal_ = 0;
    bool gestureOpen_ = false;
    int activeParamGesture_ = -1;

    // Morph group clipboard for Copy/Paste in View 2
    std::array<int, nl3::N_MORPH_SLOTS> morphClipboard_ = {};
    bool hasMorphClipboard_ = false;

    // Layout tables rebuilt per view (all coordinates in 1840x768 panel space, relative to this component at y=282)
    std::vector<ControlItem> controls_;
    std::vector<ActionBtn> actions_;
    std::array<juce::Rectangle<float>, 16> maskStepRects_ = {};
    std::vector<KeyRect> pianoKeys_;
    juce::Rectangle<float> maskLenRect_;
    juce::Image staticBgCache_;
    int staticCacheTab_ = -1;
    float staticCacheScale_ = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EditViewsPanel)
};

} // namespace nl3ui
