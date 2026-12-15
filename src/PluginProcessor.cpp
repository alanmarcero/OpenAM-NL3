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
    auto clean = juce::File::createLegalFileName(name.trim());
    return clean.isEmpty() ? juce::String("Untitled") : clean;
}

} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout OpenAmNl3Processor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (int id = 0; id < nl3::N_TOTAL_PARAMS; ++id) {
        const auto info = nl3::getParamInfo(id);
        const juce::String pid(nl3::paramIdString(id));
        const juce::String pname(nl3::paramDisplayName(id));

        if (id < nl3::N_CORE_PARAMS && info.isBool) {
            layout.add(std::make_unique<juce::AudioParameterBool>(
                juce::ParameterID{pid, 1}, pname, info.defVal != 0));
            continue;
        }
        auto attrs = juce::AudioParameterIntAttributes()
            .withStringFromValueFunction([id](int v, int) {
                return juce::String(nl3::formatParamValue(id, v, nullptr));
            });
        layout.add(std::make_unique<juce::AudioParameterInt>(
            juce::ParameterID{pid, 1}, pname, info.minVal, info.maxVal, info.defVal, attrs));
    }
    return layout;
}

OpenAmNl3Processor::OpenAmNl3Processor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "OpenAMNL3State", createParameterLayout()),
      midiCc(apvts)
{
    for (int id = 0; id < nl3::N_TOTAL_PARAMS; ++id) {
        const size_t idx = static_cast<size_t>(id);
        paramIds_[idx] = juce::String(nl3::paramIdString(id));
        rawParams_[idx] = apvts.getRawParameterValue(paramIds_[idx]);
        const int def = nl3::getParamInfo(id).defVal;
        lastAppliedVals_[idx] = def;
        lastHostVals_[idx] = def;
        hwCcOverride_[idx].store(HW_CC_UNSET, std::memory_order_relaxed);
    }
    for (auto &a : learnedChordPos_)
        a.store(0, std::memory_order_relaxed);

    metaTemplate_ = nl3::Program::soundInit();
    compareSnapshot_ = metaTemplate_;
    loadEmbeddedFactoryBanks();
    rescanUserBanks();
    if (!banks_.empty() && !banks_[0].programs.empty()) {
        currentBank_.store(0, std::memory_order_relaxed);
        currentSlot_.store(0, std::memory_order_relaxed);
        applyProgramRespectingLocks(banks_[0].programs[0], true);
    }
    lastSession_.initialize();
}

OpenAmNl3Processor::~OpenAmNl3Processor()
{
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
}

