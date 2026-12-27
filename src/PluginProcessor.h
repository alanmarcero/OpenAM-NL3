/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Nl3Engine.h"
#include "Nl3Midi.h"
#include "Nl3Params.h"
#include "Nl3Program.h"
#include "Nl3Syx.h"
#include "suite/AbSlots.h"
#include "suite/ExtendedSettings.h"
#include "suite/LastSessionState.h"
#include "suite/LockFreeQueue.h"
#include "suite/MidiCcMapping.h"
#include "suite/MidiOutFramer.h"
#include "suite/ParameterUndo.h"
#include "suite/PatchBankManager.h"
#include "suite/PostFxRack.h"
#include "suite/SafetyLimiter.h"
#include "suite/StandaloneAudioBridge.h"
#include "suite/WavDragButton.h"

#include <array>
#include <atomic>
#include <mutex>
#include <string>
#include <vector>

struct Nl3Bank
{
    juce::String id;
    juce::String name;
    bool isFactory = false;
    bool readOnly = false;
    juce::File folderPath;
    std::vector<nl3::Program> programs;
};

struct UiTelemetry
{
    int activeLogicalNotes = 0;
    int activeVoices = 0;
    float peakL = 0.0f;
    float peakR = 0.0f;
    float morphWheel = 0.0f;
    float morphAtouch = 0.0f;
    float morphVelocity = 0.0f;
    float morphKeyboard = 0.0f;
    float modWheel = 0.0f;
    float pitchStick = 0.0f;
    uint64_t heldNotesLo = 0;
    uint64_t heldNotesHi = 0;
    int arpMaskStep = 0;
    int lastPlayedNote = 60;
    bool chordLearning = false;
    bool stackLearning = false;
    float limiterGrDb = 0.0f;
    bool clipped = false;
    float cpuLoadPct = 0.0f;
};

