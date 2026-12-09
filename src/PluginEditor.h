/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
#pragma once
#include "PluginProcessor.h"

class OpenAmNl3Editor final : public juce::AudioProcessorEditor
{
public:
    explicit OpenAmNl3Editor(OpenAmNl3Processor &p);
    ~OpenAmNl3Editor() override = default;
    void paint(juce::Graphics &g) override;
    void resized() override {}

private:
    OpenAmNl3Processor &proc_;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OpenAmNl3Editor)
};