void OpenAmNl3Processor::rescanUserBanks()
{
    std::lock_guard<std::mutex> lock(bankMutex_);
    // Keep the 2 embedded factory banks and re-index user banks from disk
    if (banks_.size() > 2)
        banks_.resize(2);

    const auto root = programFolder();
    if (!root.isDirectory())
        return;

    auto scanFolderIntoBank = [&](const juce::File &dir, const juce::String &bankLabel) {
        Nl3Bank bank;
        bank.name = bankLabel;
        bank.isFactory = false;
        auto files = dir.findChildFiles(juce::File::findFiles, false);
        files.sort();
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

    scanFolderIntoBank(root, "User Programs");
    auto subDirs = root.findChildFiles(juce::File::findDirectories, false);
    subDirs.sort();
    for (const auto &sub : subDirs)
        scanFolderIntoBank(sub, "User: " + sub.getFileName());
}

void OpenAmNl3Processor::prepareToPlay(double sampleRate, int)
{
    engine_.prepare(sampleRate);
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
    engine_.panic();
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

void OpenAmNl3Processor::processBlock(juce::AudioBuffer<float> &buffer, juce::MidiBuffer &midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0)
        return;

    // 1. Drain UI commands
    drainAudioCommands();

    // 2. Sync APVTS + MidiCcMapping overrides into engine (clear hwCc override when host/UI changes a param)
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

        const int mappedVal = juce::roundToInt(midiCc.valueFor(rawParams_[idx]));
        const int hwVal = hwCcOverride_[idx].load(std::memory_order_relaxed);
        const int eff = (hwVal != HW_CC_UNSET) ? hwVal : mappedVal;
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
        if (msg.isNoteOn()) {
            engine_.noteOn(msg.getNoteNumber(), msg.getVelocity());
            return;
        }
        if (msg.isNoteOff()) {
            engine_.noteOff(msg.getNoteNumber());
            return;
        }
        if (msg.isPitchWheel()) {
            const double norm = (static_cast<double>(msg.getPitchWheelValue()) - 8192.0) / 8192.0;
            engine_.setPitchBend(norm);
            return;
        }
        if (msg.isChannelPressure()) {
            engine_.setAftertouch(static_cast<double>(msg.getChannelPressureValue()) / 127.0);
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
            return;
        }
        if (msg.isProgramChange()) {
            pendingMidiBank_.store(pendingBankSelect_, std::memory_order_relaxed);
            pendingMidiPc_.store(msg.getProgramChangeNumber(), std::memory_order_release);
            return;
        }
        if (msg.isSysEx()) {
            const uint8_t *raw = msg.getRawData();
            const int len = msg.getRawDataSize();
            nl3::Program decoded;
            if (len == static_cast<int>(nl3::SYX_PROGRAM_SIZE)
                && nl3::decodeSyxProgram(raw, static_cast<size_t>(len), decoded)) {
                pendingSyxProg_ = decoded;
                pendingSyxReady_.store(true, std::memory_order_release);
            }
            return;
        }
        if (!msg.isController())
            return;

        const int cc = msg.getControllerNumber();
        const int val = msg.getControllerValue();

        // User-assigned right-click CC mappings take priority over the 95-CC hardware chart
        if (midiCc.applyCc(cc, val)) {
            for (int id = 0; id < nl3::N_TOTAL_PARAMS; ++id) {
                const size_t idx = static_cast<size_t>(id);
                const int eff = juce::roundToInt(midiCc.valueFor(rawParams_[idx]));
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
            engine_.setSustain(act.value != 0);
            return;
        }
        auto applyHwParam = [&](int pid, int pval) noexcept {
            if (pid < 0 || pid >= nl3::N_TOTAL_PARAMS)
                return;
            const size_t idx = static_cast<size_t>(pid);
            if (midiCc.isLocked(paramIds_[idx]))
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
            engine_.process(outL + cursor, outR + cursor, pos - cursor);
            cursor = pos;
        }
        handleMidiMessage(metadata.getMessage());
    }
    if (cursor < numSamples)
        engine_.process(outL + cursor, outR + cursor, numSamples - cursor);

    // Clear extra channels if any
    for (int ch = 2; ch < buffer.getNumChannels(); ++ch)
        buffer.clear(ch, 0, numSamples);

    // 5. Publish telemetry atomics
    const auto tel = engine_.getTelemetry();
    telLogicalNotes_.store(tel.activeLogicalNotes, std::memory_order_relaxed);
    telVoices_.store(tel.activeVoices, std::memory_order_relaxed);
    telPeakL_.store(tel.peakL, std::memory_order_relaxed);
    telPeakR_.store(tel.peakR, std::memory_order_relaxed);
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

    // Trigger message-thread sync if MIDI PC, SysEx, or Learn commit happened
    if (pendingSyxReady_.load(std::memory_order_acquire)
        || pendingMidiPc_.load(std::memory_order_acquire) >= 0
        || pendingLearnSync_.load(std::memory_order_acquire)) {
        juce::MessageManager::callAsync([this]() { pollPendingAsyncUpdates(); });
    }
}

void OpenAmNl3Processor::pollPendingAsyncUpdates()
{
    if (pendingSyxReady_.exchange(false, std::memory_order_acq_rel)) {
        applyProgramRespectingLocks(pendingSyxProg_, true);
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
    return juce::roundToInt(midiCc.valueFor(rawParams_[idx]));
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

void OpenAmNl3Processor::applyProgramRespectingLocks(const nl3::Program &prog, bool updateSavedSnapshot)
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
        hwCcOverride_[idx].store(HW_CC_UNSET, std::memory_order_relaxed);
        midiCc.clearOverride(paramIds_[idx]);
        if (auto *p = apvts.getParameter(paramIds_[idx])) {
            const float norm = p->convertTo0to1(static_cast<float>(prog.getParam(id)));
            p->setValueNotifyingHost(norm);
        }
    }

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
    {
        std::lock_guard<std::mutex> lock(progMetaMutex_);
        compareSnapshot_ = snap;
    }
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
        copyXmlToBinary(*xml, destData);
    }
}

void OpenAmNl3Processor::setStateInformation(const void *data, int sizeInBytes)
{
    if (lastSession_.shouldIgnoreIncomingState())
        return;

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
    return t;
}

juce::AudioProcessorEditor *OpenAmNl3Processor::createEditor()
{
    return new OpenAmNl3Editor(*this);
}

juce::AudioProcessor *JUCE_CALLTYPE createPluginFilter()
{
    return new OpenAmNl3Processor();
}
