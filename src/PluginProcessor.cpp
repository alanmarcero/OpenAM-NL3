/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "BinaryData.h"
#include <algorithm>
#include <cmath>

namespace
{

constexpr int HW_CC_UNSET = -10000;

juce::String sanitizeFileName(const juce::String &name)
{
    auto clean = juce::File::createLegalFileName(name.trim()).trimCharactersAtStart(" .").trimCharactersAtEnd(" .");
    if (clean.length() > 64)
        clean = clean.substring(0, 64).trimCharactersAtEnd(" .");
    return clean.isEmpty() ? juce::String("Untitled") : clean;
}

} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout OpenAmNl3Processor::createParameterLayout()
{
    auto grpPerf = std::make_unique<juce::AudioProcessorParameterGroup>("perf", "Performance", "|");
    auto grpOsc = std::make_unique<juce::AudioProcessorParameterGroup>("osc", "Oscillators", "|");
    auto grpFilt = std::make_unique<juce::AudioProcessorParameterGroup>("filt", "Filter", "|");
    auto grpEnv = std::make_unique<juce::AudioProcessorParameterGroup>("env", "Envelopes", "|");
    auto grpMod = std::make_unique<juce::AudioProcessorParameterGroup>("mod", "LFO & Mod", "|");
    auto grpArp = std::make_unique<juce::AudioProcessorParameterGroup>("arp", "Arp & Unison", "|");
    auto grpMorph = std::make_unique<juce::AudioProcessorParameterGroup>("morph", "Morph Matrix", "|");
    auto grpGlob = std::make_unique<juce::AudioProcessorParameterGroup>("glob", "Global", "|");

    for (int id = 0; id < nl3::N_TOTAL_PARAMS; ++id) {
        const auto info = nl3::getParamInfo(id);
        const juce::String pid(nl3::paramIdString(id));
        const juce::String pname(nl3::paramDisplayName(id));

        std::unique_ptr<juce::RangedAudioParameter> param;
        if (id < nl3::N_CORE_PARAMS && info.isBool) {
            auto attrs = juce::AudioParameterBoolAttributes()
                .withStringFromValueFunction([id](bool v, int) {
                    return juce::String(nl3::formatParamValue(id, v ? 1 : 0, nullptr));
                })
                .withValueFromStringFunction([id](const juce::String &text) {
                    const auto t = text.trim();
                    return t.equalsIgnoreCase(juce::String(nl3::formatParamValue(id, 1, nullptr)))
                        || t.equalsIgnoreCase("on") || t.equalsIgnoreCase("true")
                        || t.getIntValue() != 0;
                });
            param = std::make_unique<juce::AudioParameterBool>(
                juce::ParameterID{pid, 1}, pname, info.defVal != 0, attrs);
        } else {
            auto attrs = juce::AudioParameterIntAttributes()
                .withStringFromValueFunction([id](int v, int) {
                    return juce::String(nl3::formatParamValue(id, v, nullptr));
                })
                .withValueFromStringFunction([id, info](const juce::String &text) {
                    const auto trimmed = text.trim();
                    int firstMatch = std::numeric_limits<int>::min();
                    int lastMatch = std::numeric_limits<int>::min();
                    for (int v = info.minVal; v <= info.maxVal; ++v) {
                        if (trimmed.equalsIgnoreCase(juce::String(nl3::formatParamValue(id, v, nullptr)))) {
                            if (firstMatch == std::numeric_limits<int>::min())
                                firstMatch = v;
                            lastMatch = v;
                        }
                    }
                    if (firstMatch != std::numeric_limits<int>::min()) {
                        if (firstMatch == lastMatch)
                            return firstMatch;
                        if (firstMatch == info.minVal)
                            return info.minVal;
                        if (lastMatch == info.maxVal)
                            return info.maxVal;
                        return firstMatch + (lastMatch - firstMatch + 1) / 2;
                    }
                    const bool isCenterAlias = trimmed.equalsIgnoreCase("c") || trimmed.equalsIgnoreCase("center");
                    if (isCenterAlias) {
                        if (nl3::isMorphParam(id) || id == nl3::P_MASTER_TUNE_SEMI || id == nl3::P_MASTER_TUNE_CENT)
                            return 0;
                        if (id == nl3::P_OSC2_COARSE || id == nl3::P_OSC2_FINE
                            || id == nl3::P_OSC2_NOISE_TYPE || id == nl3::P_OSCMIX)
                            return 64;
                        if (id == nl3::P_OCTAVE_SHIFT)
                            return 2;
                    }
                    const auto clean = trimmed.startsWith("+/-") ? trimmed.substring(3).trim() : trimmed;
                    const double num = clean.getDoubleValue();
                    if (nl3::isMorphParam(id))
                        return std::clamp(static_cast<int>(std::lround(num)), info.minVal, info.maxVal);
                    switch (id) {
                    case nl3::P_OSC2_COARSE:
                        return std::clamp(64 + static_cast<int>(std::lround(num)), info.minVal, info.maxVal);
                    case nl3::P_OSC2_FINE:
                        return std::clamp(64 + static_cast<int>(std::lround(num * (64.0 / 50.0))), info.minVal, info.maxVal);
                    case nl3::P_OCTAVE_SHIFT:
                        return std::clamp(2 + static_cast<int>(std::lround(num)), info.minVal, info.maxVal);
                    case nl3::P_ARP_RANGE:
                    case nl3::P_SUB_ARP_RANGE:
                        return std::clamp(static_cast<int>(std::lround(num)) - 1, info.minVal, info.maxVal);
                    case nl3::P_FILT_FREQ1:
                    case nl3::P_FILT_FREQ2:
                    case nl3::P_OSC2_NOISE_FREQ: {
                        const double hz = clean.containsIgnoreCase("khz") ? (num * 1000.0) : num;
                        int best = info.defVal;
                        double bestErr = 1e30;
                        for (int v = info.minVal; v <= info.maxVal; ++v) {
                            const double err = std::abs(nl3::tables::filterCutoffHz(v) - hz);
                            if (err < bestErr) { bestErr = err; best = v; }
                        }
                        return best;
                    }
                    case nl3::P_AENV_ATK:
                    case nl3::P_AENV_DEC:
                    case nl3::P_AENV_REL:
                    case nl3::P_FENV_ATK:
                    case nl3::P_FENV_DEC:
                    case nl3::P_FENV_REL:
                    case nl3::P_MENV_ATK:
                    case nl3::P_MENV_DEC_REL: {
                        if (clean.containsIgnoreCase("inf"))
                            return info.maxVal;
                        const double sec = clean.containsIgnoreCase("ms") ? (num * 0.001) : num;
                        int best = info.defVal;
                        double bestErr = 1e30;
                        for (int v = info.minVal; v <= info.maxVal; ++v) {
                            const double err = std::abs(nl3::tables::envTimeSeconds(v) - sec);
                            if (err < bestErr) { bestErr = err; best = v; }
                        }
                        return best;
                    }
                    case nl3::P_LFO1_RATE:
                    case nl3::P_LFO2_RATE: {
                        const bool asHz = clean.containsIgnoreCase("hz");
                        const double target = asHz ? num : (clean.containsIgnoreCase("ms") ? (num * 0.001) : num);
                        int best = info.defVal;
                        double bestErr = 1e30;
                        for (int v = info.minVal; v <= info.maxVal; ++v) {
                            const double cur = asHz ? nl3::tables::lfoRateHz(v) : (1.0 / nl3::tables::lfoRateHz(v));
                            const double err = std::abs(cur - target);
                            if (err < bestErr) { bestErr = err; best = v; }
                        }
                        return best;
                    }
                    case nl3::P_AENV_SUS:
                    case nl3::P_FENV_SUS: {
                        if (clean.containsIgnoreCase("inf"))
                            return 0;
                        int best = info.defVal;
                        double bestErr = 1e30;
                        for (int v = 1; v <= info.maxVal; ++v) {
                            const double db = 20.0 * std::log10(std::max(1e-9, nl3::tables::sustainGain(v)));
                            const double err = std::abs(db - num);
                            if (err < bestErr) { bestErr = err; best = v; }
                        }
                        return best;
                    }
                    case nl3::P_ARP_RATE: {
                        int best = info.defVal;
                        double bestErr = 1e30;
                        for (int v = info.minVal; v <= info.maxVal; ++v) {
                            const double err = std::abs(nl3::tables::arpFreeBpm(v) - num);
                            if (err < bestErr) { bestErr = err; best = v; }
                        }
                        return best;
                    }
                    case nl3::P_VIB_RATE: {
                        int best = info.defVal;
                        double bestErr = 1e30;
                        for (int v = info.minVal; v <= info.maxVal; ++v) {
                            const double err = std::abs(nl3::tables::vibratoRateHz(v) - num);
                            if (err < bestErr) { bestErr = err; best = v; }
                        }
                        return best;
                    }
                    case nl3::P_OSC2_CARRIER_PITCH:
                    case nl3::P_OSC2_MOD_PITCH: {
                        int best = info.defVal;
                        int bestErr = 100000;
                        for (int v = info.minVal; v <= info.maxVal; ++v) {
                            const int st = (id == nl3::P_OSC2_CARRIER_PITCH)
                                ? nl3::tables::dualSineCarrierSemitones(v)
                                : nl3::tables::dualSineModulatorSemitones(v);
                            const int err = std::abs(st - static_cast<int>(std::lround(num)));
                            if (err < bestErr) { bestErr = err; best = v; }
                        }
                        return best;
                    }
                    case nl3::P_LFO1_AMT:
                    case nl3::P_LFO2_AMT:
                    case nl3::P_MENV_AMT:
                    case nl3::P_FENV_AMT:
                    case nl3::P_OSCMOD_AMT:
                    case nl3::P_FILT_RES:
                    case nl3::P_OSC1_SHAPE:
                    case nl3::P_OSC2_SHAPE:
                    case nl3::P_OSCMIX:
                    case nl3::P_FILT_DIST:
                    case nl3::P_GLIDE_RATE:
                    case nl3::P_NL3_UNISON_DETUNE:
                    case nl3::P_NL2_UNISON_DETUNE:
                    case nl3::P_MASTER_VOL:
                        if (num > 10.0 && !clean.containsChar('.'))
                            return std::clamp(static_cast<int>(std::lround(num)), info.minVal, info.maxVal);
                        return std::clamp(static_cast<int>(std::lround((num / 10.0) * 127.0)), info.minVal, info.maxVal);
                    default:
                        return std::clamp(static_cast<int>(std::lround(num)), info.minVal, info.maxVal);
                    }
                });
            param = std::make_unique<juce::AudioParameterInt>(
                juce::ParameterID{pid, 1}, pname, info.minVal, info.maxVal, info.defVal, attrs);
        }

        if (id >= nl3::N_CORE_PARAMS)
            grpMorph->addChild(std::move(param));
        else if (nl3::isGlobalParam(id))
            grpGlob->addChild(std::move(param));
        else if (pid.containsIgnoreCase("osc"))
            grpOsc->addChild(std::move(param));
        else if (pid.containsIgnoreCase("filt") || pid.containsIgnoreCase("fenv"))
            grpFilt->addChild(std::move(param));
        else if (pid.containsIgnoreCase("env") || pid.containsIgnoreCase("amp") || pid.containsIgnoreCase("out"))
            grpEnv->addChild(std::move(param));
        else if (pid.containsIgnoreCase("lfo") || pid.containsIgnoreCase("vib") || pid.containsIgnoreCase("mod"))
            grpMod->addChild(std::move(param));
        else if (pid.containsIgnoreCase("arp") || pid.containsIgnoreCase("uni") || pid.containsIgnoreCase("stack") || pid.containsIgnoreCase("chord"))
            grpArp->addChild(std::move(param));
        else
            grpPerf->addChild(std::move(param));
    }

    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add(std::move(grpPerf));
    layout.add(std::move(grpOsc));
    layout.add(std::move(grpFilt));
    layout.add(std::move(grpEnv));
    layout.add(std::move(grpMod));
    layout.add(std::move(grpArp));
    layout.add(std::move(grpMorph));
    layout.add(std::move(grpGlob));
    return layout;
}