class OpenAmNl3Processor final : public juce::AudioProcessor,
                                 private juce::Timer
{
public:
    OpenAmNl3Processor();
    ~OpenAmNl3Processor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void reset() override;
    bool isBusesLayoutSupported(const BusesLayout &layouts) const override;
    void processBlock(juce::AudioBuffer<float> &, juce::MidiBuffer &) override;
    void processBlockBypassed(juce::AudioBuffer<float> &, juce::MidiBuffer &) override;

    juce::AudioProcessorEditor *createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "OpenAM-NL3"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    // 42.9 s amp release (longest finite; 127 holds) + 91.7 s Post-FX delay ring to -60 dB.
    double getTailLengthSeconds() const override { return 135.0; }

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int index, const juce::String &newName) override;

    void getStateInformation(juce::MemoryBlock &destData) override;
    void setStateInformation(const void *data, int sizeInBytes) override;

    // Public state & helpers for UI and tests
    juce::AudioProcessorValueTreeState apvts;
    MidiCcMapping midiCc;

    int getEffectiveParamValue(int paramId) const noexcept;
    bool isParamLocked(int paramId) const noexcept;
    uint64_t computeUiParamHash() const noexcept;
    void setParamFromUi(int paramId, int value);
    juce::String paramIdAt(int paramId) const noexcept { return paramIds_[static_cast<size_t>(paramId)]; }

    // Bank & Program navigation
    int getNumBanks() const noexcept;
    juce::String getBankName(int bankIdx) const;
    int getBankSize(int bankIdx) const noexcept;
    int getCurrentBankIndex() const noexcept { return currentBank_.load(std::memory_order_relaxed); }
    int getCurrentSlotIndex() const noexcept { return currentSlot_.load(std::memory_order_relaxed); }
    void selectBankAndSlot(int bankIdx, int slotIdx);
    void stepProgram(int delta);
    void stepBank(int delta);

    nl3::Program getCurrentProgramSnapshot() const;
    juce::String getCurrentProgramDisplayName() const;
    int getCurrentCategory() const noexcept { return currentCategory_.load(std::memory_order_relaxed); }
    void setCurrentNameAndCategory(const juce::String &name, int category);

    // Init & Compare
    void loadSoundInit();
    void loadFmInit();
    bool isComparing() const noexcept { return comparing_.load(std::memory_order_relaxed); }
    void toggleCompare();

    // Arp Mask, Chord Memory / Stack, Section Mute, Audition, Panic
    uint16_t getArpMask() const noexcept { return arpMask_.load(std::memory_order_relaxed); }
    int getArpMaskLen() const noexcept { return arpMaskLen_.load(std::memory_order_relaxed); }
    void setArpMaskFromUi(uint16_t mask, int len);

    int getChordCount() const noexcept;
    std::array<int8_t, nl3::MAX_CHORD_NOTES> getChordPositions() const noexcept;
    void setChordMemoryFromUi(int count, const std::array<int8_t, nl3::MAX_CHORD_NOTES> &positions);
    void startChordLearn();
    void commitChordLearn();
    void startStackLearn();
    void commitStackLearn();

    uint8_t getSectionMuteMask() const noexcept { return sectionMuteMask_.load(std::memory_order_relaxed); }
    void toggleSectionMuteBit(uint8_t bit);
    void triggerAuditionNote(bool down, int midiNote = 60);
    void uiNoteOn(int midiNote, int velocity = 100);
    void uiNoteOff(int midiNote);
    void uiSetPitchStick(float normMinus1To1);
    void uiSetModWheel(float norm0To1);
    void sendPanic();

    // User folder I/O (Documents/OpenAM-NL3/Programs + sibling NL3 SysEx/), overridable for isolated tests
    juce::File programFolder() const;
    juce::File sysexExportFolder() const;
    void setTestProgramFolder(const juce::File &folder);
    void rescanUserBanks();
    bool writeCurrentProgram(const juce::String &name, int category, bool alsoExportSyx, juce::String &outMessage);
    bool exportCurrentProgramSyx(const juce::File &destFile, juce::String &outWarning) const;
    bool importSyxOrMidFile(const juce::File &file, juce::String &outSummary);
    bool importAnyPatchFile(const juce::File &file, juce::String &outSummary);
    bool exportCurrentBankZip(const juce::File &destZip) const;
    bool createUserBankFolder(const juce::String &bankName);

    // Commercial Suite: PatchBankManager, Undo/Redo, A/B Compare, ExtendedSettings, Tuning, Mutate, Clipboard, Drag-to-DAW
    suite::PatchBankManager &patchBankManager() noexcept { return patchManager_; }
    const suite::PatchBankManager &patchBankManager() const noexcept { return patchManager_; }
    void syncPatchBankManager();
    juce::String currentPatchUri() const;
    bool isPatchDirty() const noexcept;
    void revertCurrentPatch();
    void mutateCurrentPatch(float amount01, uint32_t seed = 0);
    void copyPatchToClipboard();
    bool pastePatchFromClipboard();
    bool hasClipboardPatch() const noexcept { return hasClipboardPatch_; }

    void recordUndoSnapshot(const juce::String &groupTag = {});
    bool canUndo() const noexcept { return undoManager_.canUndo(); }
    bool canRedo() const noexcept { return undoManager_.canRedo(); }
    bool performUndo();
    bool performRedo();

    int abActiveSlot() const noexcept { return abSlots_.activeSlot(); }
    void selectAbSlot(int slot);
    void copyActiveAbSlot();

    suite::ExtendedSettings getExtendedSettings() const;
    void applyExtendedSettings(const suite::ExtendedSettings &settings, bool markDirty = true);
    bool saveDefaultPreferences() const;
    bool loadScalaFile(const juce::File &sclFile);
    bool loadKbmFile(const juce::File &kbmFile);
    bool loadTunFile(const juce::File &tunFile);
    void resetMicrotuning();
    const suite::MtsEspClient &mtsClient() const noexcept { return mtsClient_; }
    const suite::TuningTable &tuningTable() const noexcept { return tuningTable_; }

    juce::File renderPreviewWav() const;
    juce::File renderArpMidiFile() const;

    // Public message-thread poller (also driven automatically by 30Hz timer; safe for deterministic headless tests)
    void pollPendingAsyncUpdates();

    // UI persisted view preferences
    std::atomic<int> uiPage{0};       // 0 = FRONT, 1 = EDIT
    std::atomic<int> editSubTab{0};   // 0 = Osc/Filt/Amp, 1 = Morph Matrix, 2 = Voice/Arp/Chord/Global
    std::atomic<float> windowScale{0.75f};
    std::atomic<bool> windowScaleSet{false};

    void markSessionStateDirty() noexcept { lastSession_.markDirty(); }
    suite::LastSessionState &lastSessionForTesting() noexcept { return lastSession_; }

    UiTelemetry getTelemetry() const noexcept;
    uint32_t programRevision() const noexcept { return programRevision_.load(std::memory_order_relaxed); }

    // XML serialization for .oamnl3 extended program files
    static std::unique_ptr<juce::XmlElement> programToXml(const nl3::Program &prog);
    static bool xmlToProgram(const juce::XmlElement &xml, nl3::Program &out);

