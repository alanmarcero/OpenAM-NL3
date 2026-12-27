/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
#include "Nl3Syx.h"
#include <algorithm>
#include <array>
#include <cstring>

namespace nl3
{
namespace
{

constexpr uint8_t SYX_START = 0xF0;
constexpr uint8_t SYX_END = 0xF7;
constexpr uint8_t VENDOR_ID = 0x33;
constexpr uint8_t MODEL_NL3 = 0x09;
constexpr uint8_t TYPE_PROG_SLOT = 0x20;
constexpr uint8_t TYPE_PROG_MEM = 0x21;

struct BitReader
{
    const uint8_t *buf;
    size_t bitPos = 0;

    uint32_t read(int nBits) noexcept
    {
        uint32_t val = 0;
        for (int i = 0; i < nBits; ++i) {
            const uint8_t b = buf[bitPos >> 3];
            const int shift = 7 - static_cast<int>(bitPos & 7);
            val = (val << 1) | ((b >> shift) & 1U);
            ++bitPos;
        }
        return val;
    }

    int8_t readSigned8() noexcept
    {
        return static_cast<int8_t>(static_cast<uint8_t>(read(8)));
    }
};

struct BitWriter
{
    uint8_t *buf;
    size_t bitPos = 0;

    void write(uint32_t val, int nBits) noexcept
    {
        for (int i = nBits - 1; i >= 0; --i) {
            const uint8_t bit = static_cast<uint8_t>((val >> i) & 1U);
            if (bit != 0)
                buf[bitPos >> 3] |= static_cast<uint8_t>(1U << (7 - (bitPos & 7)));
            ++bitPos;
        }
    }

