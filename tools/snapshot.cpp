/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
// Headless deterministic UI renderer and automated host/state/CC/LockParam/reachability verification tool.
#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "PatchFolderIO.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <iostream>
#include <set>

namespace
{

int gFailures = 0;

void check(bool cond, const juce::String &msg)
{
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        ++gFailures;
    }
}

void savePng(juce::Component &comp, float pixelScale, const juce::File &outFile)
{
    const int w = std::max(1, static_cast<int>(std::round(static_cast<float>(comp.getWidth()) * pixelScale)));
    const int h = std::max(1, static_cast<int>(std::round(static_cast<float>(comp.getHeight()) * pixelScale)));
    juce::Image img(juce::Image::ARGB, w, h, true);
    {
        juce::Graphics g(img);
        g.addTransform(juce::AffineTransform::scale(pixelScale));
        comp.paintEntireComponent(g, false);
    }
    outFile.getParentDirectory().createDirectory();
    outFile.deleteFile();
    juce::FileOutputStream fos(outFile);
    check(fos.openedOk(), "Could not open output PNG: " + outFile.getFullPathName());
    if (fos.openedOk()) {
        juce::PNGImageFormat png;
        check(png.writeImageToStream(img, fos), "PNG encode failed: " + outFile.getFullPathName());
    }
}

