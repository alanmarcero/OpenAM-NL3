/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
#include "PluginEditor.h"

OpenAmNl3Editor::OpenAmNl3Editor(OpenAmNl3Processor &p)
    : AudioProcessorEditor(&p), proc_(p)
{
    setSize(1380, 576);
}

void OpenAmNl3Editor::paint(juce::Graphics &g)
{
    g.fillAll(juce::Colour(0xffc61e2b));
    g.setColour(juce::Colours::white);
    g.drawText("OpenAM-NL3 - " + proc_.getCurrentProgramDisplayName(), getLocalBounds(), juce::Justification::centred);
}
