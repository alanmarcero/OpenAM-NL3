/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
// Complete 24-logical-note / 576-voice-pool NL3 synth engine with Dual Unison, Chord/Stack, Mono/Poly Legato, and Arp.
#pragma once
#include "Nl3Arp.h"
#include "Nl3Program.h"
#include "Nl3Voice.h"
#include <array>
#include <cstdint>

namespace nl3
{

struct ArpMidiOutEvent
{
    int sampleOffset = 0;
    uint8_t note = 60;
    uint8_t velocity = 0; // 0 = noteOff, >0 = noteOn
};

struct ExtendedVoiceConfig
{
    int polyphonyOverride = 0;          // 0 = patch default, 1..24 = explicit cap
    int voiceStealMode = 0;             // 0 = Oldest, 1 = Quietest, 2 = Lowest, 3 = Highest
    int notePriorityOverride = -1;      // -1 = patch default, 0 = Last, 1 = Low, 2 = High
    double extraMasterTuneSemi = 0.0;   // A4 / fine tuning offset in semitones
    std::array<double, 128> noteOffsetSemi{}; // Scala / MTS-ESP per-note semitone offsets
    AnalogUnison unison;
    double vintageDrift = 0.0;          // 0..1 -> up to 6 cents subtle organic analog drift
    double voiceSpread = 0.0;           // 0..1 stereo spread across polyphonic voices
    int qualityOverride = -1;           // -1 = patch default, 0 = 1x Low-Latency, 1 = 2x HQ
    int pitchBendRangeOverride = 0;     // 0 = patch default, 1..48 semitones
};

struct EngineTelemetry
{
    int activeLogicalNotes = 0;
    int activeVoices = 0;
    float peakL = 0.0f;
    float peakR = 0.0f;
    float morphWheel = 0.0f;
    float morphAtouch = 0.0f;
    float morphVelocity = 0.0f;
    float morphKeyboard = 0.0f;
    float rawModWheel = 0.0f;
    float rawPitchBend = 0.0f;
    uint64_t heldNotesLo = 0;
    uint64_t heldNotesHi = 0;
    int arpMaskStep = 0;
    int lastPlayedNote = 60;
    bool chordLearning = false;
    bool stackLearning = false;
};

class Nl3Engine
{
public:
    static constexpr int MAX_LOGICAL_NOTES = 24;
    static constexpr int MAX_STACK_PER_NOTE = 24;
    static constexpr int VOICE_POOL_SIZE = MAX_LOGICAL_NOTES * MAX_STACK_PER_NOTE; // 576 pre-allocated voices

    Nl3Engine();

    void prepare(double sampleRate) noexcept;
    void reset() noexcept;

    void loadProgram(const Program &prog, bool preserveGlobals = true) noexcept;
    const Program &program() const noexcept { return prog_; }

    void setParam(int id, int val) noexcept;
    void setArpMask(uint16_t mask, int len) noexcept;
    void setChordMemory(int count, const int8_t positions[MAX_CHORD_NOTES]) noexcept;
    void setSectionMuteMask(uint8_t mask) noexcept { muteMask_ = mask; }
    uint8_t sectionMuteMask() const noexcept { return muteMask_; }

    // Live Chord Memory Learn (hold chord -> commit) and Stack Learn (press keys sequentially -> commit)
    void beginChordLearn() noexcept;
    bool commitChordLearn() noexcept;
    void beginStackLearn() noexcept;
    bool commitStackLearn() noexcept;
    bool isChordLearning() const noexcept { return chordLearnActive_; }
    bool isStackLearning() const noexcept { return stackLearnActive_; }

    void noteOn(int midiNote, int velocity) noexcept;
    void noteOff(int midiNote) noexcept;
    void noteOnChannel(int midiNote, int velocity, int midiChannel1To16) noexcept;
    void noteOffChannel(int midiNote, int midiChannel1To16) noexcept;
    void setPolyAftertouch(int midiNote, double val01) noexcept;
    void setMpeChannelBend(int midiChannel1To16, double bendSemi) noexcept;
    void setMpeChannelSlide(int midiChannel1To16, double slide01) noexcept;
    void setMpeChannelPressure(int midiChannel1To16, double pressure01) noexcept;
    void setExtendedConfig(const ExtendedVoiceConfig &cfg) noexcept;
    const ExtendedVoiceConfig &extendedConfig() const noexcept { return extCfg_; }