OpenAmNl3Processor::OpenAmNl3Processor()
    : AudioProcessor(BusesProperties()
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "OpenAMNL3State", createParameterLayout()),
      midiCc(apvts)
{
    for (int id = 0; id < nl3::N_TOTAL_PARAMS; ++id) {
        const size_t idx = static_cast<size_t>(id);
        paramIds_[idx] = juce::String(nl3::paramIdString(id));
        rawParams_[idx] = apvts.getRawParameterValue(paramIds_[idx]);
        midiCcEntries_[idx] = midiCc.findEntry(rawParams_[idx]);
        const int def = nl3::getParamInfo(id).defVal;
        lastAppliedVals_[idx] = def;
        lastHostVals_[idx] = def;
        hwCcOverride_[idx].store(HW_CC_UNSET, std::memory_order_relaxed);
    }
    midiCc.onClearOverride = [this](const juce::String &pid) {
        for (int id = 0; id < nl3::N_TOTAL_PARAMS; ++id) {
            if (paramIds_[static_cast<size_t>(id)] == pid) {
                if (hwCcOverride_[static_cast<size_t>(id)].exchange(HW_CC_UNSET, std::memory_order_relaxed) != HW_CC_UNSET)
                    programRevision_.fetch_add(1, std::memory_order_relaxed);
                return;
            }
        }
    };
    for (auto &a : learnedChordPos_)
        a.store(0, std::memory_order_relaxed);

    extSettings_.qwertyCaptureEnabled = (wrapperType == wrapperType_Standalone);
    extSettings_.rt.limiterMode = static_cast<int>(suite::SafetyLimiter::Mode::SoftClip);
    if (wrapperType != wrapperType_Undefined)
        extSettings_.loadDefaults("OpenAM-NL3");
    if (wrapperType != wrapperType_Standalone)
        extSettings_.qwertyCaptureEnabled = false; // Default safe in plugin formats unless saved explicitly

    safetyLimiter_.prepare(currentSampleRate_);
    postFx_.prepare(currentSampleRate_);

    metaTemplate_ = nl3::Program::soundInit();
    compareSnapshot_ = metaTemplate_;
    loadEmbeddedFactoryBanks();
    if (wrapperType != wrapperType_Undefined)
        patchManager_.loadDatabase();
    rescanUserBanks();
    syncPatchBankManager();

    if (!banks_.empty() && !banks_[0].programs.empty()) {
        currentBank_.store(0, std::memory_order_relaxed);
        currentSlot_.store(0, std::memory_order_relaxed);
        applyProgramRespectingLocks(banks_[0].programs[0], true);
    }
    refreshAudioThreadConfig();
    const auto initBlob = capturePatchOnlyState();
    undoManager_.reset(initBlob);
    abSlots_.captureCurrentIntoActive(initBlob);

    lastSession_.initialize();
    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr)
        startTimerHz(30);
}

OpenAmNl3Processor::~OpenAmNl3Processor()
{
    stopTimer();
    lastSession_.shutdown();
}

void OpenAmNl3Processor::loadEmbeddedFactoryBanks()
{
    std::lock_guard<std::mutex> lock(bankMutex_);
    banks_.clear();

    auto addFactory = [&](const char *label, const void *data, int size) {
        Nl3Bank bank;
        bank.name = label;
        bank.isFactory = true;
        std::vector<nl3::BankEntry> entries;
        if (nl3::loadSyxOrMidBank(static_cast<const uint8_t *>(data), static_cast<size_t>(size), entries, false)) {
            bank.programs.reserve(entries.size());
            for (const auto &e : entries)
                bank.programs.push_back(e.program);
        }
        if (bank.programs.empty())
            bank.programs.push_back(nl3::Program::soundInit());
        banks_.push_back(std::move(bank));
    };

    addFactory("Bank 1: NL3 rev3", BinaryData::Alan_M_NL3_rev3_syx, BinaryData::Alan_M_NL3_rev3_syxSize);
    addFactory("Bank 2: NL2 for NL3", BinaryData::Alan_M_NL2_for_NL3_syx, BinaryData::Alan_M_NL2_for_NL3_syxSize);
}

juce::File OpenAmNl3Processor::programFolder() const
{
    if (testProgramFolder_ != juce::File())
        return testProgramFolder_;
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
        .getChildFile("OpenAM-NL3")
        .getChildFile("Programs");
}

juce::File OpenAmNl3Processor::sysexExportFolder() const
{
    return programFolder().getSiblingFile("NL3 SysEx");
}

void OpenAmNl3Processor::setTestProgramFolder(const juce::File &folder)
{
    testProgramFolder_ = folder;
    rescanUserBanks();
    syncPatchBankManager();
}

void OpenAmNl3Processor::rescanUserBanks()
{
    std::lock_guard<std::mutex> lock(bankMutex_);
    // Keep the 2 embedded factory banks and re-index user banks from disk
    if (banks_.size() > 2)
        banks_.resize(2);

    const auto zipCache = patchManager_.zipCacheDirectory();
    auto scanFolderIntoBank = [&](const juce::File &dir, const juce::String &bankLabel,
                                  const juce::String &bankId, bool recursive, bool readOnly) {
        Nl3Bank bank;
        bank.id = bankId;
        bank.name = bankLabel;
        bank.isFactory = false;
        bank.readOnly = readOnly;
        bank.folderPath = dir;
        const auto files = suite::PatchBankManager::collectPatchFiles(
            dir, ".oamnl3;.syx;.mid", zipCache, recursive);
        for (const auto &f : files) {
            if (f.getFileName().startsWith("._"))
                continue;
            if (f.hasFileExtension("oamnl3")) {
                auto xml = juce::XmlDocument::parse(f);
                nl3::Program prog;
                if (xml != nullptr && xmlToProgram(*xml, prog))
                    bank.programs.push_back(prog);
                continue;
            }
            if (f.hasFileExtension("syx") || f.hasFileExtension("mid")) {
                juce::MemoryBlock mb;
                if (!f.loadFileAsData(mb))
                    continue;
                std::vector<nl3::BankEntry> entries;
                const bool sortByLoc = f.hasFileExtension("mid");
                if (nl3::loadSyxOrMidBank(static_cast<const uint8_t *>(mb.getData()), mb.getSize(), entries, sortByLoc)) {
                    for (const auto &e : entries)
                        bank.programs.push_back(e.program);
                }
            }
        }
        if (!bank.programs.empty())
            banks_.push_back(std::move(bank));
    };

    const auto root = programFolder();
    if (root.isDirectory()) {
        // Non-recursive root scan picks up loose files/.zips without double-counting subfolders.
        scanFolderIntoBank(root, "User Programs", "user_" + sanitizeFileName("User Programs"), false, false);
        auto subDirs = root.findChildFiles(juce::File::findDirectories, false);
        subDirs.sort();
        for (const auto &sub : subDirs) {
            const auto label = "User: " + sub.getFileName();
            scanFolderIntoBank(sub, label, "user_" + sanitizeFileName(label), true, false);
        }
    }

    for (const auto &src : patchManager_.externalSources()) {
        if (!src.enabled)
            continue;
        const juce::File target(src.path);
        if (!target.exists())
            continue;
        scanFolderIntoBank(target, target.getFileNameWithoutExtension(), "ext_" + src.id, true, true);
    }
}

void OpenAmNl3Processor::prepareToPlay(double sampleRate, int)
{
    currentSampleRate_ = std::max(8000.0, sampleRate);
    engine_.prepare(currentSampleRate_);
    safetyLimiter_.prepare(currentSampleRate_);
    postFx_.prepare(currentSampleRate_);
    refreshAudioThreadConfig();
    setLatencySamples(safetyLimiter_.latencySamples());

    // Sync full current parameter snapshot immediately
    const nl3::Program snap = getCurrentProgramSnapshot();
    engine_.loadProgram(snap, false);
    for (int id = 0; id < nl3::N_TOTAL_PARAMS; ++id) {
        const int v = getEffectiveParamValue(id);
        lastAppliedVals_[static_cast<size_t>(id)] = v;
        engine_.setParam(id, v);
    }
    engine_.setArpMask(arpMask_.load(std::memory_order_relaxed), arpMaskLen_.load(std::memory_order_relaxed));
    engine_.setSectionMuteMask(sectionMuteMask_.load(std::memory_order_relaxed));
}

void OpenAmNl3Processor::releaseResources()
{
    reset();
}

void OpenAmNl3Processor::reset()
{
    engine_.panic();
    safetyLimiter_.reset();
    postFx_.reset();
    telHeldNotesLo_.store(0, std::memory_order_relaxed);
    telHeldNotesHi_.store(0, std::memory_order_relaxed);
    telPitchStick_.store(0.0f, std::memory_order_relaxed);
}

