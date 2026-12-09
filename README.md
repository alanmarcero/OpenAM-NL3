# OpenAM-NL3

A clean-room JUCE 8 virtual-analog, deep-FM, and morphing synthesizer plugin (VST3, AU, and Standalone) modeled on the Clavia Nord Lead 3 / Nord Rack 3 (OS v1.20) single-slot Program architecture, expanded with Dual Unison (`NL3 UNISON` + `NL2 UNISON`) and zero-polyphony-loss voice stacking up to 24 voices per note.

![OpenAM-NL3 Front Panel](docs/screenshots/preview.png)

## Highlights

- **Bit-exact 261-byte native `.syx` & `.mid` Program I/O:** Reads and writes native NL3 OS v1.20 Program dumps (verified bit-exact across 2,272 real hardware `.syx` and `.mid` dumps), plus `.oamnl3` plugin presets with sidecar `.syx` export.
- **256 pre-loaded factory Programs:** Embedded directly in the plugin (`Bank 1: NL3 rev3` `1:001-1:128` and `Bank 2: NL2 for NL3` `2:001-2:128`), plus live SysEx receive and folder import for `.syx`, `.mid`, and `.zip` banks.
- **Deep FM & Oscillator Engine:** Dual oscillators (Saw, Pulse/PWM, Triangle, Sine with self-feedback, Filtered Noise with 128 deterministic seeds, and Dual Sine 2-op/4-op FM covering all 7 Dual Sine topologies), Osc Sync, Synced Noise, `Partial No.`, `KBT Off Hz`, Linear FM (`FM`), Differential/Phase Modulation FM (`DFM`), Filter FM (`FILT`), Distortion (`DIST`), Distortion Modulation (`DM`), continuous AM-to-RM (`RM`), and `Noise3`.
- **6 Single & 6 Multi Filters:** 6/12/24 dB `LP`, `HP`, `BP` (6 dB Peak EQ), `BR`, `Classic` 24 dB ladder, `Dist LP`, plus `HP-LP` series, `LP+HP`, `LP+BP`, `BP+BP` parallel, `Peak3`, and `Notch` multi-filter modes with keyboard tracking, Osc 2 bypass, and `Noise3` filter routing.
- **4 x 26 Morph Engine:** Four independent Morph groups (`Velocity`, `Keyboard`, `Aftertouch / Ctrl Pedal`, `Wheel`) mapped to 26 mode-multiplexed destinations with sum-before-clamp evaluation, live 15-LED ring tracking, Morph Assign span editing, Monitor/Copy/Paste, and full `4 x 26` matrix editing in `EDIT View 2`.
- **Dual Unison, Zero-Penalty Stack & Chord Memory:**
  - **`NL3 UNISON`:** Authentic zero-voice-cost 5-virtual-voice (2L / 1C / 2R) stereo ensemble with non-zero minimum detune floor.
  - **`NL2 UNISON`:** True multi-voice stacking (`Stack 1-24`) with independent detune and stereo spread (`0-100%`) and **zero polyphony reduction** (576-voice pre-allocated engine pool = 24 logical notes x 24 stacked voices). Both modes can run individually or together.
  - **`Chord Memory / Stack`:** Authentic learn workflow (press the same key *N* times to build an *N*-voice stack, or different keys for a transposable chord up to 24 voices), plus a clickable 2-octave piano editor in `EDIT View 3`.
- **Arpeggiator, Sliding-Window Sub-Arp & 16-Step Polymetric Mask:** Full direction/octave/clock-sync modes, 2/3/4-note sliding-window Sub-Arp, and clickable 16-step variable-length Mask grid.
- **2-Page Hardware UI & Complete Parameter Access:** Studio-grade hardware `FRONT` panel with 26 x 15-LED ring encoders, 2x16 backlit dot-matrix LCD, ruby-red 3-digit 7-segment Pitch display, and 3-view `EDIT` page exposing all 220 host-automatable parameters with right-click `Lock Param`, MIDI CC Learn/Map, and typed value entry.
- **Quality Modes:** `Standard 1x` and `HQ 2x` oversampling (24 voices at 48 kHz: ~10.9% single-core RTF in `Standard 1x`, ~17.8% in `HQ 2x`).

See [docs/SCREENSHOTS.md](docs/SCREENSHOTS.md) for full `FRONT`, `Morph Assign`, `0.75x`, and `EDIT Views 1-3` screenshots.

## Hardware Fidelity Transparency (Documented vs. Measured vs. Estimated)

