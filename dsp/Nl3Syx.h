/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Alan Marcero (OpenAM-NL3) */
// Bit-exact Nord Lead 3 v1.18/v1.20 261-byte Program SysEx (.syx) and SMF (.mid) codec.
#pragma once
#include "Nl3Program.h"
#include <cstddef>
#include <cstdint>
#include <vector>

namespace nl3
{

inline constexpr size_t SYX_PROGRAM_SIZE = 261;
inline constexpr size_t SYX_PACKED_PAYLOAD_SIZE = 219;
inline constexpr size_t SYX_UNPACKED_SIZE = 191;

struct BankEntry
{
    Program program;
    uint8_t bank = 0;
    uint8_t location = 0;
};

// Decode one 261-byte Program SysEx message (type $20 or $21). Returns false on bad header/size/checksum.
bool decodeSyxProgram(const uint8_t *data, size_t size, Program &out) noexcept;

// Encode a Program into a complete 261-byte SysEx dump (F0 33 <dev> 09 <type> <bank> <loc> ... F7).
void encodeSyxProgram(const Program &prog, uint8_t out[SYX_PROGRAM_SIZE],
                      uint8_t msgType = 0x21, uint8_t bank = 0, uint8_t location = 0,
                      uint8_t deviceId = 0x7F) noexcept;

// Load all valid NL3 261-byte Program SysEx messages from either a raw .syx or a Standard MIDI File (.mid).
// Preserves order of appearance for raw .syx; sorts by location byte (msg[6]) when multiple slots share a bank in .mid.
bool loadSyxOrMidBank(const uint8_t *data, size_t size, std::vector<BankEntry> &out, bool sortByLocation = false);

// Wrap a list of 261-byte SysEx messages into a Standard MIDI File (Format 0, 1 track, 384 PPQN, 120 BPM).
std::vector<uint8_t> encodeSmfFromSyx(const std::vector<std::array<uint8_t, SYX_PROGRAM_SIZE>> &messages);

} // namespace nl3