bool OpenAmNl3Processor::isBusesLayoutSupported(const BusesLayout &layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void OpenAmNl3Processor::pushCommand(const AudioCommand &cmd) noexcept
{
    const int head = cmdHead_.load(std::memory_order_relaxed);
    const int next = (head + 1) % CMD_CAP;
    if (next == cmdTail_.load(std::memory_order_acquire))
        return;
    cmdRing_[static_cast<size_t>(head)] = cmd;
    cmdHead_.store(next, std::memory_order_release);
}

void OpenAmNl3Processor::drainAudioCommands() noexcept
{
    while (cmdTail_.load(std::memory_order_relaxed) != cmdHead_.load(std::memory_order_acquire)) {
        const int tail = cmdTail_.load(std::memory_order_relaxed);
        const AudioCommand cmd = cmdRing_[static_cast<size_t>(tail)];
        cmdTail_.store((tail + 1) % CMD_CAP, std::memory_order_release);

        if (cmd.type == CMD_ARP_MASK) {
            engine_.setArpMask(static_cast<uint16_t>(cmd.arg1), cmd.arg2);
            continue;
        }
        if (cmd.type == CMD_CHORD_MEM) {
            engine_.setChordMemory(cmd.arg1, cmd.chord.data());
            continue;
        }
        if (cmd.type == CMD_CHORD_LEARN_START) {
            engine_.beginChordLearn();
            continue;
        }
        if (cmd.type == CMD_CHORD_LEARN_COMMIT) {
            if (engine_.commitChordLearn()) {
                const auto &p = engine_.program();
                learnedChordCount_.store(p.chordCount, std::memory_order_relaxed);
                for (int i = 0; i < nl3::MAX_CHORD_NOTES; ++i)
                    learnedChordPos_[static_cast<size_t>(i)].store(p.chordPositions[static_cast<size_t>(i)], std::memory_order_relaxed);
                pendingLearnSync_.store(true, std::memory_order_release);
            }
            continue;
        }
        if (cmd.type == CMD_STACK_LEARN_START) {
            engine_.beginStackLearn();
            continue;
        }
        if (cmd.type == CMD_STACK_LEARN_COMMIT) {
            if (engine_.commitStackLearn()) {
                const auto &p = engine_.program();
                learnedChordCount_.store(p.chordCount, std::memory_order_relaxed);
                for (int i = 0; i < nl3::MAX_CHORD_NOTES; ++i)
                    learnedChordPos_[static_cast<size_t>(i)].store(p.chordPositions[static_cast<size_t>(i)], std::memory_order_relaxed);
                pendingLearnSync_.store(true, std::memory_order_release);
            }
            continue;
        }
        if (cmd.type == CMD_MUTE_MASK) {
            engine_.setSectionMuteMask(static_cast<uint8_t>(cmd.arg1));
            continue;
        }
        if (cmd.type == CMD_AUDITION_ON) {
            engine_.noteOn(std::clamp(cmd.arg1, 0, 127), 100);
            continue;
        }
        if (cmd.type == CMD_AUDITION_OFF) {
            engine_.noteOff(std::clamp(cmd.arg1, 0, 127));
            continue;
        }
        if (cmd.type == CMD_UI_NOTE_ON) {
            engine_.noteOn(std::clamp(cmd.arg1, 0, 127), std::clamp(cmd.arg2, 1, 127));
            continue;
        }
        if (cmd.type == CMD_UI_NOTE_OFF) {
            engine_.noteOff(std::clamp(cmd.arg1, 0, 127));
            continue;
        }
        if (cmd.type == CMD_UI_PITCH_BEND) {
            engine_.setPitchBend(static_cast<double>(std::clamp(cmd.fval, -1.0f, 1.0f)));
            continue;
        }
        if (cmd.type == CMD_UI_MOD_WHEEL) {
            engine_.setModWheel(static_cast<double>(std::clamp(cmd.fval, 0.0f, 1.0f)));
            continue;
        }
        if (cmd.type == CMD_RELEASE_ALL) {
            engine_.releaseAllNotes(cmd.arg1 != 0);
            continue;
        }
        if (cmd.type == CMD_PANIC) {
            engine_.panic();
        }
    }
}

// A host bypass drops MIDI and its note-offs. The first bypassed block releases every note and the pedal.
void OpenAmNl3Processor::processBlockBypassed(juce::AudioBuffer<float> &buffer, juce::MidiBuffer &)
{
    if (!bypassed_) {
        engine_.releaseAllNotes(true);
        const auto &tel = engine_.getTelemetry();
        telHeldNotesLo_.store(tel.heldNotesLo, std::memory_order_relaxed);
        telHeldNotesHi_.store(tel.heldNotesHi, std::memory_order_relaxed);
        telLogicalNotes_.store(tel.activeLogicalNotes, std::memory_order_relaxed);
    }
    bypassed_ = true;
    buffer.clear();
}

void OpenAmNl3Processor::processBlock(juce::AudioBuffer<float> &buffer, juce::MidiBuffer &midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    bypassed_ = false;
    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0)
        return;

    const double blockStartMs = juce::Time::getMillisecondCounterHiRes();

    // 1. Drain UI commands & lock-free extended settings / voice / macro snapshots (only copy when version changes)
    drainAudioCommands();
    const uint32_t cfgVer = extCfgVersion_.load(std::memory_order_acquire);
    const bool nonRt = isNonRealtime();
    if (cfgVer != lastAudioExtCfgVersion_ || nonRt != lastAudioNonRealtime_) {
        lastAudioExtCfgVersion_ = cfgVer;
        lastAudioNonRealtime_ = nonRt;
        const auto prev = rtSettingsAudio_;
        rtSettingsAudio_ = rtSettingsBuf_.read();
        // The new settings can filter or move the note-off of a held key.
        if (rtSettingsAudio_.midiChannelFilter != prev.midiChannelFilter || rtSettingsAudio_.mpeEnabled != prev.mpeEnabled
            || rtSettingsAudio_.scaleLockType != prev.scaleLockType || rtSettingsAudio_.scaleLockRoot != prev.scaleLockRoot
            || rtSettingsAudio_.sustainInverted != prev.sustainInverted)
            engine_.releaseAllNotes(true);
        nl3::ExtendedVoiceConfig vcfg = extVoiceCfgBuf_.read();
        const int activeQual = nonRt ? rtSettingsAudio_.offlineQuality : rtSettingsAudio_.realtimeQuality;
        vcfg.qualityOverride = activeQual < 0 ? -1 : (activeQual == 0 ? 0 : 1);
        engine_.setExtendedConfig(vcfg);
        macroRtAudio_ = macroRtBuf_.read();
    }

    // 2. Sync APVTS + MidiCcMapping + Macro offsets into engine (O(1) entry dereference, zero hash lookups)
    const bool macrosActive = hasActiveMacros_.load(std::memory_order_relaxed);
    std::array<float, nl3::N_TOTAL_PARAMS> macroOffsets{};
    if (macrosActive) {
        for (const auto &m : macroRtAudio_) {
            for (int t = 0; t < suite::MacroSlot::kMaxTargets; ++t) {
                const int pid = m.paramIndex[static_cast<size_t>(t)];
                const float depth = m.depth[static_cast<size_t>(t)];
                if (pid < 0 || pid >= nl3::N_TOTAL_PARAMS || std::abs(depth) < 1e-4f)
                    continue;
                const float src = m.bipolar[static_cast<size_t>(t)] ? (m.value * 2.0f - 1.0f) : m.value;
                macroOffsets[static_cast<size_t>(pid)] += src * depth;
            }
        }
    }

    const bool forceSync = pendingFullSync_.exchange(false, std::memory_order_acq_rel);
    for (int id = 0; id < nl3::N_TOTAL_PARAMS; ++id) {
        const size_t idx = static_cast<size_t>(id);
        const float hostRaw = (rawParams_[idx] != nullptr) ? rawParams_[idx]->load(std::memory_order_relaxed) : 0.0f;
        const int hostInt = juce::roundToInt(hostRaw);
        if (forceSync) {
            lastHostVals_[idx] = hostInt;
        } else if (hostInt != lastHostVals_[idx]) {
            lastHostVals_[idx] = hostInt;
            hwCcOverride_[idx].store(HW_CC_UNSET, std::memory_order_relaxed);
        }

        const int mappedVal = juce::roundToInt(MidiCcMapping::valueForEntry(midiCcEntries_[idx], rawParams_[idx]));
        const int hwVal = hwCcOverride_[idx].load(std::memory_order_relaxed);
        int eff = (hwVal != HW_CC_UNSET) ? hwVal : mappedVal;
        if (macrosActive && std::abs(macroOffsets[idx]) > 1e-4f) {
            const auto info = nl3::getParamInfo(id);
            const float span = static_cast<float>(info.maxVal - info.minVal);
            eff = std::clamp(eff + juce::roundToInt(macroOffsets[idx] * span), info.minVal, info.maxVal);
        }
        if (forceSync || eff != lastAppliedVals_[idx]) {
            lastAppliedVals_[idx] = eff;
            engine_.setParam(id, eff);
        }
    }
    if (forceSync) {
        engine_.setArpMask(arpMask_.load(std::memory_order_relaxed), arpMaskLen_.load(std::memory_order_relaxed));
        engine_.setSectionMuteMask(sectionMuteMask_.load(std::memory_order_relaxed));
    }

    // 3. Host clock info
    double bpm = static_cast<double>(lastAppliedVals_[nl3::P_MASTER_BPM]);
    double ppq = 0.0;
    bool playing = false;
    if (auto *ph = getPlayHead()) {
        if (const auto pos = ph->getPosition()) {
            if (pos->getBpm().hasValue())
                bpm = *pos->getBpm();
            if (pos->getPpqPosition().hasValue())
                ppq = *pos->getPpqPosition();
            playing = pos->getIsPlaying();
        }
    }
    engine_.setHostClock(bpm, ppq, playing);

    // 4. Sample-accurate MIDI dispatch & audio rendering
    float *outL = buffer.getWritePointer(0);
    float *outR = (buffer.getNumChannels() > 1) ? buffer.getWritePointer(1) : outL;
    int cursor = 0;

    auto handleMidiMessage = [&](const juce::MidiMessage &msg) noexcept {
        if (msg.isSysEx()) {
            const uint8_t *raw = msg.getRawData();
            const int len = msg.getRawDataSize();
            nl3::Program decoded;
            if (len == static_cast<int>(nl3::SYX_PROGRAM_SIZE)
                && nl3::decodeSyxProgram(raw, static_cast<size_t>(len), decoded)) {
                engine_.loadProgram(decoded, true);
                int id = 0;
                while (id < nl3::N_TOTAL_PARAMS) {
                    const int paramId = id++;
                    if (nl3::isGlobalParam(paramId))
                        continue;
                    const size_t idx = static_cast<size_t>(paramId);
                    if (MidiCcMapping::isLockedEntry(midiCcEntries_[idx])) {
                        engine_.setParam(paramId, lastAppliedVals_[idx]);
                        continue;
                    }
                    const int v = decoded.getParam(paramId);
                    hwCcOverride_[idx].store(v, std::memory_order_relaxed);
                    lastAppliedVals_[idx] = v;
                }
                arpMask_.store(decoded.arpMask, std::memory_order_relaxed);
                arpMaskLen_.store(std::clamp<int>(decoded.arpMaskLen, 1, 16), std::memory_order_relaxed);
                pendingSyxProg_ = decoded;
                pendingSyxReady_.store(true, std::memory_order_release);
            }
            return;
        }

        const int chFilter = rtSettingsAudio_.midiChannelFilter;
        const int msgCh = msg.getChannel();
        if (!rtSettingsAudio_.mpeEnabled && chFilter > 0 && msgCh > 0 && msgCh != chFilter)
            return;

        if (msg.isNoteOn()) {
            const int lockedNote = suite::applyScaleLock(
                msg.getNoteNumber(),
                rtSettingsAudio_.scaleLockRoot,
                static_cast<suite::ScaleLockType>(rtSettingsAudio_.scaleLockType));
            const int vel = suite::shapeVelocity127(msg.getVelocity(), rtSettingsAudio_.velocityCurve);
            if (rtSettingsAudio_.mpeEnabled && msgCh >= 2 && msgCh <= 16)
                engine_.noteOnChannel(lockedNote, vel, msgCh);
            else
                engine_.noteOn(lockedNote, vel);
            return;
        }
        if (msg.isNoteOff()) {
            const int lockedNote = suite::applyScaleLock(
                msg.getNoteNumber(),
                rtSettingsAudio_.scaleLockRoot,
                static_cast<suite::ScaleLockType>(rtSettingsAudio_.scaleLockType));
            if (rtSettingsAudio_.mpeEnabled && msgCh >= 2 && msgCh <= 16)
                engine_.noteOffChannel(lockedNote, msgCh);
            else
                engine_.noteOff(lockedNote);
            return;
        }
        if (msg.isPitchWheel()) {
            const double norm = (static_cast<double>(msg.getPitchWheelValue()) - 8192.0) / 8192.0;
            if (rtSettingsAudio_.mpeEnabled && msgCh >= 2 && msgCh <= 16) {
                engine_.setMpeChannelBend(msgCh, norm * static_cast<double>(rtSettingsAudio_.mpePitchBendRange));
                return;
            }
            engine_.setPitchBend(norm);
            return;
        }
        if (msg.isAftertouch()) {
            const double val = static_cast<double>(suite::shapeCurve01(
                static_cast<float>(msg.getAfterTouchValue()) / 127.0f, rtSettingsAudio_.aftertouchCurve));
            engine_.setPolyAftertouch(msg.getNoteNumber(), val);
            return;
        }
        if (msg.isChannelPressure()) {
            const double val = static_cast<double>(suite::shapeCurve01(
                static_cast<float>(msg.getChannelPressureValue()) / 127.0f, rtSettingsAudio_.aftertouchCurve));
            if (rtSettingsAudio_.mpeEnabled && msgCh >= 2 && msgCh <= 16) {
                engine_.setMpeChannelPressure(msgCh, val);
                return;
            }
            engine_.setAftertouch(val);
            return;
        }
        if (msg.isAllSoundOff()) {
            engine_.panic();
            return;
        }
        if (msg.isAllNotesOff()) {
            engine_.releaseAllNotes(true);
            return;
        }
        if (msg.isControllerOfType(121)) {
            engine_.resetControllers();
            midiCc.clearPerformance();
            for (auto &ov : hwCcOverride_)
                ov.store(HW_CC_UNSET, std::memory_order_relaxed);
            return;
        }
        if (msg.isProgramChange()) {
            if (rtSettingsAudio_.ignoreProgramChange)
                return;
            pendingMidiBank_.store(pendingBankSelect_, std::memory_order_relaxed);
            pendingMidiPc_.store(msg.getProgramChangeNumber(), std::memory_order_release);
            return;
        }
        if (!msg.isController())
            return;

        const int cc = msg.getControllerNumber();
        const int val = msg.getControllerValue();

        if (rtSettingsAudio_.mpeEnabled && cc == 74 && msgCh >= 2 && msgCh <= 16) {
            engine_.setMpeChannelSlide(msgCh, static_cast<double>(val) / 127.0);
            return;
        }

        // User-assigned right-click CC mappings take priority over the 95-CC hardware chart
        if (midiCc.applyCc(cc, val)) {
            for (int id = 0; id < nl3::N_TOTAL_PARAMS; ++id) {
                const size_t idx = static_cast<size_t>(id);
                if (midiCcEntries_[idx] != nullptr
                    && midiCcEntries_[idx]->binding.load(std::memory_order_relaxed).cc == cc) {
                    hwCcOverride_[idx].store(HW_CC_UNSET, std::memory_order_relaxed);
                }
                const int hwVal = hwCcOverride_[idx].load(std::memory_order_relaxed);
                const int eff = (hwVal != HW_CC_UNSET)
                    ? hwVal
                    : juce::roundToInt(MidiCcMapping::valueForEntry(midiCcEntries_[idx], rawParams_[idx]));
                if (eff != lastAppliedVals_[idx]) {
                    lastAppliedVals_[idx] = eff;
                    engine_.setParam(id, eff);
                }
            }
            lastSession_.markDirty();
            return;
        }

        const auto act = nl3::mapHardwareMidiCc(cc, val);
        if (act.kind == nl3::MidiCcKind::ModWheel) {
            engine_.setModWheel(static_cast<double>(act.value) / 127.0);
            return;
        }
        if (act.kind == nl3::MidiCcKind::ChannelVolume) {
            engine_.setCcVolume(static_cast<double>(act.value) / 127.0);
            return;
        }
        if (act.kind == nl3::MidiCcKind::Pan) {
            engine_.setCcPan((static_cast<double>(act.value) - 64.0) / 64.0);
            return;
        }
        if (act.kind == nl3::MidiCcKind::Expression) {
            engine_.setExpression(static_cast<double>(act.value) / 127.0);
            return;
        }
        if (act.kind == nl3::MidiCcKind::BankSelectLsb) {
            pendingBankSelect_ = act.value;
            return;
        }
        if (act.kind == nl3::MidiCcKind::SustainPedal) {
            const bool down = (act.value != 0) ^ rtSettingsAudio_.sustainInverted;
            engine_.setSustain(down);
            return;
        }
        auto applyHwParam = [&](int pid, int pval) noexcept {
            if (pid < 0 || pid >= nl3::N_TOTAL_PARAMS)
                return;
            const size_t idx = static_cast<size_t>(pid);
            if (MidiCcMapping::isLockedEntry(midiCcEntries_[idx]))
                return;
            hwCcOverride_[idx].store(pval, std::memory_order_relaxed);
            lastAppliedVals_[idx] = pval;
            engine_.setParam(pid, pval);
            lastSession_.markDirty();
        };
        if (act.kind == nl3::MidiCcKind::FilterType12) {
            applyHwParam(act.paramId, act.value);
            applyHwParam(act.paramId2, act.value2);
            return;
        }
        if (act.kind == nl3::MidiCcKind::DirectParam)
            applyHwParam(act.paramId, act.value);
    };

    for (const auto metadata : midiMessages) {
        const int pos = std::clamp(metadata.samplePosition, cursor, numSamples);
        if (pos > cursor) {
            engine_.process(outL + cursor, outR + cursor, pos - cursor, cursor);
            cursor = pos;
        }
        handleMidiMessage(metadata.getMessage());
    }
    if (cursor < numSamples)
        engine_.process(outL + cursor, outR + cursor, numSamples - cursor, cursor);

    // Emit arpeggiator MIDI Out events sample-accurately (zero heap allocation)
    midiMessages.clear();
    nl3::ArpMidiOutEvent arpEvs[64];
    const int nArp = engine_.drainArpMidiOut(arpEvs, 64);
    for (int i = 0; i < nArp; ++i) {
        const uint8_t raw[3] = {
            static_cast<uint8_t>(arpEvs[i].velocity > 0 ? 0x90 : 0x80),
            arpEvs[i].note,
            arpEvs[i].velocity
        };
        midiMessages.addEvent(raw, 3, std::clamp(arpEvs[i].sampleOffset, 0, numSamples - 1));
    }

    // Optional studio Post-FX Rack (bypassed by default) + Output Safety Limiter + Standalone metronome/recorder
    postFx_.process(outL, outR, numSamples, rtSettingsAudio_.postFx, bpm);
    safetyLimiter_.process(outL, outR, numSamples);
    auto &standaloneBridge = suite::StandaloneAudioBridge::instance();
    standaloneBridge.mixMetronomeIfEnabled(outL, outR, numSamples, currentSampleRate_);
    if (standaloneBridge.isRecordingWav()) {
        const float *chPtrs[2] = {outL, outR};
        standaloneBridge.tapAudioBlock(chPtrs, (buffer.getNumChannels() > 1) ? 2 : 1, numSamples);
    }

    // 5. Publish telemetry atomics (NO MessageManager::callAsync on the audio thread!)
    const auto tel = engine_.getTelemetry();
    telLogicalNotes_.store(tel.activeLogicalNotes, std::memory_order_relaxed);
    telVoices_.store(tel.activeVoices, std::memory_order_relaxed);
    telPeakL_.store(safetyLimiter_.peakL(), std::memory_order_relaxed);
    telPeakR_.store(safetyLimiter_.peakR(), std::memory_order_relaxed);
    telLimiterGrDb_.store(safetyLimiter_.gainReductionDb(), std::memory_order_relaxed);
    telClipped_.store(safetyLimiter_.clipped(), std::memory_order_relaxed);
    telWheel_.store(tel.morphWheel, std::memory_order_relaxed);
    telAtouch_.store(tel.morphAtouch, std::memory_order_relaxed);
    telVel_.store(tel.morphVelocity, std::memory_order_relaxed);
    telKbd_.store(tel.morphKeyboard, std::memory_order_relaxed);
    telModWheel_.store(tel.rawModWheel, std::memory_order_relaxed);
    telPitchStick_.store(tel.rawPitchBend, std::memory_order_relaxed);
    telHeldNotesLo_.store(tel.heldNotesLo, std::memory_order_relaxed);
    telHeldNotesHi_.store(tel.heldNotesHi, std::memory_order_relaxed);
    telArpMaskStep_.store(tel.arpMaskStep, std::memory_order_relaxed);
    telLastNote_.store(tel.lastPlayedNote, std::memory_order_relaxed);
    telChordLearning_.store(tel.chordLearning, std::memory_order_relaxed);
    telStackLearning_.store(tel.stackLearning, std::memory_order_relaxed);

    const double elapsedMs = std::max(0.0, juce::Time::getMillisecondCounterHiRes() - blockStartMs);
    const double budgetMs = (static_cast<double>(numSamples) * 1000.0) / std::max(8000.0, currentSampleRate_);
    const float cpuNow = static_cast<float>(std::clamp((elapsedMs / std::max(0.05, budgetMs)) * 100.0, 0.0, 100.0));
    const float prevCpu = telCpuPct_.load(std::memory_order_relaxed);
    telCpuPct_.store(prevCpu * 0.85f + cpuNow * 0.15f, std::memory_order_relaxed);
}