    int drainArpMidiOut(ArpMidiOutEvent *dest, int maxEvents) noexcept;

    void releaseAllNotes(bool clearSustain = true) noexcept;
    void resetControllers() noexcept;
    void panic() noexcept;

    void setModWheel(double val01) noexcept;
    void setAftertouch(double val01) noexcept;
    void setExpression(double val01) noexcept;
    void setSustain(bool down) noexcept;
    void setPitchBend(double bipolarNeg1To1) noexcept;
    void setCcVolume(double val01) noexcept;
    void setCcPan(double bipolarNeg1To1) noexcept;
    void setHostClock(double bpm, double ppq, bool playing) noexcept;

    void process(float *outL, float *outR, int numSamples, int blockOffset = 0) noexcept;
    EngineTelemetry getTelemetry() const noexcept;

private:
    struct VoiceExpansionSlot
    {
        int voiceIdx = -1;
        int chordOffset = 0;
        int dupIdx = 0;
        int dupCount = 1;
        int nl2Idx = 0;
        int nl2Count = 1;
    };

    struct LogicalNote
    {
        bool active = false;
        bool gateHeld = false;
        bool holdLatched = false;
        int key = 60;
        int velocity = 100;
        uint64_t age = 0;
        int voiceCount = 0;
        std::array<VoiceExpansionSlot, MAX_STACK_PER_NOTE> slots = {};
    };

    struct Nl3EnsembleStage
    {
        static constexpr int BUF_SIZE = 8192;
        static constexpr int BUF_MASK = BUF_SIZE - 1;
        std::array<double, BUF_SIZE> bufL = {};
        std::array<double, BUF_SIZE> bufR = {};
        double apState[4] = {0.0, 0.0, 0.0, 0.0};
        int writePos = 0;
        double phase[4] = {0.0, 0.27, 0.53, 0.81};
        double phaseInc[4] = {0.0, 0.0, 0.0, 0.0};
        double baseDelaySamp[4] = {0.0, 0.0, 0.0, 0.0};
        double gainL[4] = {0.0, 0.0, 0.0, 0.0};
        double gainR[4] = {0.0, 0.0, 0.0, 0.0};
        double depthSamp = 0.0;
        int cachedDetune = -1;
        double sr = 44100.0;

        void prepare(double sampleRate) noexcept;
        void reset() noexcept;
        void processSample(double inL, double inR, int detune0127, double &outL, double &outR) noexcept;
    };

    void triggerNoteInternal(int midiNote, int velocity, bool fromArp) noexcept;
    void releaseNoteInternal(int midiNote, bool fromArp) noexcept;
    void triggerMonoNote(int midiNote, int velocity) noexcept;
    void releaseMonoNote(int midiNote) noexcept;
    void triggerPolyNote(int midiNote, int velocity) noexcept;
    void releasePolyNote(int midiNote) noexcept;

    void spawnExpandedVoices(LogicalNote &ln, int baseKey, int velocity, double startPitch,
                             bool glideActive, bool legato, const Nl3Voice *legatoDonor,
                             bool allowChordExpand) noexcept;
    void retargetExpandedVoices(LogicalNote &ln, int newBaseKey, bool glideActive, bool legato) noexcept;
    void releaseLogicalNote(LogicalNote &ln, bool honorSustain) noexcept;
    void releaseAllLogicalNotes(bool honorSustain) noexcept;
    void removeMonoKey(int midiNote) noexcept;
    void rebuildArpHeldFromPhysical() noexcept;
    bool voiceOwnedBy(int voiceIdx, int logicalIdx, uint64_t age) const noexcept;
    bool logicalHasSustainedVoice(const LogicalNote &ln, int logicalIdx) const noexcept;
    double computeLogicalWeightNorm(const LogicalNote &ln) const noexcept;
    void resolveSlotDetunePan(const VoiceExpansionSlot &slot, bool nl2On,
                              double nl3Detune, double nl2Detune, double nl2Spread,
                              double &detuneCents, double &pan, int logicalIdx = -1) const noexcept;
    void updateHeldStackTuning(bool modelChange = false) noexcept;
    void releaseKbHeldNotes() noexcept;