void runAutomatedHostAndUiChecks(OpenAmNl3Processor &proc, OpenAmNl3Editor &ed, const juce::File &tmpRoot)
{
    // Extended Settings shows no control for a field the engine never reads, on any tab
    {
        const juce::StringArray unreadRows{"HW Safety Buffer:", "Turbo MIDI (vs Authentic 31.25 kbps UART)",
                                           "CPU Multicore Processing", "OpenGL UI Acceleration (restart editor)",
                                           "Authentic Hardware DAC Character"};
        int unreadShown = 0;
        std::function<void(juce::Component &)> countUnread = [&](juce::Component &c) {
            if (auto *b = dynamic_cast<juce::Button *>(&c); b != nullptr && unreadRows.contains(b->getButtonText()))
                ++unreadShown;
            if (auto *l = dynamic_cast<juce::Label *>(&c); l != nullptr && unreadRows.contains(l->getText()))
                ++unreadShown;
            if (auto *tabs = dynamic_cast<juce::TabbedComponent *>(&c)) {
                for (int i = 0; i < tabs->getNumTabs(); ++i)
                    countUnread(*tabs->getTabContentComponent(i));
                return;
            }
            for (auto *child : c.getChildren())
                countUnread(*child);
        };
        ed.setSettingsOverlayVisible(true);
        juce::StringArray qualItems;
        std::function<void(juce::Component &)> collectCombos = [&](juce::Component &c) {
            if (auto *cb = dynamic_cast<juce::ComboBox *>(&c)) {
                int idx = 0;
                while (idx < cb->getNumItems()) {
                    qualItems.add(cb->getItemText(idx));
                    ++idx;
                }
            }
            if (auto *tabs = dynamic_cast<juce::TabbedComponent *>(&c)) {
                int idx = 0;
                while (idx < tabs->getNumTabs()) {
                    collectCombos(*tabs->getTabContentComponent(idx));
                    ++idx;
                }
                return;
            }
            const auto &kids = c.getChildren();
            std::for_each(kids.begin(), kids.end(), [&](juce::Component *child) { collectCombos(*child); });
        };
        countUnread(ed);
        collectCombos(ed);
        ed.setSettingsOverlayVisible(false);
        check(unreadShown == 0, "Extended Settings shows " + juce::String(unreadShown) + " controls the engine never reads");
        check(qualItems.contains("Auto (Panel Quality)") && qualItems.contains("2x High Quality")
                  && !qualItems.contains("4x High Quality"),
              "Extended Settings lists Auto/1x/2x quality options and omits unsupported 4x");

        // SUITE-005: default realtimeQuality (-1) follows panel Quality, overrides force 1x/2x, and v1 XML migrates 1 -> -1.
        juce::XmlElement v1("OpenAMExtendedSettings");
        v1.setAttribute("version", 1);
        v1.setAttribute("realtimeQuality", 1);
        juce::XmlElement v2("OpenAMExtendedSettings");
        v2.setAttribute("version", 2);
        v2.setAttribute("realtimeQuality", 1);
        suite::ExtendedSettings migrated, explicit2x;
        migrated.fromXml(&v1);
        explicit2x.fromXml(&v2);
        auto renderQual = [&](int rtQual, int panelQual) {
            auto qp = std::make_unique<OpenAmNl3Processor>();
            qp->setTestProgramFolder(tmpRoot.getChildFile("QualPrograms"));
            qp->setPlayConfigDetails(0, 2, 48000.0, 256);
            qp->prepareToPlay(48000.0, 256);
            qp->loadSoundInit();
            qp->setParamFromUi(nl3::P_QUALITY, panelQual);
            auto s = qp->getExtendedSettings();
            s.rt.vintageDrift = 0.0f;
            s.rt.unisonModel = 0;
            s.rt.realtimeQuality = rtQual;
            qp->applyExtendedSettings(s, false);
            juce::AudioBuffer<float> b(2, 256);
            juce::MidiBuffer on;
            on.addEvent(juce::MidiMessage::noteOn(1, 96, juce::uint8(110)), 0);
            b.clear();
            qp->processBlock(b, on);
            return std::vector<float>(b.getReadPointer(0), b.getReadPointer(0) + 256);
        };
        const auto autoStd = renderQual(-1, 0);
        const auto autoHq = renderQual(-1, 1);
        const auto force1x = renderQual(0, 1);
        const auto force2x = renderQual(1, 0);
        check(proc.getExtendedSettings().rt.realtimeQuality == -1 && migrated.rt.realtimeQuality == -1
                  && explicit2x.rt.realtimeQuality == 1 && autoStd != autoHq && force1x == autoStd && force2x == autoHq,
              "Realtime Quality defaults to Auto (Panel Quality), migrates v1, and forces 1x/2x overrides");
    }

    // The toolbar LIM button is lit exactly when the safety limiter is on, after a click or a restored state
    {
        suite::SuiteToolbar *bar = nullptr;
        std::function<void(juce::Component &)> findBar = [&](juce::Component &c) {
            if (auto *t = dynamic_cast<suite::SuiteToolbar *>(&c))
                bar = t;
            for (auto *child : c.getChildren())
                findBar(*child);
        };
        findBar(ed);
        juce::TextButton *lim = nullptr, *prev = nullptr;
        if (bar != nullptr)
            for (auto *child : bar->getChildren())
                if (auto *b = dynamic_cast<juce::TextButton *>(child)) {
                    if (b->getTitle() == "Safety Limiter")
                        lim = b;
                    if (b->getTitle() == "Previous Patch")
                        prev = b;
                }
        check(lim != nullptr && prev != nullptr, "Toolbar must have the Safety Limiter and Previous Patch buttons");
        if (lim != nullptr && prev != nullptr) {
            const auto rt = proc.getExtendedSettings().rt;
            auto staleLim = [&] {
                const bool lit = lim->findColour(juce::TextButton::buttonColourId) != prev->findColour(juce::TextButton::buttonColourId);
                return lit != (lim->getButtonText() != "LIM:-");
            };
            int stale = 0;
            for (int click = 0; click < 4; ++click) {
                lim->onClick();
                stale += staleLim() ? 1 : 0;
            }
            for (const int mode : {0, 1, rt.limiterMode}) {
                bar->setMasterState(rt.masterVolumeDb, mode, rt.lockMasterSection);
                stale += staleLim() ? 1 : 0;
            }
            check(stale == 0, "LIM button colour is stale in " + juce::String(stale) + " of 7 states");
        }
    }

    // Switch parameters show and parse their mode names in hosts
    {
        auto switchText = [&](const char *pid, float v) {
            auto *p = proc.apvts.getParameter(pid);
            return p != nullptr ? p->getText(v, 32) : juce::String();
        };
        check(switchText("filt_mode", 0.0f) == "Single" && switchText("filt_mode", 1.0f) == "Multi"
                  && switchText("menv_mode", 0.0f) == "A/D" && switchText("menv_mode", 1.0f) == "A/R"
                  && switchText("clock_source", 0.0f) == "Host Sync" && switchText("quality", 1.0f) == "HQ 2x"
                  && switchText("aenv_exp_atk", 1.0f) == "Exp",
              "Switch parameters must show their mode names, not Off/On: filt_mode 1 = " + switchText("filt_mode", 1.0f));
        auto *filtMode = proc.apvts.getParameter("filt_mode");
        check(filtMode != nullptr && filtMode->getValueForText("Multi") == 1.0f && filtMode->getValueForText("Single") == 0.0f,
              "Switch parameters must parse their mode names");

        // ATC1-c11: Enter Value formatted text round-trip & bipolar +0 Value menu stops + TooltipWindow sync.
        proc.setParamFromUi(nl3::P_OSC2_COARSE, 64);
        check(proc.midiCc.formattedValueText("osc2_coarse") == "+0 st",
              "Enter Value prefills '+0 st' for osc2_coarse at 64");
        check(proc.midiCc.applyTextValue("osc2_coarse", "12") && proc.getEffectiveParamValue(nl3::P_OSC2_COARSE) == 76,
              "Entering '12' on osc2_coarse sets +12 st (raw 76)");
        check(proc.midiCc.applyTextValue("osc2_coarse", "0") && proc.getEffectiveParamValue(nl3::P_OSC2_COARSE) == 64,
              "Entering '0' on osc2_coarse sets +0 st (raw 64)");
        check(proc.midiCc.applyTextValue("osc2_fine", "0") && proc.getEffectiveParamValue(nl3::P_OSC2_FINE) == 64,
              "Entering '0' on osc2_fine sets +0.0c (raw 64)");
        check(proc.midiCc.applyTextValue("lfo1_amt", "5.0") && proc.getEffectiveParamValue(nl3::P_LFO1_AMT) == 64,
              "Entering '5.0' on lfo1_amt sets ~5.03 (raw 64)");
        check(proc.midiCc.applyTextValue("m_whl_filt_freq1", "+46")
                  && proc.getEffectiveParamValue(nl3::morphParamId(nl3::MORPH_WHEEL, nl3::MS_FILT_FREQ1)) == 46,
              "Entering '+46' on morph slot sets +46");

        for (const char *bipId : {"osc2_coarse", "osc2_fine", "m_whl_filt_freq1", "master_tune_cent"}) {
            juce::PopupMenu valMenu;
            std::vector<float> vals;
            proc.midiCc.addValueMenuItems(valMenu, bipId, vals);
            const auto *bp = proc.apvts.getParameter(bipId);
            const bool hasZero = bp != nullptr && std::any_of(vals.begin(), vals.end(), [bp](float n) {
                const auto t = bp->getText(n, 32).trim();
                return t == "+0 st" || t == "+0.0c" || t == "+0" || t == "+0c";
            });
            check(hasZero, juce::String("Bipolar Value menu includes +0 center stop for ") + bipId);
        }

        // TooltipWindow toggling via ExtendedSettingsDialog synchronizes editor, TooltipWindow, and EditViewsPanel.
        juce::ToggleButton *showTipsBtn = nullptr;
        std::function<void(juce::Component &)> findShowTips = [&](juce::Component &c) {
            if (auto *tb = dynamic_cast<juce::ToggleButton *>(&c); tb != nullptr && tb->getButtonText() == "Show Tooltips")
                showTipsBtn = tb;
            if (auto *tabs = dynamic_cast<juce::TabbedComponent *>(&c)) {
                for (int i = 0; i < tabs->getNumTabs(); ++i)
                    findShowTips(*tabs->getTabContentComponent(i));
                return;
            }
            for (auto *child : c.getChildren())
                findShowTips(*child);
        };
        ed.setSettingsOverlayVisible(true);
        findShowTips(ed);
        check(showTipsBtn != nullptr, "ExtendedSettingsDialog exposes Show Tooltips toggle");
        if (showTipsBtn != nullptr) {
            showTipsBtn->setToggleState(false, juce::sendNotificationSync);
            check(!ed.isTooltipsEnabled() && !ed.hasActiveTooltipWindow() && !ed.editPanel().tooltipsEnabled(),
                  "Unchecking Show Tooltips destroys TooltipWindow and syncs EditViewsPanel");
            showTipsBtn->setToggleState(true, juce::sendNotificationSync);
            check(ed.isTooltipsEnabled() && ed.hasActiveTooltipWindow() && ed.editPanel().tooltipsEnabled(),
                  "Re-checking Show Tooltips recreates TooltipWindow and syncs EditViewsPanel");
        }
        ed.setSettingsOverlayVisible(false);
    }

    // Shift+RUN opens the Arp edit view and keeps Arp clock sync (manual pp. 99, 101)
    {
        ed.setActivePage(0);
        const int syncBefore = proc.getEffectiveParamValue(nl3::P_ARP_SYNC);
        const auto runPt = ed.panelPtToEditorPt({84.8f * nl3ui::MM, 55.5f * nl3ui::MM});
        const auto now = juce::Time::getCurrentTime();
        const juce::MouseEvent shiftClick(juce::Desktop::getInstance().getMainMouseSource(), runPt,
                                          juce::ModifierKeys(juce::ModifierKeys::shiftModifier | juce::ModifierKeys::leftButtonModifier),
                                          juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f,
                                          &ed, &ed, now, runPt, now, 1, false);
        ed.mouseDown(shiftClick);
        ed.mouseUp(shiftClick);
        check(proc.getEffectiveParamValue(nl3::P_ARP_SYNC) == syncBefore && proc.uiPage.load() == 1 && proc.editSubTab.load() == 2,
              "Shift+RUN must open the Arp edit view: arp_sync " + juce::String(syncBefore) + " -> "
                  + juce::String(proc.getEffectiveParamValue(nl3::P_ARP_SYNC)) + ", page " + juce::String(proc.uiPage.load()));
        proc.setParamFromUi(nl3::P_ARP_SYNC, syncBefore);
        ed.setActivePage(0);
        ed.setEditTab(0);
    }

    // A restored state leaves every switch parameter at exactly the saved 0 or 1
    {
        std::vector<juce::AudioProcessorParameter *> switches;
        for (auto *p : proc.getParameters())
            if (dynamic_cast<juce::AudioParameterBool *>(p) != nullptr)
                switches.push_back(p);
        std::vector<float> saved;
        for (auto *p : switches) {
            saved.push_back(p->getValue());
            p->setValueNotifyingHost(1.0f);
        }
        juce::MemoryBlock switchState;
        proc.getStateInformation(switchState);
        for (auto *p : switches)
            p->setValue(0.6f);
        proc.setStateInformation(switchState.getData(), static_cast<int>(switchState.getSize()));
        int stuck = 0;
        for (auto *p : switches)
            stuck += p->getValue() != 1.0f ? 1 : 0;
        check(stuck == 0, juce::String(stuck) + " of " + juce::String(static_cast<int>(switches.size()))
                              + " switch parameters keep a raw value after a state restore");
        for (size_t i = 0; i < switches.size(); ++i)
            switches[i]->setValueNotifyingHost(saved[i]);
    }

    // The Osc 2 pitch LED shows both Dual Sine pitches and KBT Off kHz with two decimals (manual pp. 68-69)
    {
        const int ids[7] = {nl3::P_OSC2_WAVE, nl3::P_OSC2_PARTIAL, nl3::P_OSC2_CARRIER_PITCH, nl3::P_OSC2_MOD_PITCH,
                            nl3::P_OSC2_KBT_OFF, nl3::P_OSC2_COARSE, nl3::P_OSC2_FINE};
        int saved[7];
        for (int i = 0; i < 7; ++i)
            saved[i] = proc.getEffectiveParamValue(ids[i]);
        auto pitchLed = [&](int partial, int carrier, int mod, int kbtOff, int coarse) {
            proc.setParamFromUi(nl3::P_OSC2_WAVE, 5);
            proc.setParamFromUi(nl3::P_OSC2_PARTIAL, partial);
            proc.setParamFromUi(nl3::P_OSC2_CARRIER_PITCH, carrier);
            proc.setParamFromUi(nl3::P_OSC2_MOD_PITCH, mod);
            proc.setParamFromUi(nl3::P_OSC2_KBT_OFF, kbtOff);
            proc.setParamFromUi(nl3::P_OSC2_COARSE, coarse);
            proc.setParamFromUi(nl3::P_OSC2_FINE, 64);
            juce::String s;
            ed.formatPitch7Seg(s);
            return s;
        };
        const auto semi = pitchLed(0, 12, 0, 0, 64);
        const auto subPartial = pitchLed(1, 13, 23, 0, 64);
        const auto halfPartial = pitchLed(1, 13, 26, 0, 64);
        const auto kbt = pitchLed(0, 12, 0, 1, 84);
        std::printf("    pitch LED: semitone '%s', partial -2 '%s', partial 1.5 '%s', KBT Off C6 '%s'\n", semi.toRawUTF8(),
                    subPartial.toRawUTF8(), halfPartial.toRawUTF8(), kbt.toRawUTF8());
        check(semi == "0.-19" && subPartial == "1.-2" && halfPartial == "1.1." && kbt == "1.05",
              "Osc 2 pitch LED must read 0.-19, 1.-2, 1.1. and 1.05");
        for (int i = 0; i < 7; ++i)
            proc.setParamFromUi(ids[i], saved[i]);
    }

    // The A>B label fits its button in Verdana (the Windows default font), and the toolbar fits at 50% zoom
    {
        juce::Component *bar = nullptr;
        for (auto *child : ed.getChildren())
            if (dynamic_cast<suite::SuiteToolbar *>(child) != nullptr)
                bar = child;
        juce::TextButton *abCopy = nullptr;
        if (bar != nullptr)
            for (auto *child : bar->getChildren())
                if (auto *b = dynamic_cast<juce::TextButton *>(child); b != nullptr && b->getTitle() == "Copy A/B")
                    abCopy = b;
        check(abCopy != nullptr, "Toolbar has a Copy A/B button");
        if (bar != nullptr && abCopy != nullptr) {
            // Count overlapping pairs and squeezed-out controls.
            auto layoutFaults = [&]() {
                int count = 0;
                const auto kids = bar->getChildren();
                for (int i = 0; i < kids.size(); ++i) {
                    if (!kids[i]->isVisible())
                        continue;
                    if (kids[i]->getWidth() <= 0)
                        ++count;
                    for (int j = i + 1; j < kids.size(); ++j)
                        if (kids[j]->isVisible() && kids[i]->getBounds().intersects(kids[j]->getBounds()))
                            ++count;
                }
                return count;
            };
            const auto savedBounds = bar->getBounds();
            const int faultsNow = layoutFaults();
            bar->setSize(nl3ui::PANEL_W / 2, bar->getHeight());
            const int faultsSmall = layoutFaults();
            // Same font, indents and 0.7 minimum squash as LookAndFeel_V2::drawButtonText.
            const float fontH = std::min(16.0f, static_cast<float>(abCopy->getHeight()) * 0.6f);
            const int indent = std::min(juce::roundToInt(fontH * 0.6f), 2 + std::min(abCopy->getWidth(), abCopy->getHeight()) / 4);
            const float need = juce::GlyphArrangement::getStringWidth(juce::Font(juce::FontOptions("Verdana", fontH, juce::Font::plain)), "A>B") * 0.7f;
            const int room = abCopy->getWidth() - 2 * indent;
            std::printf("    A>B label needs %.1f px of %d px (button %d x %d); toolbar layout faults: %d now, %d at 50%% zoom\n",
                        static_cast<double>(need), room, abCopy->getWidth(), abCopy->getHeight(), faultsNow, faultsSmall);
            check(need <= static_cast<float>(room) && faultsSmall <= faultsNow,
                  "Toolbar: the A>B label fits in Verdana and the controls still fit at 50% zoom");
            bar->setBounds(savedBounds);
        }
    }

    // HoverInfoBar shows the plugin version from VERSION (via JucePlugin_VersionString)
    {
        const auto &kids = ed.getChildren();
        const auto it = std::find_if(kids.begin(), kids.end(), [](juce::Component *child) {
            return dynamic_cast<suite::HoverInfoBar *>(child) != nullptr;
        });
        suite::HoverInfoBar *hoverBar = nullptr;
        if (it != kids.end())
            hoverBar = dynamic_cast<suite::HoverInfoBar *>(*it);
        juce::String actualVersion;
        if (hoverBar != nullptr)
            actualVersion = hoverBar->versionText();
        const juce::String expectedVersion = "v" JucePlugin_VersionString;
        std::printf("    HoverInfoBar version: '%s'\n", actualVersion.toRawUTF8());
        check(hoverBar != nullptr && actualVersion == expectedVersion && expectedVersion.length() >= 6,
              "HoverInfoBar must show version " + expectedVersion);
    }

    // A right-click on a knob opens its menu at the knob, not at the panel edge
    {
        ed.setActivePage(0);
        juce::PopupMenu::dismissAllActiveMenus();
        const auto knobPt = ed.panelPtToEditorPt({140.5f * nl3ui::MM, 86.6f * nl3ui::MM});
        const float radius = ed.panelPtToEditorPt({152.7f * nl3ui::MM, 86.6f * nl3ui::MM}).x - knobPt.x;
        const auto now = juce::Time::getCurrentTime();
        const juce::MouseEvent rightClick(juce::Desktop::getInstance().getMainMouseSource(), knobPt,
                                          juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier),
                                          juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f,
                                          &ed, &ed, now, knobPt, now, 1, false);
        ed.mouseDown(rightClick);
        auto &desktop = juce::Desktop::getInstance();
        const auto *menu = desktop.getNumComponents() > 0 ? desktop.getComponent(desktop.getNumComponents() - 1) : nullptr;
        const auto knobScreen = ed.localPointToGlobal(knobPt);
        std::printf("    knob menu at %d,%d; knob at %.0f,%.0f, radius %.0f\n", menu != nullptr ? menu->getScreenX() : -1,
                    menu != nullptr ? menu->getScreenY() : -1, static_cast<double>(knobScreen.x),
                    static_cast<double>(knobScreen.y), static_cast<double>(radius));
        check(menu != nullptr && std::abs(static_cast<float>(menu->getScreenX()) - knobScreen.x) <= radius
                  && std::abs(static_cast<float>(menu->getScreenY()) - knobScreen.y) <= radius,
              "A knob's right-click menu opens at the knob");
        juce::PopupMenu::dismissAllActiveMenus();
    }

    // The longest finite amp release through the Post-FX delay and reverb at their maximums ends within the tail
    {
        const double tail = proc.getTailLengthSeconds();
        const double release = nl3::tables::envTimeSeconds(126); // 127 holds the note (manual p. 80).
        const double sr = 48000.0;
        suite::PostFxRack fx;
        fx.prepare(sr);
        suite::PostFxRack::Params fxp;
        fxp.enabled = true;
        fxp.delayOn = true;
        fxp.delayDiv = 5; // A half note at 30 BPM clamps to the 1.9 s maximum.
        fxp.delayFeedback = 0.88f;
        fxp.delayDamp = 0.0f;
        fxp.delayMix = 1.0f;
        fxp.reverbOn = true;
        fxp.reverbSize = 0.95f;
        fxp.reverbDamp = 0.0f;
        fxp.reverbMix = 1.0f;
        // 120 Hz fits whole cycles into both delay taps (1.9 s and 1.425 s), so the echoes add in phase.
        const int noteOff = static_cast<int>(2.0 * sr);
        const int total = static_cast<int>((2.0 + tail + 5.0) * sr);
        const double releasePerSample = std::log(1.0e-3) / (release * sr);
        std::vector<float> l(512), r(512);
        int lastLoud = 0;
        for (int start = 0; start < total; start += 512) {
            const int n = std::min(512, total - start);
            for (int i = 0; i < n; ++i) {
                const int s = start + i;
                const double env = s < noteOff ? 1.0 : std::exp(releasePerSample * (s - noteOff));
                const auto x = static_cast<float>(env * std::sin(2.0 * juce::MathConstants<double>::pi * 120.0 * s / sr));
                l[static_cast<size_t>(i)] = x;
                r[static_cast<size_t>(i)] = x;
            }
            fx.process(l.data(), r.data(), n, fxp, 30.0);
            for (int i = 0; i < n; ++i)
                if (std::max(std::abs(l[static_cast<size_t>(i)]), std::abs(r[static_cast<size_t>(i)])) >= 1.0e-3f)
                    lastLoud = start + i;
        }
        const double ring = (lastLoud - noteOff) / sr;
        std::printf("    tail: a %.1f s release through the Post-FX falls below -60 dBFS %.1f s after note-off; tail %.0f s\n",
                    release, ring, tail);
        check(ring < tail, "The longest finite release through the Post-FX delay and reverb ends within the tail");
    }

    // 1. Factory banks loaded cleanly (128 + 128 = 256)
    check(proc.getNumBanks() >= 2, "Expected at least 2 embedded factory banks");
    check(proc.getBankSize(0) == 128, "Bank 1 must have 128 programs");
    check(proc.getBankSize(1) == 128, "Bank 2 must have 128 programs");

    // 2. PREV / NEXT / BANK stepping and wrapping
    proc.selectBankAndSlot(0, 0);
    proc.stepProgram(-1);
    check(proc.getCurrentSlotIndex() == 127, "PREV from 0 must wrap to 127");
    proc.stepProgram(1);
    check(proc.getCurrentSlotIndex() == 0, "NEXT from 127 must wrap to 0");
    proc.stepBank(1);
    check(proc.getCurrentBankIndex() == 1 && proc.getCurrentSlotIndex() == 0, "BANK+ must jump to Bank 2 slot 0");
    proc.selectBankAndSlot(0, 0);

    // 3. Lock Param immunity across Program Change & Init + MIDI CC override precedence
    const juce::String cutoffId = proc.paramIdAt(nl3::P_FILT_FREQ1);
    proc.setParamFromUi(nl3::P_FILT_FREQ1, 77);
    proc.midiCc.setLocked(cutoffId, true);
    proc.selectBankAndSlot(0, 5);
    check(proc.getEffectiveParamValue(nl3::P_FILT_FREQ1) == 77,
          "Locked parameter must survive Program Change untouched");
    proc.loadSoundInit();
    check(proc.getEffectiveParamValue(nl3::P_FILT_FREQ1) == 77,
          "Locked parameter must survive Sound Init untouched");
    proc.midiCc.setLocked(cutoffId, false);

    // Assign user CC 74 -> P_FILT_RES (overrides hardware CC 74 = Filter Freq1!)
    proc.prepareToPlay(48000.0, 256);
    proc.setParamFromUi(nl3::P_FILT_FREQ1, 50);
    proc.setParamFromUi(nl3::P_FILT_RES, 10);
    proc.midiCc.assignCc(proc.paramIdAt(nl3::P_FILT_RES), 74);
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 74, 127), 0);
    proc.processBlock(audio, midi);
    check(proc.getEffectiveParamValue(nl3::P_FILT_RES) == 127, "User-mapped CC 74 must drive mapped parameter");
    check(proc.getEffectiveParamValue(nl3::P_FILT_FREQ1) == 50, "User-mapped CC 74 must suppress hardware CC 74");
    proc.midiCc.assignCc(proc.paramIdAt(nl3::P_FILT_RES), -1);

    // 3b. Interactive MIDI Learn: CC 120/121/123 ignored, CC 64 learned & applied immediately (superseding hwCcOverride_), flushHostNotification(), unlearn
    {
        const juce::String learnId = proc.paramIdAt(nl3::P_FILT_FREQ1);
        proc.setParamFromUi(nl3::P_FILT_FREQ1, 60);
        // Set a prior hardware CC 74 override to prove newly learned CC supersedes it cleanly.
        midi.clear();
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 74, 30), 0);
        proc.processBlock(audio, midi);
        check(proc.getEffectiveParamValue(nl3::P_FILT_FREQ1) == 30, "Hardware CC 74 sets initial hwCcOverride_");

        proc.midiCc.startLearn(learnId);
        check(proc.midiCc.isLearning(learnId) && proc.midiCc.learningDisplayName().isNotEmpty(),
              "MIDI Learn arms parameter with friendly display name");

        midi.clear();
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 120, 0), 0);
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 121, 0), 4);
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 123, 0), 8);
        proc.processBlock(audio, midi);
        check(proc.midiCc.isLearning(learnId) && proc.midiCc.assignment(learnId) == -1,
              "Channel mode CCs 120/121/123 never hijack armed MIDI Learn");

        midi.clear();
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 64, 110), 0);
        proc.processBlock(audio, midi);
        check(!proc.midiCc.isLearning() && proc.midiCc.assignment(learnId) == 64,
              "MIDI Learn captures CC 64 through processBlock");
        check(proc.getEffectiveParamValue(nl3::P_FILT_FREQ1) == 110,
              "MIDI Learn immediately applies incoming CC value and supersedes prior hwCcOverride_");
        check(proc.midiCc.flushHostNotification() && !proc.midiCc.flushHostNotification(),
              "flushHostNotification() fires once after MIDI Learn capture");

        proc.midiCc.assignCc(learnId, -1);
        midi.clear();
        proc.processBlock(audio, midi);
        check(proc.midiCc.assignment(learnId) == -1 && proc.getEffectiveParamValue(nl3::P_FILT_FREQ1) == 60,
              "MIDI Unlearn clears binding and restores APVTS parameter value");

        // Editor-anchored MIDI Learn banner attaches to OpenAmNl3Editor and Escape cancels cleanly
        const int kidsBefore = ed.getNumChildComponents();
        proc.midiCc.startLearn(learnId, &ed.editPanel());
        check(proc.midiCc.isLearning(learnId) && ed.getNumChildComponents() == kidsBefore + 1,
              "MIDI Learn banner attaches to OpenAmNl3Editor from EditViewsPanel anchor");
        check(ed.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey))
                  && !proc.midiCc.isLearning()
                  && ed.getNumChildComponents() == kidsBefore,
              "Escape cancels MIDI Learn and detaches banner cleanly");
    }

    // 4. Full state round-trip (APVTS + MidiCcMapping + Lock Param + Arp Mask + Chord Memory)
    proc.setParamFromUi(nl3::P_NL2_UNISON, 1);
    proc.setParamFromUi(nl3::P_NL2_STACK, 12);
    proc.setParamFromUi(nl3::P_NL2_SPREAD, 85);
    proc.setArpMaskFromUi(0xA55A, 12);
    std::array<int8_t, nl3::MAX_CHORD_NOTES> chord = {0, 0, 7, 12};
    proc.setChordMemoryFromUi(4, chord);
    proc.midiCc.assignCc(proc.paramIdAt(nl3::P_OSCMOD_AMT), 21);
    proc.midiCc.setLocked(proc.paramIdAt(nl3::P_NL2_STACK), true);
    juce::MemoryBlock stateBlob;
    proc.getStateInformation(stateBlob);

    auto proc2 = std::make_unique<OpenAmNl3Processor>();
    proc2->setTestProgramFolder(tmpRoot.getChildFile("Programs"));
    proc2->setStateInformation(stateBlob.getData(), static_cast<int>(stateBlob.getSize()));
    check(proc2->getEffectiveParamValue(nl3::P_NL2_STACK) == 12, "State round-trip NL2 Stack failed");
    check(proc2->getEffectiveParamValue(nl3::P_NL2_SPREAD) == 85, "State round-trip NL2 Spread failed");
    check(proc2->getArpMask() == 0xA55A && proc2->getArpMaskLen() == 12, "State round-trip Arp Mask failed");
    check(proc2->getChordCount() == 4 && proc2->getChordPositions()[2] == 7, "State round-trip Chord Memory failed");
    check(proc2->midiCc.assignment(proc2->paramIdAt(nl3::P_OSCMOD_AMT)) == 21, "State round-trip MidiCcMapping failed");
    check(proc2->midiCc.isLocked(proc2->paramIdAt(nl3::P_NL2_STACK)), "State round-trip Lock Param failed");

    // 4a. lockMasterSection preserves master volume & limiter across setStateInformation()
    {
        auto extLocked = proc2->getExtendedSettings();
        extLocked.rt.lockMasterSection = true;
        extLocked.rt.masterVolumeDb = -6.0f;
        extLocked.rt.limiterMode = 2;
        proc2->applyExtendedSettings(extLocked, false);
        proc2->setParamFromUi(nl3::P_MASTER_VOL, 42);
        proc2->setStateInformation(stateBlob.getData(), static_cast<int>(stateBlob.getSize()));
        const auto after = proc2->getExtendedSettings();
        check(after.rt.lockMasterSection
                  && std::abs(after.rt.masterVolumeDb - (-6.0f)) < 0.01f
                  && after.rt.limiterMode == 2
                  && proc2->getEffectiveParamValue(nl3::P_MASTER_VOL) == 42,
              "lockMasterSection must preserve master volume & limiter across setStateInformation()");

        const juce::File w1 = proc2->renderPreviewWav();
        const juce::int64 sz1 = w1.getSize();
        const juce::File w2 = proc2->renderPreviewWav();
        check(w1.existsAsFile() && w2 == w1 && sz1 > 44 && w2.getSize() == sz1,
              "renderPreviewWav must overwrite cleanly without duplicating bytes");
        w2.deleteFile();
    }