void OpenAmNl3Processor::timerCallback()
{
    pollPendingAsyncUpdates();
    syncLatencyOnMessageThread();
}

void OpenAmNl3Processor::syncLatencyOnMessageThread()
{
    const int wanted = desiredLatencySamples_.load(std::memory_order_acquire);
    if (wanted != getLatencySamples())
        setLatencySamples(wanted);
}

void OpenAmNl3Processor::pollPendingAsyncUpdates()
{
    if (pendingSyxReady_.exchange(false, std::memory_order_acq_rel)) {
        applyProgramRespectingLocks(pendingSyxProg_, true, false);
        updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
        lastSession_.markDirty();
    }
    const int pc = pendingMidiPc_.exchange(-1, std::memory_order_acq_rel);
    if (pc >= 0) {
        const int bank = pendingMidiBank_.load(std::memory_order_relaxed);
        const int targetBank = (bank >= 0 && bank < getNumBanks()) ? bank : getCurrentBankIndex();
        selectBankAndSlot(targetBank, pc);
    }
    if (pendingLearnSync_.exchange(false, std::memory_order_acq_rel)) {
        const int cnt = std::clamp(learnedChordCount_.load(std::memory_order_relaxed), 0, nl3::MAX_CHORD_NOTES);
        {
            std::lock_guard<std::mutex> lock(progMetaMutex_);
            metaTemplate_.chordCount = static_cast<uint8_t>(cnt);
            for (int i = 0; i < nl3::MAX_CHORD_NOTES; ++i)
                metaTemplate_.chordPositions[static_cast<size_t>(i)] =
                    static_cast<int8_t>(learnedChordPos_[static_cast<size_t>(i)].load(std::memory_order_relaxed));
        }
        setParamFromUi(nl3::P_CHORD_MEM, 1);
        programRevision_.fetch_add(1, std::memory_order_relaxed);
    }
}

int OpenAmNl3Processor::getEffectiveParamValue(int paramId) const noexcept
{
    if (paramId < 0 || paramId >= nl3::N_TOTAL_PARAMS)
        return 0;
    const size_t idx = static_cast<size_t>(paramId);
    const int hw = hwCcOverride_[idx].load(std::memory_order_relaxed);
    if (hw != HW_CC_UNSET)
        return hw;
    return juce::roundToInt(MidiCcMapping::valueForEntry(midiCcEntries_[idx], rawParams_[idx]));
}

bool OpenAmNl3Processor::isParamLocked(int paramId) const noexcept
{
    if (paramId < 0 || paramId >= nl3::N_TOTAL_PARAMS)
        return false;
    return MidiCcMapping::isLockedEntry(midiCcEntries_[static_cast<size_t>(paramId)]);
}

uint64_t OpenAmNl3Processor::computeUiParamHash() const noexcept
{
    uint64_t h = 14695981039346656037ULL;
    auto mix = [&](uint64_t v) noexcept {
        h ^= v;
        h *= 1099511628211ULL;
    };
    mix(programRevision_.load(std::memory_order_relaxed));
    mix(midiCc.revision());
    mix(sectionMuteMask_.load(std::memory_order_relaxed));
    mix(comparing_.load(std::memory_order_relaxed) ? 1u : 0u);
    mix(static_cast<uint64_t>(arpMask_.load(std::memory_order_relaxed)));
    mix(static_cast<uint64_t>(arpMaskLen_.load(std::memory_order_relaxed)));
    for (int id = 0; id < nl3::N_TOTAL_PARAMS; ++id)
        mix(static_cast<uint64_t>(static_cast<uint32_t>(getEffectiveParamValue(id))));
    return h;
}

void OpenAmNl3Processor::setParamFromUi(int paramId, int value)
{
    if (paramId < 0 || paramId >= nl3::N_TOTAL_PARAMS)
        return;
    const size_t idx = static_cast<size_t>(paramId);
    hwCcOverride_[idx].store(HW_CC_UNSET, std::memory_order_relaxed);
    midiCc.clearOverride(paramIds_[idx]);
    if (auto *p = apvts.getParameter(paramIds_[idx])) {
        const float norm = p->convertTo0to1(static_cast<float>(value));
        p->beginChangeGesture();
        p->setValueNotifyingHost(norm);
        p->endChangeGesture();
    }
}

int OpenAmNl3Processor::getNumBanks() const noexcept
{
    std::lock_guard<std::mutex> lock(bankMutex_);
    return static_cast<int>(banks_.size());
}

juce::String OpenAmNl3Processor::getBankName(int bankIdx) const
{
    std::lock_guard<std::mutex> lock(bankMutex_);
    if (bankIdx < 0 || bankIdx >= static_cast<int>(banks_.size()))
        return {};
    return banks_[static_cast<size_t>(bankIdx)].name;
}

int OpenAmNl3Processor::getBankSize(int bankIdx) const noexcept
{
    std::lock_guard<std::mutex> lock(bankMutex_);
    if (bankIdx < 0 || bankIdx >= static_cast<int>(banks_.size()))
        return 0;
    return static_cast<int>(banks_[static_cast<size_t>(bankIdx)].programs.size());
}

void OpenAmNl3Processor::applyProgramRespectingLocks(const nl3::Program &prog, bool updateSavedSnapshot, bool pushAudioReset)
{
    comparing_.store(false, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lock(progMetaMutex_);
        metaTemplate_ = prog;
        if (updateSavedSnapshot)
            compareSnapshot_ = prog;
    }
    currentCategory_.store(prog.category, std::memory_order_relaxed);
    arpMask_.store(prog.arpMask, std::memory_order_relaxed);
    arpMaskLen_.store(std::clamp<int>(prog.arpMaskLen, 1, 16), std::memory_order_relaxed);

    // Update all non-global, non-locked APVTS parameters cleanly
    for (int id = 0; id < nl3::N_TOTAL_PARAMS; ++id) {
        if (nl3::isGlobalParam(id))
            continue;
        const size_t idx = static_cast<size_t>(id);
        if (midiCc.isLocked(paramIds_[idx]))
            continue;
        const int hw = hwCcOverride_[idx].load(std::memory_order_relaxed);
        const int progVal = prog.getParam(id);
        const int targetVal = (!pushAudioReset && hw != HW_CC_UNSET) ? hw : progVal;
        hwCcOverride_[idx].store(HW_CC_UNSET, std::memory_order_relaxed);
        midiCc.clearOverride(paramIds_[idx]);
        if (auto *p = apvts.getParameter(paramIds_[idx])) {
            const float norm = p->convertTo0to1(static_cast<float>(targetVal));
            p->setValueNotifyingHost(norm);
        }
    }

    if (pushAudioReset) {
        // Gracefully release active notes & reset mono/arp/legato state on program recall
        pushCommand({CMD_RELEASE_ALL, 0, 0, {}});

        AudioCommand maskCmd;
        maskCmd.type = CMD_ARP_MASK;
        maskCmd.arg1 = prog.arpMask;
        maskCmd.arg2 = std::clamp<int>(prog.arpMaskLen, 1, 16);
        pushCommand(maskCmd);

        AudioCommand chordCmd;
        chordCmd.type = CMD_CHORD_MEM;
        chordCmd.arg1 = prog.chordCount;
        chordCmd.chord = prog.chordPositions;
        pushCommand(chordCmd);
    }

    if (updateSavedSnapshot) {
        const nl3::Program postSnap = getCurrentProgramSnapshot();
        savedPatchHash_ = suite::fnv1a64(postSnap.core.data(), postSnap.core.size() * sizeof(int))
                        ^ suite::fnv1a64(postSnap.morph.data(), sizeof(postSnap.morph));
    }
    programRevision_.fetch_add(1, std::memory_order_relaxed);
}

