# OpenAM-NL3

Clean-room JUCE 8 virtual-analog, deep-FM, and morphing synthesizer plugin (VST3, AU, CLAP, LV2, and Standalone) modeled on the Lead 3 / Rack 3 (OS v1.20) single-slot Program architecture. It comes pre-loaded with 256 factory programs from Alan Marcero's patch banks and requires no proprietary firmware or ROM dumps.

Independent clean-room project: unaffiliated with and unendorsed by the original hardware manufacturer.

> **OpenAM-NL3 vs. OpenAM-NL3-HW:** OpenAM-NL3 is a clean-room C++ synthesizer with pre-loaded patches, expanded Dual Unison (`NL3 UNISON` + 1-24 voice `UNISON STACK` with front-panel `Spread` and `ANALOG` Unison Model control), and no ROM requirement. If you want cycle-level emulation running original hardware firmware ROMs on emulated MC68331 + 6x DSP56362 silicon, see [OpenAM-NL3-HW](https://github.com/alanmarcero/OpenAM-NL3-HW).

![OpenAM-NL3 front panel](docs/screenshots/preview.png)

[Install plugins with OpenVST Manager](https://github.com/alanmarcero/alan-m-OpenVSTManager-releases/releases/latest) | [All plugins at alanmarcero.com/plugins](https://alanmarcero.com/plugins)

## Features

- Dual oscillators supporting Saw, Pulse/PWM, Triangle, Sine with self-feedback, Filtered Noise (128 deterministic seeds), and Dual Sine 2-op/4-op FM across all 7 Dual Sine topologies, plus Osc Sync, Synced Noise, `Partial No.`, `KBT Off Hz`, Linear FM (`FM`), Differential/Phase Modulation FM (`DFM`), Filter FM (`FILT`), Distortion (`DIST`), Distortion Modulation (`DM`), continuous AM-to-RM (`RM`), and `Noise3`.
- Six single filters (`LP`, `HP`, `BP` 6 dB Peak EQ, `BR`, `Classic` 24 dB ladder, `Dist LP`) and six multi-filters (`HP-LP` series, `LP+HP`, `LP+BP`, `BP+BP` parallel, `Peak3`, `Notch`) with 6/12/24 dB slopes, keyboard tracking, Osc 2 bypass, and `Noise3` filter routing.
- Four independent Morph groups (`Velocity`, `Keyboard`, `Aftertouch / Ctrl Pedal`, `Wheel`) mapped across 26 mode-multiplexed destinations with sum-before-clamp evaluation, live 15-LED ring tracking, Morph Assign span editing, Monitor/Copy/Paste, and full 4x26 matrix editing in `EDIT View 2`.
- Dual Unison and Chord Memory: `NL3 UNISON` provides the 5-virtual-voice true-stereo allpass-diffused ensemble with zero voice cost, while `UNISON STACK` (`NL2 1-24`) stacks 1 to 24 voices per note with independent detune, uncorrelated oscillator phases, and stereo spread across a pre-allocated 576-voice pool (24 logical notes x 24 stacked voices) with no polyphony loss. Both unison modes can run together, alongside learnable Chord Memory (up to 24 voices) with a clickable 2-octave editor in `EDIT View 3`.
- Front-panel `ANALOG` Unison button (and **Extended Settings → Tuning & Voice → Unison Model**): left-click cycles **Analog (60% detune)**, **Analog (full detune)**, and **Classic** (right-click opens the Model, Body, and Vintage menu). On **UNISON STACK** with four or more voices, **Unison Vintage** varies tuning, cutoff, and gain, and **Unison Body** steadies the fundamental in suitable subtractive patches. The **NL3 UNISON** stereo ensemble stays independent. **Analog (60% detune)** is the default for new instances, while legacy sessions without a saved unison model recall **Classic**.
- Arpeggiator with direction, octave, and clock-sync modes, 1-8 note sliding-window Sub-Arp, and clickable 16-step variable-length Mask grid.
- Two-page hardware panel (`1840 x 990` native, `1840 x 770` with the keyboard hidden, `0.75x` default window): FRONT provides 26 encoders with 15-LED rings, a 2x16 backlit dot-matrix LCD, and a 3-digit 7-segment Pitch display; EDIT exposes all 220 host-automatable parameters across three views with right-click `Lock Param`, MIDI CC Learn/Map, and typed value entry. ADSR and Mod Env releases taper asymptotically through `-96 dB` to zero.
- Playable 49-key keyboard (`C2-C6`) with a Pitch Stick and Mod Wheel. The click position on a key sets the velocity (44-127).
- Quality modes: `Standard 1x` (~10.9% single-core RTF for 24 voices at 48 kHz) and `HQ 2x` oversampling (~17.8% single-core RTF).

## Screenshots

FRONT panel with Morph Assign, Dual Unison, Arpeggiator, and Chord Memory lit:

![OpenAM-NL3 lit front panel](docs/screenshots/lit.png)

Default `0.75x` window size (`1380 x 793`, including the toolbar):

![OpenAM-NL3 default 0.75x window](docs/screenshots/window075.png)

EDIT View 1 (Oscillators, Filter, Amplifier):

![OpenAM-NL3 EDIT View 1](docs/screenshots/edit.png)

EDIT View 2 (LFOs, Mod Env, 4x26 Morph Matrix):

![OpenAM-NL3 EDIT View 2](docs/screenshots/edit2.png)

EDIT View 3 (Voice, Arpeggiator, Chord Memory, Global):

![OpenAM-NL3 EDIT View 3](docs/screenshots/edit3.png)

See [docs/SCREENSHOTS.md](docs/SCREENSHOTS.md) for gallery details.

## Presets, SysEx, and MIDI

- Ships with 256 pre-loaded programs compiled into the binary: `Bank 1: NL3 rev3` (`presets/Alan_M_NL3_rev3.syx`, `1:001-1:128`) and `Bank 2: NL2 for NL3` (`presets/Alan_M_NL2_for_NL3.syx`, `2:001-2:128`).
- Reads and writes bit-exact 261-byte native OS v1.20 `.syx` Program dumps and reads `.mid` Program dumps (verified against 2,272 hardware dumps with 0 byte mismatches), plus `.oamnl3` plugin presets with sidecar `.syx` export, live SysEx receive, and `.syx`/`.mid`/`.zip` folder import.
- Implements all 95 hardware MIDI CCs from the OS v1.20 MIDI chart (including the 12-state `CC 44` filter type mapping), verified by `midi_tests`.

## Measured, documented, and estimated

Because OpenAM-NL3 is a clean-room implementation without proprietary ROM extraction, the table below lists what comes from documentation and patch data versus engineering estimates:

| Subsystem | Status | Source / notes |
|---|---|---|
| 261-byte Program SysEx / `.mid` bit packing and checksum | Documented and measured | Verified bit-exact across 2,272 real OS v1.20 `.syx`/`.mid` dumps (0 byte mismatches). |
| 95 hardware MIDI CC map (including 12-state `CC 44`) | Documented | OS v1.20 MIDI Implementation Chart; all 95 CCs verified in `midi_tests`. |
| Dual Sine FM 7 topologies, Partial/Semitone tables, `DFM` vs `LFM`, `AM->RM` 2:1 | Documented | OS v1.20 Manual pp. 69-77; verified analytically in `engine_tests`. |
| 4x26 Morph sum-before-clamp and mode-multiplexed targets | Documented | OS v1.20 Manual pp. 29-31; verified in `engine_tests`. |
| LFO polarity, Mod Env A/D & A/R polarity, Sliding-Window Sub-Arp, Mask | Documented | OS v1.20 Manual pp. 42-52, 97-102, 130-131; verified in `engine_tests`. |
| `NL3 UNISON` 5-virtual-voice ensemble, `UNISON STACK`, and 1-24 `Chord Memory / Stack` | Documented and hardware-calibrated | `Chord Memory / Stack` 1-24 voice detune ratios and `N^-0.4` voice gain calibrated against physical OS v1.20 hardware; expanded `UNISON STACK` supersaw detune spread modeled clean-room. |
| Filter cutoff, resonance, and saturation (`24 dB LP`, `Classic`, `Dist LP`, `DIST`/`DM`) | Hardware-calibrated | Cutoff (`12.98 Hz - 19.91 kHz`), ZDF SVF / 4-pole ladder resonance, post-SVF `Dist LP` overdrive, `DIST` rail clipper, and `DM` duty-cycle comparator calibrated across 778 hardware test cases and 256 programs. |
| Envelope times (`0.5 ms - 45 s`), LFO rate (`9.0` steps/oct), pitch mod (`amt^3 / 16384`), Glide & Arp | Hardware-calibrated | Degree-8 `-40 dB` ADSR curve, linear Filter Env sustain/velocity, exponential LFO/Glide/Arp rates, `90%` Arp gate, and LSB-first 16-step Arp Mask calibrated against OS v1.20 hardware. |
| `Noise` 128-seed PRNG, `16 kHz` Synced Noise, and 3-step `LP`/`BP`/`HP` `Osc 2` noise SVF | Hardware-calibrated | 3-step `Osc 2` noise tap selector, SVF cutoff scaling, and `16 kHz` Synced Noise formant clocking calibrated against OS v1.20 hardware. |

## Building from source

Requires CMake 3.22+ and a C11/C++17 compiler (macOS 11.0+ `arm64`, Windows, or Linux). Formats default to VST3, CLAP, and Standalone, plus AU on macOS and LV2 on Linux. JUCE 8.0.9 is fetched from GitHub unless `-DOPENAMNL3_JUCE_DIR=/path/to/JUCE` is set.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -DOPENAMNL3_JUCE_DIR=/path/to/JUCE
cmake --build build --config Release
```

Outputs are written under `build/OpenAMNL3_artefacts/Release/` (`VST3/OpenAM-NL3.vst3`, `CLAP/OpenAM-NL3.clap`, `AU/OpenAM-NL3.component` on macOS, `LV2/OpenAM-NL3.lv2` on Linux, and `Standalone/OpenAM-NL3`). Pass `-DOPENAMNL3_SNAPSHOT=ON` to also build the deterministic UI verifier `OpenAMNL3Shot`.

Standalone unit tests (no JUCE required):

```bash
cmake -S tests -B build-tests -DCMAKE_BUILD_TYPE=Release
cmake --build build-tests
./build-tests/sysex_tests
./build-tests/midi_tests
./build-tests/engine_tests
```

## Documentation

- [docs/SYSEX.md](docs/SYSEX.md): 261-byte Program dump layout and codec notes
- [docs/ENGINE.md](docs/ENGINE.md): clean-room DSP engine, FM topologies, Dual Unison, and Morph architecture
- [docs/SCREENSHOTS.md](docs/SCREENSHOTS.md): gallery of FRONT and EDIT Views 1-3
- [CHANGES.md](CHANGES.md): release history

## License

Licensed under the [Mozilla Public License 2.0 (MPL-2.0)](LICENSE). Bundled UI fonts (`Michroma`, `Archivo`, `Jost`, `JetBrains Mono`) are licensed under the SIL Open Font License 1.1 (see `fonts/`).