#if JUCE_MAC
    check(proc.lastSessionForTesting().standaloneSettingsFile()
              == juce::File("~/Library/Application Support/OpenAM-NL3.settings"),
          "LastSessionState must check the settings file the Standalone app writes");
#endif

    for (const char *validator : {"auval", "auvaltool", "pluginval", "vst3plugintesthost"})
        check(suite::LastSessionState::isPluginHelperProcessName(validator),
              juce::String("LastSessionState must stay off in ") + validator);
    check(suite::LastSessionState::isPluginHelperProcessName("python")
              && suite::LastSessionState::isPluginHelperProcessName("python3")
              && suite::LastSessionState::isPluginHelperProcessName("python3.12")
              && suite::LastSessionState::isPluginHelperProcessName("pythonw"),
          "LastSessionState must stay off in Python hosts");

    // 4b. Last-session restart persistence (simulated DAW reset / Standalone restart in isolated temp file)
    {
        const juce::File sessionFile = tmpRoot.getChildFile("last-state-test.bin");
        {
            auto pA = std::make_unique<OpenAmNl3Processor>();
            pA->setTestProgramFolder(tmpRoot.getChildFile("Programs"));
            pA->lastSessionForTesting().enableForTesting(sessionFile);
            pA->selectBankAndSlot(1, 7);
            pA->setParamFromUi(nl3::P_FILT_FREQ1, 113);
            pA->setParamFromUi(nl3::P_FILT_RES, 91);
            pA->setParamFromUi(nl3::P_NL2_UNISON, 1);
            pA->setParamFromUi(nl3::P_NL2_STACK, 10);
            pA->toggleSectionMuteBit(nl3::MUTE_OSC2);
            check(pA->lastSessionForTesting().isDirty(), "LastSessionState must mark dirty after patch/param edit");
        } // destructor flushes sessionFile automatically

        check(sessionFile.existsAsFile(), "LastSessionState must write state file on restart/shutdown");

        auto pB = std::make_unique<OpenAmNl3Processor>();
        pB->setTestProgramFolder(tmpRoot.getChildFile("Programs"));
        pB->lastSessionForTesting().enableForTesting(sessionFile);
        check(pB->getCurrentBankIndex() == 1 && pB->getCurrentSlotIndex() == 7,
              "Restart must recall last bank and patch slot");
        check(pB->getEffectiveParamValue(nl3::P_FILT_FREQ1) == 113,
              "Restart must recall edited patch filter cutoff");
        check(pB->getEffectiveParamValue(nl3::P_FILT_RES) == 91,
              "Restart must recall edited patch filter resonance");
        check(pB->getEffectiveParamValue(nl3::P_NL2_STACK) == 10,
              "Restart must recall edited NL2 Unison Stack");
        check((pB->getSectionMuteMask() & nl3::MUTE_OSC2) != 0,
              "Restart must recall section mute mask");
    }

    // 5. Isolated WRITE (.oamnl3 + sibling NL3 SysEx/.syx + extended warning) & zip IMPORT
    juce::String writeMsg;
    check(proc.writeCurrentProgram("Test Stack 12", 7, true, writeMsg), "writeCurrentProgram failed");
    check(writeMsg.contains("NL2 Unison"), "Exporting NL2 Unison program to .syx must report extended-feature warning");
    check(proc.programFolder().getChildFile("Test Stack 12.oamnl3").existsAsFile(), "Missing .oamnl3 file");
    check(proc.sysexExportFolder().getChildFile("Test Stack 12.syx").existsAsFile(), "Missing sibling .syx file");

    // Test zip import via pfio::importFiles into isolated folder
    const juce::File zipFile = tmpRoot.getChildFile("ImportedPack.zip");
    {
        juce::ZipFile::Builder zb;
        zb.addFile(proc.sysexExportFolder().getChildFile("Test Stack 12.syx"), 0, "Test Stack 12.syx");
        juce::FileOutputStream zos(zipFile);
        check(zb.writeToStream(zos, nullptr), "Could not build test zip");
    }
    const auto impRes = pfio::importFiles({zipFile}, proc.programFolder(), ".syx;.mid;.oamnl3", true);
    check(impRes.added == 1, "Zip IMPORT must extract 1 .syx into isolated bank folder");
    proc.rescanUserBanks();
    check(proc.getNumBanks() >= 3, "User bank must appear after WRITE + zip IMPORT");

    // 6. 100% parameter reachability across EDIT Views 1-3 (all 220 params!)
    const auto editReachable = ed.editPanel().collectAllReachableParamIds();
    check(static_cast<int>(editReachable.size()) == nl3::N_TOTAL_PARAMS,
          "EDIT views must expose 100% of all " + juce::String(nl3::N_TOTAL_PARAMS)
          + " params, got " + juce::String(static_cast<int>(editReachable.size())));

    // 6b. Hardware-accurate OS v1.20 LED ring quantization & LFO depth formatting (val >= 1 never reads 0% / LED 0)
    check(nl3ui::valToLedIdx(0, nl3ui::RingColorClass::ZeroOffGreen) == 0,
          "ZeroOffGreen val 0 must light LED 0 (green off)");
    check(nl3ui::valToLedIdx(1, nl3ui::RingColorClass::ZeroOffGreen) == 1,
          "ZeroOffGreen val 1 must immediately jump to LED 1 (red active)");
    check(nl3ui::valToLedIdx(127, nl3ui::RingColorClass::ZeroOffGreen) == 14,
          "ZeroOffGreen val 127 must reach LED 14");
    check(nl3ui::valToLedIdx(63, nl3ui::RingColorClass::BipolarCenterGreen) == 6
              && nl3ui::valToLedIdx(64, nl3ui::RingColorClass::BipolarCenterGreen) == 7
              && nl3ui::valToLedIdx(65, nl3ui::RingColorClass::BipolarCenterGreen) == 8,
          "BipolarCenterGreen must uniquely light center LED 7 at 64");
    check(nl3::formatParamValue(nl3::P_LFO1_AMT, 0) == "0.00"
              && nl3::formatParamValue(nl3::P_LFO1_AMT, 1) == "0.07"
              && nl3::formatParamValue(nl3::P_LFO1_AMT, 127) == "10.0",
          "LFO1 Amount must format as hardware 0.00..9.92 / 10.0 (never 0% when active)");
    check(nl3::formatParamValue(nl3::P_LFO2_AMT, 1) == "0.07",
          "LFO2 Amount val 1 must format as 0.07");

    // 7. Worst-case 16-char LCD fit across scales 1.0, 0.75, 0.5, 0.4
    ed.setLcdOverride("WWWWWWWWWWWWWWWW", "8888888888888888");
    for (const float sc : {1.0f, 0.75f, 0.50f, 0.40f}) {
        ed.setSize(static_cast<int>(std::round(nl3ui::PANEL_W * sc)), ed.totalHeightForScale(sc));
        juce::Image testImg(juce::Image::ARGB, ed.getWidth(), ed.getHeight(), true);
        juce::Graphics tg(testImg);
        ed.paintEntireComponent(tg, false);
    }

    // 8. Wooden Pitch Stick, Stone Mod Wheel, Unison Analog Button, and 49-key Fatar Keybed interaction checks
    ed.setSize(nl3ui::PANEL_W, ed.totalHeightForScale(1.0f));
    auto makeMouse = [&](juce::Point<float> panelPos,
                         juce::ModifierKeys mods = juce::ModifierKeys::leftButtonModifier) {
        const auto pos = ed.panelPtToEditorPt(panelPos);
        const auto src = juce::Desktop::getInstance().getMainMouseSource();
        return juce::MouseEvent(src, pos, mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                &ed, &ed, juce::Time::getCurrentTime(), pos,
                                juce::Time::getCurrentTime(), 1, false);
    };

    // 8a. Pitch Stick zero-dead-zone exponential drag + spring-return on mouseUp & focusLost
    const auto stickSlot = OpenAmNl3Editor::pitchStickSlotPx();
    ed.mouseDown(makeMouse({stickSlot.getCentreX() + 4.0f, stickSlot.getCentreY()}));
    const float microBend = proc.getTelemetry().pitchStick;
    check(microBend > 0.02f && microBend < 0.25f, "Pitch Stick has zero dead zone and fine center vibrato slope");
    ed.mouseDrag(makeMouse({stickSlot.getCentreX() + 42.0f, stickSlot.getCentreY()}));
    check(proc.getTelemetry().pitchStick > 0.95f, "Pitch Stick full right drag reaches +1.0");
    ed.mouseDrag(makeMouse({stickSlot.getCentreX() - 42.0f, stickSlot.getCentreY()}));
    check(proc.getTelemetry().pitchStick < -0.95f, "Pitch Stick full left drag reaches -1.0");
    ed.mouseUp(makeMouse({stickSlot.getCentreX() - 42.0f, stickSlot.getCentreY()}));
    check(std::abs(proc.getTelemetry().pitchStick) < 0.001f, "Pitch Stick springs back to exact 0.0 on mouseUp");
    ed.mouseDown(makeMouse({stickSlot.getCentreX() + 30.0f, stickSlot.getCentreY()}));
    ed.mouseUp(makeMouse({stickSlot.getCentreX() + 30.0f, stickSlot.getCentreY()}, juce::ModifierKeys::rightButtonModifier));
    check(proc.getTelemetry().pitchStick > 0.5f, "Secondary right-button mouseUp does not snap active Pitch Stick drag");
    ed.mouseUp(makeMouse({stickSlot.getCentreX() + 30.0f, stickSlot.getCentreY()}, juce::ModifierKeys::leftButtonModifier));
    check(std::abs(proc.getTelemetry().pitchStick) < 0.001f, "Left-button mouseUp snaps Pitch Stick to 0.0");
    ed.mouseDown(makeMouse({stickSlot.getCentreX() + 30.0f, stickSlot.getCentreY()}));
    ed.focusLost(juce::Component::focusChangedDirectly);
    check(std::abs(proc.getTelemetry().pitchStick) < 0.001f, "Pitch Stick springs back to 0.0 on focusLost");

    // 8b. Stone Mod Wheel 1:1 drag, hold position, mouse-wheel accumulation, and double-click reset
    const auto wheelSlot = OpenAmNl3Editor::modWheelSlotPx();
    ed.mouseDown(makeMouse({wheelSlot.getCentreX(), wheelSlot.getY() + 16.0f}));
    ed.mouseUp(makeMouse({wheelSlot.getCentreX(), wheelSlot.getY() + 16.0f}));
    check(proc.getTelemetry().modWheel > 0.98f, "Stone Mod Wheel top click maps 1:1 to 1.0 and holds position");
    ed.mouseDoubleClick(makeMouse(wheelSlot.getCentre()));
    check(std::abs(proc.getTelemetry().modWheel) < 0.001f, "Stone Mod Wheel double-click resets to 0.0");
    juce::MouseWheelDetails wd{};
    wd.deltaY = 1.0f;
    ed.mouseWheelMove(makeMouse(wheelSlot.getCentre(), juce::ModifierKeys()), wd);
    ed.mouseWheelMove(makeMouse(wheelSlot.getCentre(), juce::ModifierKeys()), wd);
    check(std::abs(proc.getTelemetry().modWheel - 0.10f) < 0.005f, "Stone Mod Wheel scroll accumulates ticks");
    ed.mouseDoubleClick(makeMouse(wheelSlot.getCentre()));

    // 8b-unison. Front-panel ANALOG button defaults to model 1 (Analog 60%) and cycles 1 -> 2 -> 0 -> 1
    check(proc.getExtendedSettings().rt.unisonModel == 1,
          "New processor instance must default unisonModel to 1 (Analog 60%)");
    const juce::Point<float> analogBtnPx{195.0f * nl3ui::MM, 55.5f * nl3ui::MM};
    ed.mouseDown(makeMouse(analogBtnPx));
    ed.mouseUp(makeMouse(analogBtnPx));
    check(proc.getExtendedSettings().rt.unisonModel == 2,
          "First ANALOG button click must cycle unisonModel 1 -> 2 (Analog Full)");
    ed.mouseDown(makeMouse(analogBtnPx));
    ed.mouseUp(makeMouse(analogBtnPx));
    check(proc.getExtendedSettings().rt.unisonModel == 0,
          "Second ANALOG button click must cycle unisonModel 2 -> 0 (Classic)");
    ed.mouseDown(makeMouse(analogBtnPx));
    ed.mouseUp(makeMouse(analogBtnPx));
    check(proc.getExtendedSettings().rt.unisonModel == 1,
          "Third ANALOG button click must cycle unisonModel 0 -> 1 (Analog 60%)");

    // Verify legacy XML without unisonModel attribute loads Classic (0)
    {
        juce::XmlElement legacyXml("OpenAMExtendedSettings");
        legacyXml.setAttribute("version", 1);
        suite::ExtendedSettings legacyS;
        check(legacyS.rt.unisonModel == 1, "Default ExtendedSettings unisonModel must be 1");
        legacyS.fromXml(&legacyXml);
        check(legacyS.rt.unisonModel == 0, "Legacy XML without unisonModel must load Classic (0)");
    }

    // 8c. All 49 keys (white + Fatar-offset black keys) press, light up, and release cleanly
    const std::array<int, 49> allKeys = [&] {
        std::array<int, 49> a{};
        std::generate(a.begin(), a.end(), [n = 0]() mutable { return n++; });
        return a;
    }();
    std::for_each(allKeys.begin(), allKeys.end(), [&](int k) {
        const auto pt = OpenAmNl3Editor::keyCenterPx(k);
        const int midi = 36 + k;
        ed.mouseDown(makeMouse(pt));
        const auto t = proc.getTelemetry();
        const bool lit = (midi < 64) ? ((t.heldNotesLo & (1ULL << midi)) != 0)
                                     : ((t.heldNotesHi & (1ULL << (midi - 64))) != 0);
        check(lit, "Keybed press activates MIDI note " + juce::String(midi));
        ed.mouseUp(makeMouse(pt));
    });
    const auto clearedTel = proc.getTelemetry();
    check(clearedTel.heldNotesLo == 0 && clearedTel.heldNotesHi == 0, "Keybed release leaves zero hung notes");

    // 8d. Wave 2: Keyboard collapse mid-drag, QWERTY Cmd-release + Browser guard, and Browser Audition stop-on-close
    {
        ed.mouseDown(makeMouse(OpenAmNl3Editor::keyCenterPx(24)));
        check((proc.getTelemetry().heldNotesLo & (1ULL << 60)) != 0, "Keybed press holds MIDI 60 before keyboard hide");
        auto kbSettings = proc.getExtendedSettings();
        kbSettings.keyboardVisible = false;
        proc.applyExtendedSettings(kbSettings);
        ed.setSettingsOverlayVisible(true);
        ed.setSettingsOverlayVisible(false);
        // Trigger UI settings sync by toggling keyboard back via ExtendedSettings + editor refresh
        ed.focusLost(juce::Component::focusChangedDirectly);
        kbSettings.keyboardVisible = true;
        kbSettings.qwertyCaptureEnabled = true;
        proc.applyExtendedSettings(kbSettings);
        OpenAmNl3Editor qwEd(proc);
        qwEd.setSize(nl3ui::PANEL_W, qwEd.totalHeightForScale(1.0f));

        // Hold 'Q' (MIDI 60), then hold Command while releasing 'Q' -> must NOT strand MIDI 60!
        qwEd.syncQwertyState([](int kc) { return kc == 'Q'; }, juce::ModifierKeys());
        check((proc.getTelemetry().heldNotesLo & (1ULL << 60)) != 0, "QWERTY 'Q' activates MIDI 60");
        qwEd.syncQwertyState([](int) { return false; }, juce::ModifierKeys::commandModifier);
        check(proc.getTelemetry().heldNotesLo == 0, "Releasing QWERTY key while Command is held must still send noteOff");

        // Patch Browser visible blocks QWERTY note-play and Left/Right program stepping
        const int slotBefore = proc.getCurrentSlotIndex();
        qwEd.setBrowserOverlayVisible(true);
        check(qwEd.isBrowserOverlayVisible(), "Patch Browser opens cleanly");
        qwEd.syncQwertyState([](int kc) { return kc == 'Q'; }, juce::ModifierKeys());
        check(proc.getTelemetry().heldNotesLo == 0, "QWERTY typing while Patch Browser is visible triggers zero notes");
        qwEd.keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
        check(proc.getCurrentSlotIndex() == slotBefore, "Right arrow while Patch Browser is visible does not step synth program");

        // Browser auto-audition triggers Note 60 on the audio engine and Escape closes browser + releases Note 60 immediately
        proc.prepareToPlay(48000.0, 256);
        juce::AudioBuffer<float> audAudio(2, 256);
        juce::MidiBuffer audMidi;
        proc.processBlock(audAudio, audMidi); // Drain prior UI command queue from tests 1..8c
        qwEd.triggerBrowserAutoAuditionForTesting();
        audMidi.clear();
        proc.processBlock(audAudio, audMidi);
        check((proc.getTelemetry().heldNotesLo & (1ULL << 60)) != 0, "Browser auto-audition triggers Note 60");
        qwEd.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        audMidi.clear();
        proc.processBlock(audAudio, audMidi);
        check(!qwEd.isBrowserOverlayVisible() && proc.getTelemetry().heldNotesLo == 0,
              "Escape closes Patch Browser and stops in-flight Note 60 audition cleanly");

        // Destroying an editor mid-audition also releases Note 60 cleanly
        {
            auto tmpEd = std::make_unique<OpenAmNl3Editor>(proc);
            tmpEd->setBrowserOverlayVisible(true);
            tmpEd->triggerBrowserAutoAuditionForTesting();
            audMidi.clear();
            proc.processBlock(audAudio, audMidi);
            check((proc.getTelemetry().heldNotesLo & (1ULL << 60)) != 0, "Temp editor audition triggers Note 60");
            tmpEd.reset();
            audMidi.clear();
            proc.processBlock(audAudio, audMidi);
            check(proc.getTelemetry().heldNotesLo == 0, "Destroying editor mid-audition releases Note 60 cleanly");
        }

        kbSettings.qwertyCaptureEnabled = false;
        proc.applyExtendedSettings(kbSettings);
    }

    // 9. Phase 0 / 1 / 2 / 3 Commercial Suite & RT-Safety Regression Suite
    {
        // 9a. CC 121 Reset All Controllers must clear midiCc performance overrides & hwCc overrides
        proc.prepareToPlay(48000.0, 256);
        proc.setParamFromUi(nl3::P_FILT_RES, 20);
        proc.midiCc.assignCc(proc.paramIdAt(nl3::P_FILT_RES), 71);
        juce::AudioBuffer<float> audio(2, 256);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 71, 127), 0);
        proc.processBlock(audio, midi);
        check(proc.getEffectiveParamValue(nl3::P_FILT_RES) == 127, "CC 71 override active before CC 121");
        midi.clear();
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 121, 0), 0);
        proc.processBlock(audio, midi);
        check(proc.getEffectiveParamValue(nl3::P_FILT_RES) == 20, "CC 121 must clear midiCc performance overrides");
        proc.midiCc.assignCc(proc.paramIdAt(nl3::P_FILT_RES), -1);

        // 9b. Ignore Incoming Program Change toggle + RT-safe pollPendingAsyncUpdates
        proc.selectBankAndSlot(0, 2);
        auto ext = proc.getExtendedSettings();
        ext.rt.ignoreProgramChange = true;
        proc.applyExtendedSettings(ext);
        midi.clear();
        midi.addEvent(juce::MidiMessage::programChange(1, 9), 0);
        proc.processBlock(audio, midi);
        proc.pollPendingAsyncUpdates();
        check(proc.getCurrentSlotIndex() == 2, "Ignore Program Change must block incoming MIDI PC");
        ext.rt.ignoreProgramChange = false;
        proc.applyExtendedSettings(ext);
        midi.clear();
        midi.addEvent(juce::MidiMessage::programChange(1, 9), 0);
        proc.processBlock(audio, midi);
        proc.pollPendingAsyncUpdates();
        check(proc.getCurrentSlotIndex() == 9, "Enabled MIDI PC must switch slot cleanly via RT-safe poller");

        // 9c. Zero-allocation MidiOutFramer: multi-block SysEx + interleaved 0xF8 realtime + running status
        suite::MidiOutFramer<512> framer;
        std::vector<std::vector<uint8_t>> emitted;
        auto emitFn = [&](const uint8_t *raw, int len, int) {
            emitted.emplace_back(raw, raw + len);
        };
        const uint8_t block1[] = {0xF0, 0x33, 0x00, 0xF8, 0x04, 0x01};
        const uint8_t block2[] = {0x02, 0xF7, 0x90, 60, 100, 64, 90};
        framer.pushBytes(block1, sizeof(block1), 0, emitFn);
        framer.pushBytes(block2, sizeof(block2), 16, emitFn);
        check(emitted.size() == 4, "MidiOutFramer must emit realtime, full multi-block SysEx, and 2 running-status notes");
        check(emitted.size() >= 2 && emitted[0].size() == 1 && emitted[0][0] == 0xF8, "Interleaved 0xF8 realtime emitted intact");
        check(emitted.size() >= 2 && emitted[1].size() == 7 && emitted[1].front() == 0xF0 && emitted[1].back() == 0xF7,
              "Multi-block SysEx framed intact without dropping");
        check(emitted.size() == 4 && emitted[3][0] == 0x90 && emitted[3][1] == 64 && emitted[3][2] == 90,
              "Running status note-on framed cleanly");

        // 9d. Lock-free SpscRing & TripleBuffer verification
        suite::SpscRing<int, 8> ring;
        for (int i = 1; i <= 5; ++i)
            check(ring.push(i), "SpscRing push");
        int popped = 0;
        check(ring.pop(popped) && popped == 1, "SpscRing FIFO pop order");
        suite::TripleBuffer<int> tb(11);
        tb.publish(42);
        check(tb.copyLatest() == 42, "TripleBuffer publishes latest snapshot lock-free");

        // 9e. PatchBankManager: Favorites, Bank drag-reorder, Categories/Tags, Playlists, Hash Dedup, .zip/.fxp, Dirty/Revert, Mutate
        auto &pm = proc.patchBankManager();
        pm.setDatabaseFile(tmpRoot.getChildFile("patch-db-test.json"));
        proc.syncPatchBankManager();
        check(pm.banks().size() >= 2, "PatchBankManager synced embedded factory banks");
        const auto firstBankId = pm.banks()[0].id;
        const auto secondBankId = pm.banks()[1].id;
        check(pm.moveBank(0, 1), "Bank reorder succeeds");
        check(pm.banks()[0].id == secondBankId && pm.banks()[1].id == firstBankId, "Bank order updated");
        const auto favUri = pm.banks()[0].patches[0].uri;
        pm.setFavorite(favUri, true);
        suite::PatchMetaOverlay ov;
        ov.favorite = true;
        ov.author = "Alan";
        ov.tags.add("Warm");
        pm.setMetadata(favUri, ov);
        const auto plId = pm.createPlaylist("Live Set");
        check(pm.addToPlaylist(plId, favUri, 12), "Add patch to playlist with PC 12");
        check(pm.resolvePlaylistProgramChange(plId, 12) == favUri, "Playlist PC 12 resolves to patch URI");

        // Reload DB into fresh PatchBankManager to verify disk persistence
        suite::PatchBankManager pmReload("OpenAM-NL3");
        pmReload.setDatabaseFile(tmpRoot.getChildFile("patch-db-test.json"));
        pmReload.setBanks(pm.banks());
        check(pmReload.isFavorite(favUri), "Favorites persist across DB reload");
        check(pmReload.metadataFor(favUri).author == "Alan", "Metadata overlay persists across DB reload");
        check(pmReload.playlists().size() == 1 && pmReload.resolvePlaylistProgramChange(plId, 12) == favUri,
              "Playlists persist across DB reload");

        // Hash deduplication test
        suite::PatchQueryFilter dedupF;
        dedupF.hideDuplicates = true;
        const auto deduped = pm.query(dedupF);
        suite::PatchQueryFilter allF;
        const auto allP = pm.query(allF);
        check(deduped.size() <= allP.size() && !deduped.empty(), "Hash deduplication query runs cleanly");

        // Zip & FXP round-trip
        const auto zipPath = tmpRoot.getChildFile("pack.zip");
        check(proc.exportCurrentBankZip(zipPath) && zipPath.existsAsFile(), "Portable .zip pack export succeeded");
        juce::MemoryBlock fxpSrc;
        proc.getStateInformation(fxpSrc);
        const auto fxpPath = tmpRoot.getChildFile("test.fxp");
        check(suite::PatchBankManager::writeFxpChunk(fxpPath, 0x4F6E6C33u, "TestFXP", fxpSrc), "FXP write succeeded");
        juce::String readFxpName;
        juce::MemoryBlock readFxpChunk;
        check(suite::PatchBankManager::readFxpChunk(fxpPath, readFxpName, readFxpChunk)
              && readFxpName == "TestFXP" && readFxpChunk == fxpSrc, "FXP chunk round-trip matched");

        // Dirty indicator + Revert + Lock-respecting Mutate + Clipboard Copy/Paste
        proc.selectBankAndSlot(0, 0);
        check(!proc.isPatchDirty(), "Freshly loaded patch is not dirty");
        const int origCut = proc.getEffectiveParamValue(nl3::P_FILT_FREQ1);
        proc.setParamFromUi(nl3::P_FILT_FREQ1, (origCut + 40) % 127);
        check(proc.isPatchDirty(), "Edited patch shows dirty indicator");
        proc.revertCurrentPatch();
        check(!proc.isPatchDirty() && proc.getEffectiveParamValue(nl3::P_FILT_FREQ1) == origCut,
              "Revert restores saved snapshot and clears dirty state");

        proc.setParamFromUi(nl3::P_FILT_RES, 73);
        proc.midiCc.setLocked(proc.paramIdAt(nl3::P_FILT_RES), true);
        proc.mutateCurrentPatch(0.50f, 12345u);
        check(proc.getEffectiveParamValue(nl3::P_FILT_RES) == 73, "Smart Mutate must respect Lock Param");
        proc.midiCc.setLocked(proc.paramIdAt(nl3::P_FILT_RES), false);

        proc.copyPatchToClipboard();
        const int clipCut = proc.getEffectiveParamValue(nl3::P_FILT_FREQ1);
        proc.loadSoundInit();
        check(proc.pastePatchFromClipboard() && proc.getEffectiveParamValue(nl3::P_FILT_FREQ1) == clipCut,
              "Patch clipboard Copy/Paste round-trips cleanly");

        // 9f. Undo/Redo + A/B Compare + ExtendedSettings + Safety Limiter PDC + Scala/TUN + Post-FX + CC Min/Max/Invert
        proc.selectBankAndSlot(0, 0);
        proc.recordUndoSnapshot();
        const int beforeUndo = proc.getEffectiveParamValue(nl3::P_FILT_FREQ1);
        const int mutatedUndo = (beforeUndo + 33) % 127;
        proc.setParamFromUi(nl3::P_FILT_FREQ1, mutatedUndo);
        proc.recordUndoSnapshot();
        check(proc.performUndo() && proc.getEffectiveParamValue(nl3::P_FILT_FREQ1) == beforeUndo, "Undo restores previous value");
        check(proc.performRedo() && proc.getEffectiveParamValue(nl3::P_FILT_FREQ1) == mutatedUndo, "Redo reapplies value");

        // Dual-slot A/B Compare + State round-trip
        proc.selectAbSlot(0);
        proc.setParamFromUi(nl3::P_FILT_FREQ1, 31);
        proc.selectAbSlot(1);
        proc.setParamFromUi(nl3::P_FILT_FREQ1, 109);
        proc.selectAbSlot(0);
        check(proc.getEffectiveParamValue(nl3::P_FILT_FREQ1) == 31, "A/B Compare recalls Slot A");
        proc.selectAbSlot(1);
        check(proc.getEffectiveParamValue(nl3::P_FILT_FREQ1) == 109, "A/B Compare recalls Slot B");

        // ExtendedSettings + Scala + Safety Limiter PDC + Post-FX + CC Min/Max/Invert round-trip
        auto s = proc.getExtendedSettings();
        s.rt.masterTuneA4Hz = 432.0;
        s.rt.velocityCurve = 0.5f;
        s.rt.limiterMode = static_cast<int>(suite::SafetyLimiter::Mode::Lookahead);
        s.rt.postFx.enabled = true;
        s.rt.postFx.reverbOn = true;
        s.rt.postFx.reverbMix = 0.35f;
        s.rt.scaleLockType = static_cast<int>(suite::ScaleLockType::Major);
        s.macros[0].value = 0.75f;
        s.macros[0].targets[0] = {proc.paramIdAt(nl3::P_FILT_RES), 0.25f, false};
        s.qwertyCaptureEnabled = false;
        proc.applyExtendedSettings(s);
        proc.prepareToPlay(48000.0, 256);
        check(proc.getLatencySamples() == suite::SafetyLimiter::kLookaheadSamples,
              "Lookahead safety limiter reports exact 64-sample PDC latency");
        s.rt.zeroLatencyMode = true;
        proc.applyExtendedSettings(s);
        proc.prepareToPlay(48000.0, 256);
        check(proc.getLatencySamples() == 0, "Zero-Latency mode drops safety limiter latency to 0 samples");

        // SoftClip passes a -6 dBFS sine unchanged and holds a +6 dBFS sine at the ceiling
        suite::SafetyLimiter softClip;
        softClip.prepare(48000.0);
        softClip.setMode(suite::SafetyLimiter::Mode::SoftClip);
        std::vector<float> quiet(4800), loud(4800);
        for (size_t i = 0; i < quiet.size(); ++i) {
            quiet[i] = 0.5f * std::sin(juce::MathConstants<float>::twoPi * 1000.0f * static_cast<float>(i) / 48000.0f);
            loud[i] = 4.0f * quiet[i];
        }
        auto quietOut = quiet;
        softClip.process(quietOut.data(), quietOut.data(), static_cast<int>(quietOut.size()));
        softClip.process(loud.data(), loud.data(), static_cast<int>(loud.size()));
        const auto loudRange = juce::FloatVectorOperations::findMinAndMax(loud.data(), static_cast<int>(loud.size()));
        check(quietOut == quiet, "SoftClip limiter passes a -6 dBFS sine unchanged");
        check(std::max(-loudRange.getStart(), loudRange.getEnd()) <= juce::Decibels::decibelsToGain(softClip.ceilingDb()) + 1e-6f,
              "SoftClip limiter holds a +6 dBFS sine at the ceiling");

        // Scala parser + MTS-ESP graceful fallback + SHA-256 / CRC32 checks
        suite::TuningTable tt;
        const std::string scl = "! 12-tet test\nTest 12\n12\n100.0\n200.0\n300.0\n400.0\n500.0\n600.0\n700.0\n800.0\n900.0\n1000.0\n1100.0\n2/1\n";
        check(tt.loadSclText(scl), "Scala .scl parser succeeds");
        check(std::abs(tt.noteToHz(69, &proc.mtsClient()) - 440.0) < 0.05, "Scala A4=440Hz & MTS-ESP fallback");
        // A Scala file without a description has an empty description line
        suite::TuningTable noDesc;
        const std::string sclNoDesc = "! t.scl\n!\n\n 12\n!\n 100.0\n 200.0\n 300.0\n 400.0\n 500.0\n 600.0\n"
                                      " 700.0\n 800.0\n 900.0\n 1000.0\n 1100.0\n 1200.0\n";
        check(noDesc.loadSclText(sclNoDesc)
                  && std::abs(noDesc.noteToHz(72, &proc.mtsClient()) / noDesc.noteToHz(60, &proc.mtsClient()) - 2.0) < 1e-9,
              "Scala .scl parser accepts an empty description line");
        const uint8_t abc[3] = {'a', 'b', 'c'};
        check(suite::sha256Hex(abc, 3) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
              "SHA-256 test vector matches NIST standard");
        check(suite::crc32(abc, 3) == 0x352441C2u, "CRC32 test vector matches IEEE 802.3");

        // CC Min/Max/Invert + state round-trip
        proc.midiCc.assignCc(proc.paramIdAt(nl3::P_OSC1_SHAPE), 16);
        proc.midiCc.setMappingRange(proc.paramIdAt(nl3::P_OSC1_SHAPE), 0.2f, 0.8f, true, 0.0f);
        juce::MemoryBlock fullState;
        proc.getStateInformation(fullState);
        auto procRestored = std::make_unique<OpenAmNl3Processor>();
        procRestored->setTestProgramFolder(tmpRoot.getChildFile("Programs"));
        procRestored->setStateInformation(fullState.getData(), static_cast<int>(fullState.getSize()));
        const auto s2 = procRestored->getExtendedSettings();
        check(std::abs(s2.rt.masterTuneA4Hz - 432.0) < 0.01 && s2.rt.postFx.reverbOn && !s2.qwertyCaptureEnabled,
              "ExtendedSettings round-trip through getStateInformation/setStateInformation");
        check(procRestored->abActiveSlot() == 1, "A/B Compare active slot round-trips through state");
        procRestored->selectAbSlot(0);
        check(procRestored->getEffectiveParamValue(nl3::P_FILT_FREQ1) == 31, "A/B Compare Slot A survives state reload");
        const auto maps2 = procRestored->midiCc.allMappings(true);
        bool foundRange = false;
        for (const auto &m : maps2) {
            if (m.paramId == procRestored->paramIdAt(nl3::P_OSC1_SHAPE) && m.cc == 16 && m.invert && std::abs(m.minNorm - 0.2f) < 0.01f)
                foundRange = true;
        }
        check(foundRange, "MIDI CC Min/Max/Invert survives state round-trip");

        // Drag-to-DAW WAV & MIDI clip export
        const auto wavFile = proc.renderPreviewWav();
        const auto midFile = proc.renderArpMidiFile();
        check(wavFile.existsAsFile() && wavFile.getSize() > 1000, "Drag-to-DAW preview WAV rendered cleanly");
        check(midFile.existsAsFile() && midFile.getSize() > 16, "Drag-to-DAW arp MIDI rendered cleanly");
        wavFile.deleteFile();
        midFile.deleteFile();
    }

    // 10. Wave 3: All-220-Parameter Text Round-Trip + Bare Input, CC Override Reset at Default,
    //     ExtendedSettingsDialog Reopen Sync & Clipping Check, Adversarial Filenames, and Rapid Stress
    {
        // 10a. 100% of all 220 AudioProcessorParameters round-trip getValueForText(getText(norm))
        const auto &allParams = proc.getParameters();
        check(static_cast<int>(allParams.size()) == nl3::N_TOTAL_PARAMS,
              "Expected 220 parameters, got " + juce::String(static_cast<int>(allParams.size())));
        int rtFailures = 0;
        for (auto *p : allParams) {
            const int steps = p->getNumSteps();
            const float stepTol = (steps > 1 && steps < 10000)
                                      ? (1.5f / static_cast<float>(steps - 1))
                                      : 0.025f;
            const float probes[6] = {0.0f, p->getDefaultValue(), 0.25f, 0.5f, 0.75f, 1.0f};
            for (float norm : probes) {
                const auto txt = p->getText(norm, 64);
                const float rt = p->getValueForText(txt);
                const auto rtTxt = p->getText(rt, 64);
                if (rtTxt != txt && std::abs(rt - norm) > stepTol) {
                    ++rtFailures;
                    if (rtFailures <= 5) {
                        std::cerr << "  Round-trip mismatch on " << p->getName(64)
                                  << " norm=" << norm << " txt='" << txt
                                  << "' rt=" << rt << " rtTxt='" << rtTxt << "'\n";
                    }
                }
            }
        }
        check(rtFailures == 0, "All 220 parameters round-trip getValueForText(getText(norm)) ("
                                   + juce::String(rtFailures) + " mismatches)");

        // Bare unitless text parsing ("0", "-6", "+12", "50", "C")
        check(proc.midiCc.applyTextValue("aenv_sus", "0")
                  && proc.getEffectiveParamValue(nl3::P_AENV_SUS) == 127,
              "Bare '0' on dB sustain aenv_sus resolves to 0.0dB unity (127), never -Inf");
        check(proc.midiCc.applyTextValue("fenv_sus", "-6")
                  && proc.getEffectiveParamValue(nl3::P_FENV_SUS) > 70
                  && proc.getEffectiveParamValue(nl3::P_FENV_SUS) < 127,
              "Bare '-6' on dB sustain fenv_sus resolves near -6.0dB");
        check(proc.midiCc.applyTextValue("osc2_coarse", "0")
                  && proc.getEffectiveParamValue(nl3::P_OSC2_COARSE) == 64
                  && proc.midiCc.applyTextValue("osc2_coarse", "-6")
                  && proc.getEffectiveParamValue(nl3::P_OSC2_COARSE) == 58
                  && proc.midiCc.applyTextValue("osc2_coarse", "+12")
                  && proc.getEffectiveParamValue(nl3::P_OSC2_COARSE) == 76
                  && proc.midiCc.applyTextValue("osc2_coarse", "C")
                  && proc.getEffectiveParamValue(nl3::P_OSC2_COARSE) == 64,
              "osc2_coarse bare '0', '-6', '+12', and 'C' parse cleanly");
        check(proc.midiCc.applyTextValue("osc2_fine", "C")
                  && proc.getEffectiveParamValue(nl3::P_OSC2_FINE) == 64,
              "osc2_fine 'C' centers to +0.0c (64)");
        const int morphWhlCut = nl3::morphParamId(nl3::MORPH_WHEEL, nl3::MS_FILT_FREQ1);
        check(proc.midiCc.applyTextValue("m_whl_filt_freq1", "-6")
                  && proc.getEffectiveParamValue(morphWhlCut) == -6
                  && proc.midiCc.applyTextValue("m_whl_filt_freq1", "+12")
                  && proc.getEffectiveParamValue(morphWhlCut) == 12
                  && proc.midiCc.applyTextValue("m_whl_filt_freq1", "50")
                  && proc.getEffectiveParamValue(morphWhlCut) == 50
                  && proc.midiCc.applyTextValue("m_whl_filt_freq1", "0")
                  && proc.getEffectiveParamValue(morphWhlCut) == 0
                  && proc.midiCc.applyTextValue("m_whl_filt_freq1", "C")
                  && proc.getEffectiveParamValue(morphWhlCut) == 0,
              "Bipolar morph bare '-6', '+12', '50', '0', and 'C' parse cleanly");
        check(proc.midiCc.applyTextValue("octave_shift", "C")
                  && proc.getEffectiveParamValue(nl3::P_OCTAVE_SHIFT) == 2
                  && proc.midiCc.applyTextValue("master_tune_semi", "C")
                  && proc.getEffectiveParamValue(nl3::P_MASTER_TUNE_SEMI) == 0
                  && proc.midiCc.applyTextValue("master_tune_cent", "C")
                  && proc.getEffectiveParamValue(nl3::P_MASTER_TUNE_CENT) == 0
                  && proc.midiCc.applyTextValue("osc2_noise_type", "C")
                  && proc.getEffectiveParamValue(nl3::P_OSC2_NOISE_TYPE) == 64
                  && proc.midiCc.applyTextValue("nl2_spread", "50")
                  && proc.getEffectiveParamValue(nl3::P_NL2_SPREAD) == 50,
              "Center aliases ('C') and percentage bare '50' parse cleanly");

        // 10b. "Reset to Default" clears BOTH user-mapped CC override and hardware CC 74 override
        //      even when the underlying APVTS parameter is ALREADY at its default value!
        proc.prepareToPlay(48000.0, 256);
        proc.loadSoundInit();
        const int defCut = nl3::getParamInfo(nl3::P_FILT_FREQ1).defVal;
        proc.setParamFromUi(nl3::P_FILT_FREQ1, defCut);
        juce::AudioBuffer<float> ccAudio(2, 256);
        juce::MidiBuffer ccMidi;
        proc.processBlock(ccAudio, ccMidi);

        // User-mapped CC 105 -> filt_freq1 while APVTS is already at defCut
        proc.midiCc.assignCc("filt_freq1", 105);
        ccMidi.addEvent(juce::MidiMessage::controllerEvent(1, 105, 25), 0);
        proc.processBlock(ccAudio, ccMidi);
        check(proc.getEffectiveParamValue(nl3::P_FILT_FREQ1) == 25,
              "Mapped CC 105 overrides filt_freq1 to 25 while APVTS stays at default");
        proc.midiCc.resetParamToDefault("filt_freq1");
        ccMidi.clear();
        proc.processBlock(ccAudio, ccMidi);
        check(proc.getEffectiveParamValue(nl3::P_FILT_FREQ1) == defCut,
              "Reset to Default clears mapped CC 105 override when APVTS already equals default");
        proc.midiCc.assignCc("filt_freq1", -1);

        // Hardware CC 74 -> filt_freq1 (hwCcOverride_) while APVTS is already at defCut
        ccMidi.clear();
        ccMidi.addEvent(juce::MidiMessage::controllerEvent(1, 74, 30), 0);
        proc.processBlock(ccAudio, ccMidi);
        check(proc.getEffectiveParamValue(nl3::P_FILT_FREQ1) == 30,
              "Hardware CC 74 overrides filt_freq1 to 30 while APVTS stays at default");
        proc.midiCc.resetParamToDefault("filt_freq1");
        check(proc.getEffectiveParamValue(nl3::P_FILT_FREQ1) == defCut,
              "Reset to Default immediately clears hardware CC 74 override on UI thread");
        ccMidi.clear();
        proc.processBlock(ccAudio, ccMidi);
        check(proc.getEffectiveParamValue(nl3::P_FILT_FREQ1) == defCut,
              "Reset to Default keeps hardware CC 74 override cleared across processBlock");

        // 10c. ExtendedSettingsDialog reopen sync & Interface & HW toggle width check
        const auto savedExt = proc.getExtendedSettings();
        ed.setSettingsOverlayVisible(true);
        ed.setSettingsOverlayVisible(false);
        auto modExt = savedExt;
        modExt.rt.limiterMode = 2;
        modExt.rt.postFx.enabled = !savedExt.rt.postFx.enabled;
        modExt.qwertyCaptureEnabled = true;
        proc.applyExtendedSettings(modExt);
        ed.setSettingsOverlayVisible(true);
        auto *dlg = ed.settingsDialogForTesting();
        check(dlg != nullptr
                  && dlg->currentSettings().rt.limiterMode == 2
                  && dlg->currentSettings().rt.postFx.enabled == modExt.rt.postFx.enabled
                  && dlg->currentSettings().qwertyCaptureEnabled,
              "Reopening ExtendedSettingsDialog refreshes live state changed while hidden");
        int narrowInterfaceToggles = 0;
        if (dlg != nullptr) {
            std::function<void(juce::Component &)> checkTab3 = [&](juce::Component &c) {
                if (auto *tabs = dynamic_cast<juce::TabbedComponent *>(&c)) {
                    if (tabs->getNumTabs() > 3) {
                        if (auto *iface = tabs->getTabContentComponent(3)) {
                            for (auto *ch : iface->getChildren()) {
                                if (dynamic_cast<juce::ToggleButton *>(ch) != nullptr && ch->getWidth() < 500)
                                    ++narrowInterfaceToggles;
                            }
                        }
                    }
                    return;
                }
                for (auto *ch : c.getChildren())
                    checkTab3(*ch);
            };
            checkTab3(*dlg);
        }
        check(narrowInterfaceToggles == 0,
              "Interface & HW toggles are wide enough (>= 500 px) to avoid clipping 56-char labels");
        ed.setSettingsOverlayVisible(false);
        proc.applyExtendedSettings(savedExt);

        // 10d. Adversarial patch/bank/export filenames + Patch Browser 0-results & two-stage Esc
        const juce::File advDir = tmpRoot.getChildFile("Wave3AdvPrograms");
        proc.setTestProgramFolder(advDir);
        const juce::String long64 = juce::String::repeatedString("N", 80);
        const juce::StringArray advNames = {
            "   ",
            long64,
            "Lead / Bass : * ? \"A>B\"",
            ": * ? / \\ \" < > | ..."
        };
        juce::AudioBuffer<float> tinyWav(2, 512);
        tinyWav.clear();
        juce::MidiMessageSequence tinySeq;
        tinySeq.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(100)), 0.0);
        tinySeq.addEvent(juce::MidiMessage::noteOff(1, 60), 120.0);
        for (const auto &nm : advNames) {
            juce::String outMsg;
            check(proc.writeCurrentProgram(nm, 0, true, outMsg),
                  "writeCurrentProgram handles adversarial name: '" + nm + "'");
            check(proc.createUserBankFolder(nm),
                  "createUserBankFolder handles adversarial name: '" + nm + "'");
            const auto wf = suite::WavDragButton::writeTempWav(nm, tinyWav, 44100.0);
            const auto mf = suite::MidiDragButton::writeTempMidi(nm, tinySeq, 120.0);
            check(wf.existsAsFile() && wf.getSize() > 44 && wf.getFileNameWithoutExtension().length() <= 64,
                  "writeTempWav sanitizes adversarial name cleanly");
            check(mf.existsAsFile() && mf.getSize() > 14 && mf.getFileNameWithoutExtension().length() <= 64,
                  "writeTempMidi sanitizes adversarial name cleanly");
            wf.deleteFile();
            mf.deleteFile();
        }
        proc.setTestProgramFolder(tmpRoot.getChildFile("Programs"));

        ed.setBrowserOverlayVisible(true);
        auto *pb = ed.patchBrowserForTesting();
        check(pb != nullptr && !pb->filteredPatches().empty(), "Patch Browser initially lists patches");
        if (pb != nullptr) {
            pb->setSearchText("zzzz_no_such_nl3_patch_999");
            check(pb->filteredPatches().empty(), "Unmatched search yields 0 patches");
            {
                juce::Image zeroImg(juce::Image::ARGB, std::max(1, ed.getWidth()), std::max(1, ed.getHeight()), true);
                juce::Graphics zg(zeroImg);
                ed.paintEntireComponent(zg, false);
            }
            check(ed.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey))
                      && ed.isBrowserOverlayVisible()
                      && pb->searchText().isEmpty()
                      && !pb->filteredPatches().empty(),
                  "First Escape clears non-empty Patch Browser search while keeping browser open");
            check(ed.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey))
                      && !ed.isBrowserOverlayVisible(),
                  "Second Escape closes Patch Browser");
        }

        // 10e. Rapid resize + FRONT/3 EDIT views + Browser/Settings toggles + concurrent audio/MIDI CC stress
        bool finiteOk = true;
        const float stressScales[4] = {0.40f, 0.75f, 1.00f, 1.35f};
        for (int iter = 0; iter < 16; ++iter) {
            const float sc = stressScales[iter % 4];
            ed.setSize(static_cast<int>(std::round(nl3ui::PANEL_W * sc)), ed.totalHeightForScale(sc));
            ed.setActivePage((iter % 4 == 0) ? 0 : 1);
            if (iter % 4 != 0)
                ed.setEditTab((iter - 1) % 3);
            ed.setBrowserOverlayVisible(iter % 5 == 1);
            ed.setSettingsOverlayVisible(iter % 5 == 3);

            juce::MidiBuffer stressMidi;
            const int note = 48 + (iter % 24);
            stressMidi.addEvent(juce::MidiMessage::noteOn(1, note, juce::uint8(96)), 0);
            stressMidi.addEvent(juce::MidiMessage::controllerEvent(1, 1, (iter * 19) & 127), 16);
            stressMidi.addEvent(juce::MidiMessage::controllerEvent(1, 74, (iter * 23) & 127), 32);
            stressMidi.addEvent(juce::MidiMessage::noteOff(1, note), 200);
            ccAudio.clear();
            proc.processBlock(ccAudio, stressMidi);
            for (int ch = 0; ch < ccAudio.getNumChannels(); ++ch) {
                const float *rd = ccAudio.getReadPointer(ch);
                for (int s = 0; s < ccAudio.getNumSamples(); ++s) {
                    if (!std::isfinite(rd[s]))
                        finiteOk = false;
                }
            }
            juce::Image frame(juce::Image::ARGB, std::max(1, ed.getWidth()), std::max(1, ed.getHeight()), true);
            juce::Graphics fg(frame);
            ed.paintEntireComponent(fg, false);
        }
        ed.setBrowserOverlayVisible(false);
        ed.setSettingsOverlayVisible(false);
        ed.setActivePage(0);
        ed.setSize(nl3ui::PANEL_W, ed.totalHeightForScale(1.0f));
        proc.sendPanic();
        ccMidi.clear();
        proc.processBlock(ccAudio, ccMidi);
        check(finiteOk && proc.getTelemetry().heldNotesLo == 0 && proc.getTelemetry().heldNotesHi == 0,
              "Rapid resize + view/overlay switching + concurrent audio/MIDI CC stress stays finite and releases all notes");
    }
}

