/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
// Verification tests for the complete 95-CC Nord Lead 3 hardware MIDI mapper.
#include "Nl3Midi.h"
#include <cstdio>
#include <set>
#include <string>

namespace
{

int gFailures = 0;

void fail(const char *file, int line, const std::string &msg)
{
    std::fprintf(stderr, "FAIL %s:%d: %s\n", file, line, msg.c_str());
    ++gFailures;
}

#define CHECK(cond, msg) do { if (!(cond)) fail(__FILE__, __LINE__, (msg)); } while (false)

void testAll95HardwareCcs()
{
    const int total = nl3::countRecognizedHardwareCcs();
    CHECK(total == 95, "Expected exactly 95 unique NL3 hardware CCs, got " + std::to_string(total));

    // Verify all 6 channel/performance CCs
    CHECK(nl3::mapHardwareMidiCc(1, 100).kind == nl3::MidiCcKind::ModWheel, "CC 1 ModWheel");
    CHECK(nl3::mapHardwareMidiCc(7, 100).kind == nl3::MidiCcKind::ChannelVolume, "CC 7 Volume");
    CHECK(nl3::mapHardwareMidiCc(10, 64).kind == nl3::MidiCcKind::Pan, "CC 10 Pan");
    CHECK(nl3::mapHardwareMidiCc(11, 80).kind == nl3::MidiCcKind::Expression, "CC 11 Expression");
    CHECK(nl3::mapHardwareMidiCc(32, 3).kind == nl3::MidiCcKind::BankSelectLsb, "CC 32 Bank Select LSB");
    CHECK(nl3::mapHardwareMidiCc(64, 63).value == 0 && nl3::mapHardwareMidiCc(64, 64).value == 1,
          "CC 64 Sustain Pedal threshold");

    // Verify CC 44 spans all 12 Filter states (6 Single + 6 Multi) monotonically
    int seenStates = 0;
    for (int state = 0; state < 12; ++state) {
        const int ccVal = (state * 128) / 12 + 5;
        const auto act = nl3::mapHardwareMidiCc(44, ccVal);
        CHECK(act.kind == nl3::MidiCcKind::FilterType12, "CC 44 kind");
        const int expectedMode = (state < 6) ? 0 : 1;
        const int expectedType = (state < 6) ? state : (state - 6);
        CHECK(act.paramId == nl3::P_FILT_MODE && act.value == expectedMode, "CC 44 filt_mode");
        CHECK(act.paramId2 == (expectedMode == 0 ? nl3::P_FILT1_TYPE : nl3::P_FILT2_TYPE) && act.value2 == expectedType,
              "CC 44 filter type");
        ++seenStates;
    }
    CHECK(seenStates == 12, "CC 44 must reach all 12 Single+Multi filter states");

    // Verify critical parameter CCs & scaling
    CHECK(nl3::mapHardwareMidiCc(74, 120).paramId == nl3::P_FILT_FREQ1 && nl3::mapHardwareMidiCc(74, 120).value == 120,
          "CC 74 Filter Frequency 1");
    CHECK(nl3::mapHardwareMidiCc(114, 90).paramId == nl3::P_FILT_DIST && nl3::mapHardwareMidiCc(114, 90).value == 90,
          "CC 114 Filter Distortion");
    CHECK(nl3::mapHardwareMidiCc(55, 127).paramId == nl3::P_VIB_AMT && nl3::mapHardwareMidiCc(55, 127).value == 100,
          "CC 55 Vibrato Amount must scale 0..127 -> 0..100 cents");
    CHECK(nl3::mapHardwareMidiCc(16, 127).paramId == nl3::P_NL3_UNISON && nl3::mapHardwareMidiCc(16, 127).value == 1,
          "CC 16 NL3 Unison On/Off");
    CHECK(nl3::mapHardwareMidiCc(53, 45).paramId == nl3::P_NL3_UNISON_DETUNE && nl3::mapHardwareMidiCc(53, 45).value == 45,
          "CC 53 NL3 Unison Detune");
    CHECK(nl3::mapHardwareMidiCc(30, 0).value == 0 && nl3::mapHardwareMidiCc(30, 127).value == 5,
          "CC 30 Osc1 Waveform 6-state range");
    CHECK(nl3::mapHardwareMidiCc(94, 0).value == 0 && nl3::mapHardwareMidiCc(94, 64).value == 1
          && nl3::mapHardwareMidiCc(94, 127).value == 2, "CC 94 Mono Priority 0=Last, 1=Lo, 2=Hi");

    // Verify no duplicate direct ParamIds across the 88 direct CCs
    std::set<int> directParams;
    for (int cc = 0; cc < 128; ++cc) {
        const auto act = nl3::mapHardwareMidiCc(cc, 64);
        if (act.kind != nl3::MidiCcKind::DirectParam)
            continue;
        CHECK(directParams.insert(act.paramId).second, "Duplicate direct ParamId mapped to CC " + std::to_string(cc));
        CHECK(nl3::hardwareCcForParam(act.paramId) == cc, "Reverse lookup mismatch for CC " + std::to_string(cc));
    }
    CHECK(directParams.size() == 88, "Expected 88 unique direct Program parameter CCs");
}

} // namespace

int main()
{
    testAll95HardwareCcs();
    if (gFailures > 0) {
        std::fprintf(stderr, "midi_tests FAILED (%d failures)\n", gFailures);
        return 1;
    }
    std::printf("midi_tests PASSED (all 95 hardware CCs verified)\n");
    return 0;
}