    int allocateLogicalSlot() noexcept;
    int allocatePoolVoice() noexcept;
    void markVoiceActive(int poolIdx) noexcept;
    int polyphonyLimit() const noexcept;
    double effectiveMorph3Source() const noexcept;
    int pickWinningMonoKey(int &outVel) const noexcept;
    void triggerMonoLfosIfFirstNote() noexcept;

    double sr_ = 44100.0;
    double invSr_ = 1.0 / 44100.0;
    Program prog_;

    std::array<LogicalNote, MAX_LOGICAL_NOTES> logical_ = {};
    std::array<Nl3Voice, VOICE_POOL_SIZE> pool_ = {};
    std::array<int, VOICE_POOL_SIZE> activeVoiceList_ = {};
    std::array<uint8_t, VOICE_POOL_SIZE> voiceInActiveList_ = {};
    int activeVoiceCount_ = 0;
    int ensembleTailSamples_ = 0;
    uint64_t heldNotesLo_ = 0;
    uint64_t heldNotesHi_ = 0;
    Nl3Arpeggiator arp_;
    Nl3EnsembleStage nl3Ensemble_;

    // Mono key stack (runs BEFORE Chord/Stack expansion!)
    std::array<int, 32> monoKeys_ = {};
    std::array<int, 32> monoVels_ = {};
    int monoKeyCount_ = 0;

    // Polyphonic Legato chord-pairing tracking
    std::array<int, MAX_LOGICAL_NOTES> prevChordSlots_ = {};
    int prevChordCount_ = 0;
    int prevChordCursor_ = 0;
    std::array<int, MAX_LOGICAL_NOTES> currentChordSlots_ = {};
    int currentChordCount_ = 0;
    int polyChordAgeSamples_ = 0;
    int heldPhysicalKeys_ = 0;
    std::array<bool, 128> physicalKeyDown_ = {};
    double lastMonoPitch_ = 60.0;
    double lastPolyPitch_ = 60.0;

    // Live Chord / Stack Learn buffers
    bool chordLearnActive_ = false;
    bool stackLearnActive_ = false;
    std::array<int, MAX_CHORD_NOTES> learnBuffer_ = {};
    int learnCount_ = 0;
    int learnRefKey_ = -1;

    // Slot-global modulators & controllers
    Nl3Lfo monoLfo1_;
    Nl3Lfo monoLfo2_;
    double vibratoPhase_ = 0.0;
    double wheel_ = 0.0;
    double aftertouch_ = 0.0;
    double expression_ = 0.0;
    bool morph3LastWasExpr_ = false;
    bool sustainDown_ = false;
    double pitchBend_ = 0.0;
    double ccVolume_ = 1.0;
    double ccPan_ = 0.0;
    double outGainL_ = -1.0; // Below 0: take the target gain on the next block.
    double outGainR_ = -1.0;
    double gainSmoothCoeff_ = 0.0;
    uint8_t muteMask_ = 0;

    double hostBpm_ = 120.0;
    double hostPpq_ = 0.0;
    bool hostPlaying_ = false;
    double internalPpq_ = 0.0;

    uint64_t ageCounter_ = 0;
    uint32_t voiceSeedCounter_ = 1;
    int lastPlayedNote_ = 60;
    double lastVelocity01_ = 0.0;
    double lastKbdMorph_ = 0.5;
    float peakL_ = 0.0f;
    float peakR_ = 0.0f;

    ExtendedVoiceConfig extCfg_{};
    int currentNoteChannel_ = 0;
    std::array<ArpMidiOutEvent, 64> arpOutBuf_{};
    int arpOutCount_ = 0;
};

} // namespace nl3