void OpenAmNl3Processor::selectBankAndSlot(int bankIdx, int slotIdx)
{
    nl3::Program chosen;
    int clampedBank = 0;
    int clampedSlot = 0;
    {
        std::lock_guard<std::mutex> lock(bankMutex_);
        if (banks_.empty())
            return;
        clampedBank = std::clamp(bankIdx, 0, static_cast<int>(banks_.size()) - 1);
        const auto &progs = banks_[static_cast<size_t>(clampedBank)].programs;
        if (progs.empty())
            return;
        clampedSlot = std::clamp(slotIdx, 0, static_cast<int>(progs.size()) - 1);
        chosen = progs[static_cast<size_t>(clampedSlot)];
    }
    currentBank_.store(clampedBank, std::memory_order_relaxed);
    currentSlot_.store(clampedSlot, std::memory_order_relaxed);
    applyProgramRespectingLocks(chosen, true);
    updateHostDisplay(ChangeDetails().withProgramChanged(true).withNonParameterStateChanged(true));
    lastSession_.markDirty();
}

void OpenAmNl3Processor::stepProgram(int delta)
{
    const int bank = getCurrentBankIndex();
    const int n = getBankSize(bank);
    if (n <= 0)
        return;
    int next = (getCurrentSlotIndex() + delta) % n;
    if (next < 0)
        next += n;
    selectBankAndSlot(bank, next);
}

void OpenAmNl3Processor::stepBank(int delta)
{
    const int nb = getNumBanks();
    if (nb <= 0)
        return;
    int next = (getCurrentBankIndex() + delta) % nb;
    if (next < 0)
        next += nb;
    selectBankAndSlot(next, 0);
}

nl3::Program OpenAmNl3Processor::getCurrentProgramSnapshot() const
{
    nl3::Program snap;
    {
        std::lock_guard<std::mutex> lock(progMetaMutex_);
        snap = metaTemplate_;
    }
    for (int id = 0; id < nl3::N_TOTAL_PARAMS; ++id)
        snap.setParam(id, getEffectiveParamValue(id));
    snap.setCategory(static_cast<uint8_t>(std::clamp(currentCategory_.load(std::memory_order_relaxed), 0, nl3::N_CATEGORIES - 1)));
    snap.arpMask = arpMask_.load(std::memory_order_relaxed);
    snap.arpMaskLen = static_cast<uint8_t>(std::clamp(arpMaskLen_.load(std::memory_order_relaxed), 1, 16));
    return snap;
}

juce::String OpenAmNl3Processor::getCurrentProgramDisplayName() const
{
    std::lock_guard<std::mutex> lock(progMetaMutex_);
    return juce::String(metaTemplate_.name);
}

void OpenAmNl3Processor::setCurrentNameAndCategory(const juce::String &name, int category)
{
    {
        std::lock_guard<std::mutex> lock(progMetaMutex_);
        metaTemplate_.setName(name.toStdString());
        metaTemplate_.setCategory(static_cast<uint8_t>(std::clamp(category, 0, nl3::N_CATEGORIES - 1)));
    }
    currentCategory_.store(std::clamp(category, 0, nl3::N_CATEGORIES - 1), std::memory_order_relaxed);
    programRevision_.fetch_add(1, std::memory_order_relaxed);
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
    lastSession_.markDirty();
}

void OpenAmNl3Processor::loadSoundInit()
{
    applyProgramRespectingLocks(nl3::Program::soundInit(), true);
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
    lastSession_.markDirty();
}

void OpenAmNl3Processor::loadFmInit()
{
    applyProgramRespectingLocks(nl3::Program::fmInit(), true);
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
    lastSession_.markDirty();
}

void OpenAmNl3Processor::toggleCompare()
{
    if (!comparing_.load(std::memory_order_relaxed)) {
        const nl3::Program edited = getCurrentProgramSnapshot();
        nl3::Program orig;
        {
            std::lock_guard<std::mutex> lock(progMetaMutex_);
            compareEditBuffer_ = edited;
            orig = compareSnapshot_;
        }
        applyProgramRespectingLocks(orig, false);
        comparing_.store(true, std::memory_order_relaxed);
        updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
        lastSession_.markDirty();
        return;
    }
    nl3::Program edited;
    {
        std::lock_guard<std::mutex> lock(progMetaMutex_);
        edited = compareEditBuffer_;
    }
    applyProgramRespectingLocks(edited, false);
    comparing_.store(false, std::memory_order_relaxed);
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
    lastSession_.markDirty();
}

void OpenAmNl3Processor::setArpMaskFromUi(uint16_t mask, int len)
{
    const int clampedLen = std::clamp(len, 1, 16);
    arpMask_.store(mask, std::memory_order_relaxed);
    arpMaskLen_.store(clampedLen, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lock(progMetaMutex_);
        metaTemplate_.arpMask = mask;
        metaTemplate_.arpMaskLen = static_cast<uint8_t>(clampedLen);
    }
    AudioCommand cmd;
    cmd.type = CMD_ARP_MASK;
    cmd.arg1 = mask;
    cmd.arg2 = clampedLen;
    pushCommand(cmd);
    programRevision_.fetch_add(1, std::memory_order_relaxed);
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
    lastSession_.markDirty();
}

int OpenAmNl3Processor::getChordCount() const noexcept
{
    std::lock_guard<std::mutex> lock(progMetaMutex_);
    return metaTemplate_.chordCount;
}

std::array<int8_t, nl3::MAX_CHORD_NOTES> OpenAmNl3Processor::getChordPositions() const noexcept
{
    std::lock_guard<std::mutex> lock(progMetaMutex_);
    return metaTemplate_.chordPositions;
}

void OpenAmNl3Processor::setChordMemoryFromUi(int count, const std::array<int8_t, nl3::MAX_CHORD_NOTES> &positions)
{
    const int n = std::clamp(count, 0, nl3::MAX_CHORD_NOTES);
    std::array<int8_t, nl3::MAX_CHORD_NOTES> sorted = {};
    for (int i = 0; i < n; ++i)
        sorted[static_cast<size_t>(i)] = positions[static_cast<size_t>(i)];
    std::sort(sorted.begin(), sorted.begin() + n);
    {
        std::lock_guard<std::mutex> lock(progMetaMutex_);
        metaTemplate_.chordCount = static_cast<uint8_t>(n);
        metaTemplate_.chordPositions = sorted;
    }
    AudioCommand cmd;
    cmd.type = CMD_CHORD_MEM;
    cmd.arg1 = n;
    cmd.chord = sorted;
    pushCommand(cmd);
    programRevision_.fetch_add(1, std::memory_order_relaxed);
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
    lastSession_.markDirty();
}

void OpenAmNl3Processor::startChordLearn() { pushCommand({CMD_CHORD_LEARN_START, 0, 0, {}}); }
void OpenAmNl3Processor::commitChordLearn() { pushCommand({CMD_CHORD_LEARN_COMMIT, 0, 0, {}}); }
void OpenAmNl3Processor::startStackLearn() { pushCommand({CMD_STACK_LEARN_START, 0, 0, {}}); }
void OpenAmNl3Processor::commitStackLearn() { pushCommand({CMD_STACK_LEARN_COMMIT, 0, 0, {}}); }

void OpenAmNl3Processor::toggleSectionMuteBit(uint8_t bit)
{
    const uint8_t next = static_cast<uint8_t>(sectionMuteMask_.load(std::memory_order_relaxed) ^ bit);
    sectionMuteMask_.store(next, std::memory_order_relaxed);
    pushCommand({CMD_MUTE_MASK, next, 0, {}});
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
    lastSession_.markDirty();
}

void OpenAmNl3Processor::triggerAuditionNote(bool down, int midiNote)
{
    pushCommand({down ? CMD_AUDITION_ON : CMD_AUDITION_OFF, midiNote, 0, {}, 0.0f});
}

void OpenAmNl3Processor::uiNoteOn(int midiNote, int velocity)
{
    const int n = std::clamp(midiNote, 0, 127);
    const int v = std::clamp(velocity, 1, 127);
    if (n < 64)
        telHeldNotesLo_.fetch_or(1ULL << n, std::memory_order_relaxed);
    if (n >= 64)
        telHeldNotesHi_.fetch_or(1ULL << (n - 64), std::memory_order_relaxed);
    pushCommand({CMD_UI_NOTE_ON, n, v, {}, 0.0f});
}

void OpenAmNl3Processor::uiNoteOff(int midiNote)
{
    const int n = std::clamp(midiNote, 0, 127);
    if (n < 64)
        telHeldNotesLo_.fetch_and(~(1ULL << n), std::memory_order_relaxed);
    if (n >= 64)
        telHeldNotesHi_.fetch_and(~(1ULL << (n - 64)), std::memory_order_relaxed);
    pushCommand({CMD_UI_NOTE_OFF, n, 0, {}, 0.0f});
}

void OpenAmNl3Processor::uiSetPitchStick(float normMinus1To1)
{
    const float clamped = std::clamp(normMinus1To1, -1.0f, 1.0f);
    telPitchStick_.store(clamped, std::memory_order_relaxed);
    pushCommand({CMD_UI_PITCH_BEND, 0, 0, {}, clamped});
}

void OpenAmNl3Processor::uiSetModWheel(float norm0To1)
{
    const float clamped = std::clamp(norm0To1, 0.0f, 1.0f);
    telModWheel_.store(clamped, std::memory_order_relaxed);
    const bool wheelActive = getEffectiveParamValue(nl3::P_ACT_WHEEL) != 0;
    telWheel_.store(wheelActive ? clamped : 0.0f, std::memory_order_relaxed);
    pushCommand({CMD_UI_MOD_WHEEL, 0, 0, {}, clamped});
}

void OpenAmNl3Processor::sendPanic()
{
    telHeldNotesLo_.store(0, std::memory_order_relaxed);
    telHeldNotesHi_.store(0, std::memory_order_relaxed);
    pushCommand({CMD_PANIC, 0, 0, {}, 0.0f});
}

// Host program API exposes flat view of Bank 1 + Bank 2 (+ User)
int OpenAmNl3Processor::getNumPrograms()
{
    std::lock_guard<std::mutex> lock(bankMutex_);
    int total = 0;
    for (const auto &b : banks_)
        total += static_cast<int>(b.programs.size());
    const int count = std::max(1, total);
    return (wrapperType == wrapperType_VST3) ? std::max(HOST_PROGRAMS, count) : count;
}

int OpenAmNl3Processor::getCurrentProgram()
{
    std::lock_guard<std::mutex> lock(bankMutex_);
    if (banks_.empty())
        return 0;
    const int cb = std::clamp(currentBank_.load(std::memory_order_relaxed), 0, static_cast<int>(banks_.size()) - 1);
    const int bankSz = static_cast<int>(banks_[static_cast<size_t>(cb)].programs.size());
    const int cs = bankSz > 0 ? std::clamp(currentSlot_.load(std::memory_order_relaxed), 0, bankSz - 1) : 0;
    int offset = 0;
    for (int b = 0; b < cb; ++b)
        offset += static_cast<int>(banks_[static_cast<size_t>(b)].programs.size());
    return offset + cs;
}

void OpenAmNl3Processor::setCurrentProgram(int index)
{
    if (index < 0)
        return;
    int rem = index;
    int targetBank = -1;
    int targetSlot = -1;
    {
        std::lock_guard<std::mutex> lock(bankMutex_);
        for (int b = 0; b < static_cast<int>(banks_.size()); ++b) {
            const int sz = static_cast<int>(banks_[static_cast<size_t>(b)].programs.size());
            if (rem < sz) {
                targetBank = b;
                targetSlot = rem;
                break;
            }
            rem -= sz;
        }
    }
    if (targetBank < 0)
        return;
    selectBankAndSlot(targetBank, targetSlot);
}

const juce::String OpenAmNl3Processor::getProgramName(int index)
{
    std::lock_guard<std::mutex> lock(bankMutex_);
    int rem = std::max(0, index);
    for (int b = 0; b < static_cast<int>(banks_.size()); ++b) {
        const auto &progs = banks_[static_cast<size_t>(b)].programs;
        if (rem < static_cast<int>(progs.size()))
            return juce::String::formatted("%d:%03d ", b + 1, rem + 1) + juce::String(progs[static_cast<size_t>(rem)].name);
        rem -= static_cast<int>(progs.size());
    }
    return "Init sound";
}

void OpenAmNl3Processor::changeProgramName(int, const juce::String &newName)
{
    setCurrentNameAndCategory(newName, getCurrentCategory());
}

