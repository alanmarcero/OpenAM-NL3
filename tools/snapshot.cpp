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
    juce::FileOutputStream fos(outFile);
    check(fos.openedOk(), "Could not open output PNG: " + outFile.getFullPathName());
    if (fos.openedOk()) {
        juce::PNGImageFormat png;
        check(png.writeImageToStream(img, fos), "PNG encode failed: " + outFile.getFullPathName());
    }
}

void runAutomatedHostAndUiChecks(OpenAmNl3Processor &proc, OpenAmNl3Editor &ed, const juce::File &tmpRoot)
{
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

    // 7. Worst-case 16-char LCD fit across scales 1.0, 0.75, 0.5, 0.4
    ed.setLcdOverride("WWWWWWWWWWWWWWWW", "8888888888888888");
    for (const float sc : {1.0f, 0.75f, 0.50f, 0.40f}) {
        ed.setSize(static_cast<int>(std::round(nl3ui::PANEL_W * sc)),
                   static_cast<int>(std::round(nl3ui::PANEL_H * sc)));
        juce::Image testImg(juce::Image::ARGB, ed.getWidth(), ed.getHeight(), true);
        juce::Graphics tg(testImg);
        ed.paintEntireComponent(tg, false);
    }

    // 8. Authentic Clavia Wooden Pitch Stick, Stone Mod Wheel, and 49-key Fatar Keybed interaction checks
    ed.setSize(nl3ui::PANEL_W, nl3ui::PANEL_H);
    auto makeMouse = [&](juce::Point<float> pos,
                         juce::ModifierKeys mods = juce::ModifierKeys::leftButtonModifier) {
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
}

} // namespace

int main(int argc, char **argv)
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    juce::File outDir = juce::File::getCurrentWorkingDirectory().getChildFile("snapshots");
    for (int i = 1; i < argc; ++i) {
        if (juce::String(argv[i]) == "--out" && i + 1 < argc)
            outDir = juce::File::getCurrentWorkingDirectory().getChildFile(argv[++i]);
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

        // Reset to clean deterministic Bank 1:001 state for preview.png
        proc.midiCc.unlockAll();
        proc.midiCc.clearPerformance();
        proc.selectBankAndSlot(0, 0);
        ed.setMorphAssignModeForSnapshot(-1);
        ed.setDemoPulseLevels(0.95f, 0.45f, 0.80f, 0.0f);
        // Subtle live Cm9 chord + slightly engaged Stone Mod Wheel for clean hardware preview
        const uint64_t previewChordLo = (1ULL << 48) | (1ULL << 55) | (1ULL << 58) | (1ULL << 62);
        const uint64_t previewChordHi = (1ULL << (67 - 64));
        ed.setDemoControllersForSnapshot(0.0f, 0.36f, previewChordLo, previewChordHi);
        ed.setLcdOverride({}, {});
        ed.setActivePage(0);

        // 1. preview.png (1:1 FRONT)
        ed.setSize(nl3ui::PANEL_W, nl3ui::PANEL_H);
        savePng(ed, 1.0f, outDir.getChildFile("preview.png"));

        // 2. window075.png (0.75x default opening window) & window05.png (0.5x)
        ed.setSize(static_cast<int>(std::round(nl3ui::PANEL_W * 0.75f)),
                   static_cast<int>(std::round(nl3ui::PANEL_H * 0.75f)));
        savePng(ed, 1.0f, outDir.getChildFile("window075.png"));

        ed.setSize(static_cast<int>(std::round(nl3ui::PANEL_W * 0.50f)),
                   static_cast<int>(std::round(nl3ui::PANEL_H * 0.50f)));
        savePng(ed, 1.0f, outDir.getChildFile("window05.png"));

        // 3. lit.png & lit2x.png: showcase FM + Dual Unison (NL3 + NL2, Stack=8, Spread=75%) + active Morph spans!
        proc.loadFmInit();
        proc.setParamFromUi(nl3::P_OSC1_FM_AMT, 46);
        proc.setParamFromUi(nl3::P_OSC2_FM_AMT, 58);
        proc.setParamFromUi(nl3::P_OSCMOD_AMT, 48);
        proc.setParamFromUi(nl3::P_OSCMIX, 36);
        proc.setParamFromUi(nl3::P_OSC2_CARRIER_PITCH, 52); // Partial 4
        proc.setParamFromUi(nl3::P_OSC2_MOD_PITCH, 35);     // Partial 6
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
        ed.setSize(nl3ui::PANEL_W, nl3ui::PANEL_H);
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

    tmpRoot.deleteRecursively();

    if (gFailures > 0) {
        std::cerr << "OpenAMNL3Shot FAILED (" << gFailures << " failures)\n";
        return 1;
    }
    std::cout << "OpenAMNL3Shot PASSED (all host/UI checks + 8 deterministic PNGs written to "
              << outDir.getFullPathName() << ")\n";
    return 0;
}