// Returns the output peak of numBlocks blocks. The first block gets first.
float pumpPeak(OpenAmNl3Processor &proc, int numBlocks, const juce::MidiBuffer &first = {})
{
    juce::AudioBuffer<float> buf(2, 256);
    float peak = 0.0f;
    for (int i = 0; i < numBlocks; ++i) {
        buf.clear();
        juce::MidiBuffer midi;
        if (i == 0)
            midi = first;
        proc.processBlock(buf, midi);
        peak = std::max(peak, buf.getMagnitude(0, 256));
    }
    return peak;
}

void runStuckNoteChecks(const juce::File &tmpRoot)
{
    auto procPtr = std::make_unique<OpenAmNl3Processor>();
    auto &proc = *procPtr;
    proc.setTestProgramFolder(tmpRoot.getChildFile("StuckPrograms"));
    proc.setPlayConfigDetails(0, 2, 48000.0, 256);
    proc.prepareToPlay(48000.0, 256);
    proc.loadSoundInit();
    juce::MidiBuffer on;
    on.addEvent(juce::MidiMessage::noteOn(1, 60, juce::uint8(100)), 7);
    juce::MidiBuffer off;
    off.addEvent(juce::MidiMessage::noteOff(1, 60), 7);

    // A host bypass drops MIDI. The note must still end.
    const float bypassPlayed = pumpPeak(proc, 20, on);
    check(proc.getTelemetry().heldNotesLo != 0, "Held note bitmask is non-zero before host bypass");
    {
        juce::AudioBuffer<float> buf(2, 256);
        juce::MidiBuffer midi(off);
        proc.processBlockBypassed(buf, midi);
    }
    const auto bypassTel = proc.getTelemetry();
    check(bypassTel.heldNotesLo == 0 && bypassTel.heldNotesHi == 0 && bypassTel.activeLogicalNotes == 0,
          "processBlockBypassed must clear UI held-note bitmasks and activeLogicalNotes immediately");
    pumpPeak(proc, 2 * 48000 / 256);
    const float bypassTail = pumpPeak(proc, 24000 / 256);
    std::printf("    note-off during a host bypass: played peak %.4f, tail peak %.6f\n", bypassPlayed, bypassTail);
    check(bypassPlayed > 0.01f && bypassTail < 1e-4f, "A note-off sent during a host bypass must release the note");

    // Scale lock moves the note-off of a key held before the change. The note must still end.
    juce::MidiBuffer on61;
    on61.addEvent(juce::MidiMessage::noteOn(1, 61, juce::uint8(100)), 7);
    juce::MidiBuffer off61;
    off61.addEvent(juce::MidiMessage::noteOff(1, 61), 7);
    const float lockPlayed = pumpPeak(proc, 20, on61);
    auto settings = proc.getExtendedSettings();
    settings.rt.scaleLockType = static_cast<int>(suite::ScaleLockType::Major);
    proc.applyExtendedSettings(settings);
    pumpPeak(proc, 2 * 48000 / 256, off61);
    const float lockTail = pumpPeak(proc, 24000 / 256);
    std::printf("    note-off after a scale lock change: played peak %.4f, tail peak %.6f\n", lockPlayed, lockTail);
    check(lockPlayed > 0.01f && lockTail < 1e-4f, "A scale lock change while a key is held must release the note");
}

} // namespace