std::unique_ptr<juce::XmlElement> OpenAmNl3Processor::programToXml(const nl3::Program &prog)
{
    auto xml = std::make_unique<juce::XmlElement>("OpenAMNL3Program");
    xml->setAttribute("version", 1);
    xml->setAttribute("name", juce::String(prog.name));
    xml->setAttribute("category", static_cast<int>(prog.category));
    xml->setAttribute("arpMask", static_cast<int>(prog.arpMask));
    xml->setAttribute("arpMaskLen", static_cast<int>(prog.arpMaskLen));
    xml->setAttribute("chordCount", static_cast<int>(prog.chordCount));

    juce::StringArray chordArr;
    for (int i = 0; i < nl3::MAX_CHORD_NOTES; ++i)
        chordArr.add(juce::String(static_cast<int>(prog.chordPositions[static_cast<size_t>(i)])));
    xml->setAttribute("chordPos", chordArr.joinIntoString(","));

    for (int id = 0; id < nl3::N_TOTAL_PARAMS; ++id) {
        if (nl3::isGlobalParam(id))
            continue;
        xml->setAttribute(juce::String(nl3::paramIdString(id)), prog.getParam(id));
    }
    return xml;
}

bool OpenAmNl3Processor::xmlToProgram(const juce::XmlElement &xml, nl3::Program &out)
{
    if (!xml.hasTagName("OpenAMNL3Program"))
        return false;
    nl3::Program p = nl3::Program::soundInit();
    p.setName(xml.getStringAttribute("name", "Init sound").toStdString());
    p.setCategory(static_cast<uint8_t>(std::clamp(xml.getIntAttribute("category", 14), 0, nl3::N_CATEGORIES - 1)));
    p.arpMask = static_cast<uint16_t>(xml.getIntAttribute("arpMask", 0xFFFF));
    p.arpMaskLen = static_cast<uint8_t>(std::clamp(xml.getIntAttribute("arpMaskLen", 16), 1, 16));
    p.chordCount = static_cast<uint8_t>(std::clamp(xml.getIntAttribute("chordCount", 2), 0, nl3::MAX_CHORD_NOTES));

    const auto tokens = juce::StringArray::fromTokens(xml.getStringAttribute("chordPos"), ",", "");
    p.chordPositions.fill(0);
    for (int i = 0; i < std::min(tokens.size(), nl3::MAX_CHORD_NOTES); ++i)
        p.chordPositions[static_cast<size_t>(i)] = static_cast<int8_t>(std::clamp(tokens[i].getIntValue(), -127, 127));

    for (int id = 0; id < nl3::N_TOTAL_PARAMS; ++id) {
        if (nl3::isGlobalParam(id))
            continue;
        const juce::String key(nl3::paramIdString(id));
        if (xml.hasAttribute(key))
            p.setParam(id, xml.getIntAttribute(key, p.getParam(id)));
    }
    out = p;
    return true;
}

bool OpenAmNl3Processor::writeCurrentProgram(const juce::String &name, int category, bool alsoExportSyx,
                                             juce::String &outMessage)
{
    setCurrentNameAndCategory(name, category);
    const nl3::Program snap = getCurrentProgramSnapshot();
    const juce::File dir = programFolder();
    if (!dir.createDirectory()) {
        outMessage = "Could not create Programs folder.";
        return false;
    }

    const juce::String base = sanitizeFileName(name);
    const juce::File xmlFile = dir.getChildFile(base + ".oamnl3");
    auto xml = programToXml(snap);
    if (xml == nullptr || !xml->writeTo(xmlFile)) {
        outMessage = "Could not write " + xmlFile.getFileName();
        return false;
    }

    outMessage = "Saved " + xmlFile.getFileName();
    if (alsoExportSyx) {
        const juce::File syxDir = sysexExportFolder();
        syxDir.createDirectory();
        const juce::File syxFile = syxDir.getChildFile(base + ".syx");
        juce::String warn;
        if (exportCurrentProgramSyx(syxFile, warn)) {
            outMessage += " and " + syxFile.getFileName();
            if (warn.isNotEmpty())
                outMessage += "\n" + warn;
        }
    }

    rescanUserBanks();
    syncPatchBankManager();
    {
        std::lock_guard<std::mutex> lock(progMetaMutex_);
        compareSnapshot_ = snap;
    }
    savedPatchHash_ = suite::fnv1a64(snap.core.data(), snap.core.size() * sizeof(int))
                    ^ suite::fnv1a64(snap.morph.data(), sizeof(snap.morph));
    comparing_.store(false, std::memory_order_relaxed);
    return true;
}

bool OpenAmNl3Processor::exportCurrentProgramSyx(const juce::File &destFile, juce::String &outWarning) const
{
    const nl3::Program snap = getCurrentProgramSnapshot();
    uint8_t buf[nl3::SYX_PROGRAM_SIZE];
    nl3::encodeSyxProgram(snap, buf, 0x20, 0x04, 0x00, 0x7F);
    if (!destFile.replaceWithData(buf, sizeof(buf)))
        return false;
    if (snap.hasExtendedFeatures()) {
        outWarning = "Note: Extended OpenAM-NL3 features were omitted in native 261-byte .syx:\n"
                   + juce::String(snap.describeExtendedFeatures());
    }
    return true;
}

bool OpenAmNl3Processor::importSyxOrMidFile(const juce::File &file, juce::String &outSummary)
{
    juce::MemoryBlock mb;
    if (!file.loadFileAsData(mb)) {
        outSummary = "Could not read " + file.getFileName();
        return false;
    }
    std::vector<nl3::BankEntry> entries;
    const bool sortByLoc = file.hasFileExtension("mid");
    if (!nl3::loadSyxOrMidBank(static_cast<const uint8_t *>(mb.getData()), mb.getSize(), entries, sortByLoc)) {
        outSummary = "No valid 261-byte NL3 Programs found in " + file.getFileName();
        return false;
    }

    const juce::File destDir = programFolder().getChildFile(sanitizeFileName(file.getFileNameWithoutExtension()));
    destDir.createDirectory();
    const juce::File copied = destDir.getChildFile(file.getFileName());
    copied.replaceWithData(mb.getData(), mb.getSize());
    rescanUserBanks();
    syncPatchBankManager();
    applyProgramRespectingLocks(entries[0].program, true);
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
    lastSession_.markDirty();
    outSummary = juce::String(static_cast<int>(entries.size())) + " program(s) imported from " + file.getFileName();
    return true;
}

void OpenAmNl3Processor::getStateInformation(juce::MemoryBlock &destData)
{
    auto state = apvts.copyState();
    // Bake active hardware MIDI CC tweaks into the saved parameter snapshot so they survive restart
    for (int id = 0; id < nl3::N_TOTAL_PARAMS; ++id) {
        const size_t idx = static_cast<size_t>(id);
        const int hw = hwCcOverride_[idx].load(std::memory_order_relaxed);
        if (hw != HW_CC_UNSET) {
            auto paramTree = state.getChildWithProperty("id", paramIds_[idx]);
            if (paramTree.isValid())
                paramTree.setProperty("value", static_cast<float>(hw), nullptr);
        }
    }
    midiCc.writeState(state);

    const nl3::Program snap = getCurrentProgramSnapshot();
    nl3::Program compareSnap;
    {
        std::lock_guard<std::mutex> lock(progMetaMutex_);
        compareSnap = compareSnapshot_;
    }

    state.setProperty("progName", juce::String(snap.name), nullptr);
    state.setProperty("progCategory", static_cast<int>(snap.category), nullptr);
    state.setProperty("arpMask", static_cast<int>(snap.arpMask), nullptr);
    state.setProperty("arpMaskLen", static_cast<int>(snap.arpMaskLen), nullptr);
    state.setProperty("chordCount", static_cast<int>(snap.chordCount), nullptr);
    state.setProperty("sectionMuteMask", static_cast<int>(sectionMuteMask_.load(std::memory_order_relaxed)), nullptr);

    juce::StringArray chordArr;
    for (int i = 0; i < nl3::MAX_CHORD_NOTES; ++i)
        chordArr.add(juce::String(static_cast<int>(snap.chordPositions[static_cast<size_t>(i)])));
    state.setProperty("chordPos", chordArr.joinIntoString(","), nullptr);

    state.setProperty("bankIndex", getCurrentBankIndex(), nullptr);
    state.setProperty("slotIndex", getCurrentSlotIndex(), nullptr);
    state.setProperty("uiPage", uiPage.load(std::memory_order_relaxed), nullptr);
    state.setProperty("editSubTab", editSubTab.load(std::memory_order_relaxed), nullptr);
    state.setProperty("windowScale", static_cast<double>(windowScale.load(std::memory_order_relaxed)), nullptr);
    state.setProperty("windowScaleSet", windowScaleSet.load(std::memory_order_relaxed), nullptr);

    if (auto xml = state.createXml()) {
        if (auto cmpXml = programToXml(compareSnap)) {
            auto *cmpWrap = xml->createNewChildElement("CompareSnapshot");
            cmpWrap->addChildElement(cmpXml.release());
        }
        {
            std::lock_guard<std::mutex> lock(settingsMutex_);
            if (auto extXml = extSettings_.toXml())
                xml->addChildElement(extXml.release());
        }
        if (auto abXml = abSlots_.toXml())
            xml->addChildElement(abXml.release());
        copyXmlToBinary(*xml, destData);
    }
}

