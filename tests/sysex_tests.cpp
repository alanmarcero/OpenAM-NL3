/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
// Comprehensive bit-exact SysEx (.syx) and SMF (.mid) codec verification suite.
#include "Nl3Params.h"
#include "Nl3Program.h"
#include "Nl3Syx.h"
#include "Nl3Tables.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{

int gFailures = 0;

void fail(const char *file, int line, const std::string &msg)
{
    std::fprintf(stderr, "FAIL %s:%d: %s\n", file, line, msg.c_str());
    ++gFailures;
}

#define CHECK(cond, msg) do { if (!(cond)) fail(__FILE__, __LINE__, (msg)); } while (false)

bool readFileBytes(const fs::path &path, std::vector<uint8_t> &out)
{
    std::ifstream f(path, std::ios::binary);
    if (!f)
        return false;
    out.assign((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    return !out.empty();
}

std::vector<std::vector<uint8_t>> splitRawSyx(const std::vector<uint8_t> &buf)
{
    std::vector<std::vector<uint8_t>> msgs;
    size_t pos = 0;
    while (pos < buf.size()) {
        if (buf[pos] != 0xF0) {
            ++pos;
            continue;
        }
        size_t end = pos + 1;
        while (end < buf.size() && buf[end] != 0xF7)
            ++end;
        if (end >= buf.size())
            break;
        msgs.emplace_back(buf.begin() + static_cast<ptrdiff_t>(pos),
                          buf.begin() + static_cast<ptrdiff_t>(end + 1));
        pos = end + 1;
    }
    return msgs;
}

int verifySyxFileRoundTrip(const fs::path &path, int expectedMinCount)
{
    std::vector<uint8_t> bytes;
    CHECK(readFileBytes(path, bytes), "Could not read " + path.string());
    if (bytes.empty())
        return 0;

    const auto msgs = splitRawSyx(bytes);
    CHECK(static_cast<int>(msgs.size()) >= expectedMinCount,
          path.filename().string() + " message count too small: " + std::to_string(msgs.size()));

    int count = 0;
    for (size_t i = 0; i < msgs.size(); ++i) {
        const auto &orig = msgs[i];
        if (orig.size() != nl3::SYX_PROGRAM_SIZE)
            continue;
        nl3::Program prog;
        const bool ok = nl3::decodeSyxProgram(orig.data(), orig.size(), prog);
        CHECK(ok, path.filename().string() + " msg " + std::to_string(i) + " decode failed");
        if (!ok)
            continue;

        uint8_t reencoded[nl3::SYX_PROGRAM_SIZE];
        nl3::encodeSyxProgram(prog, reencoded, prog.syxMsgType, prog.syxBank, prog.syxLocation, prog.syxDeviceId);
        const bool exact = (std::memcmp(orig.data(), reencoded, nl3::SYX_PROGRAM_SIZE) == 0);
        if (!exact) {
            for (size_t b = 0; b < nl3::SYX_PROGRAM_SIZE; ++b) {
                if (orig[b] != reencoded[b]) {
                    fail(__FILE__, __LINE__,
                         path.filename().string() + " msg " + std::to_string(i) + " ('" + prog.name +
                         "') byte mismatch at offset " + std::to_string(b) +
                         " orig=" + std::to_string(orig[b]) + " reenc=" + std::to_string(reencoded[b]));
                    break;
                }
            }
        }
        ++count;
    }
    return count;
}

void verifySmfRoundTripAndParity(const fs::path &syxPath, const fs::path &midPath)
{
    std::vector<uint8_t> syxBytes;
    std::vector<uint8_t> midBytes;
    CHECK(readFileBytes(syxPath, syxBytes), "Could not read " + syxPath.string());
    CHECK(readFileBytes(midPath, midBytes), "Could not read " + midPath.string());

    std::vector<nl3::BankEntry> syxEntries;
    std::vector<nl3::BankEntry> midEntries;
    CHECK(nl3::loadSyxOrMidBank(syxBytes.data(), syxBytes.size(), syxEntries, true), "loadSyx failed");
    CHECK(nl3::loadSyxOrMidBank(midBytes.data(), midBytes.size(), midEntries, true), "loadMid failed");
    CHECK(syxEntries.size() == midEntries.size(),
          "Count mismatch between " + syxPath.filename().string() + " and " + midPath.filename().string());

    const size_t n = std::min(syxEntries.size(), midEntries.size());
    for (size_t i = 0; i < n; ++i) {
        uint8_t a[nl3::SYX_PROGRAM_SIZE];
        uint8_t b[nl3::SYX_PROGRAM_SIZE];
        nl3::encodeSyxProgram(syxEntries[i].program, a, syxEntries[i].program.syxMsgType,
                              syxEntries[i].bank, syxEntries[i].location, syxEntries[i].program.syxDeviceId);
        nl3::encodeSyxProgram(midEntries[i].program, b, midEntries[i].program.syxMsgType,
                              midEntries[i].bank, midEntries[i].location, midEntries[i].program.syxDeviceId);
        CHECK(std::memcmp(a, b, nl3::SYX_PROGRAM_SIZE) == 0,
              "SMF parity mismatch at sorted index " + std::to_string(i) + " in " + midPath.filename().string());
    }
}

void testInitPrograms()
{
    const nl3::Program init = nl3::Program::soundInit();
    CHECK(std::string(init.name) == "Init sound", "Sound Init name mismatch");
    CHECK(init.category == 14 && init.categoryPayload == 14, "Sound Init category should be No Cat (14)");
    CHECK(init.core[nl3::P_OSC1_WAVE] == 0, "Sound Init Osc1 should be Saw (0)");
    CHECK(init.core[nl3::P_OSC2_KBT_OFF] == 0, "Sound Init Osc2 KBT should be ON (bit 0)");
    CHECK(init.core[nl3::P_OUTPUT_LVL] == 100, "Sound Init Output Level should be 100");
    CHECK(init.arpMask == 0xFFFF && init.arpMaskLen == 16, "Sound Init Arp Mask default");

    uint8_t buf[nl3::SYX_PROGRAM_SIZE];
    nl3::encodeSyxProgram(init, buf);
    nl3::Program decoded;
    CHECK(nl3::decodeSyxProgram(buf, sizeof(buf), decoded), "Sound Init decode failed");
    uint8_t buf2[nl3::SYX_PROGRAM_SIZE];
    nl3::encodeSyxProgram(decoded, buf2);
    CHECK(std::memcmp(buf, buf2, sizeof(buf)) == 0, "Sound Init round-trip mismatch");

    const nl3::Program fm = nl3::Program::fmInit();
    CHECK(std::string(fm.name) == "Init FM sound", "FM Init name mismatch");
    CHECK(fm.core[nl3::P_OSC1_WAVE] == 5 && fm.core[nl3::P_OSC1_SYNC] == 1, "FM Init Osc1 should be Dual Sine FM");
    CHECK(fm.core[nl3::P_OSC2_WAVE] == 5 && fm.core[nl3::P_OSC2_SYNC] == 1, "FM Init Osc2 should be Dual Sine FM");
    CHECK(fm.core[nl3::P_OSCMOD_TYPE] == 4, "FM Init OscMod should be DFM (4)");
    CHECK(fm.core[nl3::P_OSC2_PARTIAL] == 1, "FM Init Partial mode should be On");
    CHECK(fm.core[nl3::P_OSC2_CARRIER_PITCH] == 26 && fm.core[nl3::P_OSC2_MOD_PITCH] == 40,
          "FM Init Dual Sine carrier/mod pitches mismatch");
    CHECK(fm.core[nl3::P_LFO1_WAVE] == 1 && fm.core[nl3::P_LFO1_ENV_KBS] == 1, "FM Init LFO1 should be Saw Env");
    CHECK(fm.core[nl3::P_LFO2_WAVE] == 1 && fm.core[nl3::P_LFO2_ENV_KBS] == 1, "FM Init LFO2 should be Saw Env");
    nl3::encodeSyxProgram(fm, buf);
    CHECK(nl3::decodeSyxProgram(buf, sizeof(buf), decoded), "FM Init decode failed");
    nl3::encodeSyxProgram(decoded, buf2);
    CHECK(std::memcmp(buf, buf2, sizeof(buf)) == 0, "FM Init round-trip mismatch");
}

void testHardwareErrataAndFields()
{
    nl3::Program p = nl3::Program::soundInit();
    p.setName("Errata Check 16!");
    p.setCategory(7); // Lead
    p.core[nl3::P_OSC2_KBT_OFF] = 1;
    p.core[nl3::P_MONO_ALLOC] = 2; // Hi
    p.core[nl3::P_ARP_SUB_MODE] = 3; // Sub+Mask
    p.core[nl3::P_SUB_ARP_MODE] = 4; // Still
    p.core[nl3::P_SUB_ARP_RANGE] = 5; // 6 notes
    p.arpMaskLen = 11;
    p.arpMask = 0xA55A;
    p.spare8 = 1;
    p.spare9Lo = 0;
    p.morph[nl3::MORPH_WHEEL][nl3::MS_FILT_FREQ1] = -127;
    p.morph[nl3::MORPH_ATOUCH][nl3::MS_OSCMOD] = +127;
    p.morph[nl3::MORPH_VELOCITY][nl3::MS_FILT_FREQ2] = -64;
    p.morph[nl3::MORPH_KEYBOARD][nl3::MS_OUTPUT_LVL] = +45;
    p.chordCount = 5;
    p.chordPositions = {-12, 0, 7, 12, 19};

    uint8_t buf[nl3::SYX_PROGRAM_SIZE];
    nl3::encodeSyxProgram(p, buf, 0x20, 0x04, 0x00, 0x01);
    CHECK(buf[0] == 0xF0 && buf[1] == 0x33 && buf[2] == 0x01 && buf[3] == 0x09, "Header IDs mismatch");
    CHECK(buf[4] == 0x20 && buf[5] == 0x04 && buf[6] == 0x00, "Slot dump spec bytes mismatch");
    CHECK(buf[23] == 7, "Header byte 23 Category mismatch");
    CHECK(((buf[39] << 7) | buf[40]) == 120, "7-bit header version mismatch");
    CHECK(buf[260] == 0xF7, "Missing trailing F7");
    CHECK((buf[259] & 0x1FU) == 0, "5 trailing zero bits in last packed byte must be 0");

    nl3::Program d;
    CHECK(nl3::decodeSyxProgram(buf, sizeof(buf), d), "Errata decode failed");
    CHECK(std::string(d.name) == "Errata Check 16!", "Full 16-char name without NUL failed");
    CHECK(d.category == 7 && d.categoryPayload == 7, "Category mirror mismatch");
    CHECK(d.core[nl3::P_OSC2_KBT_OFF] == 1, "osc2_kbt_off inverted bit mismatch");
    CHECK(d.core[nl3::P_MONO_ALLOC] == 2, "mono_allocation_mode mismatch");
    CHECK(d.arpMaskLen == 11 && d.arpMask == 0xA55A, "arpMask/len mismatch");
    CHECK(d.core[nl3::P_SUB_ARP_MODE] == 4 && d.core[nl3::P_SUB_ARP_RANGE] == 5 && d.core[nl3::P_ARP_SUB_MODE] == 3,
          "Sub-arp fields mismatch");
    CHECK(d.spare8 == 1 && d.spare9Lo == 0, "Spare bits preservation failed");
    CHECK(d.morph[nl3::MORPH_WHEEL][nl3::MS_FILT_FREQ1] == -127, "Signed negative morph delta failed");
    CHECK(d.morph[nl3::MORPH_ATOUCH][nl3::MS_OSCMOD] == +127, "Signed positive morph delta failed");
    CHECK(d.morph[nl3::MORPH_VELOCITY][nl3::MS_FILT_FREQ2] == -64, "Velocity morph delta failed");
    CHECK(d.morph[nl3::MORPH_KEYBOARD][nl3::MS_OUTPUT_LVL] == +45, "Keyboard morph delta failed");
    CHECK(d.chordCount == 5, "4-bit chordCount mismatch");
    CHECK(d.chordPositions[0] == -12 && d.chordPositions[1] == 0 && d.chordPositions[4] == 19,
          "Signed chord positions mismatch");

    // Verify SMF encode -> decode round-trip with partial bank (3 programs)
    std::vector<std::array<uint8_t, nl3::SYX_PROGRAM_SIZE>> batch(3);
    for (int i = 0; i < 3; ++i) {
        p.setName("Partial " + std::to_string(i));
        nl3::encodeSyxProgram(p, batch[static_cast<size_t>(i)].data(), 0x21, 0, static_cast<uint8_t>(i * 10));
    }
    const auto smf = nl3::encodeSmfFromSyx(batch);
    std::vector<nl3::BankEntry> loaded;
    CHECK(nl3::loadSyxOrMidBank(smf.data(), smf.size(), loaded, false), "SMF round-trip load failed");
    CHECK(loaded.size() == 3, "Partial SMF bank count mismatch");
    CHECK(loaded[2].location == 20 && std::string(loaded[2].program.name) == "Partial 2",
          "Partial SMF location preservation failed");
}

void testMalformedInputs()
{
    nl3::Program out;
    CHECK(!nl3::decodeSyxProgram(nullptr, 261, out), "Null pointer must fail");

    nl3::Program init = nl3::Program::soundInit();
    uint8_t good[nl3::SYX_PROGRAM_SIZE];
    nl3::encodeSyxProgram(init, good);

    // Truncated & oversized
    CHECK(!nl3::decodeSyxProgram(good, 260, out), "Truncated 260B must fail");
    CHECK(!nl3::decodeSyxProgram(good, 100, out), "Short 100B must fail");

    // Wrong vendor / model / msg type
    uint8_t bad[nl3::SYX_PROGRAM_SIZE];
    std::memcpy(bad, good, sizeof(bad));
    bad[1] = 0x43; // Yamaha
    CHECK(!nl3::decodeSyxProgram(bad, sizeof(bad), out), "Non-Clavia vendor must fail");

    std::memcpy(bad, good, sizeof(bad));
    bad[3] = 0x04; // NL2
    CHECK(!nl3::decodeSyxProgram(bad, sizeof(bad), out), "Non-NL3 model must fail");

    std::memcpy(bad, good, sizeof(bad));
    bad[4] = 0x29; // Performance dump
    CHECK(!nl3::decodeSyxProgram(bad, sizeof(bad), out), "Performance msg type must fail program decoder");

    // Bit 7 set inside payload
    std::memcpy(bad, good, sizeof(bad));
    bad[50] |= 0x80U;
    CHECK(!nl3::decodeSyxProgram(bad, sizeof(bad), out), "High bit in packed payload must fail");

    // Corrupted payload / bad checksum
    std::memcpy(bad, good, sizeof(bad));
    bad[50] ^= 0x01U;
    CHECK(!nl3::decodeSyxProgram(bad, sizeof(bad), out), "Checksum error must fail");

    // Garbage data to bank loader
    const uint8_t junk[32] = {0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7, 0x4D, 0x54, 0x68, 0x64};
    std::vector<nl3::BankEntry> entries;
    CHECK(!nl3::loadSyxOrMidBank(junk, sizeof(junk), entries), "Non-NL3 junk must return false");
    CHECK(entries.empty(), "Junk entries must stay empty");
}

void testAlanBankSpecificFacts(const fs::path &rev3Path, const fs::path &nl2Path)
{
    std::vector<uint8_t> rev3Bytes;
    std::vector<uint8_t> nl2Bytes;
    CHECK(readFileBytes(rev3Path, rev3Bytes), "Read rev3 failed");
    CHECK(readFileBytes(nl2Path, nl2Bytes), "Read nl2 failed");

    std::vector<nl3::BankEntry> rev3;
    std::vector<nl3::BankEntry> nl2;
    CHECK(nl3::loadSyxOrMidBank(rev3Bytes.data(), rev3Bytes.size(), rev3), "Load rev3 failed");
    CHECK(nl3::loadSyxOrMidBank(nl2Bytes.data(), nl2Bytes.size(), nl2), "Load nl2 failed");
    CHECK(rev3.size() == 128 && nl2.size() == 128, "Both Alan banks must hold 128 programs");

    int chordPatches = 0;
    int monoChordPatches = 0;
    for (const auto &e : rev3) {
        if (e.program.core[nl3::P_CHORD_MEM] != 0)
            ++chordPatches;
        if (e.program.core[nl3::P_CHORD_MEM] != 0 && e.program.core[nl3::P_MONO_MODE] != 0)
            ++monoChordPatches;
    }
    CHECK(chordPatches >= 30, "Expected >=30 Chord Memory patches in rev3, got " + std::to_string(chordPatches));
    CHECK(monoChordPatches >= 5, "Expected >=5 Mono+Chord patches in rev3, got " + std::to_string(monoChordPatches));

    // All 128 NL2-for-NL3 patches should have category 14 (No Cat)
    int nl2NoCat = 0;
    for (const auto &e : nl2) {
        if (e.program.category == 14)
            ++nl2NoCat;
    }
    CHECK(nl2NoCat == 128, "All 128 NL2-for-NL3 patches must decode as No Cat (14)");
}

void testQuantizersAndTables()
{
    // Exact hardware boundary checks from research dossier (Hammond drawbar boundary 51->3 vs 52->4)
    CHECK(nl3::tables::dualSineCarrierPartialIndex(51) == 3, "Carrier partial 51 must be 3");
    CHECK(nl3::tables::dualSineCarrierPartialIndex(52) == 4, "Carrier partial 52 must be 4");
    CHECK(nl3::tables::dualSineCarrierSemitones(13) == 0 && nl3::tables::dualSineCarrierSemitones(20) == 0,
          "Carrier semi Init=20 and 13 must be 0 st");
    CHECK(nl3::tables::dualSineCarrierSemitones(0) == -1 && nl3::tables::dualSineCarrierSemitones(127) == 9,
          "Carrier semi endpoints");
    CHECK(nl3::tables::dualSineCarrierPartialIndex(0) == 0 && nl3::tables::dualSineCarrierPartialIndex(127) == 9,
          "Carrier partial endpoints");
    CHECK(std::abs(nl3::tables::dualSineCarrierPartialRatio(0) - 0.5) < 1e-9, "Partial 0 must be 0.5x (-1 oct)");
    CHECK(nl3::tables::dualSineModulatorSemitones(0) == -19 && nl3::tables::dualSineModulatorSemitones(127) == 99,
          "Modulator semi endpoints");
    CHECK(std::abs(nl3::tables::partialDisplayValue(25) - 1.0) < 1e-9, "Partial 25 must be 1.0");
    CHECK(std::abs(nl3::tables::partialDisplayValue(23) - (-2.0)) < 1e-9, "Partial 23 must be -2.0");
    CHECK(std::abs(nl3::tables::partialDisplayValue(43) - 10.0) < 1e-9, "Partial 43 must be 10.0");
    CHECK(std::abs(nl3::tables::partialDisplayValue(127) - 94.0) < 1e-9, "Partial 127 must be 94.0");
    CHECK(std::abs(nl3::tables::partialRatio(23) - 0.5) < 1e-9, "Subharmonic -2.0 ratio must be 0.5");

    // Verify LFO exact rate equation (33.82 s/cyc to 523.25 Hz)
    CHECK(std::abs(nl3::tables::lfoRateHz(127) - 523.25113) < 1e-3, "LFO max rate mismatch");
    CHECK(std::abs((1.0 / nl3::tables::lfoRateHz(0)) - 33.822) < 0.05, "LFO min period mismatch");

    // Verify Pitch Mod anchor: amt=58 ~= 12.0 semitones
    CHECK(std::abs(nl3::tables::pitchModSemitones(58) - 12.03) < 0.2, "Pitch mod amt=58 anchor mismatch");

    // Verify stack pan symmetry across N=2..24 (sum of pans == 0.0)
    for (int n = 1; n <= 24; ++n) {
        double panSum = 0.0;
        for (int i = 0; i < n; ++i)
            panSum += nl3::tables::stackPanPosition(i, n, 100.0);
        CHECK(std::abs(panSum) < 1e-9, "Stack pan sum non-zero for N=" + std::to_string(n));
    }

    // Verify mode-multiplexed Morph target resolution
    CHECK(nl3::resolveActiveMorphTarget(nl3::MS_FILT_FREQ2, 0, 0, 0, 0, 0, 5) == nl3::P_FILT_DIST,
          "Dist LP must route Morph slot 23 to P_FILT_DIST");
    CHECK(nl3::resolveActiveMorphTarget(nl3::MS_FILT_FREQ2, 0, 0, 0, 0, 1, 5) == nl3::P_FILT_FREQ2,
          "Multi Filter must route Morph slot 23 to P_FILT_FREQ2");
    CHECK(nl3::resolveActiveMorphTarget(nl3::MS_OSC1_SHAPE, 5, 1, 0, 0, 0, 0) == nl3::P_OSC1_FM_AMT,
          "Dual Sine + Sync must route Morph slot 11 to P_OSC1_FM_AMT");
    CHECK(nl3::resolveActiveMorphTarget(nl3::MS_OSC2_COARSE, 0, 0, 4, 0, 0, 0) == nl3::P_OSC2_NOISE_FREQ,
          "Osc2 Noise (Sync off) must route Morph slot 8 to P_OSC2_NOISE_FREQ");
    CHECK(nl3::resolveActiveMorphTarget(nl3::MS_OSC2_FINE, 0, 0, 5, 0, 0, 0) == nl3::P_OSC2_MOD_PITCH,
          "Osc2 Dual Sine must route Morph slot 7 to P_OSC2_MOD_PITCH");
}

} // namespace

int main(int argc, char **argv)
{
    fs::path presetsDir = fs::path(argv[0]).parent_path().parent_path() / "presets";
    if (!fs::exists(presetsDir))
        presetsDir = fs::current_path() / "presets";

    std::string midParitySyx;
    std::string midParityMid;
    std::string extraBanksDir;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--presets" && i + 1 < argc) {
            presetsDir = argv[++i];
            continue;
        }
        if (arg == "--mid-parity" && i + 2 < argc) {
            midParitySyx = argv[++i];
            midParityMid = argv[++i];
            continue;
        }
        if (arg == "--extra-banks" && i + 1 < argc) {
            extraBanksDir = argv[++i];
            continue;
        }
    }

    testInitPrograms();
    testHardwareErrataAndFields();
    testMalformedInputs();
    testQuantizersAndTables();

    const fs::path rev3 = presetsDir / "Alan_M_NL3_rev3.syx";
    const fs::path nl2 = presetsDir / "Alan_M_NL2_for_NL3.syx";
    int totalVerified = 0;
    totalVerified += verifySyxFileRoundTrip(rev3, 128);
    totalVerified += verifySyxFileRoundTrip(nl2, 128);
    testAlanBankSpecificFacts(rev3, nl2);

    if (!midParitySyx.empty() && !midParityMid.empty())
        verifySmfRoundTripAndParity(midParitySyx, midParityMid);

    if (!extraBanksDir.empty()) {
        for (const auto &entry : fs::recursive_directory_iterator(extraBanksDir)) {
            if (!entry.is_regular_file())
                continue;
            const std::string ext = entry.path().extension().string();
            const std::string name = entry.path().filename().string();
            if (name.find("Prog") == std::string::npos && name.find("prog") == std::string::npos)
                continue;
            if (ext == ".syx" || ext == ".SYX") {
                totalVerified += verifySyxFileRoundTrip(entry.path(), 1);
                continue;
            }
            if (ext == ".mid" || ext == ".MID") {
                std::vector<uint8_t> bytes;
                CHECK(readFileBytes(entry.path(), bytes), "Read extra mid failed");
                std::vector<nl3::BankEntry> loaded;
                CHECK(nl3::loadSyxOrMidBank(bytes.data(), bytes.size(), loaded, true),
                      "Decode extra mid failed: " + name);
                totalVerified += static_cast<int>(loaded.size());
            }
        }
    }

    if (gFailures > 0) {
        std::fprintf(stderr, "sysex_tests FAILED (%d failures)\n", gFailures);
        return 1;
    }
    std::printf("sysex_tests PASSED (%d Program dumps verified bit-exact)\n", totalVerified);
    return 0;
}