int main(int argc, char **argv)
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    bool verifyOnly = false;
    juce::File outDir = juce::File::getCurrentWorkingDirectory().getChildFile("snapshots");
    for (int i = 1; i < argc; ++i) {
        if (juce::String(argv[i]) == "--out" && i + 1 < argc)
            outDir = juce::File::getCurrentWorkingDirectory().getChildFile(argv[++i]);
        if (juce::String(argv[i]) == "--verify-only")
            verifyOnly = true;
    }

    // Strict isolation: never touch real ~/Documents during snapshot or tests
    const juce::File tmpRoot = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("openamnl3-shot-" + juce::String::toHexString(juce::Random::getSystemRandom().nextInt64()));
    tmpRoot.createDirectory();

    {
        auto procPtr = std::make_unique<OpenAmNl3Processor>();
        auto &proc = *procPtr;
        proc.setTestProgramFolder(tmpRoot.getChildFile("Programs"));
        OpenAmNl3Editor ed(proc);
        ed.setFrozenForSnapshot(true);

        runAutomatedHostAndUiChecks(proc, ed, tmpRoot);
        runStuckNoteChecks(tmpRoot);

        if (!verifyOnly) {
            // Reset to clean deterministic Bank 1:001 state for preview.png
            proc.midiCc.unlockAll();
            proc.midiCc.clearPerformance();
            proc.selectBankAndSlot(0, 0);
            ed.setMorphAssignModeForSnapshot(-1);
            ed.setDemoPulseLevels(0.95f, 0.45f, 0.80f, 0.0f);
            const uint64_t previewChordLo = (1ULL << 48) | (1ULL << 55) | (1ULL << 58) | (1ULL << 62);
            const uint64_t previewChordHi = (1ULL << (67 - 64));
            ed.setDemoControllersForSnapshot(0.0f, 0.36f, previewChordLo, previewChordHi);
            ed.setLcdOverride({}, {});
            ed.setActivePage(0);

            // 1. preview.png (1:1 FRONT + SuiteBar + HoverInfoBar)
            ed.setSize(nl3ui::PANEL_W, ed.totalHeightForScale(1.0f));
            savePng(ed, 1.0f, outDir.getChildFile("preview.png"));

            // 1b. browser.png & settings.png (inspect commercial overlays!)
            ed.setBrowserOverlayVisible(true);
            savePng(ed, 1.0f, outDir.getChildFile("browser.png"));
            ed.setBrowserOverlayVisible(false);
            ed.setSettingsOverlayVisible(true);
            savePng(ed, 1.0f, outDir.getChildFile("settings.png"));
            ed.setSettingsOverlayVisible(false);

            // 2. window075.png (0.75x default opening window) & window05.png (0.5x)
            ed.setSize(static_cast<int>(std::round(nl3ui::PANEL_W * 0.75f)), ed.totalHeightForScale(0.75f));
            savePng(ed, 1.0f, outDir.getChildFile("window075.png"));

            ed.setSize(static_cast<int>(std::round(nl3ui::PANEL_W * 0.50f)), ed.totalHeightForScale(0.50f));
            savePng(ed, 1.0f, outDir.getChildFile("window05.png"));

            // 3. lit.png & lit2x.png
            proc.loadFmInit();
            proc.setParamFromUi(nl3::P_OSC1_FM_AMT, 46);
            proc.setParamFromUi(nl3::P_OSC2_FM_AMT, 58);
            proc.setParamFromUi(nl3::P_OSCMOD_AMT, 48);
            proc.setParamFromUi(nl3::P_OSCMIX, 36);
            proc.setParamFromUi(nl3::P_OSC2_CARRIER_PITCH, 52);
            proc.setParamFromUi(nl3::P_OSC2_MOD_PITCH, 35);
            proc.setParamFromUi(nl3::P_FILT_FREQ1, 68);
            proc.setParamFromUi(nl3::P_FILT_RES, 54);
            proc.setParamFromUi(nl3::P_FENV_AMT, 42);
            proc.setParamFromUi(nl3::P_FENV_VEL, 1);
            proc.setParamFromUi(nl3::P_FILT1_KBT, 1);
            proc.setParamFromUi(nl3::P_NL3_UNISON, 1);
            proc.setParamFromUi(nl3::P_NL3_UNISON_DETUNE, 48);
            proc.setParamFromUi(nl3::P_NL2_UNISON, 1);
            proc.setParamFromUi(nl3::P_NL2_STACK, 8);
            proc.setParamFromUi(nl3::P_NL2_SPREAD, 75);
            proc.setParamFromUi(nl3::P_ARP_RUN, 1);
            proc.setParamFromUi(nl3::P_ARP_SYNC, 1);
            proc.setParamFromUi(nl3::P_CHORD_MEM, 1);
            std::array<int8_t, nl3::MAX_CHORD_NOTES> litChord = {-12, 0, 0, 7, 12};
            proc.setChordMemoryFromUi(5, litChord);
            proc.setArpMaskFromUi(0xD75A, 14);
            proc.setParamFromUi(nl3::morphParamId(nl3::MORPH_WHEEL, nl3::MS_FILT_FREQ1), 46);
            proc.setParamFromUi(nl3::morphParamId(nl3::MORPH_WHEEL, nl3::MS_OSCMOD), 52);
            proc.setParamFromUi(nl3::morphParamId(nl3::MORPH_WHEEL, nl3::MS_OSC1_SHAPE), 40);
            proc.setParamFromUi(nl3::morphParamId(nl3::MORPH_WHEEL, nl3::MS_FILT_RES), -34);
            proc.setParamFromUi(nl3::morphParamId(nl3::MORPH_VELOCITY, nl3::MS_OUTPUT_LVL), 28);
            proc.setParamFromUi(nl3::morphParamId(nl3::MORPH_VELOCITY, nl3::MS_OSC2_SHAPE), 36);
            proc.setParamFromUi(nl3::morphParamId(nl3::MORPH_KEYBOARD, nl3::MS_FILT_FREQ1), 24);
            proc.setParamFromUi(nl3::morphParamId(nl3::MORPH_ATOUCH, nl3::MS_LFO1_AMT), 55);

            ed.setDemoPulseLevels(1.0f, 0.85f, 0.95f, 1.0f);
            ed.setDemoControllersForSnapshot(0.26f, 0.64f, previewChordLo, previewChordHi);
            ed.setMorphAssignModeForSnapshot(nl3::MORPH_WHEEL);
            ed.setLcdOverride("Whl: Flt1 +46", "Stack: 8 Voices");
            ed.setActivePage(0);
            ed.setSize(nl3ui::PANEL_W, ed.totalHeightForScale(1.0f));
            savePng(ed, 1.0f, outDir.getChildFile("lit.png"));
            savePng(ed, 2.0f, outDir.getChildFile("lit2x.png"));

            // 4. EDIT Views 1, 2, 3 at 1:1
            ed.setMorphAssignModeForSnapshot(-1);
            ed.setLcdOverride("Prg 1:001   120", "Init FM sound");
            ed.setActivePage(1);
            ed.setEditTab(0);
            savePng(ed, 1.0f, outDir.getChildFile("edit.png"));
            ed.setEditTab(1);
            savePng(ed, 1.0f, outDir.getChildFile("edit2.png"));
            ed.setEditTab(2);
            savePng(ed, 1.0f, outDir.getChildFile("edit3.png"));
        }
    }

    tmpRoot.deleteRecursively();

    if (gFailures > 0) {
        std::cerr << "OpenAMNL3Shot FAILED (" << gFailures << " failures)\n";
        return 1;
    }
    std::cout << "OpenAMNL3Shot PASSED (all host/UI checks + 8 deterministic PNGs written to "
              << outDir.getFullPathName() << ")\n";
    return 0;
}
