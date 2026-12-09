# OpenAM-NL3 SysEx & MIDI File Specification

`OpenAM-NL3` reads and writes native 261-byte Nord Lead 3 / Nord Rack 3 OS v1.18 and v1.20 Program dumps in both raw System Exclusive (`.syx`) and Standard MIDI File (`.mid`) formats.

This implementation was verified 100% byte-for-byte round-trip across **1,264** standalone hardware Programs (1,008 Clavia Factory Bank programs + 256 Alan M. hardware programs) and **652** embedded Performance-slot programs.

## 1. 261-Byte Program SysEx Envelope

| Byte Offset | Len | Field | Verified Value |
|------------:|----:|-------|----------------|
| `0` | 1 | SysEx Start | `0xF0` |
| `1` | 1 | Manufacturer ID | `0x33` (Clavia) |
| `2` | 1 | Device ID | `0x00`–`0x7F` (`0x7F` = All) |
| `3` | 1 | Model ID | `0x09` (NL3) |
| `4` | 1 | Message Type | `0x20` (Slot dump) or `0x21` (Memory location dump) |
| `5` | 1 | Bank / Slot | `0x00`–`0x07` (Banks 1–8) for `0x21`; `0x00`–`0x04` for `0x20` |
| `6` | 1 | Location / Spare | `0x00`–`0x7F` (Program 1–128) for `0x21`; `0x00` for `0x20` |
| `7..22` | 16 | Program Name | 7-bit ASCII, NUL-padded if shorter than 16 chars |
| `23` | 1 | Category ID | `0x00`–`0x0E` (`0x0E` = `No Cat`) |
| `24..38` | 15 | Header Spares | Always `0x00` (preserved on round-trip) |
| `39..40` | 2 | Version (7-bit) | `(b39 << 7) | b40` (`118` = v1.18, `120` = v1.20) |
| `41..259` | 219 | Packed Payload | 8-to-7 bit MSB-first packing of 191 unpacked bytes + 5 trailing zero bits |
| `260` | 1 | SysEx End | `0xF7` |

### Category IDs

| ID | Category | ID | Category | ID | Category |
|---:|----------|---:|----------|---:|----------|
| `0` | Acoustic | `5` | Fantasy | `10` | Piano |
| `1` | Arpeggio | `6` | FX | `11` | Synth |
| `2` | Bass | `7` | Lead | `12` | User1 |
| `3` | Classic | `8` | Organ | `13` | User2 |
| `4` | Drum | `9` | Pad | `14` | No Cat |

## 2. Bit Packing & Checksum

- Unpacked payload is **191 bytes** (`1,528` bits): **190 bytes** of MSB-first bit-packed fields (`1,520` bits) followed by byte 190 = `sum(unpacked[0..189]) & 0xFF`.
- Packed into **219** 7-bit MIDI data bytes (`219 * 7 = 1,533` bits), leaving **5 trailing zero bits** in the LSBs of byte 259.

## 3. Verified Hardware Errata (Manual vs. Actual Dumps)

1. **Header byte 23** holds the Category ID (`0x00..0x0E`, where `0x0E` is `No Cat`, not `User3`), followed by 15 zero spare bytes. Payload bits `1506..1513` hold an in-payload copy of the same Category ID.
2. **Packed length** is **219** bytes (261 total), not 210 as misprinted in manual pp. 148–149.
3. **Bits `354..369`** hold OS v1.20 Sub-Arpeggiator & Arp Mask length: `arp_mask_len` (4b, stored as `len - 1`), `sub_arp_mode` (4b), `spare3` (2b), `sub_arp_range` (3b), `spare4` (1b), `arp_sub_mode` (2b).
4. **Bit `378` (`osc2_kbt_off`)** is inverted: `0` = Keyboard Tracking ON, `1` = Keyboard Tracking OFF (fixed Hz).
5. **Five 1-bit spacers** exist at bits `392`, `394`, `405`, `407`, `409` around LFO 1/2 `mono`/`invert` and Mod Env `invert`.
6. **Bit `444` (`spare8`)** is 1 bit (not 8) and is `1` in 7 factory patches; preserved verbatim.
7. **Bits `456..474`** hold `arp_kbd_sync` (1b), `spare9_hi` (1b), `spare9_lo` (1b, defaults to `1` on v1.18+/v1.20), and the **16-bit `arp_mask`** (bit 459 / MSB = Step 1; `1` = play, `0` = mute).
8. **Bits `476..477` (`mono_allocation_mode`)** use hardware order `0 = Last`, `1 = Lo`, `2 = Hi`.
9. **Bits `478..1309`** store `4 x 26` Morph deltas as **signed `int8_t`** (`-127..+127`) in order: Wheel, Aftertouch, Velocity, Keyboard.
10. **Bits `1310..1505`** store **4-bit `chord_mem_count`** (`0..15`) followed by **`24 x int8_t`** signed semitone offsets (`-128..+127`).
11. **Bits `1514..1519`** are 6 zero padding bits aligning the record to byte 190 before the checksum.

## 4. Standard MIDI Files (`.mid`) & OpenAM-NL3 Extended Presets

- `.mid` banks wrap the exact same 261-byte SysEx messages inside Format 0 SMF SysEx events (`0xF0 <VLQ> ... 0xF7`). Clavia factory `.mid` files store messages in alphabetical order, so `loadSyxOrMidBank` supports sorting by the authoritative location byte (`msg[6]`).
- Extended OpenAM-NL3 features (`NL2 UNISON`, `STACK 1–24`, `NL2 Detune`, `Spread`, and `Chord Memory > 15` voices) are persisted cleanly in plugin state and `.oamnl3` XML files. Exporting a program with extended settings to native `.syx` writes a 100% hardware-compatible 261-byte dump (capping `chord_mem_count` at 15 and omitting `NL2 UNISON`) and warns the user when extended parameters are not representable in hardware SysEx.