private:
    enum CmdType : uint8_t
    {
        CMD_NONE = 0,
        CMD_ARP_MASK,
        CMD_CHORD_MEM,
        CMD_CHORD_LEARN_START,
        CMD_CHORD_LEARN_COMMIT,
        CMD_STACK_LEARN_START,
        CMD_STACK_LEARN_COMMIT,
        CMD_MUTE_MASK,
        CMD_AUDITION_ON,
        CMD_AUDITION_OFF,
        CMD_UI_NOTE_ON,
        CMD_UI_NOTE_OFF,
        CMD_UI_PITCH_BEND,
        CMD_UI_MOD_WHEEL,
        CMD_RELEASE_ALL,
        CMD_PANIC
    };

    struct AudioCommand
    {
        CmdType type = CMD_NONE;
        int arg1 = 0;
        int arg2 = 0;
        std::array<int8_t, nl3::MAX_CHORD_NOTES> chord = {};
        float fval = 0.0f;
    };

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void loadEmbeddedFactoryBanks();
    void applyProgramRespectingLocks(const nl3::Program &prog, bool updateSavedSnapshot, bool pushAudioReset = true);
    void pushCommand(const AudioCommand &cmd) noexcept;
    void drainAudioCommands() noexcept;
    void timerCallback() override;
    void refreshAudioThreadConfig();
    void syncLatencyOnMessageThread();
    juce::MemoryBlock capturePatchOnlyState() const;
    void applyPatchOnlyState(const juce::MemoryBlock &blob);

    nl3::Nl3Engine engine_;
    std::array<std::atomic<float> *, nl3::N_TOTAL_PARAMS> rawParams_ = {};
    std::array<const MidiCcMapping::Entry *, nl3::N_TOTAL_PARAMS> midiCcEntries_ = {};
    std::array<juce::String, nl3::N_TOTAL_PARAMS> paramIds_ = {};
    std::array<int, nl3::N_TOTAL_PARAMS> lastAppliedVals_ = {};
    std::array<int, nl3::N_TOTAL_PARAMS> lastHostVals_ = {};
    std::array<std::atomic<int>, nl3::N_TOTAL_PARAMS> hwCcOverride_ = {};

    mutable std::mutex bankMutex_;
    std::vector<Nl3Bank> banks_;
    std::atomic<int> currentBank_{0};
    std::atomic<int> currentSlot_{0};
    juce::File testProgramFolder_;

    mutable std::mutex progMetaMutex_;
    nl3::Program metaTemplate_;
    nl3::Program compareSnapshot_;
    nl3::Program compareEditBuffer_;
    std::atomic<bool> comparing_{false};
    std::atomic<int> currentCategory_{14};
    std::atomic<uint16_t> arpMask_{0xFFFF};
    std::atomic<int> arpMaskLen_{16};
    std::atomic<uint8_t> sectionMuteMask_{0};
    std::atomic<uint32_t> programRevision_{1};

    // Lock-free SPSC command ring buffer (UI -> Audio)
    static constexpr int CMD_CAP = 64;
    std::array<AudioCommand, CMD_CAP> cmdRing_ = {};
    std::atomic<int> cmdHead_{0};
    std::atomic<int> cmdTail_{0};

    // Audio -> Message thread live SysEx / Program Change / Learn commit handoff
    int pendingBankSelect_ = -1;
    bool bypassed_ = false; // set by the first bypassed block; processBlock clears it
    std::atomic<int> pendingMidiPc_{-1};
    std::atomic<int> pendingMidiBank_{-1};
    std::atomic<bool> pendingSyxReady_{false};
    nl3::Program pendingSyxProg_;
    std::atomic<bool> pendingLearnSync_{false};
    std::atomic<int> learnedChordCount_{2};
    std::array<std::atomic<int>, nl3::MAX_CHORD_NOTES> learnedChordPos_ = {};

    // Telemetry atomics (written by audio thread, read by 30 Hz UI timer)
    std::atomic<int> telLogicalNotes_{0};
    std::atomic<int> telVoices_{0};
    std::atomic<float> telPeakL_{0.0f};
    std::atomic<float> telPeakR_{0.0f};
    std::atomic<float> telWheel_{0.0f};
    std::atomic<float> telAtouch_{0.0f};
    std::atomic<float> telVel_{0.0f};
    std::atomic<float> telKbd_{0.5f};
    std::atomic<float> telModWheel_{0.0f};
    std::atomic<float> telPitchStick_{0.0f};
    std::atomic<uint64_t> telHeldNotesLo_{0};
    std::atomic<uint64_t> telHeldNotesHi_{0};
    std::atomic<int> telArpMaskStep_{0};
    std::atomic<int> telLastNote_{60};
    std::atomic<bool> telChordLearning_{false};
    std::atomic<bool> telStackLearning_{false};
    std::atomic<float> telLimiterGrDb_{0.0f};
    std::atomic<bool> telClipped_{false};
    std::atomic<float> telCpuPct_{0.0f};
    std::atomic<bool> pendingFullSync_{false};
    std::atomic<int> desiredLatencySamples_{0};

    // Extended Settings, Tuning, MTS-ESP, Post-FX, Safety Limiter, Undo, A/B, Patch DB
    mutable std::mutex settingsMutex_;
    suite::ExtendedSettings extSettings_;
    suite::TripleBuffer<suite::RtSettings> rtSettingsBuf_;
    suite::RtSettings rtSettingsAudio_{};
    suite::TuningTable tuningTable_;
    suite::MtsEspClient mtsClient_;
    juce::String cachedSclText_;
    juce::String cachedKbmText_;
    suite::TripleBuffer<nl3::ExtendedVoiceConfig> extVoiceCfgBuf_;
    std::atomic<uint32_t> extCfgVersion_{1};
    uint32_t lastAudioExtCfgVersion_ = 0;
    bool lastAudioNonRealtime_ = false;
    std::atomic<bool> hasActiveMacros_{false};
    suite::SafetyLimiter safetyLimiter_;
    suite::PostFxRack postFx_;

    struct MacroRtBinding
    {
        float value = 0.0f;
        std::array<int, suite::MacroSlot::kMaxTargets> paramIndex{{-1, -1, -1, -1}};
        std::array<float, suite::MacroSlot::kMaxTargets> depth{{0.0f, 0.0f, 0.0f, 0.0f}};
        std::array<bool, suite::MacroSlot::kMaxTargets> bipolar{{false, false, false, false}};
    };
    suite::TripleBuffer<std::array<MacroRtBinding, suite::ExtendedSettings::kNumMacros>> macroRtBuf_;
    std::array<MacroRtBinding, suite::ExtendedSettings::kNumMacros> macroRtAudio_{};

    suite::PatchBankManager patchManager_{"OpenAM-NL3"};
    suite::StateUndoManager undoManager_;
    suite::AbCompareSlots abSlots_;
    nl3::Program clipboardPatch_;
    bool hasClipboardPatch_ = false;
    uint64_t savedPatchHash_ = 0;
    double currentSampleRate_ = 48000.0;
    bool suppressUndo_ = false;

    static constexpr int HOST_PROGRAMS = 512;
    suite::LastSessionState lastSession_{*this, "OpenAM-NL3"};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OpenAmNl3Processor)
};