void OpenAmNl3Processor::setStateInformation(const void *data, int sizeInBytes)
{
    if (lastSession_.shouldIgnoreIncomingState())
        return;

    if (data != nullptr && sizeInBytes == static_cast<int>(nl3::SYX_PROGRAM_SIZE)) {
        const auto *bytes = static_cast<const uint8_t *>(data);
        nl3::Program decoded;
        if (nl3::decodeSyxProgram(bytes, nl3::SYX_PROGRAM_SIZE, decoded)) {
            if (bytes[38] >= 16 && bytes[38] <= nl3::MAX_CHORD_NOTES) {
                decoded.chordCount = bytes[38];
                decoded.chordPositions.fill(0);
            }
            auto suppressDirty = lastSession_.suppressMarkingDirty();
            applyProgramRespectingLocks(decoded, true);
            pendingFullSync_.store(true, std::memory_order_release);
            return;
        }
    }

    auto xml = getXmlFromBinary(data, sizeInBytes);
    if (xml == nullptr || !xml->hasTagName(apvts.state.getType()))
        return;

    {
        auto suppressDirty = lastSession_.suppressMarkingDirty();

        nl3::Program restoredCompare;
        bool hasCompare = false;
        if (auto *cmpWrap = xml->getChildByName("CompareSnapshot")) {
            if (auto *progXml = cmpWrap->getChildByName("OpenAMNL3Program"))
                hasCompare = xmlToProgram(*progXml, restoredCompare);
            xml->removeChildElement(cmpWrap, true);
        }

        const auto prevExt = getExtendedSettings();
        const bool prevLock = prevExt.rt.lockMasterSection;
        auto *masterVolParam = apvts.getParameter(paramIdAt(nl3::P_MASTER_VOL));
        const float prevMasterVolNorm = masterVolParam != nullptr ? masterVolParam->getValue() : 0.78f;

        if (auto *extXml = xml->getChildByName("OpenAMExtendedSettings")) {
            suite::ExtendedSettings restoredExt = prevExt;
            restoredExt.fromXml(extXml);
            if (prevLock) {
                restoredExt.rt.lockMasterSection = true;
                restoredExt.rt.masterVolumeDb = prevExt.rt.masterVolumeDb;
                restoredExt.rt.limiterMode = prevExt.rt.limiterMode;
                restoredExt.rt.limiterCeilingDb = prevExt.rt.limiterCeilingDb;
            }
            applyExtendedSettings(restoredExt, false);
            xml->removeChildElement(extXml, true);
        } else {
            auto restoredExt = prevExt;
            restoredExt.rt.unisonModel = 0;
            restoredExt.rt.unisonVintage = 1.0f;
            restoredExt.rt.unisonBody = 1.0f;
            applyExtendedSettings(restoredExt, false);
        }

        if (auto *abXml = xml->getChildByName("OpenAMAbCompare")) {
            abSlots_.fromXml(abXml);
            xml->removeChildElement(abXml, true);
        }

        auto state = juce::ValueTree::fromXml(*xml);
        midiCc.restoreState(state);
        if (auto ccNode = state.getChildWithName("MidiCcMappings"); ccNode.isValid())
            state.removeChild(ccNode, nullptr);
        if (auto lockNode = state.getChildWithName("LockedParams"); lockNode.isValid())
            state.removeChild(lockNode, nullptr);

        const juce::String pName = state.getProperty("progName", "Init sound").toString();
        const int pCat = std::clamp<int>(state.getProperty("progCategory", 14), 0, nl3::N_CATEGORIES - 1);
        const uint16_t mask = static_cast<uint16_t>(static_cast<int>(state.getProperty("arpMask", 0xFFFF)));
        const int maskLen = std::clamp<int>(state.getProperty("arpMaskLen", 16), 1, 16);
        const int cCount = std::clamp<int>(state.getProperty("chordCount", 2), 0, nl3::MAX_CHORD_NOTES);
        const uint8_t muteMask = static_cast<uint8_t>(static_cast<int>(state.getProperty("sectionMuteMask", 0)));

        std::array<int8_t, nl3::MAX_CHORD_NOTES> cPos = {};
        const auto tokens = juce::StringArray::fromTokens(state.getProperty("chordPos", "0,7").toString(), ",", "");
        for (int i = 0; i < std::min(tokens.size(), nl3::MAX_CHORD_NOTES); ++i)
            cPos[static_cast<size_t>(i)] = static_cast<int8_t>(std::clamp(tokens[i].getIntValue(), -127, 127));
        std::sort(cPos.begin(), cPos.begin() + cCount);

        int clampedBank = 0;
        int clampedSlot = 0;
        {
            std::lock_guard<std::mutex> lock(bankMutex_);
            if (!banks_.empty()) {
                clampedBank = std::clamp<int>(state.getProperty("bankIndex", 0), 0, static_cast<int>(banks_.size()) - 1);
                const int bankSz = static_cast<int>(banks_[static_cast<size_t>(clampedBank)].programs.size());
                clampedSlot = bankSz > 0 ? std::clamp<int>(state.getProperty("slotIndex", 0), 0, bankSz - 1) : 0;
            }
        }

        const int restoredPage = std::clamp<int>(state.getProperty("uiPage", 0), 0, 1);
        const int restoredTab = std::clamp<int>(state.getProperty("editSubTab", 0), 0, 2);
        const float restoredScale = std::clamp<float>(
            static_cast<float>(static_cast<double>(state.getProperty("windowScale", 0.75))), 0.4f, 1.6f);
        const bool restoredScaleSet = state.hasProperty("windowScaleSet")
            ? static_cast<bool>(state.getProperty("windowScaleSet"))
            : state.hasProperty("windowScale");

        apvts.replaceState(state);
        // replaceState does not reset a bool that holds a raw value such as 0.6. Set it to the restored 0 or 1.
        for (auto *param : getParameters())
            if (auto *b = dynamic_cast<juce::AudioParameterBool *>(param))
                param->setValue(b->convertTo0to1(apvts.getRawParameterValue(b->getParameterID())->load()));
        if (prevLock && masterVolParam != nullptr)
            masterVolParam->setValueNotifyingHost(prevMasterVolNorm);
        for (auto &ov : hwCcOverride_)
            ov.store(HW_CC_UNSET, std::memory_order_relaxed);
        midiCc.clearPerformance();
        comparing_.store(false, std::memory_order_relaxed);

        {
            std::lock_guard<std::mutex> lock(progMetaMutex_);
            metaTemplate_.setName(pName.toStdString());
            metaTemplate_.setCategory(static_cast<uint8_t>(pCat));
            metaTemplate_.arpMask = mask;
            metaTemplate_.arpMaskLen = static_cast<uint8_t>(maskLen);
            metaTemplate_.chordCount = static_cast<uint8_t>(cCount);
            metaTemplate_.chordPositions = cPos;
        }
        currentCategory_.store(pCat, std::memory_order_relaxed);
        arpMask_.store(mask, std::memory_order_relaxed);
        arpMaskLen_.store(maskLen, std::memory_order_relaxed);
        sectionMuteMask_.store(muteMask, std::memory_order_relaxed);

        AudioCommand maskCmd;
        maskCmd.type = CMD_ARP_MASK;
        maskCmd.arg1 = mask;
        maskCmd.arg2 = maskLen;
        pushCommand(maskCmd);

        AudioCommand chordCmd;
        chordCmd.type = CMD_CHORD_MEM;
        chordCmd.arg1 = cCount;
        chordCmd.chord = cPos;
        pushCommand(chordCmd);

        pushCommand({CMD_MUTE_MASK, muteMask, 0, {}});

        currentBank_.store(clampedBank, std::memory_order_relaxed);
        currentSlot_.store(clampedSlot, std::memory_order_relaxed);
        uiPage.store(restoredPage, std::memory_order_relaxed);
        editSubTab.store(restoredTab, std::memory_order_relaxed);
        windowScale.store(restoredScale, std::memory_order_relaxed);
        windowScaleSet.store(restoredScaleSet, std::memory_order_relaxed);

        const nl3::Program snap = getCurrentProgramSnapshot();
        {
            std::lock_guard<std::mutex> lock(progMetaMutex_);
            compareSnapshot_ = hasCompare ? restoredCompare : snap;
        }
        pendingFullSync_.store(true, std::memory_order_release);
        programRevision_.fetch_add(1, std::memory_order_relaxed);
    }

    lastSession_.onExternalStateRestored();
}

UiTelemetry OpenAmNl3Processor::getTelemetry() const noexcept
{
    UiTelemetry t;
    t.activeLogicalNotes = telLogicalNotes_.load(std::memory_order_relaxed);
    t.activeVoices = telVoices_.load(std::memory_order_relaxed);
    t.peakL = telPeakL_.load(std::memory_order_relaxed);
    t.peakR = telPeakR_.load(std::memory_order_relaxed);
    t.morphWheel = telWheel_.load(std::memory_order_relaxed);
    t.morphAtouch = telAtouch_.load(std::memory_order_relaxed);
    t.morphVelocity = telVel_.load(std::memory_order_relaxed);
    t.morphKeyboard = telKbd_.load(std::memory_order_relaxed);
    t.modWheel = telModWheel_.load(std::memory_order_relaxed);
    t.pitchStick = telPitchStick_.load(std::memory_order_relaxed);
    t.heldNotesLo = telHeldNotesLo_.load(std::memory_order_relaxed);
    t.heldNotesHi = telHeldNotesHi_.load(std::memory_order_relaxed);
    t.arpMaskStep = telArpMaskStep_.load(std::memory_order_relaxed);
    t.lastPlayedNote = telLastNote_.load(std::memory_order_relaxed);
    t.chordLearning = telChordLearning_.load(std::memory_order_relaxed);
    t.stackLearning = telStackLearning_.load(std::memory_order_relaxed);
    t.limiterGrDb = telLimiterGrDb_.load(std::memory_order_relaxed);
    t.clipped = telClipped_.load(std::memory_order_relaxed);
    t.cpuLoadPct = telCpuPct_.load(std::memory_order_relaxed);
    return t;
}

void OpenAmNl3Processor::syncPatchBankManager()
{
    std::vector<suite::BankRecord> records;
    {
        std::lock_guard<std::mutex> lock(bankMutex_);
        records.reserve(banks_.size());
        for (size_t bi = 0; bi < banks_.size(); ++bi) {
            const auto &b = banks_[bi];
            suite::BankRecord br;
            br.id = b.id.isNotEmpty() ? b.id
                  : (b.isFactory ? ("factory_" + juce::String(static_cast<int>(bi)))
                                 : ("user_" + sanitizeFileName(b.name)));
            br.name = b.name;
            br.kind = b.isFactory ? suite::BankKind::Factory : suite::BankKind::User;
            br.readOnly = b.isFactory || b.readOnly;
            br.originalIndex = static_cast<int>(bi);
            br.folderPath = b.folderPath;
            br.patches.reserve(b.programs.size());
            for (size_t si = 0; si < b.programs.size(); ++si) {
                const auto &p = b.programs[si];
                suite::PatchRecord pr;
                pr.uri = br.id + "::" + juce::String(static_cast<int>(si));
                pr.bankId = br.id;
                pr.bankIndex = static_cast<int>(bi);
                pr.slotIndex = static_cast<int>(si);
                pr.name = juce::String(p.name);
                pr.nativeCategory = nl3::CATEGORY_NAMES[std::clamp<int>(p.category, 0, nl3::N_CATEGORIES - 1)];
                pr.stdCategory = suite::mapNativeCategoryToStandard(pr.nativeCategory, pr.name);
                pr.contentHash = suite::fnv1a64(p.core.data(), p.core.size() * sizeof(int))
                               ^ suite::fnv1a64(p.morph.data(), sizeof(p.morph));
                pr.readOnly = br.readOnly;
                br.patches.push_back(std::move(pr));
            }
            records.push_back(std::move(br));
        }
    }
    patchManager_.setBanks(std::move(records));
}

juce::String OpenAmNl3Processor::currentPatchUri() const
{
    const int bi = getCurrentBankIndex();
    const int si = getCurrentSlotIndex();
    const auto &banks = patchManager_.banks();
    for (const auto &b : banks) {
        if (b.originalIndex == bi && si >= 0 && si < static_cast<int>(b.patches.size()))
            return b.patches[static_cast<size_t>(si)].uri;
    }
    return "bank_" + juce::String(bi) + "::" + juce::String(si);
}

bool OpenAmNl3Processor::isPatchDirty() const noexcept
{
    const nl3::Program snap = getCurrentProgramSnapshot();
    const uint64_t h = suite::fnv1a64(snap.core.data(), snap.core.size() * sizeof(int))
                     ^ suite::fnv1a64(snap.morph.data(), sizeof(snap.morph));
    return savedPatchHash_ != 0 && h != savedPatchHash_;
}

void OpenAmNl3Processor::revertCurrentPatch()
{
    nl3::Program orig;
    {
        std::lock_guard<std::mutex> lock(progMetaMutex_);
        orig = compareSnapshot_;
    }
    applyProgramRespectingLocks(orig, true);
    recordUndoSnapshot("revert");
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
    lastSession_.markDirty();
}

void OpenAmNl3Processor::mutateCurrentPatch(float amount01, uint32_t seed)
{
    recordUndoSnapshot();
    suite::PatchBankManager::mutateApvtsParameters(
        apvts, amount01,
        [this](const juce::String &pid) { return midiCc.isLocked(pid); },
        [](const juce::String &pid) {
            return pid.containsIgnoreCase("master") || pid.containsIgnoreCase("global")
                || pid.containsIgnoreCase("clock") || pid.containsIgnoreCase("quality");
        },
        seed);
    recordUndoSnapshot("mutate");
    programRevision_.fetch_add(1, std::memory_order_relaxed);
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
    lastSession_.markDirty();
}

void OpenAmNl3Processor::copyPatchToClipboard()
{
    clipboardPatch_ = getCurrentProgramSnapshot();
    hasClipboardPatch_ = true;
}

bool OpenAmNl3Processor::pastePatchFromClipboard()
{
    if (!hasClipboardPatch_)
        return false;
    recordUndoSnapshot();
    applyProgramRespectingLocks(clipboardPatch_, false);
    recordUndoSnapshot("paste");
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
    lastSession_.markDirty();
    return true;
}

juce::MemoryBlock OpenAmNl3Processor::capturePatchOnlyState() const
{
    const nl3::Program snap = getCurrentProgramSnapshot();
    juce::MemoryBlock mb;
    if (auto xml = programToXml(snap))
        copyXmlToBinary(*xml, mb);
    return mb;
}

void OpenAmNl3Processor::applyPatchOnlyState(const juce::MemoryBlock &blob)
{
    auto xml = getXmlFromBinary(blob.getData(), static_cast<int>(blob.getSize()));
    nl3::Program p;
    if (xml != nullptr && xmlToProgram(*xml, p))
        applyProgramRespectingLocks(p, false);
}

void OpenAmNl3Processor::recordUndoSnapshot(const juce::String &groupTag)
{
    if (suppressUndo_)
        return;
    undoManager_.pushSnapshot(capturePatchOnlyState(), groupTag);
}

bool OpenAmNl3Processor::performUndo()
{
    juce::MemoryBlock state;
    if (!undoManager_.undo(state))
        return false;
    suppressUndo_ = true;
    applyPatchOnlyState(state);
    suppressUndo_ = false;
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
    lastSession_.markDirty();
    return true;
}

bool OpenAmNl3Processor::performRedo()
{
    juce::MemoryBlock state;
    if (!undoManager_.redo(state))
        return false;
    suppressUndo_ = true;
    applyPatchOnlyState(state);
    suppressUndo_ = false;
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
    lastSession_.markDirty();
    return true;
}

void OpenAmNl3Processor::selectAbSlot(int slot)
{
    abSlots_.selectSlot(
        slot,
        [this]() { return capturePatchOnlyState(); },
        [this](const juce::MemoryBlock &b) {
            suppressUndo_ = true;
            applyPatchOnlyState(b);
            suppressUndo_ = false;
        });
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
    lastSession_.markDirty();
}

void OpenAmNl3Processor::copyActiveAbSlot()
{
    abSlots_.copyActiveToOther([this]() { return capturePatchOnlyState(); });
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
    lastSession_.markDirty();
}

suite::ExtendedSettings OpenAmNl3Processor::getExtendedSettings() const
{
    std::lock_guard<std::mutex> lock(settingsMutex_);
    return extSettings_;
}