OpenAM-NL3 is a clean-room implementation built without proprietary firmware or ROM extraction. The table below states which behaviors come from official documentation/real patch data and which curves are engineering estimates awaiting hardware measurements:

| Subsystem | Status | Source / Notes |
|---|---|---|
| 261-byte Program SysEx / `.mid` bit packing & checksum | **Documented & Measured** | Verified bit-exact across 2,272 real OS v1.20 `.syx`/`.mid` dumps (0 byte mismatches). |
| 95 Hardware MIDI CC map (incl. 12-state `CC 44`) | **Documented** | OS v1.20 MIDI Implementation Chart; all 95 CCs verified in `midi_tests`. |
| Dual Sine FM 7 topologies, Partial/Semitone tables, `DFM` vs `LFM`, `AM->RM` 2:1 | **Documented** | OS v1.20 Manual pp. 69-77; verified analytically in `engine_tests`. |
| 4 x 26 Morph sum-before-clamp & mode-multiplexed targets | **Documented** | OS v1.20 Manual pp. 60-66; verified in `engine_tests`. |
| LFO polarity (p. 48), Mod Env A/D & A/R polarity (p. 52), Sliding-Window Sub-Arp & Mask | **Documented** | OS v1.20 Manual pp. 46-55, 84-93; verified in `engine_tests`. |
| `NL3 UNISON` 5-virtual-voice ensemble detune spread & `NL2 UNISON` true stack | **Documented + Estimated** | Ensemble topology and non-zero detune floor documented; exact per-voice detune ratios in cents estimated. |
| Filter saturation curves (`Classic` ladder, `Dist LP`, `DIST`/`DM` waveshaper) | **Estimated** | Clean-room ZDF/TPT SVF, 4-pole ladder, and tanh saturation calibrated by ear; not curve-traced on physical hardware. |
| Exact envelope time table (`0.5 ms - 45 s`) & concave-up `Exp Atk` curve shape | **Documented endpoints, Estimated curve** | Min/max times and concave-up shape documented; intermediate curve polynomial estimated. |
| `Noise` 128-seed PRNG sequence & `LP`/`BP`/`HP` noise filter Q | **Estimated** | Deterministic per-seed PRNG and 2-pole SVF color filter; exact hardware LFSR polynomial unknown. |

## Building Locally (macOS arm64)

### Prerequisites
- macOS 11.0+ on Apple Silicon (`arm64`)
- Xcode / Clang with C++20 support and CMake 3.22+
- Local JUCE 8 checkout (passed via `-DFETCHCONTENT_SOURCE_DIR_JUCE=...` or fetched automatically if omitted)

### Build VST3, AU, Standalone & Snapshot Tool
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release \
  -DOPENAMNL3_SNAPSHOT=ON \
  -DFETCHCONTENT_SOURCE_DIR_JUCE=/path/to/JUCE
cmake --build build --config Release -j 4
```

Artifacts are written to:
- `build/OpenAMNL3_artefacts/Release/VST3/OpenAM-NL3.vst3`
- `build/OpenAMNL3_artefacts/Release/AU/OpenAM-NL3.component`
- `build/OpenAMNL3_artefacts/Release/Standalone/OpenAM-NL3.app`

### Run Unit Tests
```bash
cmake -S tests -B build-tests -DCMAKE_BUILD_TYPE=Release
cmake --build build-tests -j 4
./build-tests/sysex_tests
./build-tests/midi_tests
./build-tests/engine_tests
```

## Documentation

- [docs/SYSEX.md](docs/SYSEX.md) — Native 261-byte Program dump layout and codec notes
- [docs/ENGINE.md](docs/ENGINE.md) — Clean-room DSP engine, FM topologies, Dual Unison, and Morphing architecture
- [docs/SCREENSHOTS.md](docs/SCREENSHOTS.md) — Visual gallery of `FRONT` and `EDIT Views 1-3`
- [CHANGES.md](CHANGES.md) — Release history

## License & Disclaimer

Licensed under the [Mozilla Public License 2.0 (MPL-2.0)](LICENSE). Bundled UI fonts (`Michroma`, `Archivo`, `Jost`, `JetBrains Mono`) are licensed under the SIL Open Font License 1.1 (see `fonts/`).

*OpenAM-NL3 is an independent open-source clean-room project and is not affiliated with, sponsored by, or endorsed by Clavia DMI AB. "Nord", "Nord Lead", and "Nord Rack" are trademarks of Clavia DMI AB and are used here solely for factual compatibility reference.*