    void writeSigned8(int8_t val) noexcept
    {
        write(static_cast<uint8_t>(val), 8);
    }
};

bool unpack7to8(const uint8_t in[SYX_PACKED_PAYLOAD_SIZE], uint8_t out[SYX_UNPACKED_SIZE]) noexcept
{
    std::memset(out, 0, SYX_UNPACKED_SIZE);
    size_t outBit = 0;
    constexpr size_t totalOutBits = SYX_UNPACKED_SIZE * 8;
    for (size_t i = 0; i < SYX_PACKED_PAYLOAD_SIZE; ++i) {
        if ((in[i] & 0x80U) != 0)
            return false;
        for (int b = 6; b >= 0; --b) {
            if (outBit >= totalOutBits)
                return true;
            if (((in[i] >> b) & 1U) != 0)
                out[outBit >> 3] |= static_cast<uint8_t>(1U << (7 - (outBit & 7)));
            ++outBit;
        }
    }
    return true;
}

void pack8to7(const uint8_t in[SYX_UNPACKED_SIZE], uint8_t out[SYX_PACKED_PAYLOAD_SIZE]) noexcept
{
    std::memset(out, 0, SYX_PACKED_PAYLOAD_SIZE);
    size_t outByte = 0;
    int outShift = 6;
    for (size_t i = 0; i < SYX_UNPACKED_SIZE; ++i) {
        for (int b = 7; b >= 0; --b) {
            if (((in[i] >> b) & 1U) != 0)
                out[outByte] |= static_cast<uint8_t>(1U << outShift);
            --outShift;
            if (outShift < 0) {
                outShift = 6;
                ++outByte;
            }
        }
    }
}

uint8_t sum8(const uint8_t *data, size_t len) noexcept
{
    uint32_t s = 0;
    for (size_t i = 0; i < len; ++i)
        s += data[i];
    return static_cast<uint8_t>(s & 0xFFU);
}

bool readVlq(const uint8_t *data, size_t size, size_t &pos, uint32_t &val) noexcept
{
    val = 0;
    for (int i = 0; i < 4; ++i) {
        if (pos >= size)
            return false;
        const uint8_t b = data[pos++];
        val = (val << 7) | (b & 0x7FU);
        if ((b & 0x80U) == 0)
            return true;
    }
    return false;
}

void writeVlq(std::vector<uint8_t> &out, uint32_t val)
{
    uint8_t tmp[4];
    int n = 0;
    tmp[n++] = static_cast<uint8_t>(val & 0x7FU);
    val >>= 7;
    while (val > 0) {
        tmp[n++] = static_cast<uint8_t>((val & 0x7FU) | 0x80U);
        val >>= 7;
    }
    for (int i = n - 1; i >= 0; --i)
        out.push_back(tmp[i]);
}

bool extractSmfSysex(const uint8_t *data, size_t size, std::vector<std::vector<uint8_t>> &msgs)
{
    if (size < 14 || std::memcmp(data, "MThd", 4) != 0)
        return false;
    size_t pos = 0;
    while (pos + 8 <= size) {
        const uint32_t chunkLen = (static_cast<uint32_t>(data[pos + 4]) << 24)
            | (static_cast<uint32_t>(data[pos + 5]) << 16)
            | (static_cast<uint32_t>(data[pos + 6]) << 8)
            | static_cast<uint32_t>(data[pos + 7]);
        const bool isTrack = std::memcmp(data + pos, "MTrk", 4) == 0;
        pos += 8;
        if (pos + chunkLen > size)
            return !msgs.empty();
        const size_t trackEnd = pos + chunkLen;
        if (!isTrack) {
            pos = trackEnd;
            continue;
        }
        uint8_t runningStatus = 0;
        std::vector<uint8_t> pendingSysex;
        while (pos < trackEnd) {
            uint32_t delta = 0;
            if (!readVlq(data, trackEnd, pos, delta) || pos >= trackEnd)
                break;
            uint8_t status = runningStatus;
            if ((data[pos] & 0x80U) != 0) {
                status = data[pos++];
                if (status < 0xF0)
                    runningStatus = status;
            }
            if (status == 0xF0 || status == 0xF7) {
                uint32_t len = 0;
                if (!readVlq(data, trackEnd, pos, len) || pos + len > trackEnd)
                    break;
                if (status == 0xF0) {
                    pendingSysex.clear();
                    pendingSysex.push_back(0xF0);
                }
                pendingSysex.insert(pendingSysex.end(), data + pos, data + pos + len);
                pos += len;
                if (!pendingSysex.empty() && pendingSysex.back() == 0xF7) {
                    msgs.push_back(pendingSysex);
                    pendingSysex.clear();
                }
                continue;
            }
            if (status == 0xFF) {
                if (pos >= trackEnd)
                    break;
                ++pos; // meta type
                uint32_t len = 0;
                if (!readVlq(data, trackEnd, pos, len) || pos + len > trackEnd)
                    break;
                pos += len;
                continue;
            }
            const uint8_t hi = status & 0xF0U;
            const size_t skip = (hi == 0xC0 || hi == 0xD0) ? 1 : 2;
            if (pos + skip > trackEnd)
                break;
            pos += skip;
        }
        pos = trackEnd;
    }
    return !msgs.empty();
}

} // namespace

bool decodeSyxProgram(const uint8_t *data, size_t size, Program &out) noexcept
{
    if (data == nullptr || size != SYX_PROGRAM_SIZE)
        return false;
    if (data[0] != SYX_START || data[1] != VENDOR_ID || data[3] != MODEL_NL3 || data[260] != SYX_END)
        return false;
    if ((data[2] & 0x80U) != 0)
        return false;
    if (data[4] != TYPE_PROG_SLOT && data[4] != TYPE_PROG_MEM)
        return false;

    uint8_t raw[SYX_UNPACKED_SIZE];
    if (!unpack7to8(data + 41, raw))
        return false;
    if (sum8(raw, SYX_UNPACKED_SIZE - 1) != raw[SYX_UNPACKED_SIZE - 1])
        return false;

    Program p = Program::soundInit();
    p.syxDeviceId = data[2];
    p.syxMsgType = data[4];
    p.syxBank = data[5];
    p.syxLocation = data[6];

    std::memset(p.name, 0, sizeof(p.name));
    for (int i = 0; i < NAME_MAX_LEN; ++i) {
        if (data[7 + i] == 0)
            break;
        p.name[i] = static_cast<char>(data[7 + i] & 0x7FU);
    }
    p.category = data[23];
    std::memcpy(p.headerSpares.data(), data + 24, p.headerSpares.size());
    const uint16_t hdrVer = static_cast<uint16_t>((static_cast<uint16_t>(data[39] & 0x7FU) << 7)
                                                  | static_cast<uint16_t>(data[40] & 0x7FU));

    BitReader r{raw, 0};
    p.version = static_cast<uint16_t>(r.read(16));
    if (p.version == 0)
        p.version = hdrVer;

    // 38 consecutive 7-bit parameters (bits 16..281)
    p.core[P_OSC1_SHAPE] = static_cast<int>(r.read(7));
    p.core[P_OSC2_COARSE] = static_cast<int>(r.read(7));
    p.core[P_OSC2_FINE] = static_cast<int>(r.read(7));
    p.core[P_OSC2_SHAPE] = static_cast<int>(r.read(7));
    p.core[P_OSCMIX] = static_cast<int>(r.read(7));
    p.core[P_OSCMOD_AMT] = static_cast<int>(r.read(7));
    p.core[P_LFO1_RATE] = static_cast<int>(r.read(7));
    p.core[P_LFO1_AMT] = static_cast<int>(r.read(7));
    p.core[P_LFO2_RATE] = static_cast<int>(r.read(7));
    p.core[P_LFO2_AMT] = static_cast<int>(r.read(7));
    p.core[P_AENV_ATK] = static_cast<int>(r.read(7));
    p.core[P_AENV_DEC] = static_cast<int>(r.read(7));
    p.core[P_AENV_SUS] = static_cast<int>(r.read(7));
    p.core[P_AENV_REL] = static_cast<int>(r.read(7));
    p.core[P_OUTPUT_LVL] = static_cast<int>(r.read(7));
    p.core[P_FENV_ATK] = static_cast<int>(r.read(7));
    p.core[P_FENV_DEC] = static_cast<int>(r.read(7));
    p.core[P_FENV_SUS] = static_cast<int>(r.read(7));
    p.core[P_FENV_REL] = static_cast<int>(r.read(7));
    p.core[P_MENV_ATK] = static_cast<int>(r.read(7));
    p.core[P_MENV_DEC_REL] = static_cast<int>(r.read(7));
    p.core[P_MENV_AMT] = static_cast<int>(r.read(7));
    p.core[P_FENV_AMT] = static_cast<int>(r.read(7));
    p.core[P_FILT_FREQ1] = static_cast<int>(r.read(7));
    p.core[P_FILT_RES] = static_cast<int>(r.read(7));
    p.core[P_FILT_FREQ2] = static_cast<int>(r.read(7));
    p.core[P_NL3_UNISON_DETUNE] = static_cast<int>(r.read(7));
    p.core[P_FILT_DIST] = static_cast<int>(r.read(7));
    p.core[P_OSC1_SYNC_TUNE] = static_cast<int>(r.read(7));
    p.core[P_OSC2_SYNC_TUNE] = static_cast<int>(r.read(7));
    p.core[P_OSC1_NOISE_SEED] = static_cast<int>(r.read(7));
    p.core[P_OSC2_NOISE_SEED] = static_cast<int>(r.read(7));
    p.core[P_OSC1_FM_AMT] = static_cast<int>(r.read(7));
    p.core[P_OSC2_FM_AMT] = static_cast<int>(r.read(7));
    p.core[P_OSC2_CARRIER_PITCH] = static_cast<int>(r.read(7));
    p.core[P_OSC2_NOISE_TYPE] = static_cast<int>(r.read(7));
    p.core[P_OSC2_MOD_PITCH] = static_cast<int>(r.read(7));
    p.core[P_OSC2_NOISE_FREQ] = static_cast<int>(r.read(7));

    p.spare1 = static_cast<uint8_t>(r.read(8));
    p.spare2 = static_cast<uint8_t>(r.read(8));

    p.core[P_GLIDE_RATE] = static_cast<int>(r.read(7));
    p.core[P_ARP_RATE] = static_cast<int>(r.read(7));
    p.core[P_VIB_RATE] = static_cast<int>(r.read(7));
    p.core[P_VIB_AMT] = static_cast<int>(r.read(7));
    p.core[P_ARP_SYNC_DIV] = static_cast<int>(r.read(7));
    p.core[P_LFO1_SYNC_DIV] = static_cast<int>(r.read(7));
    p.core[P_LFO2_SYNC_DIV] = static_cast<int>(r.read(7));
    p.transpose = static_cast<uint8_t>(r.read(7));

    // Sub-Arp & Mask length (bits 354..369)
    p.arpMaskLen = static_cast<uint8_t>(r.read(4) + 1);
    p.core[P_SUB_ARP_MODE] = static_cast<int>(r.read(4));
    p.spare3 = static_cast<uint8_t>(r.read(2));
    p.core[P_SUB_ARP_RANGE] = static_cast<int>(r.read(3));
    p.spare4 = static_cast<uint8_t>(r.read(1));
    p.core[P_ARP_SUB_MODE] = static_cast<int>(r.read(2));

    // Oscillators & OscMod flags (bits 370..382)
    p.core[P_OSC1_WAVE] = static_cast<int>(r.read(3));
    p.core[P_OSC1_SYNC] = static_cast<int>(r.read(1));
    p.core[P_OSC2_WAVE] = static_cast<int>(r.read(3));
    p.core[P_OSC2_SYNC] = static_cast<int>(r.read(1));
    p.core[P_OSC2_KBT_OFF] = static_cast<int>(r.read(1));
    p.core[P_OSC2_PARTIAL] = static_cast<int>(r.read(1));
    p.core[P_OSCMOD_TYPE] = static_cast<int>(r.read(3));

    // LFO 1 (bits 383..395, including hardware 1-bit spacers at 392 and 394)
    p.core[P_LFO1_WAVE] = static_cast<int>(r.read(3));
    p.core[P_LFO1_DEST] = static_cast<int>(r.read(4));
    p.core[P_LFO1_ENV_KBS] = static_cast<int>(r.read(2));
    p.lfo1Spare1 = static_cast<uint8_t>(r.read(1));
    p.core[P_LFO1_MONO] = static_cast<int>(r.read(1));
    p.spare5 = static_cast<uint8_t>(r.read(1));
    p.core[P_LFO1_INV] = static_cast<int>(r.read(1));

    // LFO 2 (bits 396..409, including hardware 1-bit spacers at 405, 407, 409)
    p.core[P_LFO2_WAVE] = static_cast<int>(r.read(3));
    p.core[P_LFO2_DEST] = static_cast<int>(r.read(4));
    p.core[P_LFO2_ENV_KBS] = static_cast<int>(r.read(2));
    p.spare6 = static_cast<uint8_t>(r.read(1));
    p.core[P_LFO2_MONO] = static_cast<int>(r.read(1));
    p.lfo2Spare2 = static_cast<uint8_t>(r.read(1));
    p.core[P_LFO2_INV] = static_cast<int>(r.read(1));
    p.spare7 = static_cast<uint8_t>(r.read(1));

    // Mod Env (bits 410..416)
    p.core[P_MENV_INV] = static_cast<int>(r.read(1));
    p.core[P_MENV_DEST] = static_cast<int>(r.read(4));
    p.core[P_MENV_MODE] = static_cast<int>(r.read(1));
    p.core[P_MENV_REPEAT] = static_cast<int>(r.read(1));

    // Filter & Env flags (bits 417..433)
    p.core[P_FILT1_TYPE] = static_cast<int>(r.read(3));
    p.core[P_FILT1_SLOPE] = static_cast<int>(r.read(2));
    p.core[P_FENV_VEL] = static_cast<int>(r.read(1));
    p.core[P_FILT1_KBT] = static_cast<int>(r.read(1));
    p.core[P_FENV_INV] = static_cast<int>(r.read(1));
    p.core[P_AENV_EXP_ATK] = static_cast<int>(r.read(1));
    p.core[P_MENV_EXP_ATK] = static_cast<int>(r.read(1));
    p.core[P_FENV_EXP_ATK] = static_cast<int>(r.read(1));
    p.core[P_FILT_MODE] = static_cast<int>(r.read(1));
    p.core[P_FILT2_ENV] = static_cast<int>(r.read(1));
    p.core[P_FILT2_TYPE] = static_cast<int>(r.read(3));
    p.core[P_FILT_BYPASS] = static_cast<int>(r.read(1));

    // Sync, Noise3, Glide, Vibrato, Voice, Unison, Arp (bits 434..477)
    p.core[P_LFO1_SYNC] = static_cast<int>(r.read(1));
    p.core[P_LFO2_SYNC] = static_cast<int>(r.read(1));
    p.core[P_ARP_SYNC] = static_cast<int>(r.read(1));
    p.core[P_OSCMIX_NOISE] = static_cast<int>(r.read(1));
    p.core[P_GLIDE_MODE] = static_cast<int>(r.read(2));
    p.core[P_VIB_SOURCE] = static_cast<int>(r.read(2));
    p.core[P_MONO_MODE] = static_cast<int>(r.read(1));
    p.core[P_ARP_RUN] = static_cast<int>(r.read(1));
    p.spare8 = static_cast<uint8_t>(r.read(1));
    p.core[P_NL3_UNISON] = static_cast<int>(r.read(1));
    p.core[P_OCTAVE_SHIFT] = static_cast<int>(r.read(3));
    p.core[P_CHORD_MEM] = static_cast<int>(r.read(1));
    p.core[P_ARP_MODE] = static_cast<int>(r.read(3));
    p.core[P_ARP_RANGE] = static_cast<int>(r.read(3));
    p.core[P_ARP_KBD_SYNC] = static_cast<int>(r.read(1));
    p.spare9Hi = static_cast<uint8_t>(r.read(1));
    p.spare9Lo = static_cast<uint8_t>(r.read(1));
    // OS v1.20 packs the 16-step Arp Mask LSB-first within each byte; reverse each byte into MSB-first step 1..16.
    uint16_t rawMask = static_cast<uint16_t>(r.read(16));
    rawMask = static_cast<uint16_t>(((rawMask & 0xF0F0U) >> 4) | ((rawMask & 0x0F0FU) << 4));
    rawMask = static_cast<uint16_t>(((rawMask & 0xCCCCU) >> 2) | ((rawMask & 0x3333U) << 2));
    p.arpMask = static_cast<uint16_t>(((rawMask & 0xAAAAU) >> 1) | ((rawMask & 0x5555U) << 1));
    p.core[P_LEGATO_MODE] = static_cast<int>(r.read(1));
    p.core[P_MONO_ALLOC] = static_cast<int>(r.read(2));

    // 4 x 26 signed int8 Morph groups (bits 478..1309)
    for (int g = 0; g < N_MORPH_GROUPS; ++g) {
        for (int s = 0; s < N_MORPH_SLOTS; ++s)
            p.morph[static_cast<size_t>(g)][static_cast<size_t>(s)] = r.readSigned8();
    }

    // Chord Memory count (4 bits: 1310..1313) & 24 signed semitone offsets (bits 1314..1505)
    p.chordCount = static_cast<uint8_t>(r.read(4));
    for (int i = 0; i < MAX_CHORD_NOTES; ++i)
        p.chordPositions[static_cast<size_t>(i)] = r.readSigned8();

    // In-payload category mirror (bits 1506..1513) & 6 trailing zero pad bits (bits 1514..1519)
    p.categoryPayload = static_cast<uint8_t>(r.read(8));
    p.trailing6 = static_cast<uint8_t>(r.read(6));

    // Native .syx loads keep NL2 Unison off with ready-to-play defaults when user clicks NL2 UNISON
    p.core[P_NL2_UNISON] = 0;
    p.core[P_NL2_STACK] = 4;
    p.core[P_NL2_UNISON_DETUNE] = 32;
    p.core[P_NL2_SPREAD] = 100;

    out = p;
    return true;
}

void encodeSyxProgram(const Program &p, uint8_t out[SYX_PROGRAM_SIZE],
                      uint8_t msgType, uint8_t bank, uint8_t location, uint8_t deviceId) noexcept
{
    std::memset(out, 0, SYX_PROGRAM_SIZE);
    out[0] = SYX_START;
    out[1] = VENDOR_ID;
    out[2] = deviceId & 0x7FU;
    out[3] = MODEL_NL3;
    out[4] = (msgType == TYPE_PROG_SLOT) ? TYPE_PROG_SLOT : TYPE_PROG_MEM;
    out[5] = bank & 0x7FU;
    out[6] = location & 0x7FU;

    for (int i = 0; i < NAME_MAX_LEN; ++i) {
        if (p.name[i] == '\0')
            break;
        out[7 + i] = static_cast<uint8_t>(p.name[i]) & 0x7FU;
    }
    out[23] = p.category & 0x7FU;
    std::memcpy(out + 24, p.headerSpares.data(), p.headerSpares.size());
    out[39] = static_cast<uint8_t>((p.version >> 7) & 0x7FU);
    out[40] = static_cast<uint8_t>(p.version & 0x7FU);

    uint8_t raw[SYX_UNPACKED_SIZE];
    std::memset(raw, 0, sizeof(raw));
    BitWriter w{raw, 0};

    w.write(p.version, 16);
    w.write(static_cast<uint32_t>(p.core[P_OSC1_SHAPE]), 7);
    w.write(static_cast<uint32_t>(p.core[P_OSC2_COARSE]), 7);
    w.write(static_cast<uint32_t>(p.core[P_OSC2_FINE]), 7);
    w.write(static_cast<uint32_t>(p.core[P_OSC2_SHAPE]), 7);
    w.write(static_cast<uint32_t>(p.core[P_OSCMIX]), 7);
    w.write(static_cast<uint32_t>(p.core[P_OSCMOD_AMT]), 7);
    w.write(static_cast<uint32_t>(p.core[P_LFO1_RATE]), 7);
    w.write(static_cast<uint32_t>(p.core[P_LFO1_AMT]), 7);
    w.write(static_cast<uint32_t>(p.core[P_LFO2_RATE]), 7);
    w.write(static_cast<uint32_t>(p.core[P_LFO2_AMT]), 7);
    w.write(static_cast<uint32_t>(p.core[P_AENV_ATK]), 7);
    w.write(static_cast<uint32_t>(p.core[P_AENV_DEC]), 7);
    w.write(static_cast<uint32_t>(p.core[P_AENV_SUS]), 7);
    w.write(static_cast<uint32_t>(p.core[P_AENV_REL]), 7);
    w.write(static_cast<uint32_t>(p.core[P_OUTPUT_LVL]), 7);
    w.write(static_cast<uint32_t>(p.core[P_FENV_ATK]), 7);
    w.write(static_cast<uint32_t>(p.core[P_FENV_DEC]), 7);
    w.write(static_cast<uint32_t>(p.core[P_FENV_SUS]), 7);
    w.write(static_cast<uint32_t>(p.core[P_FENV_REL]), 7);
    w.write(static_cast<uint32_t>(p.core[P_MENV_ATK]), 7);
    w.write(static_cast<uint32_t>(p.core[P_MENV_DEC_REL]), 7);
    w.write(static_cast<uint32_t>(p.core[P_MENV_AMT]), 7);
    w.write(static_cast<uint32_t>(p.core[P_FENV_AMT]), 7);
    w.write(static_cast<uint32_t>(p.core[P_FILT_FREQ1]), 7);
    w.write(static_cast<uint32_t>(p.core[P_FILT_RES]), 7);
    w.write(static_cast<uint32_t>(p.core[P_FILT_FREQ2]), 7);
    w.write(static_cast<uint32_t>(p.core[P_NL3_UNISON_DETUNE]), 7);
    w.write(static_cast<uint32_t>(p.core[P_FILT_DIST]), 7);
    w.write(static_cast<uint32_t>(p.core[P_OSC1_SYNC_TUNE]), 7);
    w.write(static_cast<uint32_t>(p.core[P_OSC2_SYNC_TUNE]), 7);
    w.write(static_cast<uint32_t>(p.core[P_OSC1_NOISE_SEED]), 7);
    w.write(static_cast<uint32_t>(p.core[P_OSC2_NOISE_SEED]), 7);
    w.write(static_cast<uint32_t>(p.core[P_OSC1_FM_AMT]), 7);
    w.write(static_cast<uint32_t>(p.core[P_OSC2_FM_AMT]), 7);
    w.write(static_cast<uint32_t>(p.core[P_OSC2_CARRIER_PITCH]), 7);
    w.write(static_cast<uint32_t>(p.core[P_OSC2_NOISE_TYPE]), 7);
    w.write(static_cast<uint32_t>(p.core[P_OSC2_MOD_PITCH]), 7);
    w.write(static_cast<uint32_t>(p.core[P_OSC2_NOISE_FREQ]), 7);

    w.write(p.spare1, 8);
    w.write(p.spare2, 8);

    w.write(static_cast<uint32_t>(p.core[P_GLIDE_RATE]), 7);
    w.write(static_cast<uint32_t>(p.core[P_ARP_RATE]), 7);
    w.write(static_cast<uint32_t>(p.core[P_VIB_RATE]), 7);
    w.write(static_cast<uint32_t>(p.core[P_VIB_AMT]), 7);
    w.write(static_cast<uint32_t>(p.core[P_ARP_SYNC_DIV]), 7);
    w.write(static_cast<uint32_t>(p.core[P_LFO1_SYNC_DIV]), 7);
    w.write(static_cast<uint32_t>(p.core[P_LFO2_SYNC_DIV]), 7);
    w.write(p.transpose, 7);

    w.write(static_cast<uint32_t>(std::clamp<int>(p.arpMaskLen, 1, 16) - 1), 4);
    w.write(static_cast<uint32_t>(p.core[P_SUB_ARP_MODE]), 4);
    w.write(p.spare3, 2);
    w.write(static_cast<uint32_t>(p.core[P_SUB_ARP_RANGE]), 3);
    w.write(p.spare4, 1);
    w.write(static_cast<uint32_t>(p.core[P_ARP_SUB_MODE]), 2);

    w.write(static_cast<uint32_t>(p.core[P_OSC1_WAVE]), 3);
    w.write(static_cast<uint32_t>(p.core[P_OSC1_SYNC]), 1);
    w.write(static_cast<uint32_t>(p.core[P_OSC2_WAVE]), 3);
    w.write(static_cast<uint32_t>(p.core[P_OSC2_SYNC]), 1);
    w.write(static_cast<uint32_t>(p.core[P_OSC2_KBT_OFF]), 1);
    w.write(static_cast<uint32_t>(p.core[P_OSC2_PARTIAL]), 1);
    w.write(static_cast<uint32_t>(p.core[P_OSCMOD_TYPE]), 3);

    w.write(static_cast<uint32_t>(p.core[P_LFO1_WAVE]), 3);
    w.write(static_cast<uint32_t>(p.core[P_LFO1_DEST]), 4);
    w.write(static_cast<uint32_t>(p.core[P_LFO1_ENV_KBS]), 2);
    w.write(p.lfo1Spare1, 1);
    w.write(static_cast<uint32_t>(p.core[P_LFO1_MONO]), 1);
    w.write(p.spare5, 1);
    w.write(static_cast<uint32_t>(p.core[P_LFO1_INV]), 1);

    w.write(static_cast<uint32_t>(p.core[P_LFO2_WAVE]), 3);
    w.write(static_cast<uint32_t>(p.core[P_LFO2_DEST]), 4);
    w.write(static_cast<uint32_t>(p.core[P_LFO2_ENV_KBS]), 2);
    w.write(p.spare6, 1);
    w.write(static_cast<uint32_t>(p.core[P_LFO2_MONO]), 1);
    w.write(p.lfo2Spare2, 1);
    w.write(static_cast<uint32_t>(p.core[P_LFO2_INV]), 1);
    w.write(p.spare7, 1);

    w.write(static_cast<uint32_t>(p.core[P_MENV_INV]), 1);
    w.write(static_cast<uint32_t>(p.core[P_MENV_DEST]), 4);
    w.write(static_cast<uint32_t>(p.core[P_MENV_MODE]), 1);
    w.write(static_cast<uint32_t>(p.core[P_MENV_REPEAT]), 1);

    w.write(static_cast<uint32_t>(p.core[P_FILT1_TYPE]), 3);
    w.write(static_cast<uint32_t>(p.core[P_FILT1_SLOPE]), 2);
    w.write(static_cast<uint32_t>(p.core[P_FENV_VEL]), 1);
    w.write(static_cast<uint32_t>(p.core[P_FILT1_KBT]), 1);
    w.write(static_cast<uint32_t>(p.core[P_FENV_INV]), 1);
    w.write(static_cast<uint32_t>(p.core[P_AENV_EXP_ATK]), 1);
    w.write(static_cast<uint32_t>(p.core[P_MENV_EXP_ATK]), 1);
    w.write(static_cast<uint32_t>(p.core[P_FENV_EXP_ATK]), 1);
    w.write(static_cast<uint32_t>(p.core[P_FILT_MODE]), 1);
    w.write(static_cast<uint32_t>(p.core[P_FILT2_ENV]), 1);
    w.write(static_cast<uint32_t>(p.core[P_FILT2_TYPE]), 3);
    w.write(static_cast<uint32_t>(p.core[P_FILT_BYPASS]), 1);

    w.write(static_cast<uint32_t>(p.core[P_LFO1_SYNC]), 1);
    w.write(static_cast<uint32_t>(p.core[P_LFO2_SYNC]), 1);
    w.write(static_cast<uint32_t>(p.core[P_ARP_SYNC]), 1);
    w.write(static_cast<uint32_t>(p.core[P_OSCMIX_NOISE]), 1);
    w.write(static_cast<uint32_t>(p.core[P_GLIDE_MODE]), 2);
    w.write(static_cast<uint32_t>(p.core[P_VIB_SOURCE]), 2);
    w.write(static_cast<uint32_t>(p.core[P_MONO_MODE]), 1);
    w.write(static_cast<uint32_t>(p.core[P_ARP_RUN]), 1);
    w.write(p.spare8, 1);
    w.write(static_cast<uint32_t>(p.core[P_NL3_UNISON]), 1);
    w.write(static_cast<uint32_t>(p.core[P_OCTAVE_SHIFT]), 3);
    w.write(static_cast<uint32_t>(p.core[P_CHORD_MEM]), 1);
    w.write(static_cast<uint32_t>(p.core[P_ARP_MODE]), 3);
    w.write(static_cast<uint32_t>(p.core[P_ARP_RANGE]), 3);
    w.write(static_cast<uint32_t>(p.core[P_ARP_KBD_SYNC]), 1);
    w.write(p.spare9Hi, 1);
    w.write(p.spare9Lo, 1);
    uint16_t syxMask = p.arpMask;
    syxMask = static_cast<uint16_t>(((syxMask & 0xF0F0U) >> 4) | ((syxMask & 0x0F0FU) << 4));
    syxMask = static_cast<uint16_t>(((syxMask & 0xCCCCU) >> 2) | ((syxMask & 0x3333U) << 2));
    syxMask = static_cast<uint16_t>(((syxMask & 0xAAAAU) >> 1) | ((syxMask & 0x5555U) << 1));
    w.write(syxMask, 16);
    w.write(static_cast<uint32_t>(p.core[P_LEGATO_MODE]), 1);
    w.write(static_cast<uint32_t>(p.core[P_MONO_ALLOC]), 2);

    for (int g = 0; g < N_MORPH_GROUPS; ++g) {
        for (int s = 0; s < N_MORPH_SLOTS; ++s)
            w.writeSigned8(p.morph[static_cast<size_t>(g)][static_cast<size_t>(s)]);
    }

    const uint8_t cappedChordCount = std::min<uint8_t>(p.chordCount, 15);
    w.write(cappedChordCount, 4);
    for (int i = 0; i < MAX_CHORD_NOTES; ++i)
        w.writeSigned8(i < cappedChordCount ? p.chordPositions[static_cast<size_t>(i)] : static_cast<int8_t>(0));

    w.write(p.categoryPayload, 8);
    w.write(p.trailing6, 6);

    raw[SYX_UNPACKED_SIZE - 1] = sum8(raw, SYX_UNPACKED_SIZE - 1);
    pack8to7(raw, out + 41);
    out[260] = SYX_END;
}

bool loadSyxOrMidBank(const uint8_t *data, size_t size, std::vector<BankEntry> &out, bool sortByLocation)
{
    out.clear();
    if (data == nullptr || size < 14)
        return false;

    std::vector<std::vector<uint8_t>> rawMsgs;
    const bool isSmf = (std::memcmp(data, "MThd", 4) == 0);
    if (isSmf) {
        extractSmfSysex(data, size, rawMsgs);
    }
    if (!isSmf) {
        size_t pos = 0;
        while (pos < size) {
            if (data[pos] != SYX_START) {
                ++pos;
                continue;
            }
            size_t end = pos + 1;
            while (end < size && data[end] != SYX_END)
                ++end;
            if (end >= size)
                break;
            rawMsgs.emplace_back(data + pos, data + end + 1);
            pos = end + 1;
        }
    }

    for (const auto &msg : rawMsgs) {
        Program prog;
        if (!decodeSyxProgram(msg.data(), msg.size(), prog))
            continue;
        out.push_back({prog, prog.syxBank, prog.syxLocation});
    }

    if (sortByLocation && out.size() > 1) {
        std::stable_sort(out.begin(), out.end(), [](const BankEntry &a, const BankEntry &b) {
            if (a.bank != b.bank)
                return a.bank < b.bank;
            return a.location < b.location;
        });
    }
    return !out.empty();
}

std::vector<uint8_t> encodeSmfFromSyx(const std::vector<std::array<uint8_t, SYX_PROGRAM_SIZE>> &messages)
{
    std::vector<uint8_t> track;
    // Set Tempo 120 BPM (500,000 us/quarter note) at delta 0
    const uint8_t tempoMeta[] = {0x00, 0xFF, 0x51, 0x03, 0x07, 0xA1, 0x20};
    track.insert(track.end(), tempoMeta, tempoMeta + sizeof(tempoMeta));

    for (size_t i = 0; i < messages.size(); ++i) {
        writeVlq(track, i == 0 ? 0U : 15U);
        track.push_back(0xF0);
        writeVlq(track, static_cast<uint32_t>(SYX_PROGRAM_SIZE - 1));
        track.insert(track.end(), messages[i].begin() + 1, messages[i].end());
    }
    const uint8_t eot[] = {0x00, 0xFF, 0x2F, 0x00};
    track.insert(track.end(), eot, eot + sizeof(eot));

    std::vector<uint8_t> smf = {
        'M', 'T', 'h', 'd', 0x00, 0x00, 0x00, 0x06,
        0x00, 0x00, 0x00, 0x01, 0x01, 0x80,
        'M', 'T', 'r', 'k',
        static_cast<uint8_t>((track.size() >> 24) & 0xFFU),
        static_cast<uint8_t>((track.size() >> 16) & 0xFFU),
        static_cast<uint8_t>((track.size() >> 8) & 0xFFU),
        static_cast<uint8_t>(track.size() & 0xFFU)
    };
    smf.insert(smf.end(), track.begin(), track.end());
    return smf;
}

} // namespace nl3