void OpenAmNl3Processor::applyExtendedSettings(const suite::ExtendedSettings &settings, bool markDirty)
{
    {
        std::lock_guard<std::mutex> lock(settingsMutex_);
        extSettings_ = settings;
    }
    refreshAudioThreadConfig();
    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr
        && juce::MessageManager::getInstance()->isThisTheMessageThread()) {
        syncLatencyOnMessageThread();
    }
    if (markDirty) {
        updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
        lastSession_.markDirty();
    }
}

void OpenAmNl3Processor::refreshAudioThreadConfig()
{
    suite::ExtendedSettings copy;
    {
        std::lock_guard<std::mutex> lock(settingsMutex_);
        copy = extSettings_;
        if (!tuningTable_.isCustomLoaded())
            tuningTable_.resetTo12Tet(copy.rt.masterTuneA4Hz, copy.rt.masterTuneCents);
    }

    const auto mode = suite::SafetyLimiter::effectiveMode(copy.rt.limiterMode, copy.rt.zeroLatencyMode);
    safetyLimiter_.setMode(mode);
    safetyLimiter_.setCeilingDb(copy.rt.limiterCeilingDb);
    safetyLimiter_.setMasterVolumeDb(copy.rt.masterVolumeDb);
    desiredLatencySamples_.store(suite::SafetyLimiter::latencyForMode(mode), std::memory_order_release);

    rtSettingsBuf_.publish(copy.rt);

    nl3::ExtendedVoiceConfig vcfg;
    vcfg.polyphonyOverride = copy.rt.polyphonyLimit;
    vcfg.voiceStealMode = copy.rt.voiceStealPriority;
    vcfg.notePriorityOverride = (copy.rt.notePriority == 0) ? -1 : copy.rt.notePriority;
    vcfg.extraMasterTuneSemi = 12.0 * std::log2(std::clamp(copy.rt.masterTuneA4Hz, 415.0, 466.0) / 440.0)
                             + copy.rt.masterTuneCents * 0.01;
    for (int n = 0; n < 128; ++n) {
        const double fracNote = tuningTable_.noteToMidiFloat(n, &mtsClient_, -1);
        vcfg.noteOffsetSemi[static_cast<size_t>(n)] = tuningTable_.isCustomLoaded() || mtsClient_.hasMaster()
                                                          ? (fracNote - static_cast<double>(n) - vcfg.extraMasterTuneSemi)
                                                          : 0.0;
    }
    vcfg.vintageDrift = copy.rt.vintageDrift;
    vcfg.unison = {copy.rt.unisonModel, copy.rt.unisonVintage, copy.rt.unisonBody};
    vcfg.voiceSpread = copy.rt.voiceSpread;
    vcfg.pitchBendRangeOverride = copy.rt.pitchBendRangeOverride;
    extVoiceCfgBuf_.publish(vcfg);

    bool anyMacro = false;
    std::array<MacroRtBinding, suite::ExtendedSettings::kNumMacros> macrosRt{};
    for (int i = 0; i < suite::ExtendedSettings::kNumMacros; ++i) {
        const auto &src = copy.macros[static_cast<size_t>(i)];
        auto &dst = macrosRt[static_cast<size_t>(i)];
        dst.value = src.value;
        for (int t = 0; t < suite::MacroSlot::kMaxTargets; ++t) {
            dst.paramIndex[static_cast<size_t>(t)] = -1;
            dst.depth[static_cast<size_t>(t)] = src.targets[static_cast<size_t>(t)].depth;
            dst.bipolar[static_cast<size_t>(t)] = src.targets[static_cast<size_t>(t)].bipolar;
            const auto &pid = src.targets[static_cast<size_t>(t)].paramId;
            if (pid.isEmpty())
                continue;
            for (int id = 0; id < nl3::N_TOTAL_PARAMS; ++id) {
                if (paramIds_[static_cast<size_t>(id)] == pid) {
                    dst.paramIndex[static_cast<size_t>(t)] = id;
                    if (std::abs(dst.depth[static_cast<size_t>(t)]) >= 1e-4f)
                        anyMacro = true;
                    break;
                }
            }
        }
    }
    macroRtBuf_.publish(macrosRt);
    hasActiveMacros_.store(anyMacro, std::memory_order_relaxed);
    extCfgVersion_.fetch_add(1, std::memory_order_release);
}

bool OpenAmNl3Processor::saveDefaultPreferences() const
{
    return getExtendedSettings().saveDefaults("OpenAM-NL3");
}

bool OpenAmNl3Processor::loadScalaFile(const juce::File &sclFile)
{
    if (!sclFile.existsAsFile())
        return false;
    const auto text = sclFile.loadFileAsString();
    {
        std::lock_guard<std::mutex> lock(settingsMutex_);
        if (!tuningTable_.loadSclText(text.toStdString(), cachedKbmText_.toStdString()))
            return false;
        cachedSclText_ = text;
        extSettings_.sclFilePath = sclFile.getFullPathName();
    }
    refreshAudioThreadConfig();
    lastSession_.markDirty();
    return true;
}

bool OpenAmNl3Processor::loadKbmFile(const juce::File &kbmFile)
{
    if (!kbmFile.existsAsFile())
        return false;
    const auto text = kbmFile.loadFileAsString();
    {
        std::lock_guard<std::mutex> lock(settingsMutex_);
        cachedKbmText_ = text;
        extSettings_.kbmFilePath = kbmFile.getFullPathName();
        if (cachedSclText_.isNotEmpty())
            tuningTable_.loadSclText(cachedSclText_.toStdString(), cachedKbmText_.toStdString());
    }
    refreshAudioThreadConfig();
    lastSession_.markDirty();
    return true;
}

bool OpenAmNl3Processor::loadTunFile(const juce::File &tunFile)
{
    if (!tunFile.existsAsFile())
        return false;
    const auto text = tunFile.loadFileAsString();
    {
        std::lock_guard<std::mutex> lock(settingsMutex_);
        if (!tuningTable_.loadTunText(text.toStdString()))
            return false;
        extSettings_.tunFilePath = tunFile.getFullPathName();
    }
    refreshAudioThreadConfig();
    lastSession_.markDirty();
    return true;
}

void OpenAmNl3Processor::resetMicrotuning()
{
    {
        std::lock_guard<std::mutex> lock(settingsMutex_);
        cachedSclText_.clear();
        cachedKbmText_.clear();
        extSettings_.sclFilePath.clear();
        extSettings_.kbmFilePath.clear();
        extSettings_.tunFilePath.clear();
        tuningTable_.resetTo12Tet(extSettings_.rt.masterTuneA4Hz, extSettings_.rt.masterTuneCents);
    }
    refreshAudioThreadConfig();
    lastSession_.markDirty();
}

bool OpenAmNl3Processor::importAnyPatchFile(const juce::File &file, juce::String &outSummary)
{
    if (file.hasFileExtension("syx") || file.hasFileExtension("mid")) {
        const bool ok = importSyxOrMidFile(file, outSummary);
        if (ok) syncPatchBankManager();
        return ok;
    }
    if (file.hasFileExtension("fxp")) {
        juce::String pName;
        juce::MemoryBlock chunk;
        if (!suite::PatchBankManager::readFxpChunk(file, pName, chunk)) {
            outSummary = "Invalid .fxp chunk file.";
            return false;
        }
        setStateInformation(chunk.getData(), static_cast<int>(chunk.getSize()));
        outSummary = "Imported FXP patch: " + (pName.isEmpty() ? file.getFileNameWithoutExtension() : pName);
        return true;
    }
    if (file.hasFileExtension("zip")) {
        const auto dest = programFolder().getChildFile(sanitizeFileName(file.getFileNameWithoutExtension()));
        std::vector<juce::File> extracted;
        if (!suite::PatchBankManager::extractZipToFolder(file, dest, extracted)) {
            outSummary = "No patch files extracted from " + file.getFileName();
            return false;
        }
        rescanUserBanks();
        syncPatchBankManager();
        outSummary = "Extracted " + juce::String(static_cast<int>(extracted.size())) + " file(s) from " + file.getFileName();
        return true;
    }
    if (file.hasFileExtension("oamnl3")) {
        auto xml = juce::XmlDocument::parse(file);
        nl3::Program prog;
        if (xml == nullptr || !xmlToProgram(*xml, prog)) {
            outSummary = "Could not parse " + file.getFileName();
            return false;
        }
        applyProgramRespectingLocks(prog, true);
        outSummary = "Loaded " + juce::String(prog.name);
        return true;
    }
    outSummary = "Unsupported file format: " + file.getFileExtension();
    return false;
}

bool OpenAmNl3Processor::exportCurrentBankZip(const juce::File &destZip) const
{
    const auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("OpenAMNL3_ZipExport");
    tempDir.createDirectory();
    const nl3::Program snap = getCurrentProgramSnapshot();
    const juce::String base = sanitizeFileName(juce::String(snap.name));
    std::vector<juce::File> files;
    const auto xmlF = tempDir.getChildFile(base + ".oamnl3");
    if (auto xml = programToXml(snap); xml != nullptr && xml->writeTo(xmlF))
        files.push_back(xmlF);
    const auto syxF = tempDir.getChildFile(base + ".syx");
    juce::String warn;
    if (exportCurrentProgramSyx(syxF, warn))
        files.push_back(syxF);
    return suite::PatchBankManager::exportFilesToZip(destZip, files);
}

bool OpenAmNl3Processor::createUserBankFolder(const juce::String &bankName)
{
    const auto clean = sanitizeFileName(bankName);
    const auto dir = programFolder().getChildFile(clean);
    if (!dir.createDirectory())
        return false;
    const auto initXml = programToXml(nl3::Program::soundInit());
    if (initXml != nullptr)
        initXml->writeTo(dir.getChildFile("Init.oamnl3"));
    rescanUserBanks();
    syncPatchBankManager();
    return true;
}

juce::File OpenAmNl3Processor::renderPreviewWav() const
{
    // Heap-allocate Nl3Engine (~1.8 MB) so Windows threads do not overflow a 1 MB stack.
    auto offline = std::make_unique<nl3::Nl3Engine>();
    constexpr double sr = 44100.0;
    offline->prepare(sr);
    const auto rt = getExtendedSettings().rt;
    nl3::ExtendedVoiceConfig config;
    config.unison = {rt.unisonModel, rt.unisonVintage, rt.unisonBody};
    config.vintageDrift = rt.vintageDrift;
    config.voiceSpread = rt.voiceSpread;
    offline->setExtendedConfig(config);
    offline->loadProgram(getCurrentProgramSnapshot(), false);
    constexpr int totalSamples = static_cast<int>(sr * 2.0);
    constexpr int holdSamples = static_cast<int>(sr * 1.1);
    juce::AudioBuffer<float> buf(2, totalSamples);
    buf.clear();
    offline->noteOn(60, 108);
    offline->process(buf.getWritePointer(0), buf.getWritePointer(1), holdSamples);
    offline->noteOff(60);
    offline->process(buf.getWritePointer(0) + holdSamples, buf.getWritePointer(1) + holdSamples, totalSamples - holdSamples);
    return suite::WavDragButton::writeTempWav("OpenAM-NL3_" + getCurrentProgramDisplayName(), buf, sr);
}

juce::File OpenAmNl3Processor::renderArpMidiFile() const
{
    juce::MidiMessageSequence seq;
    const uint16_t mask = getArpMask();
    const int len = std::clamp(getArpMaskLen(), 1, 16);
    const int chordCount = std::max(1, getChordCount());
    const auto chordPos = getChordPositions();
    const double stepTicks = 120.0; // 16th notes at 480 TPQ
    for (int s = 0; s < len; ++s) {
        if (((mask >> s) & 1u) == 0)
            continue;
        const int note = std::clamp(60 + static_cast<int>(chordPos[static_cast<size_t>(s % chordCount)]), 0, 127);
        seq.addEvent(juce::MidiMessage::noteOn(1, note, static_cast<juce::uint8>(104)), s * stepTicks);
        seq.addEvent(juce::MidiMessage::noteOff(1, note), (s + 0.85) * stepTicks);
    }
    const double bpm = std::clamp(static_cast<double>(getEffectiveParamValue(nl3::P_MASTER_BPM)), 40.0, 240.0);
    return suite::MidiDragButton::writeTempMidi("OpenAM-NL3_Arp_" + getCurrentProgramDisplayName(), seq, bpm);
}

juce::AudioProcessorEditor *OpenAmNl3Processor::createEditor()
{
    return new OpenAmNl3Editor(*this);
}

juce::AudioProcessor *JUCE_CALLTYPE createPluginFilter()
{
    return new OpenAmNl3Processor();
}
